#include "qtopenlayers/source/ProceduralTileGenerator.h"

#include <QPainter>

namespace ol {
namespace source {

QImage ProceduralTileGenerator::generate(const TileCoord& coord, int tileSize)
{
    QImage image(tileSize, tileSize, QImage::Format_RGBA8888);
    // Soft ocean-like background varying by tile.
    const int tone = 160 + ((coord.x * 17 + coord.y * 31 + coord.z * 13) & 31);
    image.fill(QColor(tone - 40, tone - 10, tone + 20));

    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(QColor(255, 255, 255, 60), 1));
    const int step = tileSize / 8;
    for (int i = 0; i <= tileSize; i += step) {
        p.drawLine(i, 0, i, tileSize);
        p.drawLine(0, i, tileSize, i);
    }
    p.setPen(QColor(30, 40, 60, 200));
    p.drawRect(0, 0, tileSize - 1, tileSize - 1);
    p.drawText(QRect(0, 0, tileSize, tileSize), Qt::AlignCenter,
               QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y));
    p.end();
    return image;
}

} // namespace source
} // namespace ol
