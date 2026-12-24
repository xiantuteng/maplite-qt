#pragma once

#include "maplite/core/Map.h"
#include "maplite/core/Types.h"
#include "maplite/render/GlobeCamera.h"
#include "maplite/render/MapCamera.h"
#include "maplite/render/Tile3DRenderer.h"
#include "maplite/render/VectorGlRenderer.h"
#include "maplite/source/ModelAsset.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/TileSource.h"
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

    /** 一个可渲染的瓦片图层配置（由 MapWidget 按 Map 图层栈编译）。 */
    struct TileLayerConfig {
        QString id;
        source::TileSource* source = nullptr;
        double opacity = 1.0;
        double minZoom = 0.0;
        double maxZoom = 22.0;
        int zIndex = 0;
        QRectF viewportClip; // 归一化视口裁剪矩形（0..1），用于图层裁剪/卷帘
        Extent extentLimit;  // 地图范围限制
        TileGrid tileGrid;   // 自定义瓦片网格（可选）
        QString projectionCode; // 数据源投影（默认 EPSG:3857）
    };
    /** 设置参与渲染的瓦片图层栈（按 zIndex 稳定排序合成，后面的覆盖前面的）。 */
    void setTileLayers(const QVector<TileLayerConfig>& layers);
    const QVector<TileLayerConfig>& tileLayers() const { return tileLayers_; }
    /** 兼容旧接口：单底图源（等价于仅含一个瓦片图层的栈）。 */
    void setBaseMapSource(source::XYZTileSource* source);
    void setTerrainSource(std::shared_ptr<source::TerrainSource> terrain)
    {
        // MapWidget calls this every frame; only bump epoch when the source actually changes.
        if (terrain_ != terrain) {
            ++terrainSourceEpoch_;
            terrain_ = std::move(terrain);
            vectorGl_.setTerrainSource(terrain_);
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
            vectorGl_.setVerticalExaggeration(v);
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

    /**
     * 交互/动画期运动降级开关：关闭瓦片淡入、暂停屏幕空间注记收集、
     * 冻结贴地矢量网格重建、不再新建 2D 地形网格。恢复后自动补全质量。
     */
    void setMotionActive(bool active);
    bool motionActive() const { return motionActive_; }
    /** 指定图层最近一次渲染使用的瓦片层级（未渲染时为 -1），用于过滤过期瓦片。 */
    int layerTileZoom(const QString& layerId) const { return layerTileZooms_.value(layerId, -1); }
    /** 上一帧是否因上传预算而推迟了纹理上传（调用方据此续帧）。 */
    bool hasDeferredTileUploads() const { return deferredTileUploads_; }
    /** 离屏导出等一次性渲染可关闭绘制期上传预算，保证单帧内补齐缓存瓦片纹理。 */
    void setInlineUploadUnlimited(bool unlimited) { inlineUploadUnlimited_ = unlimited; }

    /** Replace or insert the cached GPU texture for a tile (must be called with GL context current). */
    void updateTileTexture(const TileCoord& coord, const QImage& image);
    /** 按图层 id 更新瓦片纹理（多瓦片图层栈使用）。 */
    void updateTileTexture(const QString& layerId, const TileCoord& coord, const QImage& image);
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
     * 2D 倾斜地形下启用 GPU 贴地矢量管线（C 方案）：线/面直接按地形高程建网并共享深度缓冲；
     * 点符号与注记仍由 MapWidget 以屏幕空间 billboard 叠加。
     */
    void setTerrainVectorGlEnabled(bool enabled) { vectorGl_.setEnabled(enabled); }
    bool terrainVectorGlEnabled() const { return vectorGl_.enabled(); }
    /** 上一帧是否已由 GL 贴地管线绘制线/面几何。 */
    bool vectorsDrawnToTerrain() const { return vectorGl_.drawnThisFrame(); }
    /** GPU 贴地矢量网格缓存数量。 */
    int cachedVectorGlMeshCount() const { return vectorGl_.cachedMeshCount(); }
    /** 清空 GPU 贴地矢量网格/纹理缓存（需在 GL 上下文当前时调用）。 */
    void clearVectorGlCaches() { vectorGl_.clearCaches(); }
    /** 3D Tiles renderer (layers, picking, GPU cache). */
    Tile3DRenderer& tile3DRenderer() { return tile3d_; }
    const Tile3DRenderer& tile3DRenderer() const { return tile3d_; }

    /** 每帧地形网格构建时间预算（毫秒，<=0 不限制）；用于避免缩放时集中重建卡顿。 */
    void setTerrainMeshBuildBudgetMs(double ms) { terrainMeshBuildBudgetMs_ = ms; }
    double terrainMeshBuildBudgetMs() const { return terrainMeshBuildBudgetMs_; }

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

    /** Last globe 3D camera projection/view-projection and a screen ray in globe scene coords. */
    QMatrix4x4 globeRenderViewProjection() const { return globeCamera_.viewProjection; }
    const GlobeCamera& globeCamera() const { return globeCamera_; }
    bool screenToGlobeRay(double sx, double sy, const QSize& viewport,
                          QVector3D& origin, QVector3D& direction) const;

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
    /** 运动期/淡入关闭时瓦片是否执行淡入动画。 */
    bool tileFadeEnabled() const { return tileFadeDurationMs_ > 0 && !motionActive_; }
    /** 立即结束所有进行中的瓦片淡入（释放 prevId 备份纹理）。 */
    void cancelTileFades();
    /** 共享占位网格纹理（懒加载，单张复用于所有未加载瓦片）。 */
    GpuTexture* ensurePlaceholderTexture();
    /** 绘制期临时内存瓦片上传预算：每帧少量、超预算推迟到下一帧。 */
    bool consumeInlineUploadBudget();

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
    void drawTiles2DForLayer(const Map& map, const MapCamera& camera);
    void drawGlobe3D(const Map& map, const MapCamera& camera);
    void drawGlobe3DForLayer(const Map& map, const MapCamera& camera);
    void drawTerrain3D(const Map& map, const MapCamera& camera);
    QString textureKeyFor(const TileCoord& coord, const QString& layerKey) const;
    void drawModels(const Map& map, const MapCamera& camera);
    void drawGpuPointLayers(const Map& map, const MapCamera& camera);
    void initCelestialCatalog();
    GpuMesh buildGlobeTileMesh(const TileCoord& coord, int segments, bool applyTerrain = true) const;
    GpuMesh buildPolarCapMesh(bool north, int lonSegs) const;
    GpuMesh buildAtmosphereMesh(int lonSegs, int latSegs, float radius) const;
    void trimGpuCaches();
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
    GLuint progGpuPoints_ = 0;
    GLuint gpuPointVao_ = 0;
    GLuint gpuPointVbo_ = 0;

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

    QVector<TileLayerConfig> tileLayers_;
    source::TileSource* activeSource_ = nullptr;
    QString activeLayerKey_;
    double activeLayerOpacity_ = 1.0;
    TileGrid activeLayerGrid_;
    QString activeLayerProjection_;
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
    bool motionActive_ = false;
    QHash<QString, int> layerTileZooms_;
    QHash<QString, int> motionBaseZooms_;
    bool deferredTileUploads_ = false;
    bool inlineUploadUnlimited_ = false;
    int inlineUploadsThisFrame_ = 0;
    QElapsedTimer inlineUploadBudgetTimer_;
    GpuTexture placeholderTexture_;
    bool anisotropySupported_ = false;
    GLfloat maxAnisotropy_ = 0.0f;
    QVector<ScreenLabel> screenLabels_;

    QHash<QString, GpuTexture> textureCache_;
    QHash<QString, GpuTexture> terrainOverlayCache_;
    VectorGlRenderer vectorGl_;
    Tile3DRenderer tile3d_;
    GlobeCamera globeCamera_;
    QMatrix4x4 lastGlobeRenderVP_;
    Vec3d lastGlobeEyeScene_;
    double lastGlobeAltitude_ = 0.0;
    double terrainMeshBuildBudgetMs_ = 4.0;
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
