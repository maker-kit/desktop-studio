#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QString>

namespace cavo::agent {

// Local metadata only. Content, paths and provider error bodies never enter this log.
class AgentDiagnostics final {
public:
    AgentDiagnostics();
    void begin(const QString &turnId);
    void record(const QString &phase, const QJsonObject &metadata = {}) const;
    static QString path();
    static QJsonObject failure(const QString &code, const QString &message = {}, int httpStatus = 0,
                               bool retryable = false);

private:
    QString m_sessionId;
    QString m_turnId;
    QElapsedTimer m_elapsed;
};

} // namespace cavo::agent
