#pragma once

#include <QObject>
#include <QString>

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

public:
    explicit ProcessSession(QObject *parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QString planId() const;
    [[nodiscard]] bool stale() const;
    [[nodiscard]] bool canStart() const;
    [[nodiscard]] bool physicalMachine() const;
    [[nodiscard]] QString validation() const;

    Q_INVOKABLE void requestGenerate();
    void markReady(QString planId, QString artifactHash, bool physicalMachine, QString validation);
    void invalidate(const QString &reason);
    void setUnavailable(const QString &reason);

signals:
    void generationRequested();
    void stateChanged();

private:
    QString m_state = QStringLiteral("unavailable");
    QString m_statusLabel = QStringLiteral("等待 maker-sdk 与锁定布局");
    QString m_planId;
    QString m_artifactHash;
    QString m_validation;
    bool m_physicalMachine = false;
};

} // namespace cavo::process
