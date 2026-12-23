#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/core/TileGrid.h"

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cmath>
#include <functional>
#include <memory>

namespace maplite {
namespace proj {

constexpr double kPi = 3.14159265358979323846;
/** WGS84 semi-major axis (m). */
constexpr double kEarthRadius = 6378137.0;
/** Web Mercator half-world extent. */
constexpr double kHalfWorld3857 = kEarthRadius * kPi;
/** Max latitude representable in Web Mercator (~85.05112878°). */
constexpr double kMaxMercatorLat = 85.05112877980659;
/** Initial resolution at zoom 0 for 256px Web Mercator tiles (m/px). */
constexpr double kInitialResolution3857 = 2.0 * kPi * kEarthRadius / 256.0;

using TransformFn = std::function<Coordinate(const Coordinate&)>;

class Projection {
public:
    Projection() = default;
    Projection(QString code,
               Extent extent,
               QString units,
               bool canWrapX,
               TileGrid tileGrid = TileGrid());

    const QString& code() const { return code_; }
    const Extent& extent() const { return extent_; }
    const QString& units() const { return units_; }
    bool canWrapX() const { return canWrapX_; }
    const TileGrid& tileGrid() const { return tileGrid_; }
    bool isValid() const { return !code_.isEmpty(); }

private:
    QString code_;
    Extent extent_;
    QString units_;
    bool canWrapX_ = false;
    TileGrid tileGrid_;
};

class ProjectionRegistry {
public:
    static ProjectionRegistry& instance();

    void ensureBuiltIns();

    bool has(const QString& code) const;
    Projection get(const QString& code) const;

    /** Register or replace a projection definition. */
    void registerProjection(const Projection& projection);

    /**
     * Register a transform pair between two projections.
     * Codes are normalized (case-insensitive EPSG:nnnn).
     */
    void addTransform(const QString& fromCode,
                      const QString& toCode,
                      TransformFn forward,
                      TransformFn inverse);

    Coordinate transform(const Coordinate& c,
                         const QString& fromCode,
                         const QString& toCode) const;

    Extent transformExtent(const Extent& e,
                           const QString& fromCode,
                           const QString& toCode,
                           int samplesPerEdge = 16) const;

    QStringList codes() const;

private:
    ProjectionRegistry();
    QString normalize(const QString& code) const;
    TransformFn findTransform(const QString& fromCode, const QString& toCode) const;
    void registerBuiltIns();

    QHash<QString, Projection> projections_;
    QHash<QString, TransformFn> transforms_; // key: "FROM>TO"
    bool builtInsReady_ = false;
};

// Convenience free functions -------------------------------------------------

Coordinate fromLonLat(double lonDeg, double latDeg, double z = 0.0, bool hasZ = false);
Coordinate fromLonLat(const Coordinate& lonLat);
Coordinate toLonLat(const Coordinate& mercator);

Coordinate transform(const Coordinate& c, const QString& fromCode, const QString& toCode);
Extent transformExtent(const Extent& e, const QString& fromCode, const QString& toCode);

/** Clamp latitude to Web Mercator valid range. */
double clampMercatorLat(double latDeg);

/**
 * Mercator scale factor at latitude (true meters / mercator meters on ground).
 * Equals cos(lat) for spherical Mercator.
 */
double mercatorScaleAtLat(double latDeg);

/** Built-in forward/inverse helpers used by registry and tests. */
Coordinate wgs84ToWebMercator(const Coordinate& lonLat);
Coordinate webMercatorToWgs84(const Coordinate& mercator);
Coordinate wgs84ToWorldMercator3395(const Coordinate& lonLat);
Coordinate worldMercator3395ToWgs84(const Coordinate& xy);
Coordinate wgs84ToUtm(const Coordinate& lonLat, int zone, bool north);
Coordinate utmToWgs84(const Coordinate& en, int zone, bool north);

QString utmEpsgCode(int zone, bool north);
bool parseUtmEpsg(const QString& code, int& zone, bool& north);

/** 内置世界投影：Equal Earth（EPSG:8857）与 Mollweide（ESRI:54009）。 */
QString equalEarthEpsgCode();
QString mollweideCode();
/** 从 proj4 字符串注册自定义投影（支持 +proj=eqearth|moll|merc|longlat、+R）。 */
bool registerProjectionFromProj4(const QString& code, const QString& proj4, QString* error = nullptr);

void registerMetaTypes();

} // namespace proj
} // namespace maplite
