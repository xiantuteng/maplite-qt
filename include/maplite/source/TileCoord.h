#pragma once

#include "maplite/core/Types.h"

#include <QString>
#include <QStringList>

namespace maplite {
namespace source {

/** Expand XYZ/TMS URL templates: {z} {x} {y} {-y} {s}. */
QString expandTileUrl(const QString& templateUrl,
                      const TileCoord& coord,
                      const QStringList& subdomains = {QStringLiteral("a"), QStringLiteral("b"),
                                                       QStringLiteral("c")});

/** Parent tile and UV transform for fallback rendering. */
struct ParentTileFallback {
    TileCoord parent;
    /** uOffset, vOffset, uScale, vScale in [0,1] child space within parent. */
    float uOffset = 0.f;
    float vOffset = 0.f;
    float uScale = 1.f;
    float vScale = 1.f;
};

ParentTileFallback parentFallback(const TileCoord& child, int levelsUp = 1);

} // namespace source
} // namespace maplite
