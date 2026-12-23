#pragma once

#include <QMatrix4x4>
#include <QSize>
#include <QVector3D>

namespace maplite {

class View;

namespace render {

/**
 * Globe 3D camera state shared by drawGlobe3D, 3D Tiles globe rendering and picking.
 * Scene coordinates are WGS84 ECEF scaled by 1 / kWgs84A (near-unit ellipsoid).
 */
struct GlobeCamera {
    QMatrix4x4 viewMatrix;
    QMatrix4x4 projectionMatrix;
    QMatrix4x4 viewProjection;
    QMatrix4x4 starProjection;
    QMatrix4x4 starViewProjection;

    QVector3D surface;
    QVector3D up;
    QVector3D east;
    QVector3D north;
    QVector3D eye;
    QVector3D target;
    QVector3D camUp;

    double altitude = 0.0;       // scene units (ellipsoid radii)
    double altitudeMeters = 0.0;
    double fovYDeg = 45.0;
    float nearPlane = 1e-5f;
    float farPlane = 2.5f;
    QSize viewport{1, 1};
    bool valid = false;

    void updateFromView(const View& view, const QSize& viewportSize);

    /** Ray in globe scene coordinates (ellipsoid ECEF / a). */
    bool screenToRay(double sx, double sy, QVector3D& origin, QVector3D& direction) const;
};

} // namespace render
} // namespace maplite
