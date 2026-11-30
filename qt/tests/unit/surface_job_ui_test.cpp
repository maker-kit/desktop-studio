// Actual Main and SDK surface CAM; isolated/offscreen, no model or device transport.
#include "app/shell/app_controller.h"
#include "app/project/surface_binding.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName("CavoHiddenSurfaceTest");
    QCoreApplication::setApplicationName("surface-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir isolated;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
    for (const auto *key : {"CAVO_USER_MCP_URL", "CAVO_DEVICE_API_ORIGIN", "CAVO_COMMUNITY_MCP_URL", "CAVO_IOT_HTTP_URL"}) qputenv(key, "");
    QQuickStyle::setStyle("Basic");
    const auto config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto cleanup = qScopeGuard([&] { QDir(config).removeRecursively(); if (data != config) QDir(data).removeRecursively(); });
    int checks = 0, failures = 0;
    const auto check = [&](bool ok, const char *name) { ++checks; if (!ok) ++failures; qInfo() << (ok ? "PASS" : "FAIL") << name; return ok; };
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &items) { warnings.append(items); });
        engine.addImportPath("qrc:/qt/qml"); engine.setInitialProperties({{"visible", false}});
        engine.loadFromModule("Cavo.Studio", "Main");
        if (!check(!engine.rootObjects().isEmpty(), "production Main loads hidden")) return 2;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        auto *app = window->findChild<cavo::shell::AppController *>("studioController");
        if (!check(app, "production controller")) return 3;
        std::function<QQuickItem *(QQuickItem *, const QString &)> find = [&](QQuickItem *parent, const QString &name) -> QQuickItem * {
            if (parent->objectName() == name) return parent;
            for (auto *child : parent->childItems()) if (auto *hit = find(child, name)) return hit;
            return nullptr;
        };
        std::function<void(QQuickItem *)> polish = [&](QQuickItem *item) { item->ensurePolished(); for (auto *child : item->childItems()) polish(child); };
        const auto settle = [&] { for (int i = 0; i < 4; ++i) { polish(window->contentItem()); QTest::qWait(5); } };
        const auto wait = [&](auto predicate) { for (int i = 0; i < 2000 && !predicate(); ++i) QTest::qWait(5); settle(); return predicate(); };
        if (!check(app->createProject("Surface fixture", isolated.path()) && wait([&] { return !app->projectOpening() && !app->project()->busy(); }), "isolated real SDK project")) return 4;
        QFile fixture(qEnvironmentVariable("CAVO_HOME_TEST_DESIGN")); if (!fixture.open(QIODevice::ReadOnly)) return 5;
        auto design = QJsonDocument::fromJson(fixture.readAll()).object().value("design").toObject();
        design.insert("lid", QJsonObject{{"kind", "removable"}, {"clearanceMm", 0.2}});
        if (!check(app->project()->generateFurnitureDesign(app->project()->revision(), design)
            && wait([&] { return !app->project()->busy() && !app->scene3d()->loading(); }), "real removable-lid box geometry")) return 6;
        window->setProperty("page", "workspace"); window->setProperty("inspectorTab", "process");
        app->assets()->setConfiguration("http://127.0.0.1:1", "isolated-fixture");
        QSignalSpy requests(app->device(), &cavo::device::DeviceSession::mainRequest);
        const auto state = [&](int seq, bool simulated) {
            return QMetaObject::invokeMethod(app->device(), "handleMessage", Qt::DirectConnection,
                Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", "device.job.state"},
                    {"params", QJsonObject{{"runtime_id", "isolated-boot"}, {"device_seq", seq}, {"phase", "empty"}, {"job_id", ""}, {"simulated", simulated}}}})));
        };
        check(QMetaObject::invokeMethod(app->device(), "handleMessage", Qt::DirectConnection,
            Q_ARG(QString, QString("main")), Q_ARG(QJsonObject, (QJsonObject{{"type", "event"}, {"method", "device.jog.position"},
                {"params", QJsonObject{{"runtime_id", "isolated-boot"}, {"device_seq", 0}, {"homing", "unknown"}}}}))), "local position snapshot accepted");
        int seq = 0;
        const auto selectedRole = qEnvironmentVariable("CAVO_SURFACE_TEST_ROLE", "both");
        if (!check(QStringList{"both", "front", "lid"}.contains(selectedRole), "valid surface test row")) return 7;
        for (const auto *role : {"front", "lid"}) {
            if (selectedRole != "both" && selectedRole != role) continue;
            QString node;
            for (const auto &value : app->scene3d()->renderNodes()) if (value.furnitureRole == role) node = value.id;
            app->scene3d()->selectNode(node);
            if (!check(!node.isEmpty() && app->scene3d()->beginSurfaceEdit(), "selected plate enters surface editor")) return 7;
            app->addText("MY MAKER BOX");
            if (!check(wait([&] { return !app->project()->busy() && app->scene3d()->surfaceObjects().size() == 1; }), "editable text belongs to this plate")) return 8;
            window->setProperty("inspectorTab", "process");
            auto *inspector = find(window->contentItem(), "processInspector");
            auto *prepare = inspector ? find(inspector, "prepareJobButton") : nullptr; settle();
            check(inspector && inspector->isVisible() && inspector->property("surfaceMode").toBool(), "real surface process inspector visible");
            if (!check(prepare && prepare->isVisible(), "surface Prepare action visible")) return 9;
            check(state(++seq, true), "local simulated state accepted"); settle();
            check(prepare->isEnabled(), "surface Prepare enabled with independent virtual state and asset configuration");
            check(state(++seq, false), "local physical state accepted"); settle();
            check(!prepare->isEnabled(), "surface Prepare disabled for physical device");
            state(++seq, true); settle();
            app->generateCam();
            if (!check(wait([&] { return !app->project()->busy(); }) && app->process()->state() == "ready", "formal SDK surface JobArtifact ready")) {
                qWarning() << role << app->process()->statusLabel() << app->project()->statusMessage() << app->toast();
                return 10;
            }
            const auto plan = QJsonObject::fromVariantMap(app->process()->plan());
            check(plan.value("coordinateSpace") == "surface-local" && app->process()->jobMetadata().value("sdkDigestVerified") == true
                && cavo::project::surfacePlacementMatches(plan, {{"space3d", app->project()->space3d()}, {"layers", app->project()->sceneLayers()}}), "SDK digest and placement preserved without host path conversion");
            check(app->process()->statusLabel().contains(QStringLiteral("仅虚拟设备")) && prepare->isEnabled(), "ready state keeps explicit Prepare available");
            app->scene3d()->endSurfaceEdit(); settle();
        }
        check(requests.isEmpty(), "no device commands from inspection or software CAM");
        check(warnings.isEmpty(), "zero production QML warnings");
        for (const auto &warning : warnings) qWarning().noquote() << warning.toString();
    }
    qInfo() << "SURFACE_JOB_MAIN" << checks << "checks" << failures << "failures";
    return failures ? 1 : 0;
}
