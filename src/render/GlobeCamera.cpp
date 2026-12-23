#include "maplite/render/GlobeCamera.h"

#include "maplite/core/Ecef.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace render {

void GlobeCamera::updateFromView(const View& view, const QSize& viewportSize)
{
    viewport = QSize(std::max(1, viewportSize.width()), std::max(1, viewportSize.height()));
    const Coordinate ll = proj::transform(view.center(), view.projectionCode(),
                                          QStringLiteral("EPSG:4326"));
    const double lonRad = ll.x * proj::kPi / 180.0;
    const proj::Vec3d surfEcef = proj::ecefFromGeodetic(ll.x, ll.y, 0.0);
    const double invA = 1.0 / proj::kWgs84A;
    surface = QVector3D(static_cast<float>(surfEcef.x * invA),
                        static_cast<float>(surfEcef.y * invA),
                        static_cast<float>(surfEcef.z * invA));
    const proj::Vec3d upE = proj::geodeticUp(ll.x, ll.y);
    up = QVector3D(static_cast<float>(upE.x), static_cast<float>(upE.y),
                   static_cast<float>(upE.z)).normalized();
    east = QVector3D(static_cast<float>(-std::sin(lonRad)),
                     static_cast<float>(std::cos(lonRad)), 0.f).normalized();
    north = QVector3D::crossProduct(up, east).normalized();

    const double pitchRad = std::clamp(view.pitch(), 0.0, 75.0) * proj::kPi / 180.0;
    const double bearing = view.rotation();

    // Altitude from Web Mercator resolution so 3D scale matches 2D 1:1 at every zoom.
    const double vpH = std::max(1, viewport.height());
    const double cosLat = std::max(0.15, std::cos(ll.y * proj::kPi / 180.0));
    const double resMeters = (proj::kInitialResolution3857 * cosLat) / std::pow(2.0, view.zoom());
    const double distMeters = (vpH * resMeters) / (2.0 * std::tan(22.5 * proj::kPi / 180.0));
    altitude = std::clamp(distMeters / proj::kEarthRadius, 1e-6, 3.8);
    altitudeMeters = altitude * proj::kEarthRadius;

    const QVector3D horizDir =
        (-north * static_cast<float>(std::cos(bearing))
         + east * static_cast<float>(std::sin(bearing))).normalized();
    eye = surface
        + up * static_cast<float>(altitude * std::cos(pitchRad))
        + horizDir * static_cast<float>(altitude * std::sin(pitchRad));

    camUp = (north * static_cast<float>(std::cos(pitchRad * 0.85))
             + up * static_cast<float>(std::sin(pitchRad * 0.85))).normalized();
    if (std::abs(QVector3D::dotProduct((surface - eye).normalized(), camUp)) > 0.98f) {
        camUp = north;
    }

    const float aspect = static_cast<float>(viewport.width())
        / static_cast<float>(viewport.height());
    nearPlane = std::max(1e-6f, static_cast<float>(altitude * 0.12));
    const float starFarPlane = 40.0f;
    farPlane = static_cast<float>(altitude + 2.5);
    starProjection.setToIdentity();
    starProjection.perspective(static_cast<float>(fovYDeg), aspect, nearPlane, starFarPlane);
    projectionMatrix.setToIdentity();
    projectionMatrix.perspective(static_cast<float>(fovYDeg), aspect, nearPlane, farPlane);

    const float centerBlend = static_cast<float>(std::clamp((altitude - 0.35) / 0.9, 0.0, 1.0));
    target = surface * (1.f - centerBlend);
    viewMatrix.setToIdentity();
    viewMatrix.lookAt(eye, target, camUp);
    starViewProjection = starProjection * viewMatrix;
    viewProjection = projectionMatrix * viewMatrix;
    valid = true;
}

bool GlobeCamera::screenToRay(double sx, double sy, QVector3D& origin, QVector3D& direction) const
{
    if (!valid || viewport.width() <= 0 || viewport.height() <= 0) {
        return false;
    }
    bool ok = false;
    const QMatrix4x4 inv = viewProjection.inverted(&ok);
    if (!ok) {
        return false;
    }
    const float ndcX = static_cast<float>((sx / viewport.width()) * 2.0 - 1.0);
    const float ndcY = static_cast<float>(1.0 - (sy / viewport.height()) * 2.0);
    const QVector3D nearP = inv.map(QVector3D(ndcX, ndcY, -1.f));
    const QVector3D farP = inv.map(QVector3D(ndcX, ndcY, 1.f));
    origin = nearP;
    direction = (farP - nearP).normalized();
    return direction.lengthSquared() > 1e-12f;
}

} // namespace render
} // namespace maplite
