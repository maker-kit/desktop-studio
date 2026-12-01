#include "scenarios.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <cstdio>

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen"); // 无窗口、无 Dock 图标、不抢焦点
    QGuiApplication app(argc, argv);
    Options o; const QStringList args = app.arguments();
    auto value = [&](const QString &name, const QString &fallback) { int i = args.indexOf(name); return i >= 0 && i + 1 < args.size() ? args[i + 1] : fallback; };
    o.scenario = value("--scenario", "smoke"); o.tier = value("--tier", "unlimited"); o.asset = value("--asset", "main"); o.out = value("--out", ""); o.loads = value("--loads", "4").toInt(); o.paceMs = value("--pace", "0").toDouble(); o.step = value("--step", "0").toInt();
    const QString root = QDir(QCoreApplication::applicationDirPath() + "/../..").absolutePath();
    o.producer = value("--producer", root + "/producer/target/release/slicer-sim"); o.assets = value("--assets", root + "/assets/out"); o.previews = value("--previews", root + "/results/tmp-qt");
    QDir().mkpath(o.previews);
    const QJsonObject result = runScenario(o);
    QJsonObject envelope{{"qt", QString::fromLatin1(qVersion())}, {"platform", "darwin"}, {"options", QJsonObject{{"scenario", o.scenario}, {"tier", o.tier}, {"asset", o.asset}, {"step", o.step}}}, {"result", result}};
    const QByteArray text = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
    if (!o.out.isEmpty()) { QDir().mkpath(QFileInfo(o.out).absolutePath()); QFile f(o.out); if (f.open(QIODevice::WriteOnly)) f.write(text); }
    std::printf("BENCH_RESULT %s\n", text.constData()); std::fflush(stdout);
    return result.contains("error") ? 1 : 0;
}
