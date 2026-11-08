#pragma once

#include "app/project/maker_sdk_port.h"

#include <QObject>
#include <QTimer>

#include <memory>

namespace cavo::project {

class MakerSdkWorker final : public QObject {
    Q_OBJECT

public:
    explicit MakerSdkWorker(std::unique_ptr<MakerSdkPort> port, QObject *parent = nullptr);

public slots:
    void createProject(quint64 requestId, const QString &directory);
    void applyCommands(quint64 requestId, quint64 expectedRevision, const QJsonObject &request);
    void snapshot(quint64 requestId);
    void generateCam(quint64 requestId, quint64 revision, const QJsonObject &context);
    void cancelCam();
    void shutdown();

signals:
    void operationFinished(quint64 requestId, const QString &operation, bool ok,
                           const QString &code, const QString &message, const QJsonObject &payload);
    void camProgress(quint64 requestId, bool indeterminate, qreal value);

private slots:
    void pollCam();

private:
    void finish(quint64 requestId, const QString &operation, const PortResult &result);

    std::unique_ptr<MakerSdkPort> m_port;
    QTimer *m_camTimer = nullptr;
    quint64 m_camRequestId = 0;
};

} // namespace cavo::project
