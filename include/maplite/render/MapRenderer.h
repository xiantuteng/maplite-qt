#pragma once

#include "maplite/core/Map.h"
#include "maplite/core/Types.h"
#include "maplite/render/MapCamera.h"
#include "maplite/source/ModelAsset.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QElapsedTimer>
#include <QHash>
#include <QOpenGLFunctions_3_3_Core>
#include <QPointF>
#include <QString>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace maplite {
namespace render {

/**
 * Unified OpenGL 3.3 Core renderer: sky / terrain_tile / vector / model3d.
 * Uses RTE (camera-relative) float coordinates with View::center as origin.
 */
class MapRenderer {
public:
    MapRenderer() = default;
    ~MapRenderer();

    MapRenderer(const MapRenderer&) = delete;
    MapRenderer& operator=(const MapRenderer&) = delete;

    bool initialize(QOpenGLFunctions_3_3_Core* gl);
    void release();
    bool isReady() const { return ready_; }

    void setBaseMapSource(source::XYZTileSource* source) { baseMap_ = source; }
    void setTerrainSource(std::shared_ptr<source::TerrainSource> terrain)
    {
        // MapWidget calls this every frame; only bump epoch when the source actually changes.
        if (terrain_ != terrain) {
            ++terrainSourceEpoch_;
            terrain_ = std::move(terrain);
        }
    }
    void setVerticalExaggeration(double v)
    {
        if (!std::isfinite(v)) {
            return;
        }
        if (v != verticalExaggeration_) {
            verticalExaggeration_ = v;
            ++verticalExaggerationEpoch_;
        }
    }
    void setTerrainRenderMode(TerrainRenderMode mode) { terrainMode_ = mode; }

    /** When enabled, use cached ancestor/child tiles as previews while target zoom tiles load. */
    void setTilePreviewEnabled(bool enabled) { tilePreviewEnabled_ = enabled; }
    bool tilePreviewEnabled() const { return tilePreviewEnabled_; }

    /** Fade-in duration in milliseconds when a loaded tile replaces a placeholder/preview. */
    void setTileFadeDurationMs(int ms) { tileFadeDurationMs_ = ms; }
    int tileFadeDurationMs() const { return tileFadeDurationMs_; }
    bool hasActiveTileFades() const { return activeTileFades_; }

    /** Replace or insert the cached GPU texture for a tile (must be called with GL context current). */
    void updateTileTexture(const TileCoord& coord, const QImage& image);
    /** Remove all cached base map tile textures (must be called with GL context current). */
    void clearTileTextures();

    /** 内容像素比（dpr × 用户显示倍率），用于点/线宽度与程序化瓦片分辨率。 */
    void setPixelRatio(double ratio) { pixelRatio_ = std::clamp(ratio, 1.0, 4.0); }
    double pixelRatio() const { return pixelRatio_; }
    /** 用户文字倍率，用于程序化占位瓦片文字。 */
    void setLabelScale(double scale) { labelScale_ = std::clamp(scale, 1.0, 3.0); }
    double labelScale() const { return labelScale_; }
    /**
     * 栅格底图缩放偏移（单位：瓦片层级）。
     * 正值表示请求更低层级并放大显示，使烘焙在瓦片中的文字更大。
     */
    void setTileZoomBias(double bias) { tileZoomBias_ = std::clamp(bias, 0.0, 4.0); }
    double tileZoomBias() const { return tileZoomBias_; }

    /**
     * 2D 倾斜地形下将矢量图层栅格化为瓦片纹理并贴地采样（D 方案）。
     * 启用时 GL 渲染器直接在地形网格上绘制矢量；MapWidget 仅保留屏幕空间橡皮筋草图。
     */
    void setTerrainVectorOverlayEnabled(bool enabled) { terrainVectorOverlayEnabled_ = enabled; }
    bool terrainVectorOverlayEnabled() const { return terrainVectorOverlayEnabled_; }
    /** 上一帧是否已由 GL 贴地管线绘制矢量图层。 */
    bool vectorsDrawnToTerrain() const { return vectorsDrawnToTerrain_; }
    /** 贴地矢量叠加瓦片纹理缓存数量。 */
    int cachedVectorOverlayTextureCount() const { return vectorOverlayTextureCache_.size(); }
    /** 清空贴地矢量叠加瓦片纹理缓存（需在 GL 上下文当前时调用）。 */
    void clearVectorOverlayTextures();

