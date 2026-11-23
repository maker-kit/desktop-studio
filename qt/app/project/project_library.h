#pragma once

#include <QObject>
#include <QThread>
#include <QVariantList>
#include <functional>

class QSqlDatabase;

namespace cavo::project {

class ProjectLibrary final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList records READ records NOTIFY recordsChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY recordsChanged)

public:
    explicit ProjectLibrary(const QString &databasePath = {}, QObject *parent = nullptr);
    ~ProjectLibrary() override;
    QVariantList records() const { return m_records; }
    bool ready() const { return m_ready; }
    QVariantMap record(const QString &id) const;
    void opened(const QString &root, const QString &title, const QString &relocatedId = {});
    void saved(const QString &root, const QString &title = {}, const QString &headToken = {});
    void updateCover(const QString &root, const QString &path, const QString &headToken);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void removeConfirmed(const QString &id);

signals:
    void recordsChanged();
    void failed(const QString &message);

private:
    void run(std::function<QString(QSqlDatabase &)> operation);
    QThread m_thread;
    QObject *m_worker = nullptr;
    QString m_databasePath;
    QVariantList m_records;
    bool m_ready = false;
};

} // namespace cavo::project
