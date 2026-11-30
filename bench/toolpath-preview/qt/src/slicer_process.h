#pragma once
#include <QJsonObject>
#include <QString>
struct SliceResult { QJsonObject summary; double t0Ms = 0; bool ok = false; QString error; };
double nowMs();
/** 独立 slicer-sim 进程，阻塞到它退出；t0 = 此刻（与 Electron 侧"主进程收到 utility 完成消息"同义）。 */
SliceResult runSlicer(const QString &producer, const QString &kind, const QString &input, const QString &output);
