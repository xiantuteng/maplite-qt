#pragma once

#include "maplite/core/Types.h"

#include <QImage>

namespace maplite {
namespace source {

class ProceduralTileGenerator {
public:
    /**
     * 生成离线兜底占位瓦片（网格 + 水印）。
     * tileSize 为物理像素尺寸（高分屏可传入 512/1024），
     * labelScale 用于进一步放大水印文字（对应界面“显示倍率”）。
     */
    static QImage generate(const TileCoord& coord, int tileSize = 256, double labelScale = 1.0);
    /**
     * 生成无文字的通用占位网格纹理（单张共享，供所有未加载瓦片复用，
     * 避免在渲染线程逐瓦片光栅化占位图）。
     */
    static QImage generateGrid(int tileSize = 256);
};

} // namespace source
} // namespace maplite
