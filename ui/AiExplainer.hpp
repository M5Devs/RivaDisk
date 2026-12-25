// RivaDisk - GPLv3 - see LICENSE
// Optional, privacy-first AI explainer. It is disabled by default and sends
// only a small metadata description to an OpenAI-compatible endpoint. File
// contents never enter a request.

#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

namespace rivadisk::ui {

struct AiConfig {
    bool enabled = false;
    QString baseUrl;
    QString model;
    QString apiKey;

    [[nodiscard]] bool valid(QString* error = nullptr) const;
};

struct AiExplainContext {
    QString path;
    QString name;
    bool directory = false;
    quint64 bytes = 0;
    quint64 files = 0;
    QString ruleId;
    QString category;
    QString risk;
    QString source;
};

struct AiReply {
    bool ok = false;
    QString text;
    QString error;
    int httpStatus = 0;
    QString model;
};

/// Normalizes a base URL to an OpenAI-compatible chat-completions endpoint.
[[nodiscard]] QString aiEndpoint(const QString& baseUrl);

/// Metadata object sent to the model. It deliberately contains only the
/// basename, size/kind and rule/category context.
[[nodiscard]] QJsonObject aiMetadata(const AiExplainContext& context);

[[nodiscard]] QJsonObject aiRequestBody(const AiConfig& config,
                                        const AiExplainContext& context);
[[nodiscard]] QByteArray aiRequestBodyBytes(const AiConfig& config,
                                            const AiExplainContext& context);

/// Parses an OpenAI-compatible response without touching the network.
[[nodiscard]] AiReply aiParseResponse(const QByteArray& body, int httpStatus);

class AiExplainer final : public QObject {
    Q_OBJECT

public:
    explicit AiExplainer(QObject* parent = nullptr);

    [[nodiscard]] AiConfig config() const { return m_config; }
    void setConfig(const AiConfig& config) { m_config = config; }
    [[nodiscard]] bool reloadConfig();
    [[nodiscard]] bool saveConfig(const AiConfig& config, QString* error = nullptr);
    [[nodiscard]] static AiConfig loadConfig();
    [[nodiscard]] bool configured(QString* reason = nullptr) const;

    void explain(const AiExplainContext& context);
    void cancel();

signals:
    void finished(const rivadisk::ui::AiReply& reply);

private:
    void handleReply();

    QNetworkAccessManager* m_manager = nullptr;
    QNetworkReply* m_reply = nullptr;
    AiConfig m_config;
};

}  // namespace rivadisk::ui
