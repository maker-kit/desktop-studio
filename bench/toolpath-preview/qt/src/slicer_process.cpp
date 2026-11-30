#include "slicer_process.h"
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QProcess>

double nowMs() { static QElapsedTimer t = [] { QElapsedTimer x; x.start(); return x; }(); return t.nsecsElapsed() / 1e6; }

SliceResult runSlicer(const QString &producer, const QString &kind, const QString &input, const QString &output) {
    QProcess process; process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(producer, {kind, input, output});
    if (!process.waitForFinished(-1) || process.exitCode() != 0) return {{}, 0, false, QString::fromUtf8(process.readAllStandardError())};
    const QByteArray last = process.readAllStandardOutput().trimmed().split('\n').last();
    return {QJsonDocument::fromJson(last).object(), nowMs(), true, {}};
}
