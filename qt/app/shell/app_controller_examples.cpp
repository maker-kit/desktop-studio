#include "app/shell/app_controller.h"
#include "app/community/example_projects.h"

#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>

namespace cavo::shell {

void AppController::openLocalExampleNow(const QString &workId)
{
    const auto work = m_community.localExample(workId);
    if (work.isEmpty() || workflowBusy() || projectContext().project.busy())
        return;
    if (work.value(QStringLiteral("support")).toString() != QStringLiteral("editable")) {
        emit localExamplePreviewRequested(work);
        return;
    }
    auto name = work.value(QStringLiteral("title")).toString();
    name.replace(QRegularExpression(QStringLiteral("[/\\\\:]")), QStringLiteral("-"));
    const auto destination = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/Cavo Projects/") + name + QLatin1Char('-')
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    QString error;
    if (!community::copyExampleProject(work.value(QStringLiteral("projectSource")).toString(), destination, error)) {
        showToast(error);
        return;
    }
    emit localExampleOpening();
    if (!m_opening || !m_opening->project.createProject(destination))
        showToast(projectContext().project.statusMessage());
}

} // namespace cavo::shell
