// RivaDisk - GPLv3 - see LICENSE
// Offline tests for the optional AI explainer's metadata, request and response
// serialization. No network request is made.

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>
#include <string>

#include "ui/AiExplainer.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using namespace rivadisk::ui;

    CHECK(aiEndpoint("https://api.openai.com") ==
          "https://api.openai.com/v1/chat/completions");
    CHECK(aiEndpoint("https://api.openai.com/v1/") ==
          "https://api.openai.com/v1/chat/completions");
    CHECK(aiEndpoint("http://localhost:11434/v1") ==
          "http://localhost:11434/v1/chat/completions");
    CHECK(aiEndpoint("https://host/custom/chat/completions") ==
          "https://host/custom/chat/completions");

    AiConfig disabled;
    QString reason;
    CHECK(!disabled.valid(&reason));
    CHECK(!reason.isEmpty());
    AiConfig enabled;
    enabled.enabled = true;
    CHECK(!enabled.valid(&reason));
    enabled.baseUrl = "https://api.example.test/v1";
    enabled.model = "test-model";
    CHECK(enabled.valid(&reason));
    enabled.baseUrl = "file:///tmp/model";
    CHECK(!enabled.valid(&reason));

    AiExplainContext context;
    context.path = "/home/private/report.bin";
    context.directory = false;
    context.bytes = 2048;
    context.files = 1;
    context.ruleId = "dev.cache";
    context.category = "Development";
    context.risk = "Safe";
    context.source = "cleanup-rule";

    const QJsonObject metadata = aiMetadata(context);
    CHECK(metadata.value(QStringLiteral("name")).toString() == QStringLiteral("report.bin"));
    CHECK(metadata.value(QStringLiteral("type")).toString() == QStringLiteral("file"));
    CHECK(metadata.value(QStringLiteral("sizeBytes")).toDouble() == 2048.0);
    CHECK(metadata.contains(QStringLiteral("ruleId")));

    const QByteArray request = aiRequestBodyBytes(enabled, context);
    CHECK(!request.contains("/home/private"));
    CHECK(request.contains("report.bin"));
    const QJsonDocument requestDocument = QJsonDocument::fromJson(request);
    CHECK(requestDocument.isObject());
    const QJsonObject body = requestDocument.object();
    CHECK(body.value(QStringLiteral("model")).toString() == QStringLiteral("test-model"));
    CHECK(body.value(QStringLiteral("messages")).toArray().size() == 2);
    CHECK(!body.value(QStringLiteral("stream")).toBool());
    CHECK(body.value(QStringLiteral("messages"))
              .toArray()
              .at(1)
              .toObject()
              .value(QStringLiteral("content"))
              .toString()
              .contains("report.bin"));

    const AiReply success = aiParseResponse(
        R"({"model":"test-model","choices":[{"message":{"role":"assistant","content":"Safe cache."}}]})",
        200);
    CHECK(success.ok);
    CHECK(success.text == QStringLiteral("Safe cache."));
    CHECK(success.model == QStringLiteral("test-model"));
    CHECK(success.httpStatus == 200);

    const AiReply legacy = aiParseResponse(R"({"choices":[{"text":"Legacy reply"}]})", 200);
    CHECK(legacy.ok);
    CHECK(legacy.text == QStringLiteral("Legacy reply"));

    const AiReply unauthorized = aiParseResponse(
        R"({"error":{"message":"invalid api key"}})", 401);
    CHECK(!unauthorized.ok);
    CHECK(unauthorized.error == QStringLiteral("invalid api key"));

    const AiReply invalid = aiParseResponse("not-json", 200);
    CHECK(!invalid.ok);
    CHECK(!invalid.error.isEmpty());

    const AiReply empty = aiParseResponse(R"({"choices":[]})", 200);
    CHECK(!empty.ok);
    CHECK(!empty.error.isEmpty());

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ai_explainer: all checks passed\n";
    return 0;
}
