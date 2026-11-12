#include "app/agent/mako_worker.h"

#include <QDir>
#include <QJsonDocument>
#include <QtEndian>
#include <cstring>

namespace cavo::agent {
namespace {

template<typename Function>
bool resolve(QLibrary &library, const char *symbol, Function &function)
{
    function = reinterpret_cast<Function>(library.resolve(symbol));
    return function != nullptr;
}

} // namespace

MakoWorker::MakoWorker(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_library(m_config.libraryPath)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(30);
    connect(m_pollTimer, &QTimer::timeout, this, &MakoWorker::poll);
}

MakoWorker::~MakoWorker()
{
    m_pollTimer->stop();
    destroyRun();
    destroyEngine();
}

void MakoWorker::initializeRuntime()
{
    initialize();
}

void MakoWorker::submit(const QString &text, const QByteArray &image, const QString &mime)
{
    if (text.trimmed().isEmpty())
        return;
    if (m_run) {
        emit failed(QStringLiteral("agent_busy"), QStringLiteral("当前 AI 回合仍在运行"));
        return;
    }
    if (!image.isEmpty() && (image.size() > 8 * 1024 * 1024
                            || (mime != QStringLiteral("image/png") && mime != QStringLiteral("image/jpeg")))) {
        emit failed(QStringLiteral("agent_image"), QStringLiteral("图片格式或大小无效"));
        return;
    }
    if (!initialize())
        return;

    const auto bytes = text.toUtf8();
    MakoRun *run = nullptr;
    int32_t code;
    if (!image.isEmpty()) {
        const auto submitInput = m_hasSubmitted ? m_continueInput : m_submitInput;
        if (!submitInput) {
            emit failed(QStringLiteral("agent_images_unavailable"), QStringLiteral("当前 mako-core 不支持图片输入，请更新运行库后重试"));
            return;
        }
        // Snapshot bytes travel inline; the worker never reopens the user's file.
        const auto encoded = image.toBase64();
        const auto mimeBytes = mime.toUtf8();
        QByteArray frame(4 + 1 + 2 + mimeBytes.size() + 4 + encoded.size(), Qt::Uninitialized);
        auto *cursor = reinterpret_cast<uchar *>(frame.data());
        qToLittleEndian<quint32>(1, cursor); cursor += 4;
        *cursor++ = 1;
        qToLittleEndian<quint16>(mimeBytes.size(), cursor); cursor += 2;
        memcpy(cursor, mimeBytes.constData(), mimeBytes.size()); cursor += mimeBytes.size();
        qToLittleEndian<quint32>(encoded.size(), cursor); cursor += 4;
        memcpy(cursor, encoded.constData(), encoded.size());
        code = submitInput(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(),
                           reinterpret_cast<const uint8_t *>(frame.constData()), frame.size(), &run);
    } else {
        code = m_hasSubmitted
            ? m_continue(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(), &run)
            : m_submit(m_engine, reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size(), &run);
    }
    if (code != MAKO_OK || !run) {
        emit failed(QStringLiteral("agent_submit"), lastError());
        return;
    }
    m_run = run;
    m_hasSubmitted = true;
    m_terminalSeen = false;
    emit runStarted();
    m_pollTimer->start();
}

void MakoWorker::completeTool(const QString &requestId, const QJsonObject &result)
{
    if (!m_engine)
        return;
    const auto requestBytes = requestId.toUtf8();
    const auto resultBytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
    const auto code = m_completeHostTool(
        m_engine, reinterpret_cast<const std::uint8_t *>(requestBytes.constData()), requestBytes.size(),
        reinterpret_cast<const std::uint8_t *>(resultBytes.constData()), resultBytes.size());
    if (code != MAKO_OK)
        emit failed(QStringLiteral("host_tool_complete"), lastError());
}

void MakoWorker::cancel()
{
    if (m_run && m_cancel(m_run) != MAKO_OK)
        emit failed(QStringLiteral("agent_cancel"), lastError());
}

void MakoWorker::close()
{
    m_pollTimer->stop();
    if (m_run)
        m_cancel(m_run);
    destroyRun();
    destroyEngine();
}

void MakoWorker::poll()
{
    if (!m_engine)
        return;

    for (int count = 0; count < 32; ++count) {
        int32_t code = MAKO_POLL_EMPTY;
        const auto bytes = pollBytes(m_pollHostTool, m_engine, code);
        if (code == MAKO_POLL_EMPTY)
            break;
        if (code != MAKO_POLL_OK) {
            emit failed(QStringLiteral("host_tool_poll"), lastError());
            break;
        }
        const auto message = QJsonDocument::fromJson(bytes).object();
        const auto requestId = message.value(QStringLiteral("request_id")).toString();
        if (message.value(QStringLiteral("type")).toString() == QStringLiteral("call"))
            emit hostToolRequested(requestId, message.value(QStringLiteral("tool")).toString(),
                                   message.value(QStringLiteral("arguments")).toObject());
        else if (message.value(QStringLiteral("type")).toString() == QStringLiteral("cancel"))
            emit hostToolCancelled(requestId);
    }

    if (!m_run)
        return;
    for (int count = 0; count < 64; ++count) {
        int32_t code = MAKO_POLL_EMPTY;
        const auto bytes = pollBytes(m_pollEvent, m_run, code);
        if (code == MAKO_POLL_EMPTY)
            break;
        if (code == MAKO_POLL_CLOSED) {
            if (!m_terminalSeen)
                emit failed(QStringLiteral("agent_stream_closed"),
                            QStringLiteral("mako-core 在终态事件前关闭了事件流"));
            destroyRun();
            m_pollTimer->stop();
            break;
        }
        if (code != MAKO_POLL_OK) {
            emit failed(QStringLiteral("agent_event_poll"), lastError());
            break;
        }
        const auto envelope = QJsonDocument::fromJson(bytes).object();
        const auto event = envelope.value(QStringLiteral("event")).toObject();
        const auto type = event.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("done") || type == QStringLiteral("error"))
            m_terminalSeen = true;
        emit eventReceived(event);
        if (m_terminalSeen) {
            destroyRun();
            m_pollTimer->stop();
            break;
        }
    }
}

