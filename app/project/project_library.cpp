#include "app/project/project_library.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>

namespace cavo::project {
namespace {

QString execute(QSqlDatabase &database, const QString &sql, const QVariantList &values = {})
{
    QSqlQuery query(database);
    if (!query.prepare(sql))
        return query.lastError().text();
    for (const auto &value : values)
        query.addBindValue(value);
    return query.exec() ? QString{} : query.lastError().text();
}

QString initialize(QSqlDatabase &database)
{
    QSqlQuery version(database);
    if (!version.exec(QStringLiteral("PRAGMA user_version")) || !version.next())
        return version.lastError().text();
    if (version.value(0).toInt() > 1)
        return QStringLiteral("最近工程数据库版本较新，请使用新版应用");
    auto error = execute(database, QStringLiteral(
        "CREATE TABLE IF NOT EXISTS projects ("
        "id TEXT PRIMARY KEY, root TEXT NOT NULL UNIQUE, title TEXT NOT NULL, "
        "created TEXT NOT NULL, opened TEXT NOT NULL, saved TEXT NOT NULL DEFAULT '', "
        "cover TEXT NOT NULL DEFAULT '', source TEXT NOT NULL DEFAULT '')"));
    if (error.isEmpty())
        error = execute(database, QStringLiteral("PRAGMA user_version=1"));
    return error;
}

} // namespace

ProjectLibrary::ProjectLibrary(const QString &databasePath, QObject *parent)
    : QObject(parent), m_databasePath(databasePath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/projects.sqlite") : databasePath)
{
    m_worker = new QObject;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    refresh();
}

ProjectLibrary::~ProjectLibrary()
{
    QMetaObject::invokeMethod(m_worker, [] {}, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

QVariantMap ProjectLibrary::record(const QString &id) const
{
    for (const auto &value : m_records)
        if (value.toMap().value(QStringLiteral("id")).toString() == id)
            return value.toMap();
    return {};
}

void ProjectLibrary::run(std::function<QString(QSqlDatabase &)> operation)
{
    // The connection, filesystem checks and queries stay on one serial worker.
    QMetaObject::invokeMethod(m_worker, [this, operation = std::move(operation)] {
        QString error;
        QVariantList records;
        const auto connection = QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            database.setDatabaseName(m_databasePath);
            database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
            if (!QDir().mkpath(QFileInfo(m_databasePath).absolutePath()) || !database.open())
                error = database.lastError().text().isEmpty()
                    ? QStringLiteral("无法创建最近工程数据库") : database.lastError().text();
            if (error.isEmpty()) error = initialize(database);
            if (error.isEmpty()) error = operation(database);
            if (error.isEmpty()) {
                QSqlQuery query(database);
                if (!query.exec(QStringLiteral("SELECT id,root,title,created,opened,saved,cover,source "
                                               "FROM projects ORDER BY opened DESC,id"))) {
                    error = query.lastError().text();
                } else {
                    while (query.next()) {
                        const auto root = query.value(1).toString();
                        records.append(QVariantMap{
                            {QStringLiteral("id"), query.value(0)}, {QStringLiteral("root"), root},
                            {QStringLiteral("title"), query.value(2)}, {QStringLiteral("createdAt"), query.value(3)},
                            {QStringLiteral("lastOpened"), query.value(4)}, {QStringLiteral("lastSaved"), query.value(5)},
                            {QStringLiteral("coverPath"), query.value(6)}, {QStringLiteral("coverSource"), query.value(7)},
                            {QStringLiteral("coverUrl"), query.value(6).toString().isEmpty() ? QUrl{} : QUrl::fromLocalFile(query.value(6).toString())},
                            {QStringLiteral("missing"), !QFileInfo(root).isDir()}});
                    }
                }
            }
            database.close();
        }
        QSqlDatabase::removeDatabase(connection);
        QMetaObject::invokeMethod(this, [this, records, error] {
            if (!error.isEmpty()) {
                emit failed(QStringLiteral("最近工程记录未更新：%1").arg(error));
                return;
            }
            m_ready = true;
            m_records = records;
            emit recordsChanged();
        });
    });
}

void ProjectLibrary::refresh() { run([](QSqlDatabase &) { return QString{}; }); }

void ProjectLibrary::opened(const QString &root, const QString &title, const QString &relocatedId)
{
    run([root, title, relocatedId](QSqlDatabase &database) {
        const auto canonical = QFileInfo(root).canonicalFilePath();
        if (canonical.isEmpty())
            return QStringLiteral("工程目录已失联");
        const auto now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        if (!database.transaction()) return database.lastError().text();
        if (!relocatedId.isEmpty()) {
            auto error = execute(database, QStringLiteral("DELETE FROM projects WHERE root=? AND id<>?"),
                                 {canonical, relocatedId});
            if (error.isEmpty())
                error = execute(database, QStringLiteral(
                    "UPDATE projects SET root=?,title=?,opened=?,cover='',source='' WHERE id=?"),
                    {canonical, title, now, relocatedId});
            if (!error.isEmpty()) { database.rollback(); return error; }
            return database.commit() ? QString{} : database.lastError().text();
        }
        auto error = execute(database, QStringLiteral(
            "INSERT INTO projects(id,root,title,created,opened) VALUES(?,?,?,?,?) "
            "ON CONFLICT(root) DO UPDATE SET title=excluded.title,opened=excluded.opened"),
            {QUuid::createUuid().toString(QUuid::WithoutBraces), canonical, title, now, now});
        if (!error.isEmpty()) { database.rollback(); return error; }
        return database.commit() ? QString{} : database.lastError().text();
    });
}

void ProjectLibrary::saved(const QString &root, const QString &title, const QString &headToken)
{
    run([root, title, headToken](QSqlDatabase &database) {
        return execute(database, QStringLiteral("UPDATE projects SET saved=?,title=COALESCE(NULLIF(?,''),title),"
            "cover=CASE WHEN source=? THEN cover ELSE '' END,source=CASE WHEN source=? THEN source ELSE '' END WHERE root=?"),
            {QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), title, headToken, headToken, QFileInfo(root).canonicalFilePath()});
    });
}

void ProjectLibrary::updateCover(const QString &root, const QString &path, const QString &headToken)
{
    run([root, path, headToken](QSqlDatabase &database) {
        return execute(database, QStringLiteral("UPDATE projects SET cover=?,source=? WHERE root=?"),
                       {path.isEmpty() ? QStringLiteral("") : path,
                        path.isEmpty() || headToken.isEmpty() ? QStringLiteral("") : headToken,
                        QFileInfo(root).canonicalFilePath()});
    });
}

void ProjectLibrary::removeConfirmed(const QString &id)
{
    run([id](QSqlDatabase &database) {
        return execute(database, QStringLiteral("DELETE FROM projects WHERE id=?"), {id});
    });
}

} // namespace cavo::project
