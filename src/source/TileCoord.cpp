#include "maplite/source/TileCoord.h"

#include <cmath>
#include <cstdlib>

namespace maplite {
namespace source {

QString expandTileUrl(const QString& templateUrl,
                      const TileCoord& coord,
                      const QStringList& subdomains)
{
    QString url = templateUrl;
    url.replace(QStringLiteral("{z}"), QString::number(coord.z));
    url.replace(QStringLiteral("{x}"), QString::number(coord.x));
    url.replace(QStringLiteral("{y}"), QString::number(coord.y));

    const int flippedY = static_cast<int>((1 << coord.z) - 1 - coord.y);
    url.replace(QStringLiteral("{-y}"), QString::number(flippedY));

    if (!subdomains.isEmpty() && url.contains(QStringLiteral("{s}"))) {
        const QString s = subdomains.at(std::abs(coord.x + coord.y) % subdomains.size());
        url.replace(QStringLiteral("{s}"), s);
    }
    return url;
}

ParentTileFallback parentFallback(const TileCoord& child, int levelsUp)
{
    ParentTileFallback out;
    const int levels = std::max(1, levelsUp);
    out.parent.z = std::max(0, child.z - levels);
    const int shift = child.z - out.parent.z;
    out.parent.x = child.x >> shift;
    out.parent.y = child.y >> shift;

    const int size = 1 << shift;
    const int localX = child.x - (out.parent.x << shift);
    const int localY = child.y - (out.parent.y << shift);
    out.uScale = 1.0f / static_cast<float>(size);
    out.vScale = 1.0f / static_cast<float>(size);
    out.uOffset = static_cast<float>(localX) * out.uScale;
    out.vOffset = static_cast<float>(localY) * out.vScale;
    return out;
}

} // namespace source
} // namespace maplite
