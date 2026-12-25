// RivaDisk - GPLv3 - see LICENSE

#include "ui/AiExplainer.hpp"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>

#include <utility>

namespace rivadisk::ui {
namespace {

constexpr const char* kSystemPrompt =
    "You are RivaDisk's cautious file-explanation assistant. Explain the supplied metadata in "
    "plain language and say whether it is usually safe to delete. Never claim to have read file "
    "contents. Distinguish disposable caches/build artifacts from user data, mention the risk and "
    "whether the application should be closed first. Keep the answer under 180 words. If the "
    "metadata is insufficient, say so instead of guessing.";

QString firstContent(const QJsonObject& root) {
    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (!choices.isEmpty()) {
        const QJsonObject choice = choices.at(0).toObject();
        const QJsonObject message = choice.value(QStringLiteral("message")).toObject();
        const QJsonValue content = message.value(QStringLiteral("content"));
        if (content.isString()) return content.toString();
        if (content.isArray()) {
            QString joined;
            for (const QJsonValue& part : content.toArray()) {
                if (part.isObject()) {
                    const QJsonValue text = part.toObject().value(QStringLiteral("text"));
                    if (text.isString()) joined += text.toString();
                } else if (part.isString()) {
                    joined += part.toString();
                }
            }
            return joined;
        }
        const QJsonValue text = choice.value(QStringLiteral("text"));
        if (text.isString()) return text.toString();
    }
    const QJsonValue outputText = root.value(QStringLiteral("output_text"));
    if (outputText.isString()) return outputText.toString();
    return {};
}

}  // namespace

bool AiConfig::valid(QString* error) const {
    const auto fail = [error](const QString& reason) {
        if (error != nullptr) *error = reason;
        return false;
    };
    if (!enabled) return fail(QStringLiteral("AI explanation is disabled in Settings."));
    if (baseUrl.trimmed().isEmpty()) return fail(QStringLiteral("Base URL is missing."));
    if (model.trimmed().isEmpty()) return fail(QStringLiteral("Model is missing."));
    const QUrl endpoint(aiEndpoint(baseUrl));
    if (!endpoint.isValid() || (endpoint.scheme() != QStringLiteral("http") &&
                                endpoint.scheme() != QStringLiteral("https"))) {
        return fail(QStringLiteral("Base URL must be an http(s) URL."));
    }
    if (error != nullptr) error->clear();
    return true;
}

QString aiEndpoint(const QString& baseUrl) {
    QString base = baseUrl.trimmed();
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    if (base.isEmpty()) return {};
    if (base.endsWith(QStringLiteral("/chat/completions"))) return base;
    if (base.endsWith(QStringLiteral("/v1"))) return base + QStringLiteral("/chat/completions");
    return base + QStringLiteral("/v1/chat/completions");
}

QJsonObject aiMetadata(const AiExplainContext& context) {
    QJsonObject metadata;
    QString name = QFileInfo(context.path).fileName();
    if (name.isEmpty()) {
        QString fallback = QFileInfo(context.name).fileName();
        if (fallback.isEmpty()) {
            fallback = context.name;
            fallback.replace(QLatin1Char('\\'), QLatin1Char('/'));
            fallback = fallback.section(QLatin1Char('/'), -1);
        }
        name = fallback;
    }
    if (name.isEmpty()) name = QStringLiteral("unnamed");
    metadata.insert(QStringLiteral("name"), name);
    metadata.insert(QStringLiteral("type"),
                     context.directory ? QStringLiteral("directory") : QStringLiteral("file"));
    metadata.insert(QStringLiteral("sizeBytes"), static_cast<double>(context.bytes));
    metadata.insert(QStringLiteral("fileCount"), static_cast<double>(context.files));
    if (!context.ruleId.isEmpty()) metadata.insert(QStringLiteral("ruleId"), context.ruleId);
    if (!context.category.isEmpty()) metadata.insert(QStringLiteral("category"), context.category);
    if (!context.risk.isEmpty()) metadata.insert(QStringLiteral("risk"), context.risk);
    if (!context.source.isEmpty()) metadata.insert(QStringLiteral("source"), context.source);
    return metadata;
}

QJsonObject aiRequestBody(const AiConfig& config, const AiExplainContext& context) {
    const QString metadata = QString::fromUtf8(
        QJsonDocument(aiMetadata(context)).toJson(QJsonDocument::Compact));
    const QString userPrompt =
        QStringLiteral("Here is metadata about one filesystem item:\n%1\n\n"
                       "Explain what this item is, whether deleting it is normally safe, and what "
                       "the user should check first. The JSON contains no file contents.")
            .arg(metadata);

    QJsonArray messages;
    QJsonObject systemMessage;
    systemMessage.insert(QStringLiteral("role"), QStringLiteral("system"));
    systemMessage.insert(QStringLiteral("content"), QString::fromLatin1(kSystemPrompt));
    messages.append(systemMessage);
    QJsonObject userMessage;
    userMessage.insert(QStringLiteral("role"), QStringLiteral("user"));
    userMessage.insert(QStringLiteral("content"), userPrompt);
    messages.append(userMessage);

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model.trimmed());
    body.insert(QStringLiteral("messages"), messages);
    body.insert(QStringLiteral("temperature"), 0.2);
    body.insert(QStringLiteral("max_tokens"), 320);
    body.insert(QStringLiteral("stream"), false);
    return body;
}

