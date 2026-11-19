#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include "app/scene3d/scene_renderer.h"
#include "app/account/credential_store.h"
#include <QJsonDocument>
#include <QDebug>

int main(int argc, char *argv[])
{
    if (argc == 2 && qstrcmp(argv[1], "--credential-store-diagnostics") == 0) {
        QCoreApplication diagnosticApplication(argc, argv);
        qInfo().noquote() << QJsonDocument(cavo::account::systemCredentialStoreDiagnostics()).toJson(QJsonDocument::Compact);
        return 0;
    }
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Cavo"));
    QCoreApplication::setApplicationName(QStringLiteral("Cavo Studio"));
    QFont interfaceFont;
    interfaceFont.setFamilies({QStringLiteral("Avenir Next"), QStringLiteral("PingFang SC"),
                               QStringLiteral("Microsoft YaHei")});
    interfaceFont.setPixelSize(13);
    interfaceFont.setWeight(QFont::Normal);
    application.setFont(interfaceFont);
    QFontDatabase::setApplicationFallbackFontFamilies(
        QChar::Script_Han, {QStringLiteral("PingFang SC"), QStringLiteral("Microsoft YaHei")});
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    cavo::scene3d::prepareSceneRendering();
    int result;
    {
        QQmlApplicationEngine engine;
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                         &application, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
        engine.loadFromModule(QStringLiteral("Cavo.Studio"), QStringLiteral("Main"));
        for (auto *object : engine.rootObjects())
            if (auto *window = qobject_cast<QQuickWindow *>(object)) cavo::scene3d::initializeSceneRendering(window);
        result = application.exec();
    }
    cavo::scene3d::shutdownSceneRendering();
    return result;
}
