#pragma once
#include <QJsonObject>
#include <QString>
struct Options { QString scenario = "smoke", tier = "unlimited", asset = "main", out, producer, assets, previews; int loads = 4; double paceMs = 0; int step = 0; };
/** 与 electron/scenarios.cjs 同名同参数。返回可序列化结果。 */
QJsonObject runScenario(const Options &options);
