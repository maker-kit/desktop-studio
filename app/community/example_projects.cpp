#include "app/community/example_projects.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <algorithm>

namespace cavo::community {

QVariantList readExampleProjects()
{
    auto path = qEnvironmentVariable("CAVO_EXAMPLES_ROOT");
    if (path.isEmpty()) {
        path = QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/example/proj");
        if (!QDir(path).exists())
            path = QStringLiteral(CAVO_DEFAULT_EXAMPLES_ROOT);
    }
    const QDir root(path);
    QVariantList result;
    for (const auto &entry : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir project(entry.absoluteFilePath());
        QFile metadata(project.filePath(QStringLiteral("example.json")));
        if (!metadata.open(QIODevice::ReadOnly)
            || !project.exists(QStringLiteral("manifest.json")) || !project.exists(QStringLiteral("scene.json")))
            continue;
        auto work = QJsonDocument::fromJson(metadata.readAll()).object().toVariantMap();
        if (work.value(QStringLiteral("work_id")).toString().isEmpty())
            continue;
        work.insert(QStringLiteral("source"), QStringLiteral("local-example"));
        work.insert(QStringLiteral("projectSource"), project.absolutePath());
        work.insert(QStringLiteral("coverSource"), QUrl::fromLocalFile(project.filePath(work.value(QStringLiteral("cover")).toString())));
        result.append(work);
    }
    std::stable_sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(QStringLiteral("sort_order")).toInt()
            < right.toMap().value(QStringLiteral("sort_order")).toInt();
    });
    return result;
}

bool copyExampleProject(const QString &source, const QString &destination, QString &error)
{
    if (QFileInfo::exists(destination) || !QDir().mkpath(destination)) {
        error = QStringLiteral("无法创建范例工程副本目录");
        return false;
    }
    const QDir project(source);
    QDirIterator files(source, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto original = files.next();
        const auto target = QDir(destination).filePath(project.relativeFilePath(original));
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(original, target)) {
            error = QStringLiteral("无法复制范例资源：") + project.relativeFilePath(original);
            return false;
        }
    }
    return true;
}

} // namespace cavo::community