bool MakoWorker::initialize()
{
    if (m_engine)
        return true;
    if (!loadLibrary() || !createEngine())
        return false;
    emit ready();
    return true;
}

bool MakoWorker::loadLibrary()
{
    if (m_library.isLoaded())
        return true;
    if (!m_library.load()) {
        emit failed(QStringLiteral("mako_library_load"), m_library.errorString());
        return false;
    }
    const auto valid = resolve(m_library, "mako_engine_create", m_engineCreate)
        && resolve(m_library, "mako_engine_destroy", m_engineDestroy)
        && resolve(m_library, "mako_run_destroy", m_runDestroy)
        && resolve(m_library, "mako_submit", m_submit)
        && resolve(m_library, "mako_continue_task", m_continue)
        && resolve(m_library, "mako_register_host_tools", m_registerTools)
        && resolve(m_library, "mako_poll_event", m_pollEvent)
        && resolve(m_library, "mako_poll_host_tool", m_pollHostTool)
        && resolve(m_library, "mako_complete_host_tool", m_completeHostTool)
        && resolve(m_library, "mako_cancel", m_cancel)
        && resolve(m_library, "mako_last_error", m_lastError);
    if (!valid) {
        emit failed(QStringLiteral("mako_symbol_missing"), QStringLiteral("mako-core 缺少冻结的 host-tools ABI"));
        m_library.unload();
    } else {
        resolve(m_library, "mako_submit_input", m_submitInput);
        resolve(m_library, "mako_continue_task_input", m_continueInput);
    }
    return valid;
}

bool MakoWorker::createEngine()
{
    QDir().mkpath(m_config.taskDirectory);
    QJsonObject config{{QStringLiteral("taskdir"), m_config.taskDirectory},
                       {QStringLiteral("builtin_tools"), false},
                       {QStringLiteral("approval_mode"), QStringLiteral("full-access")},
                       {QStringLiteral("image_support"), true}};
    const auto configBytes = QJsonDocument(config).toJson(QJsonDocument::Compact);
    const auto code = m_engineCreate(reinterpret_cast<const std::uint8_t *>(configBytes.constData()),
                                     configBytes.size(), &m_engine);
    if (code != MAKO_OK || !m_engine) {
        emit failed(QStringLiteral("mako_engine_create"), lastError());
        return false;
    }
    const auto manifestBytes = QJsonDocument(m_config.toolManifest).toJson(QJsonDocument::Compact);
    if (m_registerTools(m_engine, reinterpret_cast<const std::uint8_t *>(manifestBytes.constData()),
                        manifestBytes.size()) != MAKO_OK) {
        emit failed(QStringLiteral("mako_tools_register"), lastError());
        destroyEngine();
        return false;
    }
    return true;
}

QByteArray MakoWorker::pollBytes(auto pollFunction, auto *handle, int32_t &code)
{
    size_t length = 0;
    code = pollFunction(handle, nullptr, 0, &length);
    if (code != MAKO_POLL_BUFFER_TOO_SMALL)
        return {};
    QByteArray bytes(static_cast<qsizetype>(length), Qt::Uninitialized);
    code = pollFunction(handle, reinterpret_cast<std::uint8_t *>(bytes.data()), bytes.size(), &length);
    if (code == MAKO_POLL_OK)
        bytes.resize(static_cast<qsizetype>(length));
    else
        bytes.clear();
    return bytes;
}

QString MakoWorker::lastError()
{
    if (!m_lastError)
        return QStringLiteral("mako-core 未提供错误详情");
    size_t length = 0;
    const auto query = m_lastError(nullptr, 0, &length);
    if (query != MAKO_ERR_BUFFER_TOO_SMALL || length == 0)
        return QStringLiteral("mako-core 未提供错误详情");
    QByteArray bytes(static_cast<qsizetype>(length), Qt::Uninitialized);
    if (m_lastError(reinterpret_cast<std::uint8_t *>(bytes.data()), bytes.size(), &length) != MAKO_OK)
        return QStringLiteral("读取 mako-core 错误失败");
    return QString::fromUtf8(bytes.constData(), static_cast<qsizetype>(length));
}

void MakoWorker::destroyRun()
{
    if (m_run && m_runDestroy)
        m_runDestroy(m_run);
    m_run = nullptr;
}

void MakoWorker::destroyEngine()
{
    if (m_engine && m_engineDestroy)
        m_engineDestroy(m_engine);
    m_engine = nullptr;
    m_hasSubmitted = false;
}

} // namespace cavo::agent
