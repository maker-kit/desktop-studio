#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QVariantList>
#include <QTimer>

namespace cavo::process {

class ProcessSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(QString planId READ planId NOTIFY stateChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged)
    Q_PROPERTY(bool canStart READ canStart NOTIFY stateChanged)
    Q_PROPERTY(bool physicalMachine READ physicalMachine NOTIFY stateChanged)
    Q_PROPERTY(QString validation READ validation NOTIFY stateChanged)
    Q_PROPERTY(QString jobPath READ jobPath NOTIFY stateChanged)
    Q_PROPERTY(QString jobMime READ jobMime NOTIFY stateChanged)
    Q_PROPERTY(qint64 jobSizeBytes READ jobSizeBytes NOTIFY stateChanged)
    Q_PROPERTY(QString artifactHash READ artifactHash NOTIFY stateChanged)
    Q_PROPERTY(QVariantList previewSegments READ previewSegments NOTIFY stateChanged)
    Q_PROPERTY(QVariantList previewRasterRows READ previewRasterRows NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY stateChanged)
    Q_PROPERTY(qreal previewProgress READ previewProgress WRITE setPreviewProgress NOTIFY previewProgressChanged)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY previewProgressChanged)
    Q_PROPERTY(QVariantMap routerPass READ routerPass NOTIFY previewProgressChanged)

public:
    explicit ProcessSession(QObject *parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QString planId() const;
    [[nodiscard]] bool stale() const;
    [[nodiscard]] bool canStart() const;
    [[nodiscard]] bool physicalMachine() const;
    [[nodiscard]] QString validation() const;
    [[nodiscard]] QString jobPath() const;
    [[nodiscard]] QString jobMime() const;
    [[nodiscard]] qint64 jobSizeBytes() const;
    [[nodiscard]] QString artifactHash() const;
    [[nodiscard]] QString jobSha256() const { return m_jobSha256; }
    QJsonObject jobMetadata() const { return m_jobMetadata; }
    [[nodiscard]] QVariantList previewSegments() const;
    [[nodiscard]] QVariantList previewRasterRows() const;
    QVariantMap plan() const { return m_plan.toVariantMap(); }
    qreal previewProgress() const { return m_previewProgress; }
    void setPreviewProgress(qreal value);
    bool playing() const { return m_playTimer.isActive(); }
    void setPlaying(bool value);
    QVariantMap routerPass() const;

    Q_INVOKABLE void requestGenerate();
    void markReady(QString planId, QString artifactHash, bool physicalMachine, QString validation,
                   QString jobPath = {}, QString jobMime = {}, qint64 jobSizeBytes = 0,
                   QJsonObject preview = {}, QJsonObject plan = {}, QString jobSha256 = {}, QJsonObject jobMetadata = {});
    void invalidate(const QString &reason);
    void setUnavailable(const QString &reason);

signals:
    void generationRequested();
    void stateChanged();
    void previewProgressChanged();

private:
    void rebuildRouterSegments();
    void clearRouterPlayback();
    QString m_state = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("等待 maker-sdk 与锁定布局");
    QString m_planId;
    QString m_artifactHash;
    QString m_jobSha256;
    QString m_validation;
    QString m_jobPath;
    QString m_jobMime;
    QVariantList m_previewSegments;
    QVariantList m_previewRasterRows;
    QJsonObject m_plan;
    QJsonObject m_jobMetadata;
    QVariantList m_routerPasses;
    qreal m_previewProgress = 1;
    QTimer m_playTimer;
    qint64 m_jobSizeBytes = 0;
    bool m_physicalMachine = false;
};

} // namespace cavo::process
