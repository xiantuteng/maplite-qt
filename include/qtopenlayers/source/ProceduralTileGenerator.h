#pragma once

#include "qtopenlayers/core/Types.h"

#include <QImage>

namespace ol {
namespace source {

class ProceduralTileGenerator {
public:
    /** Generate a 256×256 offline fallback tile with grid + watermark. */
    static QImage generate(const TileCoord& coord, int tileSize = 256);
};

} // namespace source
} // namespace ol
