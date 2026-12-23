#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Mat4d.h"
#include "maplite/source/Tiles3D/Tile3DTraversal.h"
#include "maplite/source/Tiles3D/TileContent.h"

#include <QHash>
#include <QImage>
#include <QMatrix4x4>
#include <QOpenGLFunctions_3_3_Core>
#include <QPointF>
#include <QSet>
#include <QSharedPointer>
#include <QString>
#include <QVector>

namespace maplite {

class Map;
namespace render {
class MapCamera;
}
namespace source {
class Tile3DSource;
} // namespace source

namespace render {

struct Tile3DLayerConfig {
    QString layerId;
    source::Tile3DSource* source = nullptr;
    bool visible = true;
    double opacity = 1.0;
    source::Tile3DPlacement placement;
    bool polygonOffset = true;
    float pointSize = 2.0f;
    int maxScreenSpaceError = 16;
    int maxVisibleTiles = 512;
    int memoryBudgetMB = 256;
};

struct Tile3DPickResult {
    bool hit = false;
    QString layerId;
    QString tileId;
    double lon = 0.0;
    double lat = 0.0;
    double elev = 0.0;
    double distance = 1e30;
};

class Tile3DRenderer {
public:
    Tile3DRenderer() = default;
    ~Tile3DRenderer() = default;

    bool initialize(QOpenGLFunctions_3_3_Core* gl);
    void release();
    bool isReady() const { return ready_; }

    void setLayers(const QVector<Tile3DLayerConfig>& configs);

    /** Draw local-ENU placed 3D Tiles in the 2D tilted scene. */
    void draw2D(const Map& map, const MapCamera& camera);

    /** Draw 3D Tiles in the globe (3D) scene with camera-relative matrices. */
    void drawGlobe(const Map& map,
                   const QMatrix4x4& globeViewProjection,
                   const Vec3d& globeEyeScene,
                   double globeAltitudeScene,
                   double sceneToMeters);

    bool pick2D(const Map& map, const MapCamera& camera, const QPointF& pixel,
                Tile3DPickResult& out) const;
    bool pickGlobe(const QMatrix4x4& globeViewProjection, const QVector3D& rayOrigin,
                   const QVector3D& rayDir, const QPointF& pixel,
                   Tile3DPickResult& out) const;

    bool hasPendingUploads() const { return pendingUploads_; }
    int visibleTileCount() const { return lastVisibleCount_; }
    int cachedGpuEntryCount() const { return gpu_.size(); }
    size_t cachedGpuBytes() const { return gpuBytes_; }
    void clearCaches();

private:
    struct PrimitiveGpu {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        int indexCount = 0;
        GLuint texture = 0;
        source::Tile3DMaterial material;
        source::AABB bounds;
    };
    struct GpuEntry {
        QSharedPointer<const source::Tile3DContent> content;
        QVector<PrimitiveGpu> primitives;
        GLuint instanceVbo = 0;
        int instanceCount = 0;
        GLuint pointVao = 0;
        GLuint pointVbo = 0;
        int pointCount = 0;
        qint64 lastUsed = 0;
        size_t gpuBytes = 0;
    };
    struct PickItem {
        QString layerId;
        QString tileId;
        QSharedPointer<source::Tile3DNode> node;
        QSharedPointer<const source::Tile3DContent> content;
        Mat4d baseToLocal; // anchor offset * placement * node.worldEcef
        source::Tile3DPlacement placement;
    };
    struct BlendItem {
        QString key;
        QString layerId;
        QString tileId;
        int primIndex = 0;
        Mat4d model;
        double distance = 0.0;
        double opacity = 1.0;
        int instanceIndex = -1;
        bool placeholder = false;
    };
    struct LayerState {
        Tile3DLayerConfig config;
        QSharedPointer<const source::Tileset> lastTileset;
        uint64_t lastPlacementKey = 0;
    };
    struct Uniforms {
        GLint uMVP = -1;
        GLint uModel = -1;
        GLint uVP = -1;
        GLint uBaseColor = -1;
        GLint uOpacity = -1;
        GLint uHasTexture = -1;
        GLint uUnlit = -1;
        GLint uAlphaMode = -1;
        GLint uAlphaCutoff = -1;
        GLint uLightDir = -1;
        GLint uAmbient = -1;
        GLint uTex = -1;
        GLint uUvOffset = -1;
        GLint uUvScale = -1;
        GLint uPointSize = -1;
    };

    bool compilePrograms();
    bool ensureGpuEntry(const QString& key, const source::Tile3DSource* source,
                        const QString& tileId, const QSharedPointer<const source::Tile3DContent>& content);
    void destroyEntry(GpuEntry& entry);
    void destroyPrimitive(PrimitiveGpu& prim);
    void trimGpuCache(const QSet<QString>& visibleKeys, size_t budgetBytes);
    GLuint uploadTexture(const QImage& image);
    Mat4d tileBaseMatrix(const source::Tile3DNode& node, const source::Tile3DPlacement& p,
                         const Coordinate& viewCenter) const;
    QMatrix4x4 toQMatrix(const Mat4d& m) const;
    void setMaterialUniforms(const Uniforms& u, const PrimitiveGpu& prim, double opacity);
    void drawPrimitiveOpaque(const GpuEntry& entry, int primIndex, const QMatrix4x4& model,
                             const QMatrix4x4& mvp, double opacity, bool instanced);
    void drawPrimitiveBlend(const GpuEntry& entry, const BlendItem& item);
    void drawPoints(const GpuEntry& entry, const QMatrix4x4& model, const QMatrix4x4& mvp,
                    double opacity, float pointSize);
    bool buildViewState(const Map& map, const MapCamera& camera,
                        const source::Tile3DPlacement& placement, source::Tile3DViewState& out) const;
    void drawLayer(const Tile3DLayerConfig& cfg, const source::Tile3DViewState& view,
                   const QMatrix4x4& vp, const Coordinate& viewCenter,
                   const Map& map, QVector<BlendItem>& blends, QSet<QString>& visibleKeys);
    bool pickInternal(const QVector3D& rayOrigin, const QVector3D& rayDir,
                      const QPointF& pixel, const QMatrix4x4& vp,
                      Tile3DPickResult& out) const;
    bool rayTriangle(const QVector3D& origin, const QVector3D& dir,
                     const QVector3D& v0, const QVector3D& v1, const QVector3D& v2,
                     float& outT) const;

    QOpenGLFunctions_3_3_Core* gl_ = nullptr;
    bool ready_ = false;
    GLuint progMesh_ = 0;
    GLuint progInstanced_ = 0;
    GLuint progPoints_ = 0;
    GLuint whiteTexture_ = 0;
    Uniforms meshU_;
    Uniforms instU_;
    Uniforms pointsU_;
    QHash<QString, LayerState> layers_;
    QHash<QString, GpuEntry> gpu_;
    QVector<PickItem> pickItems_;
    size_t gpuBytes_ = 0;
    qint64 useClock_ = 0;
    qint64 frameClock_ = 0;
    int lastVisibleCount_ = 0;
    bool pendingUploads_ = false;
    int maxUploadsPerFrame_ = 4;
    int gpuBudgetMB_ = 256;
    double lastGlobeSceneToMeters_ = 1.0;
    QMatrix4x4 currentVP_;
    QSize lastViewport_{1, 1};
};

} // namespace render
} // namespace maplite
