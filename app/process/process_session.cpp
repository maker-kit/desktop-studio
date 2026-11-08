#include "app/process/process_session.h"

namespace cavo::process {

ProcessSession::ProcessSession(QObject *parent) : QObject(parent) {}
QString ProcessSession::state() const { return m_state; }
QString ProcessSession::statusLabel() const { return m_statusLabel; }
QString ProcessSession::planId() const { return m_planId; }
bool ProcessSession::stale() const { return m_state == QStringLiteral("stale"); }
bool ProcessSession::canStart() const { return m_state == QStringLiteral("ready") && m_physicalMachine; }
bool ProcessSession::physicalMachine() const { return m_physicalMachine; }
QString ProcessSession::validation() const { return m_validation; }

void ProcessSession::requestGenerate()
{
    m_state = QStringLiteral("generating");
    m_statusLabel = QStringLiteral("正在请求 maker-sdk 生成 CAM");
    emit stateChanged();
    emit generationRequested();
}

void ProcessSession::markReady(QString planId, QString artifactHash, bool physicalMachine,
                               QString validation)
{
    m_state = QStringLiteral("ready");
    m_statusLabel = physicalMachine ? QStringLiteral("CAM 已就绪，可下发物理设备")
                                    : QStringLiteral("CAM 预览已就绪，仅通过虚拟运行时校验");
    m_planId = std::move(planId);
    m_artifactHash = std::move(artifactHash);
    m_physicalMachine = physicalMachine;
    m_validation = std::move(validation);
    emit stateChanged();
}

void ProcessSession::invalidate(const QString &reason)
{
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
    m_state = QStringLiteral("unavailable");
    m_statusLabel = reason;
    m_planId.clear();
    m_artifactHash.clear();
    m_physicalMachine = false;
    m_validation.clear();
    emit stateChanged();
}

} // namespace cavo::process