    /** 屏幕空间文字标签（由 MVT 瓦片解析得到，渲染后由 MapWidget 用 QPainter 绘制）。 */
    struct ScreenLabel {
        QPointF pos;
        QString text;
        int zoom = 0;
        double priority = 0.0;
        double fontSize = 13.0;
        int fontWeight = 500;
        QColor textColor = QColor(26, 36, 52);
        QColor haloColor = QColor(255, 255, 255, 245);
        double haloWidth = 1.5;
        int layerOrder = 0;
        double sortKey = 0.0;
        bool hasCustomStyle = false;
    };
    void setScreenLabelsEnabled(bool enabled) { screenLabelsEnabled_ = enabled; }
    bool screenLabelsEnabled() const { return screenLabelsEnabled_; }
    QVector<ScreenLabel> takeScreenLabels();

    /** Bounds for GPU caches (LRU; tiles/meshes used in the current frame are never evicted). */
    void setTileTextureCacheCapacity(int tiles) { tileTextureCacheCapacity_ = std::max(1, tiles); }
    int tileTextureCacheCapacity() const { return tileTextureCacheCapacity_; }
    int cachedTileTextureCount() const { return textureCache_.size(); }
    void setGlobeMeshCacheCapacity(int meshes) { globeMeshCacheCapacity_ = std::max(1, meshes); }
    int globeMeshCacheCapacity() const { return globeMeshCacheCapacity_; }
    int cachedGlobeMeshCount() const { return globeMeshCache_.size(); }
    void setTerrainMeshCacheCapacity(int meshes) { terrainMeshCacheCapacity_ = std::max(1, meshes); }
    int terrainMeshCacheCapacity() const { return terrainMeshCacheCapacity_; }
    int cachedTerrainMeshCount() const { return terrainMeshCache_.size(); }

    void clearModels();
    void addModel(const source::ModelInstance& instance, std::shared_ptr<source::ModelAsset> asset);

    void render(const Map& map, const MapCamera& camera);

    /** Deep-space starfield & real galaxy catalog in 3D globe mode. */
    void setStarFieldEnabled(bool enabled) { starFieldEnabled_ = enabled; }
    bool starFieldEnabled() const { return starFieldEnabled_; }
    void setStarFieldInteractive(bool enabled) { starFieldInteractive_ = enabled; }
    bool starFieldInteractive() const { return starFieldInteractive_; }
    void setHoveredCelestialId(const QString& id) { hoveredCelestialId_ = id; }
    QString hoveredCelestialId() const { return hoveredCelestialId_; }
    QString pickCelestialObject(double sx, double sy, const QSize& viewport,
                                QString* outName = nullptr, QString* outInfo = nullptr) const;

    /** Ray-AABB pick against loaded model instances (local RTE space). */
    QString pickModel(const Ray& ray) const;

private:
    struct GpuTexture {
        GLuint id = 0;
        GLuint prevId = 0;
        int w = 0;
        int h = 0;
        bool isPlaceholder = false;
        bool fading = false;
        qint64 fadeStartMs = 0;
        quint64 lastUsed = 0;
    };
    struct GpuMesh {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        int indexCount = 0;
    };
    struct CachedMesh {
        GpuMesh mesh;
        quint64 lastUsed = 0;
    };
    struct ModelGpu {
        source::ModelInstance instance;
        std::shared_ptr<source::ModelAsset> asset;
        QVector<GpuMesh> meshes;
        source::AABB worldBounds; // local RTE AABB (updated each frame origin)
    };

    bool compileProgram(const char* vs, const char* fs, GLuint& outProgram);
    GpuTexture uploadTexture(const QImage& image);
    void destroyTexture(GpuTexture& tex);
    void destroyMesh(GpuMesh& mesh);

    struct CelestialObject {
        QString id;
        QString name;
        QString type;
        QString constellation;
        QString distance;
        double raHours = 0.0;
        double decDeg = 0.0;
        float magnitude = 5.0f;
        QVector3D position;
        QVector3D color;
        float pointSize = 10.f;
    };

