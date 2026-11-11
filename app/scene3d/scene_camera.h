#pragma once

#include <QMatrix4x4>
#include <QSize>
#include <QVector3D>
#include <utility>

namespace cavo::scene3d {

class SceneCamera {
public:
    void fit(const QVector3D &minimum, const QVector3D &maximum, const QSize &viewport);
    void orbit(float horizontalDegrees, float verticalDegrees);
    void zoom(float wheelSteps);
    void front();
    void top();
    void isometric();
    QMatrix4x4 view() const;
    QMatrix4x4 projection(const QSize &viewport) const;
    QVector3D eye() const;
    QVector3D center() const { return m_center; }
    float distance() const { return m_distance; }
    std::pair<float, float> clippingPlanes() const;

private:
    QVector3D m_center;
    float m_distance = 200;
    float m_radius = 50;
    float m_azimuth = -55;
    float m_elevation = 30;
};

} // namespace cavo::scene3d
