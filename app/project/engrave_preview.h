#pragma once

#include "app/project/geometry_asset.h"
#include <QJsonObject>

namespace cavo::project {

struct EngravePreview {
    QJsonObject plan;
    PointAssetPtr points;
    static std::shared_ptr<const EngravePreview> decode(const QByteArray &sequence,
        const QJsonObject &plan, const QJsonObject &request, QString &error);
};

using EngravePreviewPtr = std::shared_ptr<const EngravePreview>;

} // namespace cavo::project

Q_DECLARE_METATYPE(cavo::project::EngravePreviewPtr)