    void drawSky(const MapCamera& camera, bool spaceBackdrop = false, double pitchDeg = 0.0);
    void drawStarField(const QMatrix4x4& vp);
    void drawTiles2D(const Map& map, const MapCamera& camera);
    void drawGlobe3D(const Map& map, const MapCamera& camera);
    void drawTerrain3D(const Map& map, const MapCamera& camera);
    void drawModels(const Map& map, const MapCamera& camera);
    void initCelestialCatalog();
    GpuMesh buildGlobeTileMesh(const TileCoord& coord, int segments, bool applyTerrain = true) const;
    GpuMesh buildPolarCapMesh(bool north, int lonSegs) const;
    GpuMesh buildAtmosphereMesh(int lonSegs, int latSegs, float radius) const;
    void trimGpuCaches();
    uint64_t computeVectorOverlaySignature(const Map& map) const;
    GLuint acquireVectorOverlayTexture(const Map& map, const TileCoord& tc,
                                       const Extent& canonicalTileExtent,
                                       double styleResolution);

    Extent visibleExtent(const Map& map, const MapCamera& camera) const;
    int visibleZoom(const Map& map) const;
    int tilePixelSize() const;
    void collectTileLabels2D(const TileCoord& tc, const Extent& te, const QMatrix4x4& mvp,
                             const QSize& vp, const Coordinate& origin, double priority,
                             const QString& dstProjection = QStringLiteral("EPSG:3857"));
    void collectTileLabels3D(const TileCoord& tc, const Extent& te, const QMatrix4x4& mvp,
                             const QSize& vp, const QVector3D& eye, double priority);

    QOpenGLFunctions_3_3_Core* gl_ = nullptr;
    bool ready_ = false;

    GLuint progSky_ = 0;
    GLuint progTerrain_ = 0;
    GLuint progGlobe_ = 0;
    GLuint progAtmo_ = 0;
    GLuint progStars_ = 0;
    GLuint progModel_ = 0;

    GLuint quadVao_ = 0;
    GLuint quadVbo_ = 0;
    GLuint skyVao_ = 0;
    GLuint skyVbo_ = 0;
    GLuint starVao_ = 0;
    GLuint starVbo_ = 0;
    int starVertexCount_ = 0;
    GLuint galaxyVao_ = 0;
    GLuint galaxyVbo_ = 0;
    GpuMesh atmosphereMesh_;
    GpuMesh northCapMesh_;
    GpuMesh southCapMesh_;
    QHash<QString, CachedMesh> globeMeshCache_;
    QVector<CelestialObject> celestialObjects_;
    bool starFieldEnabled_ = true;
    bool starFieldInteractive_ = false;
    QString hoveredCelestialId_;
    QMatrix4x4 lastGlobeVP_;
    QVector3D lastGlobeEye_;
    bool hasLastGlobeVP_ = false;

    source::XYZTileSource* baseMap_ = nullptr;
    std::shared_ptr<source::TerrainSource> terrain_;
    uint64_t terrainSourceEpoch_ = 1;
    double verticalExaggeration_ = 1.5;
    uint64_t verticalExaggerationEpoch_ = 1;
    TerrainRenderMode terrainMode_ = TerrainRenderMode::ImageryDrape;
    bool tilePreviewEnabled_ = true;
    int tileFadeDurationMs_ = 250;
    bool activeTileFades_ = false;
    QElapsedTimer fadeTimer_;
    double pixelRatio_ = 1.0;
    double labelScale_ = 1.0;
    double tileZoomBias_ = 0.0;
    bool screenLabelsEnabled_ = true;
    bool anisotropySupported_ = false;
    QVector<ScreenLabel> screenLabels_;

    QHash<QString, GpuTexture> textureCache_;
    QHash<QString, GpuTexture> terrainOverlayCache_;
    QHash<QString, GpuTexture> vectorOverlayTextureCache_;
    uint64_t vectorOverlaySignature_ = 0;
    bool vectorOverlaySignatureValid_ = false;
    bool terrainVectorOverlayEnabled_ = true;
    bool vectorsDrawnToTerrain_ = false;
    int vectorOverlayTextureCacheCapacity_ = 128;
    QHash<QString, CachedMesh> terrainMeshCache_;
    QHash<QString, CachedMesh> terrain2DMeshCache_;
    QVector<ModelGpu> models_;
    quint64 useClock_ = 0;
    quint64 frameStartClock_ = 0;
    int tileTextureCacheCapacity_ = 256;
    int globeMeshCacheCapacity_ = 128;
    int terrainMeshCacheCapacity_ = 64;
    int terrain2DMeshCacheCapacity_ = 256;
};

} // namespace render
} // namespace maplite
