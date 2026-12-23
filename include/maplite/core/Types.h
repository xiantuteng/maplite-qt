#pragma once

#include <QtGlobal>
#include <QMetaType>
#include <QString>

namespace maplite {

enum class ViewMode {
    Mode2D = 0,
    Mode3D = 1
};

enum class GeometryType {
    Unknown = 0,
    Point,
    LineString,
    Polygon,
    MultiPoint,
    MultiLineString,
    MultiPolygon,
    GeometryCollection,
    Circle
};

enum class LayerType {
    Unknown = 0,
    Tile = 1,
    Vector = 2,
    VectorTile = 3,
    Terrain = 4,
    Model3D = 5,
    LayerGroup = 6,
    Tile3D = 7,
    Heatmap = 8,
    WindField = 9,
    GpuPoint = 10
};

enum class TerrainRenderMode {
    ImageryDrape = 0,
    Hypsometric = 1,
    Hillshade = 2
};

struct TileCoord {
    int z = 0;
    int x = 0;
    int y = 0;

    bool operator==(const TileCoord& o) const noexcept
    {
        return z == o.z && x == o.x && y == o.y;
    }
    bool operator!=(const TileCoord& o) const noexcept { return !(*this == o); }
};

inline uint qHash(const TileCoord& c, uint seed = 0)
{
    return ::qHash(static_cast<quint64>(c.z) << 48
                       | (static_cast<quint64>(static_cast<quint32>(c.x)) << 24)
                       | static_cast<quint64>(static_cast<quint32>(c.y) & 0xFFFFFF),
                   seed);
}

inline QString viewModeToString(ViewMode mode)
{
    return mode == ViewMode::Mode3D ? QStringLiteral("3D") : QStringLiteral("2D");
}

inline QString layerTypeToString(LayerType type)
{
    switch (type) {
    case LayerType::Tile: return QStringLiteral("Tile");
    case LayerType::Vector: return QStringLiteral("Vector");
    case LayerType::VectorTile: return QStringLiteral("VectorTile");
    case LayerType::Terrain: return QStringLiteral("Terrain");
    case LayerType::Model3D: return QStringLiteral("Model3D");
    case LayerType::LayerGroup: return QStringLiteral("LayerGroup");
    case LayerType::Tile3D: return QStringLiteral("Tile3D");
    case LayerType::Heatmap: return QStringLiteral("Heatmap");
    case LayerType::WindField: return QStringLiteral("WindField");
    case LayerType::GpuPoint: return QStringLiteral("GpuPoint");
    case LayerType::Unknown: break;
    }
    return QStringLiteral("Unknown");
}

} // namespace maplite

Q_DECLARE_METATYPE(maplite::ViewMode)
Q_DECLARE_METATYPE(maplite::GeometryType)
Q_DECLARE_METATYPE(maplite::LayerType)
Q_DECLARE_METATYPE(maplite::TerrainRenderMode)
Q_DECLARE_METATYPE(maplite::TileCoord)
