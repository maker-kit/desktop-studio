#include "app/device/iot_app_worker.h"

#include <QJsonDocument>

namespace cavo::device {
namespace {

template<typename Function>
bool resolve(QLibrary &library, const char *symbol, Function &function)
{
    function = reinterpret_cast<Function>(library.resolve(symbol));
    return function != nullptr;
}

} // namespace

IotAppWorker::IotAppWorker(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_library(m_config.libraryPath)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(40);
    connect(m_pollTimer, &QTimer::timeout, this, &IotAppWorker::poll);
}

IotAppWorker::~IotAppWorker()
{
    m_pollTimer->stop();
    closeHandle(m_cameraHandle);
    closeHandle(m_mainHandle);
    destroyApp();
}

void IotAppWorker::connectHandles()
{
    if (m_app) {
        emit connected();
        if (m_cameraHandle) emit cameraConnected();
        return;
    }
    if (!loadLibrary()) return;
    emit diagnostic("library_ready", {}, {}, -1);
    if (!createApp()) return;
    if (!connectOne(m_config.mainTarget, m_mainHandle)) {
        closeHandle(m_cameraHandle);
        closeHandle(m_mainHandle);
        destroyApp();
        return;
    }
    if (!m_config.cameraTarget.isEmpty()) connectOne(m_config.cameraTarget, m_cameraHandle, true);
    else emit cameraUnavailable();

    m_pollTimer->start();
    emit connected();
    if (m_cameraHandle) emit cameraConnected();
}

void IotAppWorker::close()
{
    m_pollTimer->stop();
    closeHandle(m_cameraHandle);
    closeHandle(m_mainHandle);
    destroyApp();
    emit closed();
}

void IotAppWorker::sendMain(const QString &method, const QJsonObject &params)
{
    send(m_mainHandle, QStringLiteral("main"), method, params);
}

void IotAppWorker::sendCamera(const QString &method, const QJsonObject &params)
{
    send(m_cameraHandle, QStringLiteral("camera"), method, params);
}

void IotAppWorker::poll()
{
    pollHandle(QStringLiteral("main"), m_mainHandle);
    pollHandle(QStringLiteral("camera"), m_cameraHandle);
}

bool IotAppWorker::loadLibrary()
{
    if (!m_library.load()) {
        emit failed(QStringLiteral("iot_library_load"), m_library.errorString());
        return false;
    }
    const auto valid = resolve(m_library, "iot_app_new", m_new)
        && resolve(m_library, "iot_app_free", m_free)
        && resolve(m_library, "iot_app_connect", m_connect)
        && resolve(m_library, "iot_app_send", m_send)
        && resolve(m_library, "iot_app_recv", m_recv)
        && resolve(m_library, "iot_app_close", m_close)
        && resolve(m_library, "iot_app_free_bytes", m_freeBytes);
    if (!valid) {
        emit failed(QStringLiteral("iot_symbol_missing"), QStringLiteral("IoT App SDK 缺少冻结的 C ABI 符号"));
        m_library.unload();
    }
    return valid;
}

bool IotAppWorker::createApp()
{
    iot_app_error error{};
    m_app = m_new(m_config.appConfig.constData(), &error);
    if (!m_app) {
        emit failed(QStringLiteral("iot_app_create"), takeError(error));
        return false;
    }
    releaseError(error);
    return true;
}

bool IotAppWorker::connectOne(const QByteArray &target, std::uint64_t &handle, bool optional)
{
    iot_app_error error{};
    if (!m_connect(m_app, target.constData(), &handle, &error)) {
        const auto message = takeError(error);
        if (optional) emit cameraUnavailable(); else emit failed(QStringLiteral("iot_connect"), message);
        handle = 0;
        return false;
    }
    releaseError(error);
    return true;
}

bool IotAppWorker::send(std::uint64_t handle, const QString &channel, const QString &method,
                        const QJsonObject &params)
{
    if (!m_app || handle == 0) {
        if (channel == "camera") { emit cameraUnavailable(); return false; }
        emit failed(QStringLiteral("iot_not_connected"), QStringLiteral("IoT handle 尚未连接"));
        return false;
    }
    const auto methodBytes = method.toUtf8();
    const auto paramsBytes = QJsonDocument(params).toJson(QJsonDocument::Compact);
    std::uint64_t requestId = 0;
    iot_app_error error{};
    if (!m_send(m_app, handle, methodBytes.constData(),
                reinterpret_cast<const std::uint8_t *>(paramsBytes.constData()), paramsBytes.size(),
                &requestId, &error)) {
        const auto message = takeError(error);
        if (channel == "camera") { closeHandle(m_cameraHandle); emit cameraUnavailable(); }
        else emit failed(QStringLiteral("iot_send"), message);
        return false;
    }
    releaseError(error);
    PendingRequest pending{method, {}}; pending.timer.start();
    m_pendingRequests.insert(channel + QLatin1Char(':') + QString::number(requestId), pending);
    emit diagnostic("request_sent", channel == "camera" ? "camera" : "main", method, requestId);
    return true;
}

void IotAppWorker::pollHandle(const QString &channel, std::uint64_t handle)
{
    if (!m_app || handle == 0)
        return;
    for (int count = 0; count < 64; ++count) {
        iot_app_bytes output{};
        iot_app_error error{};
        const auto hasMessage = m_recv(m_app, handle, &output, &error);
        if (!hasMessage) {
            if (error.code != IOT_APP_STATUS_OK) {
                const auto message = takeError(error);
                if (channel == "camera") { closeHandle(m_cameraHandle); emit cameraUnavailable(); }
                else emit failed(QStringLiteral("iot_receive"), message);
            }
            else
                releaseError(error);
            return;
        }
        releaseError(error);
        const QByteArray bytes(reinterpret_cast<const char *>(output.data), output.len);
        m_freeBytes(output);
        const auto document = QJsonDocument::fromJson(bytes);
        if (document.isObject()) {
            auto message = document.object();
            const auto type = message.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("response") || type == QStringLiteral("failed")) {
                const auto requestId = message.value(QStringLiteral("request_id")).toInteger();
                const auto key = channel + QLatin1Char(':') + QString::number(requestId);
                const auto pending = m_pendingRequests.take(key);
                const auto method = pending.method;
                if (!method.isEmpty())
                    message.insert(QStringLiteral("_request_method"), method);
                emit diagnostic(type == "failed" ? "request_failed" : "response_received",
                    type == "failed" ? "sdk_request_failed" : message.value("response").toObject().contains("err") ? "protocol_error" : "ok",
                    method, requestId, pending.timer.isValid() ? QJsonObject{{"elapsed_ms", pending.timer.elapsed()}} : QJsonObject{});
            }
            emit messageReceived(channel, message);
        } else {
            if (channel == "camera") { closeHandle(m_cameraHandle); emit cameraUnavailable(); }
            else emit failed(QStringLiteral("iot_invalid_message"), QStringLiteral("IoT SDK 返回了无效 JSON"));
            return;
        }
    }
}

void IotAppWorker::releaseError(iot_app_error &error)
{
    if (m_freeBytes && error.message.data)
        m_freeBytes(error.message);
    error = {};
}

QString IotAppWorker::takeError(iot_app_error &error)
{
    const auto message = error.message.data
        ? QString::fromUtf8(reinterpret_cast<const char *>(error.message.data), error.message.len)
        : QStringLiteral("IoT SDK 未提供错误详情");
    releaseError(error);
    return message;
}

void IotAppWorker::closeHandle(std::uint64_t &handle)
{
    if (!m_app || !m_close || handle == 0)
        return;
    iot_app_bytes failures{};
    iot_app_error error{};
    m_close(m_app, handle, &failures, &error);
    if (failures.data)
        m_freeBytes(failures);
    releaseError(error);
    handle = 0;
}

void IotAppWorker::destroyApp()
{
    if (m_app && m_free)
        m_free(m_app);
    m_app = nullptr;
    m_pendingRequests.clear();
}

} // namespace cavo::device
