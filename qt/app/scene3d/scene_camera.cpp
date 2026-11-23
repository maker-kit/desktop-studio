#include "app/scene3d/scene_camera.h"

#include <QtMath>
#include <cmath>

namespace cavo::scene3d {

namespace { constexpr float FieldOfView = 40.f; }

void SceneCamera::fit(const QVector3D &minimum, const QVector3D &maximum, const QSize &viewport)
{
    const auto radius = (maximum - minimum).length() / 2;
    if (!qIsFinite(radius)) return;
    m_center = minimum / 2 + maximum / 2;
    m_radius = qMax(radius, .01f);
    const auto aspect = float(qMax(1, viewport.width())) / qMax(1, viewport.height());
    m_distance = 1.10f * m_radius / (qTan(qDegreesToRadians(FieldOfView / 2)) * qMin(1.f, aspect));
}

void SceneCamera::orbit(float horizontalDegrees, float verticalDegrees)
{
    if (!qIsFinite(horizontalDegrees) || !qIsFinite(verticalDegrees)) return;
    m_azimuth = std::remainder(m_azimuth + horizontalDegrees, 360.f);
    m_elevation = qBound(-89.9f, m_elevation + verticalDegrees, 89.9f);
}

void SceneCamera::zoom(float wheelSteps)
{
    if (!qIsFinite(wheelSteps)) return;
    m_distance = qBound(m_radius * .02f, m_distance * qExp(-qBound(-20.f, wheelSteps, 20.f) * std::log(1.05f)), m_radius * 1000.f);
}

void SceneCamera::front() { m_azimuth = -90; m_elevation = 0; }
void SceneCamera::top() { m_azimuth = -90; m_elevation = 90; }
void SceneCamera::isometric(bool furniture)
{
    m_azimuth = -90 + qRadiansToDegrees(furniture ? .64f : .65f);
    m_elevation = qRadiansToDegrees(furniture ? .46f : .32f);
}

QPointF SceneCamera::planarDrag(const QPointF &pixels, const QSize &viewport) const
{
    if (viewport.isEmpty() || !qIsFinite(pixels.x()) || !qIsFinite(pixels.y())) return {};
    const auto azimuth = qDegreesToRadians(double(m_azimuth));
    const auto scale = 2 * double(m_distance) * qTan(qDegreesToRadians(double(FieldOfView) / 2)) / viewport.height();
    const QPointF right(-qSin(azimuth), qCos(azimuth));
    const auto elevation = qSin(qDegreesToRadians(double(m_elevation)));
    // A nearly edge-on XY plane cannot resolve a vertical drag. Fade that component
    // in smoothly instead of moving along an invisible depth axis or jumping at the cutoff.
    const auto blend = qBound(0., (qAbs(elevation) - .05) / .05, 1.);
    const auto vertical = blend > 0 ? blend * blend * (3 - 2 * blend) / elevation : 0;
    return (right * pixels.x() + QPointF(right.y(), -right.x()) * pixels.y() * vertical) * scale;
}

QVector3D SceneCamera::eye() const
{
    const auto azimuth = qDegreesToRadians(m_azimuth), elevation = qDegreesToRadians(m_elevation);
    return m_center + m_distance * QVector3D(qCos(elevation) * qCos(azimuth),
        qCos(elevation) * qSin(azimuth), qSin(elevation));
}

QMatrix4x4 SceneCamera::view() const
{
    QMatrix4x4 matrix;
    matrix.lookAt(eye(), m_center, qAbs(m_elevation) > 89.99f ? QVector3D(0, 1, 0) : QVector3D(0, 0, 1));
    return matrix;
}

QMatrix4x4 SceneCamera::projection(const QSize &viewport) const
{
    QMatrix4x4 matrix;
    const auto [nearPlane, farPlane] = clippingPlanes();
    const auto halfHeight = m_distance * qTan(qDegreesToRadians(FieldOfView / 2));
    const auto halfWidth = halfHeight * float(qMax(1, viewport.width())) / qMax(1, viewport.height());
    matrix.ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, nearPlane, farPlane);
    return matrix;
}

std::pair<float, float> SceneCamera::clippingPlanes() const
{
    const auto nearPlane = qMax(.001f, m_distance - m_radius * 1.5f);
    const auto farPlane = qMax(nearPlane + m_radius, m_distance + m_radius * 2);
    return {nearPlane, farPlane};
}

} // namespace cavo::scene3d
