#include "app/process/process_session.h"

#include <QFile>
#include <QJsonArray>
#include <QtMath>

namespace cavo::process {

ProcessSession::ProcessSession(QObject *parent) : QObject(parent)
{
    m_playTimer.setInterval(50);
    connect(&m_playTimer, &QTimer::timeout, this, [this] {
        setPreviewProgress(qMin(1., m_previewProgress + .01));
        if (m_previewProgress >= 1) setPlaying(false);
    });
}
QString ProcessSession::state() const { return m_state; }
QString ProcessSession::statusLabel() const { return m_statusLabel; }
QString ProcessSession::planId() const { return m_planId; }
bool ProcessSession::stale() const { return m_state == QStringLiteral("stale"); }
bool ProcessSession::canStart() const
{
    return m_state == QStringLiteral("ready") && !m_jobPath.isEmpty()
        && (m_physicalMachine || m_validation == QStringLiteral("virtual-runtime-only"));
}
bool ProcessSession::physicalMachine() const { return m_physicalMachine; }
QString ProcessSession::validation() const { return m_validation; }
QString ProcessSession::jobPath() const { return m_jobPath; }
QString ProcessSession::jobMime() const { return m_jobMime; }
qint64 ProcessSession::jobSizeBytes() const { return m_jobSizeBytes; }
QString ProcessSession::artifactHash() const { return m_artifactHash; }
QVariantList ProcessSession::previewSegments() const { return m_previewSegments; }
QVariantList ProcessSession::previewRasterRows() const { return m_previewRasterRows; }

void ProcessSession::requestGenerate()
{
    clearRouterPlayback();
    m_state = QStringLiteral("generating");
    m_statusLabel = QStringLiteral("正在请求 maker-sdk 生成 CAM");
    emit stateChanged();
    emit generationRequested();
}

void ProcessSession::markReady(QString planId, QString artifactHash, bool physicalMachine,
                               QString validation, QString jobPath, QString jobMime,
                               qint64 jobSizeBytes, QJsonObject preview, QJsonObject plan, QString jobSha256, QJsonObject jobMetadata)
{
    clearRouterPlayback();
    if (!m_jobPath.isEmpty() && m_jobPath != jobPath)
        QFile::remove(m_jobPath);
    m_state = QStringLiteral("ready");
    m_statusLabel = physicalMachine ? QStringLiteral("CAM 已就绪，可下发物理设备")
                                    : QStringLiteral("CAM 与 G-code 已就绪，仅允许下发明确标记的模拟设备");
    m_planId = std::move(planId);
    m_artifactHash = std::move(artifactHash);
    m_jobSha256 = std::move(jobSha256);
    m_jobMetadata = std::move(jobMetadata);
    m_physicalMachine = physicalMachine;
    m_validation = std::move(validation);
    m_jobPath = std::move(jobPath);
    m_jobMime = std::move(jobMime);
    m_jobSizeBytes = jobSizeBytes;
    m_previewSegments = preview.value(QStringLiteral("segments")).toArray().toVariantList();
    m_previewRasterRows = preview.value(QStringLiteral("rasterRows")).toArray().toVariantList();
    m_plan = std::move(plan);
    m_routerPasses = preview.value("routerPasses").toArray().toVariantList();
    m_previewProgress = 1;
    if (m_plan.value("process") == "router2.5d") {
        m_statusLabel = QStringLiteral("整板刀路预览已就绪 · 仅软件几何预览");
        rebuildRouterSegments();
    }
    if (m_plan.contains("surfaceBinding")) m_statusLabel = QStringLiteral("板面雕刻作业已就绪 · 局部毫米坐标 · 仅虚拟设备");
    emit previewProgressChanged();
    emit stateChanged();
}

void ProcessSession::invalidate(const QString &reason)
{
    clearRouterPlayback();
    if (!m_jobPath.isEmpty())
        QFile::remove(m_jobPath);
    m_jobPath.clear();
    m_jobMime.clear();
    m_jobSizeBytes = 0;
    m_previewSegments.clear();
    m_previewRasterRows.clear();
    m_plan = {};
    m_jobMetadata = {};
    if (m_planId.isEmpty()) {
        m_state = QStringLiteral("unavailable");
        m_statusLabel = reason;
    } else {
        m_state = QStringLiteral("stale");
        m_statusLabel = QStringLiteral("CAM 已失效：%1").arg(reason);
    }
    emit stateChanged();
}

void ProcessSession::setUnavailable(const QString &reason)
{
    clearRouterPlayback();
    m_state = QStringLiteral("unavailable");
    m_statusLabel = reason;
    m_planId.clear();
    m_artifactHash.clear();
    m_jobSha256.clear();
    m_jobMetadata = {};
    m_physicalMachine = false;
    m_validation.clear();
    if (!m_jobPath.isEmpty())
        QFile::remove(m_jobPath);
    m_jobPath.clear();
    m_jobMime.clear();
    m_jobSizeBytes = 0;
    m_previewSegments.clear();
    m_previewRasterRows.clear();
    m_plan = {};
    emit stateChanged();
}

void ProcessSession::clearRouterPlayback()
{
    m_playTimer.stop();
    m_routerPasses.clear();
    m_previewProgress = 1;
    emit previewProgressChanged();
}

void ProcessSession::setPreviewProgress(qreal value)
{
    if (m_state != "ready" || m_routerPasses.isEmpty() || !qIsFinite(value)) return;
    value = qBound(0., value, 1.);
    if (value == m_previewProgress) return;
    m_previewProgress = value;
    rebuildRouterSegments();
    emit previewProgressChanged();
    emit stateChanged();
}

void ProcessSession::setPlaying(bool value)
{
    if (value == playing() || (value && (m_state != "ready" || m_routerPasses.isEmpty()))) return;
    if (value) {
        if (m_previewProgress >= 1) setPreviewProgress(0);
        m_playTimer.start();
    } else m_playTimer.stop();
    emit previewProgressChanged();
}

QVariantMap ProcessSession::routerPass() const
{
    if (m_routerPasses.isEmpty()) return {};
    const auto index = qMin(qsizetype(m_previewProgress * m_routerPasses.size()), m_routerPasses.size()-1);
    auto result = m_routerPasses[index].toMap();
    result.insert("passNumber", index + 1);
    result.insert("passCount", m_routerPasses.size());
    return result;
}

void ProcessSession::rebuildRouterSegments()
{
    m_previewSegments.clear();
    const auto completed = m_previewProgress * m_routerPasses.size();
    for (qsizetype index = 0; index < m_routerPasses.size() && index < completed; ++index) {
        const auto pass = m_routerPasses[index].toMap();
        const auto path = pass.value("path").toList();
        const auto fraction = qMin(1., completed - index);
        for (qsizetype point = 1; point < path.size() && point <= fraction*(path.size()-1); ++point)
            m_previewSegments.append(QVariantMap{{"from", path[point-1]}, {"to", path[point]},
                {"motion", "work"}, {"depthMm", pass.value("depthMm")}});
    }
}

} // namespace cavo::process