QByteArray aiRequestBodyBytes(const AiConfig& config, const AiExplainContext& context) {
    return QJsonDocument(aiRequestBody(config, context)).toJson(QJsonDocument::Compact);
}

AiReply aiParseResponse(const QByteArray& body, int httpStatus) {
    AiReply reply;
    reply.httpStatus = httpStatus;
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        reply.error = QStringLiteral("The endpoint returned invalid JSON.");
        return reply;
    }
    if (!document.isObject()) {
        reply.error = QStringLiteral("The endpoint returned a non-object JSON value.");
        return reply;
    }
    const QJsonObject root = document.object();
    reply.model = root.value(QStringLiteral("model")).toString();

    if (httpStatus < 200 || httpStatus >= 300) {
        const QJsonObject errorObject = root.value(QStringLiteral("error")).toObject();
        const QString message = errorObject.value(QStringLiteral("message")).toString();
        reply.error = message.isEmpty()
                          ? QStringLiteral("The AI endpoint returned HTTP %1.").arg(httpStatus)
                          : message;
        return reply;
    }

    reply.text = firstContent(root).trimmed();
    if (reply.text.isEmpty()) {
        const QJsonObject errorObject = root.value(QStringLiteral("error")).toObject();
        reply.error = errorObject.value(QStringLiteral("message")).toString();
        if (reply.error.isEmpty()) reply.error = QStringLiteral("The AI response contained no text.");
        return reply;
    }
    reply.ok = true;
    return reply;
}

AiExplainer::AiExplainer(QObject* parent)
    : QObject(parent), m_manager(new QNetworkAccessManager(this)), m_config(loadConfig()) {}

AiConfig AiExplainer::loadConfig() {
    QSettings settings;
    AiConfig config;
    config.enabled = settings.value(QStringLiteral("ai/enabled"), false).toBool();
    config.baseUrl = settings.value(QStringLiteral("ai/baseUrl")).toString();
    config.model = settings.value(QStringLiteral("ai/model")).toString();
    config.apiKey = settings.value(QStringLiteral("ai/apiKey")).toString();
    return config;
}

bool AiExplainer::reloadConfig() {
    m_config = loadConfig();
    return true;
}

bool AiExplainer::saveConfig(const AiConfig& config, QString* error) {
    QSettings settings;
    settings.setValue(QStringLiteral("ai/enabled"), config.enabled);
    settings.setValue(QStringLiteral("ai/baseUrl"), config.baseUrl.trimmed());
    settings.setValue(QStringLiteral("ai/model"), config.model.trimmed());
    settings.setValue(QStringLiteral("ai/apiKey"), config.apiKey);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (error != nullptr) *error = QStringLiteral("Could not save AI settings.");
        return false;
    }
    m_config = config;
    m_config.baseUrl = m_config.baseUrl.trimmed();
    m_config.model = m_config.model.trimmed();
    if (error != nullptr) error->clear();
    return true;
}

bool AiExplainer::configured(QString* reason) const {
    return m_config.valid(reason);
}

void AiExplainer::cancel() {
    if (m_reply == nullptr) return;
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    reply->abort();
    reply->deleteLater();
}

void AiExplainer::explain(const AiExplainContext& context) {
    QString reason;
    if (!configured(&reason)) {
        AiReply reply;
        reply.error = reason;
        emit finished(reply);
        return;
    }
    cancel();

    QNetworkRequest request{QUrl(aiEndpoint(m_config.baseUrl))};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(45000);
    if (!m_config.apiKey.isEmpty()) {
        request.setRawHeader("Authorization", "Bearer " + m_config.apiKey.toUtf8());
    }
    m_reply = m_manager->post(request, aiRequestBodyBytes(m_config, context));
    connect(m_reply, &QNetworkReply::finished, this, &AiExplainer::handleReply);
}

void AiExplainer::handleReply() {
    auto* reply = qobject_cast<QNetworkReply*>(sender());
    if (reply == nullptr) return;
    if (reply != m_reply) {
        reply->deleteLater();
        return;
    }
    m_reply = nullptr;
    const QByteArray body = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    AiReply parsed;
    if (reply->error() != QNetworkReply::NoError && status == 0) {
        parsed.error = reply->errorString();
    } else {
        parsed = aiParseResponse(body, status);
    }
    reply->deleteLater();
    emit finished(parsed);
}

}  // namespace rivadisk::ui
