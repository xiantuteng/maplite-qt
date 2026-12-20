#include "maplite/core/Projection.h"

#include <QtMath>
#include <cmath>
#include <mutex>

#if MLQT_HAVE_PROJ
#  include <proj.h>
#endif

namespace maplite {
namespace proj {
namespace {

constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kRad2Deg = 180.0 / kPi;

// WGS84 ellipsoid constants for EPSG:3395 / UTM
constexpr double kWgs84A = 6378137.0;
constexpr double kWgs84F = 1.0 / 298.257223563;
constexpr double kWgs84E2 = kWgs84F * (2.0 - kWgs84F);

TileGrid makeMercatorTileGrid(int maxZoom = 22)
{
    const Extent e(-kHalfWorld3857, -kHalfWorld3857, kHalfWorld3857, kHalfWorld3857);
    Coordinate origin(-kHalfWorld3857, kHalfWorld3857);
    QVector<double> resolutions;
    resolutions.reserve(maxZoom + 1);
    for (int z = 0; z <= maxZoom; ++z) {
        resolutions.push_back(kInitialResolution3857 / std::pow(2.0, z));
    }
    return TileGrid(e, origin, resolutions, 256);
}

TileGrid makeGeographicTileGrid(int maxZoom = 22)
{
    const Extent e = Extent::world4326();
    Coordinate origin(e.minX, e.maxY);
    QVector<double> resolutions;
    resolutions.reserve(maxZoom + 1);
    // Zoom 0: two tiles covering 360° longitude => 180° per tile.
    const double maxRes = 180.0 / 256.0;
    for (int z = 0; z <= maxZoom; ++z) {
        resolutions.push_back(maxRes / std::pow(2.0, z));
    }
    return TileGrid(e, origin, resolutions, 256);
}

double wrapLon(double lon)
{
    while (lon < -180.0) {
        lon += 360.0;
    }
    while (lon > 180.0) {
        lon -= 360.0;
    }
    return lon;
}

} // namespace

Projection::Projection(QString code,
                       Extent extent,
                       QString units,
                       bool canWrapX,
                       TileGrid tileGrid)
    : code_(std::move(code))
    , extent_(extent)
    , units_(std::move(units))
    , canWrapX_(canWrapX)
    , tileGrid_(std::move(tileGrid))
{
}

ProjectionRegistry& ProjectionRegistry::instance()
{
    static ProjectionRegistry reg;
    return reg;
}

ProjectionRegistry::ProjectionRegistry()
{
    registerBuiltIns();
}

void ProjectionRegistry::ensureBuiltIns()
{
    if (!builtInsReady_) {
        registerBuiltIns();
    }
}

QString ProjectionRegistry::normalize(const QString& code) const
{
    QString c = code.trimmed().toUpper();
    if (c.startsWith(QStringLiteral("EPSG:"))) {
        return c;
    }
    bool ok = false;
    const int n = c.toInt(&ok);
    if (ok) {
        return QStringLiteral("EPSG:%1").arg(n);
    }
    return c;
}

void ProjectionRegistry::registerProjection(const Projection& projection)
{
    projections_.insert(normalize(projection.code()), projection);
}

bool ProjectionRegistry::has(const QString& code) const
{
    return projections_.contains(normalize(code));
}

Projection ProjectionRegistry::get(const QString& code) const
{
    return projections_.value(normalize(code));
}

QStringList ProjectionRegistry::codes() const
{
    return projections_.keys();
}

void ProjectionRegistry::addTransform(const QString& fromCode,
                                      const QString& toCode,
                                      TransformFn forward,
                                      TransformFn inverse)
{
    const QString from = normalize(fromCode);
    const QString to = normalize(toCode);
    transforms_.insert(from + QLatin1Char('>') + to, std::move(forward));
    transforms_.insert(to + QLatin1Char('>') + from, std::move(inverse));
}

TransformFn ProjectionRegistry::findTransform(const QString& fromCode,
                                              const QString& toCode) const
{
    const QString from = normalize(fromCode);
    const QString to = normalize(toCode);
    if (from == to) {
        return [](const Coordinate& c) { return c; };
    }

    const QString direct = from + QLatin1Char('>') + to;
    if (transforms_.contains(direct)) {
        return transforms_.value(direct);
    }

    // Via WGS84 hub when possible.
    const QString viaFrom = from + QStringLiteral(">EPSG:4326");
    const QString viaTo = QStringLiteral("EPSG:4326>") + to;
    if (transforms_.contains(viaFrom) && transforms_.contains(viaTo)) {
        const TransformFn a = transforms_.value(viaFrom);
        const TransformFn b = transforms_.value(viaTo);
        return [a, b](const Coordinate& c) { return b(a(c)); };
    }
    return TransformFn();
}

Coordinate ProjectionRegistry::transform(const Coordinate& c,
                                         const QString& fromCode,
                                         const QString& toCode) const
{
    const TransformFn fn = findTransform(fromCode, toCode);
    if (!fn) {
        return c;
    }
    return fn(c);
}

Extent ProjectionRegistry::transformExtent(const Extent& e,
                                           const QString& fromCode,
                                           const QString& toCode,
                                           int samplesPerEdge) const
{
    if (e.isEmpty()) {
        return Extent::empty();
    }
    if (normalize(fromCode) == normalize(toCode)) {
        return e;
    }
    const TransformFn fn = findTransform(fromCode, toCode);
    if (!fn) {
        return Extent::empty();
    }

    const int n = std::max(2, samplesPerEdge);
    Extent out = Extent::empty();
    for (int i = 0; i <= n; ++i) {
        const double tx = static_cast<double>(i) / static_cast<double>(n);
        const double x = e.minX + tx * e.width();
        const double yBottom = e.minY;
        const double yTop = e.maxY;
        out.expand(fn(Coordinate(x, yBottom)));
        out.expand(fn(Coordinate(x, yTop)));
    }
    for (int j = 1; j < n; ++j) {
        const double ty = static_cast<double>(j) / static_cast<double>(n);
        const double y = e.minY + ty * e.height();
        out.expand(fn(Coordinate(e.minX, y)));
        out.expand(fn(Coordinate(e.maxX, y)));
    }
    return out;
}

void ProjectionRegistry::registerBuiltIns()
{
    projections_.clear();
    transforms_.clear();

    registerProjection(Projection(
        QStringLiteral("EPSG:3857"),
        Extent(-kHalfWorld3857, -kHalfWorld3857, kHalfWorld3857, kHalfWorld3857),
        QStringLiteral("m"),
        true,
        makeMercatorTileGrid()));

    registerProjection(Projection(
        QStringLiteral("EPSG:4326"),
        Extent::world4326(),
        QStringLiteral("degrees"),
        true,
        makeGeographicTileGrid()));

    // World Mercator (ellipsoid) — approximate world extent.
    constexpr double half3395 = 20037508.342789244;
    registerProjection(Projection(
        QStringLiteral("EPSG:3395"),
        Extent(-half3395, -half3395, half3395, half3395),
        QStringLiteral("m"),
        true,
        makeMercatorTileGrid()));

    addTransform(QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3857"),
                 wgs84ToWebMercator, webMercatorToWgs84);
    addTransform(QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3395"),
                 wgs84ToWorldMercator3395, worldMercator3395ToWgs84);

    // UTM zones 1–60 north/south.
    for (int zone = 1; zone <= 60; ++zone) {
        for (bool north : {true, false}) {
            const QString code = utmEpsgCode(zone, north);
            // Approximate UTM zone extent in projected meters.
            const Extent utmExtent(-1000000.0, north ? 0.0 : 1000000.0,
                                   2000000.0, north ? 10000000.0 : 10000000.0);
            registerProjection(Projection(code, utmExtent, QStringLiteral("m"), false,
                                          TileGrid::createXYZ(utmExtent, 16, 256)));

            const int z = zone;
            const bool n = north;
            addTransform(QStringLiteral("EPSG:4326"), code,
                         [z, n](const Coordinate& c) { return wgs84ToUtm(c, z, n); },
                         [z, n](const Coordinate& c) { return utmToWgs84(c, z, n); });
        }
    }

#if MLQT_HAVE_PROJ
    // Optional: dynamic PROJ-backed transforms can be registered by callers.
#endif

    builtInsReady_ = true;
}

double clampMercatorLat(double latDeg)
{
    return std::max(-kMaxMercatorLat, std::min(kMaxMercatorLat, latDeg));
}

double mercatorScaleAtLat(double latDeg)
{
    return std::cos(latDeg * kDeg2Rad);
}

Coordinate wgs84ToWebMercator(const Coordinate& lonLat)
{
    const double lon = wrapLon(lonLat.x);
    const double lat = clampMercatorLat(lonLat.y);
    const double x = kEarthRadius * lon * kDeg2Rad;
    const double sinLat = std::sin(lat * kDeg2Rad);
    const double y = 0.5 * kEarthRadius * std::log((1.0 + sinLat) / (1.0 - sinLat));
    if (lonLat.hasZ) {
        return Coordinate(x, y, lonLat.z);
    }
    return Coordinate(x, y);
}

Coordinate webMercatorToWgs84(const Coordinate& mercator)
{
    const double lon = (mercator.x / kEarthRadius) * kRad2Deg;
    const double lat = (2.0 * std::atan(std::exp(mercator.y / kEarthRadius)) - kPi / 2.0) * kRad2Deg;
    if (mercator.hasZ) {
        return Coordinate(wrapLon(lon), lat, mercator.z);
    }
    return Coordinate(wrapLon(lon), lat);
}

Coordinate fromLonLat(double lonDeg, double latDeg, double z, bool hasZ)
{
    Coordinate c(lonDeg, latDeg);
    if (hasZ) {
        c.z = z;
        c.hasZ = true;
    }
    return wgs84ToWebMercator(c);
}

Coordinate fromLonLat(const Coordinate& lonLat)
{
    return wgs84ToWebMercator(lonLat);
}

Coordinate toLonLat(const Coordinate& mercator)
{
    return webMercatorToWgs84(mercator);
}

Coordinate transform(const Coordinate& c, const QString& fromCode, const QString& toCode)
{
    return ProjectionRegistry::instance().transform(c, fromCode, toCode);
}

Extent transformExtent(const Extent& e, const QString& fromCode, const QString& toCode)
{
    return ProjectionRegistry::instance().transformExtent(e, fromCode, toCode);
}

Coordinate wgs84ToWorldMercator3395(const Coordinate& lonLat)
{
    // Ellipsoidal Mercator (EPSG:3395) using WGS84.
    const double lon = wrapLon(lonLat.x) * kDeg2Rad;
    const double lat = clampMercatorLat(lonLat.y) * kDeg2Rad;
    const double e = std::sqrt(kWgs84E2);
    const double sinLat = std::sin(lat);
    const double x = kWgs84A * lon;
    const double con = e * sinLat;
    const double ts = std::tan(kPi / 4.0 - lat / 2.0)
        / std::pow((1.0 - con) / (1.0 + con), e / 2.0);
    const double y = -kWgs84A * std::log(ts);
    if (lonLat.hasZ) {
        return Coordinate(x, y, lonLat.z);
    }
    return Coordinate(x, y);
}

Coordinate worldMercator3395ToWgs84(const Coordinate& xy)
{
    const double e = std::sqrt(kWgs84E2);
    const double lon = (xy.x / kWgs84A) * kRad2Deg;
    const double ts = std::exp(-xy.y / kWgs84A);
    double phi = kPi / 2.0 - 2.0 * std::atan(ts);
    for (int i = 0; i < 15; ++i) {
        const double con = e * std::sin(phi);
        const double dphi = kPi / 2.0 - 2.0 * std::atan(ts * std::pow((1.0 - con) / (1.0 + con), e / 2.0)) - phi;
        phi += dphi;
        if (std::abs(dphi) < 1e-12) {
            break;
        }
    }
    if (xy.hasZ) {
        return Coordinate(wrapLon(lon), phi * kRad2Deg, xy.z);
    }
    return Coordinate(wrapLon(lon), phi * kRad2Deg);
}

Coordinate wgs84ToUtm(const Coordinate& lonLat, int zone, bool north)
{
    // Transverse Mercator on WGS84 (simplified series).
    const double lon0 = ((zone - 1) * 6 - 180 + 3) * kDeg2Rad;
    const double lat = lonLat.y * kDeg2Rad;
    const double lon = wrapLon(lonLat.x) * kDeg2Rad;

    const double a = kWgs84A;
    const double e2 = kWgs84E2;
    const double ep2 = e2 / (1.0 - e2);
    const double n = kWgs84F / (2.0 - kWgs84F); // more precisely (a-b)/(a+b)
    const double n2 = n * n;
    const double n3 = n2 * n;
    const double n4 = n3 * n;
    const double n5 = n4 * n;

    const double A = a / (1.0 + n) * (1.0 + n2 / 4.0 + n4 / 64.0);

    const double cosLat = std::cos(lat);
    const double sinLat = std::sin(lat);
    const double tanLat = std::tan(lat);
    const double T = tanLat * tanLat;
    const double C = ep2 * cosLat * cosLat;
    const double N = a / std::sqrt(1.0 - e2 * sinLat * sinLat);
    const double ALon = (lon - lon0) * cosLat;

    // Meridional arc (Krüger series truncated).
    const double M = a * ((1.0 - e2 / 4.0 - 3.0 * e2 * e2 / 64.0 - 5.0 * e2 * e2 * e2 / 256.0) * lat
        - (3.0 * e2 / 8.0 + 3.0 * e2 * e2 / 32.0 + 45.0 * e2 * e2 * e2 / 1024.0) * std::sin(2.0 * lat)
        + (15.0 * e2 * e2 / 256.0 + 45.0 * e2 * e2 * e2 / 1024.0) * std::sin(4.0 * lat)
        - (35.0 * e2 * e2 * e2 / 3072.0) * std::sin(6.0 * lat));

    Q_UNUSED(A);
    Q_UNUSED(n3);
    Q_UNUSED(n5);

    const double ALon2 = ALon * ALon;
    const double ALon3 = ALon2 * ALon;
    const double ALon4 = ALon3 * ALon;
    const double ALon5 = ALon4 * ALon;
    const double ALon6 = ALon5 * ALon;

    constexpr double k0 = 0.9996;
    double easting = 500000.0 + k0 * N * (ALon + (1.0 - T + C) * ALon3 / 6.0
        + (5.0 - 18.0 * T + T * T + 72.0 * C - 58.0 * ep2) * ALon5 / 120.0);
    double northing = k0 * (M + N * tanLat * (ALon2 / 2.0 + (5.0 - T + 9.0 * C + 4.0 * C * C) * ALon4 / 24.0
        + (61.0 - 58.0 * T + T * T + 600.0 * C - 330.0 * ep2) * ALon6 / 720.0));

    if (!north) {
        northing += 10000000.0;
    }
    if (lonLat.hasZ) {
        return Coordinate(easting, northing, lonLat.z);
    }
    return Coordinate(easting, northing);
}

Coordinate utmToWgs84(const Coordinate& en, int zone, bool north)
{
    constexpr double k0 = 0.9996;
    const double a = kWgs84A;
    const double e2 = kWgs84E2;
    const double ep2 = e2 / (1.0 - e2);
    const double e1 = (1.0 - std::sqrt(1.0 - e2)) / (1.0 + std::sqrt(1.0 - e2));

    double x = en.x - 500000.0;
    double y = en.y;
    if (!north) {
        y -= 10000000.0;
    }

    const double M = y / k0;
    const double mu = M / (a * (1.0 - e2 / 4.0 - 3.0 * e2 * e2 / 64.0 - 5.0 * e2 * e2 * e2 / 256.0));

    const double phi1 = mu + (3.0 * e1 / 2.0 - 27.0 * e1 * e1 * e1 / 32.0) * std::sin(2.0 * mu)
        + (21.0 * e1 * e1 / 16.0 - 55.0 * e1 * e1 * e1 * e1 / 32.0) * std::sin(4.0 * mu)
        + (151.0 * e1 * e1 * e1 / 96.0) * std::sin(6.0 * mu)
        + (1097.0 * e1 * e1 * e1 * e1 / 512.0) * std::sin(8.0 * mu);

    const double sinPhi1 = std::sin(phi1);
    const double cosPhi1 = std::cos(phi1);
    const double tanPhi1 = std::tan(phi1);
    const double N1 = a / std::sqrt(1.0 - e2 * sinPhi1 * sinPhi1);
    const double T1 = tanPhi1 * tanPhi1;
    const double C1 = ep2 * cosPhi1 * cosPhi1;
    const double R1 = a * (1.0 - e2) / std::pow(1.0 - e2 * sinPhi1 * sinPhi1, 1.5);
    const double D = x / (N1 * k0);

    const double D2 = D * D;
    const double D3 = D2 * D;
    const double D4 = D3 * D;
    const double D5 = D4 * D;
    const double D6 = D5 * D;

    const double lat = phi1 - (N1 * tanPhi1 / R1) * (D2 / 2.0
        - (5.0 + 3.0 * T1 + 10.0 * C1 - 4.0 * C1 * C1 - 9.0 * ep2) * D4 / 24.0
        + (61.0 + 90.0 * T1 + 298.0 * C1 + 45.0 * T1 * T1 - 252.0 * ep2 - 3.0 * C1 * C1) * D6 / 720.0);

    const double lon0 = ((zone - 1) * 6 - 180 + 3) * kDeg2Rad;
    const double lon = lon0 + (D - (1.0 + 2.0 * T1 + C1) * D3 / 6.0
        + (5.0 - 2.0 * C1 + 28.0 * T1 - 3.0 * C1 * C1 + 8.0 * ep2 + 24.0 * T1 * T1) * D5 / 120.0) / cosPhi1;

    if (en.hasZ) {
        return Coordinate(wrapLon(lon * kRad2Deg), lat * kRad2Deg, en.z);
    }
    return Coordinate(wrapLon(lon * kRad2Deg), lat * kRad2Deg);
}

QString utmEpsgCode(int zone, bool north)
{
    const int code = (north ? 32600 : 32700) + zone;
    return QStringLiteral("EPSG:%1").arg(code);
}

bool parseUtmEpsg(const QString& code, int& zone, bool& north)
{
    QString c = code.trimmed().toUpper();
    if (c.startsWith(QStringLiteral("EPSG:"))) {
        c = c.mid(5);
    }
    bool ok = false;
    const int n = c.toInt(&ok);
    if (!ok) {
        return false;
    }
    if (n >= 32601 && n <= 32660) {
        north = true;
        zone = n - 32600;
        return true;
    }
    if (n >= 32701 && n <= 32760) {
        north = false;
        zone = n - 32700;
        return true;
    }
    return false;
}

// registerMetaTypes() is implemented in src/qt/QtCompat.cpp

} // namespace proj
} // namespace maplite
