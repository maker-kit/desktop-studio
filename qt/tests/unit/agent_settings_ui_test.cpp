// Production settings dialog, isolated configuration and localhost directory. No model requests.
#include "app/agent/agent_settings.h"
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

class Catalog final : public QTcpServer {
public:
    int requests = 0;
    bool hold = false;
    QList<QPointer<QTcpSocket>> pending;
    Catalog() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    socket->setProperty("bytes", socket->property("bytes").toByteArray() + socket->readAll());
                    const auto bytes = socket->property("bytes").toByteArray();
                    if (!bytes.contains("\r\n\r\n") || socket->property("answered").toBool()) return;
                    socket->setProperty("answered", true);
                    if (!bytes.startsWith("GET /v1/models ")) qFatal("Unexpected non-catalog request");
                    ++requests;
                    if (hold) pending.append(socket); else respond(socket);
                });
            }
        });
    }
    static void respond(QTcpSocket *socket) {
        const QByteArray body = R"({"data":[{"id":"declared-small","capabilities":{"chat":true,"tools":true},"context_profile":{"effective_context_tokens":8192,"reserved_output_tokens":1024,"estimator_id":"compat_bytes_v1","safety_margin_tokens":256}},{"id":"identity-only","context_window":65536}]})";
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
    QString endpoint() const { return QString("http://127.0.0.1:%1/v1").arg(serverPort()); }
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    QTemporaryDir isolated;
    cavo::agent::AgentSettings settings(isolated.filePath("settings/mako.config.json"));
    Catalog catalog;
    int checks = 0, failures = 0;
    const auto check = [&](bool ok, const char *name) {
        ++checks; if (!ok) ++failures;
        qInfo() << (ok ? "PASS" : "FAIL") << name;
        return ok;
    };
    if (!check(catalog.listen(QHostAddress::LocalHost), "localhost catalog only")) return 2;
    QQmlApplicationEngine engine;
    engine.addImportPath("qrc:/qt/qml");
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &items) { warnings.append(items); });
    QQuickWindow window;
    window.resize(1000, 820);
    window.show(); // Runner forces offscreen; never a native user window.
    QQmlComponent component(&engine);
    component.loadFromModule("Cavo.Studio", "AgentSettingsDialog");
    std::unique_ptr<QObject> dialog(component.createWithInitialProperties({
        {"settings", QVariant::fromValue(&settings)}, {"parent", QVariant::fromValue(window.contentItem())}}));
    if (!check(bool(dialog), "real production settings dialog creates")) {
        qWarning() << component.errors(); return 3;
    }
    const auto find = [&](const char *name) { return dialog->findChild<QObject *>(QString::fromLatin1(name)); };
    const auto invoke = [&](QObject *object, const char *method) { return object && QMetaObject::invokeMethod(object, method); };
    const auto wait = [&](auto predicate) {
        for (int i = 0; i < 800 && !predicate(); ++i) QTest::qWait(5);
        return predicate();
    };
    invoke(dialog.get(), "begin");
    auto *url = find("agentBaseUrl"); auto *key = find("agentApiKey");
    auto *choices = find("agentModelChoices"); auto *manual = find("agentModelId");
    if (!check(url && key && choices && manual, "connection, one model selector and manual fallback exist")) return 4;
    check(!manual->property("visible").toBool() && !find("agentCandidatePriority") && !find("agentModelCapability"),
          "ordinary flow has no manual priority or capability declarations");
    url->setProperty("text", catalog.endpoint()); invoke(url, "textEdited");
    key->setProperty("text", "fixture-key"); invoke(key, "textEdited");
    check(wait([&] { return catalog.requests == 1 && !settings.modelsLoading(); }), "URL and Key automatically discover once");
    check(dialog->property("selectedModel") == "Auto" && choices->property("count").toInt() == 3,
          "Auto and directory identities share one selector");
    choices->setProperty("currentIndex", 1);
    QMetaObject::invokeMethod(choices, "activated", Q_ARG(int, 1));
    check(dialog->property("selectedModel") == "declared-small", "select actual directory model");
    invoke(find("agentManualModel"), "clicked");
    check(manual->property("text") == "declared-small", "manual fallback reflects current dropdown choice");
    invoke(find("agentManualModel"), "clicked");
    QSignalSpy saved(dialog.get(), SIGNAL(saved()));
    invoke(find("agentSettingsSave"), "clicked");
    const auto profile = settings.configuration().coreOptions().value("context_profile").toObject();
    check(saved.size() == 1 && !settings.automatic() && settings.model() == "declared-small"
              && profile.value("effective_context_tokens") == 8192 && profile.value("reserved_output_tokens") == 1024,
          "save fixed directory model with exact profile");
    cavo::agent::AgentSettings reopened(settings.filePath());
    check(reopened.configuration() == settings.configuration(), "saved configuration reopens intact");

    invoke(dialog.get(), "begin");
    invoke(find("agentFetchModels"), "clicked");
    check(wait([&] { return catalog.requests == 2 && !settings.modelsLoading(); }), "explicit refresh reads same directory");
    choices->setProperty("currentIndex", 0);
    QMetaObject::invokeMethod(choices, "activated", Q_ARG(int, 0));
    invoke(find("agentSettingsSave"), "clicked");
    check(settings.automatic() && settings.configured()
              && settings.configuration().candidates.first().toObject().value("context_profile").toObject() == profile,
          "Auto save preserves already known profile and capabilities");

    invoke(dialog.get(), "begin");
    invoke(find("agentManualModel"), "clicked");
    manual->setProperty("text", "unknown-manual"); invoke(manual, "textEdited");
    invoke(find("agentSettingsSave"), "clicked");
    const auto configuration = settings.configuration();
    bool unknown = false;
    for (const auto &value : configuration.candidates) {
        const auto candidate = value.toObject();
        if (candidate.value("model") == "unknown-manual") unknown = candidate.value("capabilities").toArray().isEmpty()
            && !candidate.contains("context_profile");
    }
    check(settings.model() == "unknown-manual" && !settings.automatic() && unknown,
          "manual fallback keeps unknown capabilities and capacity unknown");
    invoke(dialog.get(), "begin");
    catalog.hold = true;
    key->setProperty("text", "unsaved-key"); invoke(key, "textEdited");
    invoke(find("agentFetchModels"), "clicked");
    check(wait([&] { return catalog.requests == 3 && settings.modelsLoading(); }), "unsaved connection request is pending");
    invoke(dialog.get(), "close");
    check(wait([&] { return !settings.modelsLoading(); }), "cancel aborts pending discovery");
    for (const auto &socket : catalog.pending) if (socket && socket->state() == QAbstractSocket::ConnectedState) Catalog::respond(socket);
    QTest::qWait(30);
    check(settings.configuration() == configuration, "cancelled or late directory never changes saved connection/profile/choice");
    check(warnings.isEmpty(), "zero production QML warnings");
    for (const auto &warning : warnings) qWarning().noquote() << warning.toString();
    qInfo() << "AGENT_SETTINGS_UI" << checks << "checks" << failures << "failures";
    return failures ? 1 : 0;
}
