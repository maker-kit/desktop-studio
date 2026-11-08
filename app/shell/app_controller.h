#pragma once

#include "app/agent/agent_session.h"
#include "app/community/community_service.h"
#include "app/device/device_session.h"
#include "app/layout/layout_session.h"
#include "app/process/process_session.h"
#include "app/project/project_session.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace cavo::shell {

class AppController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(cavo::project::ProjectSession *project READ project CONSTANT)
    Q_PROPERTY(cavo::layout::LayoutSession *layout READ layout CONSTANT)
    Q_PROPERTY(cavo::process::ProcessSession *process READ process CONSTANT)
    Q_PROPERTY(cavo::community::CommunityService *community READ community CONSTANT)
    Q_PROPERTY(cavo::device::DeviceSession *device READ device CONSTANT)
    Q_PROPERTY(cavo::agent::AgentSession *agent READ agent CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)

public:
    explicit AppController(QObject *parent = nullptr);

    [[nodiscard]] project::ProjectSession *project();
    [[nodiscard]] layout::LayoutSession *layout();
    [[nodiscard]] process::ProcessSession *process();
    [[nodiscard]] community::CommunityService *community();
    [[nodiscard]] device::DeviceSession *device();
    [[nodiscard]] agent::AgentSession *agent();
    [[nodiscard]] bool darkMode() const;
    void setDarkMode(bool darkMode);
    [[nodiscard]] QString toast() const;

    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE void generateCam();
    Q_INVOKABLE void createProject();
    Q_INVOKABLE void addRectangle();

signals:
    void darkModeChanged();
    void toastChanged();

private:
    void showToast(const QString &message);
    void executeHostTool(const QString &requestId, const QString &tool, const QJsonObject &arguments);

    project::ProjectSession m_project;
    layout::LayoutSession m_layout;
    process::ProcessSession m_process;
    community::CommunityService m_community;
    device::DeviceSession m_device;
    agent::AgentSession m_agent;
    QString m_toast;
    bool m_darkMode = false;
};

} // namespace cavo::shell
