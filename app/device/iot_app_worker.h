#pragma once

#include <QJsonObject>
#include <QHash>
#include <QLibrary>
#include <QObject>
#include <QTimer>
#include <QElapsedTimer>

#include <iot_app.h>

namespace cavo::device {

class IotAppWorker final : public QObject {
    Q_OBJECT

public:
    struct Config {
        QString libraryPath;
        QByteArray appConfig;
        QByteArray mainTarget;
        QByteArray cameraTarget;
    };

    explicit IotAppWorker(Config config, QObject *parent = nullptr);
    ~IotAppWorker() override;

public slots:
    void connectHandles();
    void close();
    void sendMain(const QString &method, const QJsonObject &params);
    void sendCamera(const QString &method, const QJsonObject &params);

signals:
    void connected();
    void closed();
    void failed(const QString &code, const QString &message);
    void messageReceived(const QString &channel, const QJsonObject &message);
    void cameraUnavailable();
    void cameraConnected();
    void diagnostic(const QString &event, const QString &code, const QString &method, qint64 requestId, const QJsonObject &metadata = {});

private slots:
    void poll();

private:
    using NewFn = iot_app *(*)(const char *, iot_app_error *);
    using FreeFn = void (*)(iot_app *);
    using ConnectFn = bool (*)(iot_app *, const char *, uint64_t *, iot_app_error *);
    using SendFn = bool (*)(iot_app *, uint64_t, const char *, const uint8_t *, size_t,
                            uint64_t *, iot_app_error *);
    using RecvFn = bool (*)(iot_app *, uint64_t, iot_app_bytes *, iot_app_error *);
    using CloseFn = bool (*)(iot_app *, uint64_t, iot_app_bytes *, iot_app_error *);
    using FreeBytesFn = void (*)(iot_app_bytes);

    bool loadLibrary();
    bool createApp();
    bool connectOne(const QByteArray &target, std::uint64_t &handle, bool optional = false);
    bool send(std::uint64_t handle, const QString &channel, const QString &method,
              const QJsonObject &params);
    void pollHandle(const QString &channel, std::uint64_t handle);
    void releaseError(iot_app_error &error);
    QString takeError(iot_app_error &error);
    void closeHandle(std::uint64_t &handle);
    void destroyApp();

    Config m_config;
    QLibrary m_library;
    QTimer *m_pollTimer = nullptr;
    iot_app *m_app = nullptr;
    std::uint64_t m_mainHandle = 0;
    std::uint64_t m_cameraHandle = 0;
    struct PendingRequest { QString method; QElapsedTimer timer; };
    QHash<QString, PendingRequest> m_pendingRequests;
    NewFn m_new = nullptr;
    FreeFn m_free = nullptr;
    ConnectFn m_connect = nullptr;
    SendFn m_send = nullptr;
    RecvFn m_recv = nullptr;
    CloseFn m_close = nullptr;
    FreeBytesFn m_freeBytes = nullptr;
};

} // namespace cavo::device

Q_DECLARE_METATYPE(cavo::device::IotAppWorker::Config)
