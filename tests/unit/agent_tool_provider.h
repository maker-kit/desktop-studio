#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <functional>
#include <memory>

namespace cavo::test {
class ToolProvider : public QTcpServer {
public:
    QList<QJsonObject> requests;
    QJsonObject arguments;
    QList<QPair<QString, QJsonObject>> pendingTools;
    bool callTool = true;
    int failureRequest = 0;
    int failureAdvanceRequest = 0;
    int advanceRequests = 0;
    int summaryRequests = 0;
    QString answer = "SDK table completed";
    std::function<void()> beforeToolReply;
    ToolProvider() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                auto bytes = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, bytes] {
                    bytes->append(socket->readAll());
                    const auto split = bytes->indexOf("\r\n\r\n");
                    if (split < 0 || socket->property("answered").toBool()) return;
                    int length = 0;
                    for (const auto &line : bytes->left(split).split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                    if (bytes->size() < split + 4 + length) return;
                    socket->setProperty("answered", true);
                    requests.append(QJsonDocument::fromJson(bytes->mid(split + 4, length)).object());
                    const auto request = requests.last();
                    const bool summary = request.value("stream") == false && !request.contains("tools");
                    if (summary) ++summaryRequests;
                    else ++advanceRequests;
                    if (requests.size() == failureRequest || (!summary && advanceRequests == failureAdvanceRequest) || summary) {
                        const QByteArray body = R"({"error":{"code":"no_available_channel","message":"private-fixture-provider-body"}})";
                        socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Type: application/json\r\nContent-Length: "
                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                        socket->disconnectFromHost();
                        return;
                    }
                    const bool scripted = !pendingTools.isEmpty();
                    const auto nextTool = scripted ? pendingTools.takeFirst() : QPair<QString, QJsonObject>{};
                    const bool first = scripted || (callTool && requests.size() == 1);
                    if (first && beforeToolReply) beforeToolReply();
                    QJsonObject delta;
                    if (first) delta.insert("tool_calls", QJsonArray{QJsonObject{{"index", 0}, {"id", "call-table"},
                        {"type", "function"}, {"function", QJsonObject{{"name", scripted ? nextTool.first : "mako__furniture__generate"},
                        {"arguments", QString::fromUtf8(QJsonDocument(scripted ? nextTool.second : arguments).toJson(QJsonDocument::Compact))}}}}});
                    else delta.insert("content", answer);
                    const auto frame = QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"index", 0},
                        {"delta", delta}, {"finish_reason", first ? "tool_calls" : "stop"}}}}}).toJson(QJsonDocument::Compact);
                    const auto body = "data: " + frame + "\n\ndata: [DONE]\n\n";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }
    QString endpoint() const { return QString("http://127.0.0.1:%1/v1").arg(serverPort()); }
};
}
