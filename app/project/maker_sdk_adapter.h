#pragma once

#include "app/project/maker_sdk_port.h"

#include <QLibrary>

#include <maker_sdk.h>

namespace cavo::project {

class MakerSdkAdapter final : public MakerSdkPort {
public:
    explicit MakerSdkAdapter(QString libraryPath);
    ~MakerSdkAdapter() override;

    [[nodiscard]] bool available() const override;
    [[nodiscard]] QString providerName() const override;
    [[nodiscard]] std::uint32_t abiVersion() const override;
    PortResult createProject(const QString &directory) override;
    PortResult applyCommands(std::uint64_t expectedRevision, const QJsonObject &batch) override;
    PortResult snapshot() override;
    PortResult startCam(std::uint64_t revision, const QJsonObject &context) override;
    PortResult pollCam() override;
    PortResult cancelCam() override;

private:
    using AbiVersionFn = uint32_t (*)();
    using SdkCreateFn = maker_status (*)(maker_bytes, maker_sdk **);
    using SdkReleaseFn = maker_status (*)(maker_sdk *);
    using ProjectOpenFn = maker_status (*)(maker_sdk *, maker_bytes, maker_project **, maker_buffer *);
    using ProjectReleaseFn = maker_status (*)(maker_project *);
    using ProjectJsonFn = maker_status (*)(maker_project *, maker_buffer *);
    using ProjectRequestFn = maker_status (*)(maker_project *, maker_bytes, maker_buffer *);
    using StartCamFn = maker_status (*)(maker_project *, maker_bytes, maker_task **);
    using TaskPollFn = maker_status (*)(maker_task *, maker_buffer *);
    using TaskCancelFn = maker_status (*)(maker_task *);
    using TaskTakePlanFn = maker_status (*)(maker_task *, maker_buffer *);
    using TaskReleaseFn = maker_status (*)(maker_task *);
    using LastErrorFn = maker_status (*)(maker_buffer *);
    using BufferFreeFn = void (*)(maker_sdk *, maker_buffer *);

    bool load();
    bool ensureSdk();
    PortResult jsonResult(maker_status status, maker_buffer &buffer);
    PortResult failure(maker_status status);
    QString lastError();
    void releaseProject();
    void releaseTask();
    static maker_bytes bytes(const QByteArray &value);

    QLibrary m_library;
    QString m_loadError;
    std::uint32_t m_abiVersion = 0;
    maker_sdk *m_sdk = nullptr;
    maker_project *m_project = nullptr;
    maker_task *m_task = nullptr;
    AbiVersionFn m_getAbiVersion = nullptr;
    SdkCreateFn m_sdkCreate = nullptr;
    SdkReleaseFn m_sdkRelease = nullptr;
    ProjectOpenFn m_projectOpen = nullptr;
    ProjectReleaseFn m_projectRelease = nullptr;
    ProjectJsonFn m_projectScene = nullptr;
    ProjectRequestFn m_projectApply = nullptr;
    StartCamFn m_startCam = nullptr;
    TaskPollFn m_taskPoll = nullptr;
    TaskCancelFn m_taskCancel = nullptr;
    TaskTakePlanFn m_taskTakePlan = nullptr;
    TaskReleaseFn m_taskRelease = nullptr;
    LastErrorFn m_lastError = nullptr;
    BufferFreeFn m_bufferFree = nullptr;
};

} // namespace cavo::project
