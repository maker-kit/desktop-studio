#pragma once

#include <QString>
#include <QVariantList>

namespace cavo::community {

QVariantList readExampleProjects();
bool copyExampleProject(const QString &source, const QString &destination, QString &error);

} // namespace cavo::community
