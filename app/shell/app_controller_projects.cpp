#include "app/shell/app_controller.h"
#include <utility>

namespace cavo::shell {

void AppController::setupProjectLibrary()
{
    connect(&m_projectLibrary, &project::ProjectLibrary::failed, this, &AppController::showToast);
    connect(&m_project, &project::ProjectSession::projectOpened, this, [this] {
        m_projectLibrary.opened(m_project.projectRoot(), m_project.title(), m_relocatedProjectId);
        m_relocatedProjectId.clear();
    });
    connect(&m_project, &project::ProjectSession::projectSaved, this, [this] {
        m_projectLibrary.saved(m_project.projectRoot());
        if (m_switchAfterSave) {
            m_switchAfterSave = false;
            // ProjectSession finishes its busy notification after this signal.
            QMetaObject::invokeMethod(this, [this] { executeProjectSwitch(); }, Qt::QueuedConnection);
        }
    });
    connect(&m_project, &project::ProjectSession::commandFailed, this, [this] {
        m_relocatedProjectId.clear();
        m_switchAfterSave = false;
        m_pendingProjectSwitch.clear();
        m_pendingProjectArguments.clear();
    });
}

bool AppController::requestProjectSwitch(const QString &kind, const QVariantMap &arguments)
{
    if (workflowBusy() || m_project.busy() || !m_project.sdkAvailable()) {
        showToast(QStringLiteral("请等待当前工程操作完成"));
        emit projectSwitchCancelled();
        return false;
    }
    m_pendingProjectSwitch = kind;
    m_pendingProjectArguments = arguments;
    if (m_project.dirty()) {
        emit projectSwitchConfirmationRequested();
        return true;
    }
    return executeProjectSwitch();
}

void AppController::confirmProjectSwitch(const QString &choice)
{
    if (choice == QStringLiteral("cancel")) {
        m_pendingProjectSwitch.clear();
        m_pendingProjectArguments.clear();
        m_switchAfterSave = false;
        emit projectSwitchCancelled();
    } else if (choice == QStringLiteral("save")) {
        if (m_pendingProjectSwitch.isEmpty() || m_project.busy())
            return;
        m_switchAfterSave = m_project.saveProject();
    } else if (choice == QStringLiteral("discard")) {
        executeProjectSwitch();
    }
}

bool AppController::executeProjectSwitch()
{
    if (m_pendingProjectSwitch.isEmpty() || m_project.busy() || workflowBusy())
        return false;
    const auto kind = std::exchange(m_pendingProjectSwitch, {});
    const auto arguments = std::exchange(m_pendingProjectArguments, {});
    if (kind == QStringLiteral("create"))
        return m_project.createNewProject(arguments.value("parent").toString(), arguments.value("name").toString());
    if (kind == QStringLiteral("open")) {
        m_relocatedProjectId = arguments.value("relocatedId").toString();
        return m_project.openProject(arguments.value("path").toString());
    }
    if (kind == QStringLiteral("import"))
        importProjectArchiveNow(arguments.value("url").toUrl());
    else if (kind == QStringLiteral("example"))
        openLocalExampleNow(arguments.value("id").toString());
    else if (kind == QStringLiteral("community"))
        openSelectedCommunityWorkNow();
    return true;
}

bool AppController::createProject(const QString &name, const QString &parentDirectory)
{
    return requestProjectSwitch(QStringLiteral("create"), {{"name", name}, {"parent", parentDirectory}});
}

bool AppController::openProjectDirectory(const QUrl &source, const QString &relocatedId)
{
    if (!source.isLocalFile())
        return false;
    return requestProjectSwitch(QStringLiteral("open"), {{"path", source.toLocalFile()}, {"relocatedId", relocatedId}});
}

bool AppController::openRecentProject(const QString &id)
{
    const auto record = m_projectLibrary.record(id);
    if (record.isEmpty())
        return false;
    if (record.value("root").toString() == m_project.projectRoot()) {
        emit projectViewRequested();
        return true;
    }
    return openProjectDirectory(QUrl::fromLocalFile(record.value("root").toString()));
}

void AppController::openProjectArchive(const QUrl &source)
{
    requestProjectSwitch(QStringLiteral("import"), {{"url", source}});
}

void AppController::openLocalExample(const QString &workId)
{
    const auto work = m_community.localExample(workId);
    if (work.value("support").toString() != QStringLiteral("editable")) {
        openLocalExampleNow(workId);
        return;
    }
    requestProjectSwitch(QStringLiteral("example"), {{"id", workId}});
}

void AppController::openSelectedCommunityWork()
{
    requestProjectSwitch(QStringLiteral("community"), {});
}

} // namespace cavo::shell
