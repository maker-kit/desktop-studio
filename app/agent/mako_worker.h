#pragma once

#include <QJsonObject>
#include <QLibrary>
#include <QObject>
#include <QTimer>

#include <mako_core.h>

namespace cavo::agent {

class MakoWorker final : public QObject {
    Q_OBJECT

public:
    struct Config {
        QString libraryPath;
        QString taskDirectory;
        QJsonObject toolManifest;
    };

    explicit MakoWorker(Config config, QObject *parent = nullptr);
    ~MakoWorker() override;

public slots:
    void initializeRuntime();
    void submit(const QString &text, const QByteArray &image = {}, const QString &mime = {});
    void completeTool(const QString &requestId, const QJsonObject &result);
    void cancel();
    void close();

signals:
    void ready();
    void runStarted();
    void eventReceived(const QJsonObject &event);
    void hostToolRequested(const QString &requestId, const QString &tool, const QJsonObject &arguments);
    void hostToolCancelled(const QString &requestId);
    void failed(const QString &code, const QString &message);

private slots:
    void poll();

private:
    using EngineCreateFn = int32_t (*)(const uint8_t *, size_t, MakoEngine **);
    using EngineDestroyFn = void (*)(MakoEngine *);
    using RunDestroyFn = void (*)(MakoRun *);
    using SubmitFn = int32_t (*)(MakoEngine *, const uint8_t *, size_t, MakoRun **);
    using ContinueFn = int32_t (*)(MakoEngine *, const uint8_t *, size_t, MakoRun **);
    using SubmitInputFn = int32_t (*)(MakoEngine *, const uint8_t *, size_t,
                                      const uint8_t *, size_t, MakoRun **);
    using RegisterToolsFn = int32_t (*)(MakoEngine *, const uint8_t *, size_t);
    using PollEventFn = int32_t (*)(MakoRun *, uint8_t *, size_t, size_t *);
    using PollHostToolFn = int32_t (*)(MakoEngine *, uint8_t *, size_t, size_t *);
    using CompleteHostToolFn = int32_t (*)(MakoEngine *, const uint8_t *, size_t,
                                           const uint8_t *, size_t);
    using CancelFn = int32_t (*)(MakoRun *);
    using LastErrorFn = int32_t (*)(uint8_t *, size_t, size_t *);

    bool initialize();
    bool loadLibrary();
    bool createEngine();
    QByteArray pollBytes(auto pollFunction, auto *handle, int32_t &code);
    QString lastError();
    void destroyRun();
    void destroyEngine();

    Config m_config;
    QLibrary m_library;
    QTimer *m_pollTimer = nullptr;
    MakoEngine *m_engine = nullptr;
    MakoRun *m_run = nullptr;
    bool m_hasSubmitted = false;
    bool m_terminalSeen = false;
    EngineCreateFn m_engineCreate = nullptr;
    EngineDestroyFn m_engineDestroy = nullptr;
    RunDestroyFn m_runDestroy = nullptr;
    SubmitFn m_submit = nullptr;
    ContinueFn m_continue = nullptr;
    SubmitInputFn m_submitInput = nullptr;
    SubmitInputFn m_continueInput = nullptr;
    RegisterToolsFn m_registerTools = nullptr;
    PollEventFn m_pollEvent = nullptr;
    PollHostToolFn m_pollHostTool = nullptr;
    CompleteHostToolFn m_completeHostTool = nullptr;
    CancelFn m_cancel = nullptr;
    LastErrorFn m_lastError = nullptr;
};

} // namespace cavo::agent

Q_DECLARE_METATYPE(cavo::agent::MakoWorker::Config)
