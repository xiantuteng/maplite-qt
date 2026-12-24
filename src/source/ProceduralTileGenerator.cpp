#include "maplite/source/ProceduralTileGenerator.h"

#include <QFont>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {

QImage ProceduralTileGenerator::generate(const TileCoord& coord, int tileSize, double labelScale)
{
    tileSize = std::max(32, tileSize);
    const double pixelScale = static_cast<double>(tileSize) / 256.0;
    const double textScale = std::max(1.0, labelScale);

    QImage image(tileSize, tileSize, QImage::Format_RGBA8888);
    // Soft ocean-like background varying by tile.
    const int tone = 160 + ((coord.x * 17 + coord.y * 31 + coord.z * 13) & 31);
    image.fill(QColor(tone - 40, tone - 10, tone + 20));

    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing, false);
    // 网格与边框线宽随物理像素密度同步放大，避免高分屏下过细。
    const double lineWidth = std::max(1.0, pixelScale);
    p.setPen(QPen(QColor(255, 255, 255, 60), lineWidth));
    const int step = std::max(1, tileSize / 8);
    for (int i = 0; i <= tileSize; i += step) {
        p.drawLine(i, 0, i, tileSize);
        p.drawLine(0, i, tileSize, i);
    }
    p.setPen(QPen(QColor(30, 40, 60, 200), lineWidth));
    p.drawRect(0, 0, tileSize - 1, tileSize - 1);

    // 水印字号 = 基础逻辑字号 × 物理像素比 × 用户显示倍率。
    QFont f = p.font();
    const int fontPixels = std::max(
        8, static_cast<int>(std::lround(14.0 * pixelScale * textScale)));
    f.setPixelSize(fontPixels);
    p.setFont(f);
    p.setPen(QColor(30, 40, 60, 200));
    p.drawText(QRect(0, 0, tileSize, tileSize), Qt::AlignCenter,
               QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y));
    p.end();
    return image;
}

QImage ProceduralTileGenerator::generateGrid(int tileSize)
{
    tileSize = std::max(32, tileSize);
    const double pixelScale = static_cast<double>(tileSize) / 256.0;
    QImage image(tileSize, tileSize, QImage::Format_RGBA8888);
    image.fill(QColor(132, 150, 170));

    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing, false);
    const double lineWidth = std::max(1.0, pixelScale);
    p.setPen(QPen(QColor(255, 255, 255, 60), lineWidth));
    const int step = std::max(1, tileSize / 8);
    for (int i = 0; i <= tileSize; i += step) {
        p.drawLine(i, 0, i, tileSize);
        p.drawLine(0, i, tileSize, i);
    }
    p.setPen(QPen(QColor(30, 40, 60, 160), lineWidth));
    p.drawRect(0, 0, tileSize - 1, tileSize - 1);
    p.end();
    return image;
}

} // namespace source
} // namespace maplite
