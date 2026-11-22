#pragma once

#include "app/project/project_session.h"
#include "app/scene3d/scene3d_session.h"
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>

namespace cavo::shell {

class FurnitureProposal final : public QObject {
    Q_OBJECT
public:
    FurnitureProposal(const QString &sourceId, const QString &conversationId, const QString &turnId,
                      project::ProjectSession *source, const QString &libraryPath,
                      const QJsonObject &request, QObject *parent);
    const QString id;
    const QString sourceId;
    const QString conversationId, turnId;
    const quint64 sourceRevision;
    QVariantMap data() const;
    bool current() const;
    bool sourceSettled() const;
    bool start();
    void cancel();
    QString prepareOpen(const QString &parentDirectory);
    void openFailed();
    void markOpened(const QString &contextId);
    QString state() const { return m_state; }
    QString openedContextId() const { return m_openedContextId; }
    scene3d::Scene3dSession *scene() { return &m_scene; }
    void expire(const QString &message);

signals:
    void changed();
    void finished(bool ok, const QString &code, const QString &message);

private:
    void advance();
    void finish(const QString &state, const QString &code, const QString &message);
    enum class Stage { Create, Generate, Save, Done } m_stage = Stage::Create;
    QPointer<project::ProjectSession> m_source;
    QTemporaryDir m_storage;
    std::unique_ptr<QTemporaryDir> m_destination;
    project::ProjectSession m_project;
    scene3d::Scene3dSession m_scene{&m_project, this};
    QJsonObject m_request;
    QTimer m_timeout;
    QString m_title, m_state = "generating", m_message, m_openedContextId;
    bool m_finished = false;
};
}
