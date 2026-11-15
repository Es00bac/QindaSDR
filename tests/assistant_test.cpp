// SPDX-License-Identifier: LGPL-3.0-or-later
// Exercises the assistant's request building, tool loop and error handling
// against a local stand-in for the Messages API. Nothing leaves this machine
// and no real key is used.
#include "assistant.h"
#include "bookmarks.h"
#include "receiver.h"
#include "scanner.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
struct Exchange { QJsonObject body; QHash<QByteArray, QByteArray> headers; };
class FakeApi : public QTcpServer {
public:
    QList<Exchange> requests;
    QList<QPair<int, QByteArray>> replies;
    FakeApi() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            auto *socket = nextPendingConnection();
            auto buffer = std::make_shared<QByteArray>();
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
                buffer->append(socket->readAll());
                const int end = buffer->indexOf("\r\n\r\n");
                if (end < 0) return;
                Exchange exchange;
                int length = 0;
                for (const auto &line : buffer->left(end).split('\n').mid(1)) {
                    const int colon = line.indexOf(':');
                    if (colon < 0) continue;
                    exchange.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
                }
                length = exchange.headers.value("content-length").toInt();
                if (buffer->size() < end + 4 + length) return;
                exchange.body = QJsonDocument::fromJson(buffer->mid(end + 4, length)).object();
                requests.append(exchange);
                const auto reply = replies.isEmpty() ? qMakePair(500, QByteArray("{}")) : replies.takeFirst();
                socket->write("HTTP/1.1 " + QByteArray::number(reply.first) + " X\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                              QByteArray::number(reply.second.size()) + "\r\n\r\n" + reply.second);
                socket->disconnectFromHost();
            });
        });
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("QindaSDRTests"); app.setApplicationName("Assistant");
    QTemporaryDir dir;
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    qputenv("PATH", dir.path().toUtf8());
    qunsetenv("ANTHROPIC_API_KEY");
    int failures = 0;
    auto check = [&](bool ok, const char *message) { if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); } };
    auto until = [&](auto condition, int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms && !condition()) { QCoreApplication::processEvents(); QThread::msleep(2); } return condition(); };
    Receiver radio;
    Scanner scanner(&radio);
    Bookmarks bookmarks;
    FakeApi api;
    check(api.listen(QHostAddress::LocalHost), "stand-in API listens on loopback");
    {
        // Credentials: never accepted malformed, stored owner-only, removable.
        Assistant off(&radio, &scanner, &bookmarks, nullptr, nullptr, QString());
        check(!off.configured() && !off.saveKey("sk-ant-api03-aaaaaaaaaaaaaaaaaaaaaaaa"), "no configuration directory means no credential handling at all");
        Assistant keys(&radio, &scanner, &bookmarks, nullptr, nullptr, dir.filePath("config"));
        check(!keys.configured(), "no key at first");
        check(!keys.saveKey("hunter2") && !keys.saveKey("sk-ant-short") && !keys.saveKey("sk-ant-with space aaaaaaaaaaaaaaaa"), "malformed keys rejected");
        check(keys.saveKey("  sk-ant-api03-TESTONLYnotarealkey0000000000 ") && keys.configured() && keys.keySource() == "saved on this computer", "key saved and loaded");
        const QFile file(dir.filePath("config/anthropic-api-key"));
        check(file.exists() && file.permissions() == (QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser), "key file is readable only by its owner");
        qputenv("ANTHROPIC_API_KEY", "sk-ant-api03-ENVONLYnotarealkey00000000000");
        Assistant environment(&radio, &scanner, &bookmarks, nullptr, nullptr, dir.filePath("config"));
        check(environment.keySource().contains("environment"), "environment variable takes precedence");
        qunsetenv("ANTHROPIC_API_KEY");
        keys.forgetKey();
        check(!keys.configured() && !file.exists(), "saved key can be removed");
        keys.setEndpoint(QUrl(QString("http://127.0.0.1:%1/v1/messages").arg(api.serverPort())));
        keys.ask("hello");
        check(api.requests.isEmpty() && !keys.busy() && keys.messages().last().toMap().value("role") == "notice", "nothing is sent without a key");
    }
    Assistant assistant(&radio, &scanner, &bookmarks, nullptr, nullptr, dir.filePath("config"));
    assistant.setEndpoint(QUrl(QString("http://127.0.0.1:%1/v1/messages").arg(api.serverPort())));
    assistant.setApiKeyForTesting("sk-ant-api03-TESTONLYnotarealkey0000000000");
    // A turn with reasoning, text and two tool calls, then a final answer.
    api.replies = {{200, R"({"model":"claude-opus-5-5","stop_reason":"tool_use","usage":{"input_tokens":1200,"output_tokens":60},"content":[
        {"type":"thinking","thinking":"","signature":"sig-abc123"},{"type":"text","text":"Let me check the radio."},
        {"type":"tool_use","id":"toolu_1","name":"get_radio_state","input":{}},
        {"type":"tool_use","id":"toolu_2","name":"tune_radio","input":{"frequency_mhz":5000}}]})"},
        {200, R"({"model":"claude-opus-5-5","stop_reason":"end_turn","usage":{"input_tokens":1500,"output_tokens":40,"cache_read_input_tokens":1000},"content":[{"type":"text","text":"The radio is stopped."}]})"}};
    assistant.ask("What is the radio doing?");
    check(assistant.busy(), "busy while a request is out");
    check(until([&] { return !assistant.busy(); }, 8000) && api.requests.size() == 2, "tool loop runs to the final answer");
    if (api.requests.size() == 2) {
        const auto &first = api.requests[0], &second = api.requests[1];
        check(first.headers.value("x-api-key") == "sk-ant-api03-TESTONLYnotarealkey0000000000" && first.headers.value("anthropic-version") == "2026-10-21", "authentication and version headers");
        check(first.headers.value("anthropic-beta") == "server-side-fallback-2026-07-01" && first.body.value("fallbacks") == "default", "refusal fallback requested");
        check(first.body.value("model") == "claude-opus-5-5" && first.body.value("max_tokens").toInt() == 16000 && first.body.value("output_config").toObject().value("effort") == "medium", "model, length and effort");
        check(!first.body.contains("thinking") && !first.body.contains("temperature") && !first.body.contains("tool_choice"), "no parameters the current models reject");
        check(first.body.value("tools").toArray().size() == 16 && first.body.value("system").toArray().first().toObject().value("text").toString().contains("receive-only"), "tools and system prompt present");
        for (const auto &t : first.body.value("tools").toArray()) check(t.toObject().value("input_schema").toObject().value("type") == "object" && !t.toObject().value("description").toString().isEmpty(), "every tool has a schema and description");
        check(first.body.value("messages").toArray().size() == 1, "first request carries only the question");
        const auto messages = second.body.value("messages").toArray();
        check(messages.size() == 3 && messages[1].toObject().value("role") == "assistant" && messages[2].toObject().value("role") == "user", "assistant turn and tool results appended");
        const auto echoed = messages[1].toObject().value("content").toArray();
        check(echoed.size() == 4 && echoed[0].toObject().value("type") == "thinking" && echoed[0].toObject().value("signature") == "sig-abc123", "reasoning block returned unchanged");
        const auto results = messages[2].toObject().value("content").toArray();
        check(results.size() == 2 && results[0].toObject().value("tool_use_id") == "toolu_1" && results[1].toObject().value("tool_use_id") == "toolu_2", "all results in one message, in order");
        check(!results[0].toObject().contains("is_error") && results[0].toObject().value("content").toArray().first().toObject().value("text").toString().contains("\"running\":false"), "state tool reports the real, stopped receiver");
        check(results[1].toObject().value("is_error").toBool(), "out-of-range tuning is refused and reported as an error");
    }
    check(!radio.running() && radio.mode() == "sky", "a rejected tool call changes nothing");
    QStringList roles;
    for (const auto &m : assistant.messages()) roles << m.toMap().value("role").toString();
    check(roles == QStringList{"user", "assistant", "assistant"} && assistant.messages().last().toMap().value("text") == "The radio is stopped.", "transcript shows the conversation");
    check(assistant.sessionCost() > 0.006 && assistant.sessionCost() < 0.02 && assistant.sessionTokens() == 3800, "cost estimate from reported token counts");
    // A bookmark tool call acts on the real store.
    api.requests.clear();
    api.replies = {{200, R"({"model":"claude-opus-5-5","stop_reason":"tool_use","usage":{},"content":[{"type":"tool_use","id":"toolu_3","name":"bookmarks","input":{"action":"add","name":"Weather","frequency_mhz":162.55}}]})"},
        {200, R"({"model":"claude-opus-5-5","stop_reason":"end_turn","usage":{},"content":[{"type":"text","text":"Saved."}]})"}};
    assistant.ask("Bookmark the weather channel");
    check(until([&] { return !assistant.busy(); }, 8000) && bookmarks.items().size() == 1 && bookmarks.items().first().toMap().value("mhz").toDouble() == 162.55, "tool call saved a bookmark");
    check(api.requests.size() == 2 && api.requests[0].body.value("messages").toArray().size() == 5, "earlier turns stay in the conversation");
    // Authentication failure: explained, and the unanswered question is not left dangling.
    api.requests.clear();
    api.replies = {{401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})"}};
    assistant.ask("Tune somewhere");
    check(until([&] { return !assistant.busy(); }, 5000) && assistant.messages().last().toMap().value("text").toString().contains("key was not accepted"), "rejected key is explained");
    api.requests.clear();
    api.replies = {{200, R"({"model":"claude-opus-5-5","stop_reason":"refusal","stop_details":{"type":"refusal","category":"cyber","explanation":"not allowed"},"usage":{},"content":[]})"}};
    assistant.ask("Something declined");
    check(until([&] { return !assistant.busy(); }, 5000) && assistant.messages().last().toMap().value("text").toString().contains("declined"), "refusal is reported as a refusal");
    check(api.requests.size() == 1 && api.requests[0].body.value("messages").toArray().last().toObject().value("content").toArray().first().toObject().value("text") == "Something declined"
        && api.requests[0].body.value("messages").toArray().size() == 9, "failed question was removed before the next request");
    // Overload is retried without bothering the person.
    api.requests.clear();
    api.replies = {{529, R"({"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})"},
        {200, R"({"model":"claude-opus-5-5","stop_reason":"end_turn","usage":{},"content":[{"type":"text","text":"Back."}]})"}};
    assistant.ask("Are you there?");
    check(until([&] { return !assistant.busy(); }, 9000) && api.requests.size() == 2 && assistant.messages().last().toMap().value("text") == "Back.", "overloaded service retried");
    // Cut-off reply and model switch.
    api.requests.clear();
    api.replies = {{200, R"({"model":"claude-opus-5-5","stop_reason":"max_tokens","usage":{},"content":[{"type":"text","text":"Partial"}]})"}};
    assistant.ask("Long answer please");
    check(until([&] { return !assistant.busy(); }, 5000) && assistant.messages().last().toMap().value("text").toString().contains("cut off"), "truncated reply is flagged");
    assistant.setModel("claude-haiku-5-5");
    check(assistant.messages().isEmpty(), "changing model starts a new conversation");
    api.requests.clear();
    api.replies = {{200, R"({"model":"claude-haiku-5-5","stop_reason":"end_turn","usage":{},"content":[{"type":"text","text":"Hi."}]})"}};
    assistant.ask("Hello");
    check(until([&] { return !assistant.busy(); }, 5000) && api.requests.size() == 1 && api.requests[0].body.value("model") == "claude-haiku-5-5"
        && !api.requests[0].body.contains("fallbacks") && !api.requests[0].headers.contains("anthropic-beta"), "Haiku requests omit the unsupported fallback");
    assistant.setModel("not-a-model");
    check(assistant.model() == "claude-haiku-5-5", "unknown model names are ignored");
    // Cancelling mid-request leaves a usable conversation.
    api.requests.clear(); api.replies.clear();
    assistant.ask("This will be cancelled");
    assistant.cancel();
    check(!assistant.busy() && assistant.messages().last().toMap().value("text") == "Stopped.", "cancel stops immediately");
    std::printf("Assistant verification: %s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
