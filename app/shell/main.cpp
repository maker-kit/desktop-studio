#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

int main(int argc, char *argv[])
{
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

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &application, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("Cavo.Studio"), QStringLiteral("Main"));
    return application.exec();
}
