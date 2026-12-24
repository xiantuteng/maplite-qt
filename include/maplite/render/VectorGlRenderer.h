#pragma once

#include "maplite/core/Coordinate.h"

#include <QHash>
#include <QImage>
#include <QOpenGLFunctions_3_3_Core>
#include <QString>
#include <cstdint>
#include <memory>

namespace maplite {

class Feature;
class Map;
namespace geom {
class Geometry;
}
namespace style {
struct Style;
}
namespace source {
class TerrainSource;
}
namespace render {
class MapCamera;
}

namespace render {

/**
 * GPU 贴地矢量渲染器（C 方案）。
 *
 * 面：按地形高程细分的三角网（缓存复用），GL 深度测试与地形网格共享深度缓冲；
 * 线：屏幕空间等宽三角形带（顶点着色器按像素扩张，支持虚线/连接方向），顶点 z 采样地形高程；
 * 点符号/文字仍由 VectorStyleRenderer::paintSymbols() 以屏幕空间 billboard 方式绘制。
 */
class VectorGlRenderer {
public:
    VectorGlRenderer() = default;
    ~VectorGlRenderer() = default;

    bool initialize(QOpenGLFunctions_3_3_Core* gl);
    void release();
    bool isReady() const { return ready_; }

    void setTerrainSource(std::shared_ptr<source::TerrainSource> terrain)
    {
        terrain_ = std::move(terrain);
    }
    void setVerticalExaggeration(double ve)
    {
        if (ve != verticalExaggeration_) {
            verticalExaggeration_ = ve;
        }
    }
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool enabled() const { return enabled_; }
    /**
     * 交互/动画期冻结网格重建：复用已缓存网格（忽略连续变化的细分步长与地形版本），
     * 停手后恢复按最新参数重建。
     */
    void setMotionActive(bool active)
    {
        if (motionActive_ == active) {
            return;
        }
        motionActive_ = active;
        motionKeyMap_.clear();
    }
    bool motionActive() const { return motionActive_; }

    /** 本帧是否由 GL 绘制了线/面几何（MapWidget 据此仅叠加点符号与注记）。 */
    bool drawnThisFrame() const { return drawnThisFrame_; }
    int cachedMeshCount() const { return meshCache_.size(); }
    int cachedPatternCount() const { return patternTextures_.size(); }
    void clearCaches();

    /** 在 terrain 已写入颜色/深度缓冲后调用。 */
    void draw(const Map& map, const MapCamera& camera);

private:
    struct FillVertex {
        float pos[3];
        float uv[2];
    };
    struct LineVertex {
        float pos[3];
        float prev[3];
        float next[3];
        float side;
        float dist;
        float cap;
    };
    struct MeshEntry {
        GLuint fillVao = 0;
        GLuint fillVbo = 0;
        int fillVertexCount = 0;
        GLuint lineVao = 0;
        GLuint lineVbo = 0;
        GLuint lineEbo = 0;
        int lineIndexCount = 0;
        double anchorX = 0.0;
        double anchorY = 0.0;
        qint64 patternKey = 0;
        quint64 lastUsed = 0;
    };
    struct BuildContext {
        QString projectionCode;
        bool isWebMercator = true;
        double verticalExaggeration = 1.0;
        double zRes = 1.0;
        double fillStep = 10.0;
        double lineStep = 8.0;
        uint64_t terrainRevision = 0;
    };

    bool compileProgram(const char* vs, const char* fs, GLuint& outProgram);
    uint64_t computeDataSignature(const Map& map) const;
    double sampleElevationZ(const Coordinate& viewCoord, const BuildContext& ctx) const;
    GLuint patternTexture(const QImage& image, qint64* outKey);
    void destroyMeshEntry(MeshEntry& entry);
    MeshEntry& ensureMesh(const Map& map, const Feature& feature, int styleIndex,
                          const style::Style& style, const geom::Geometry& geometry,
                          const QString& featureKey, const BuildContext& ctx, double anchorX,
                          double anchorY);
    void buildFillMesh(MeshEntry& entry, const style::Style& style,
                       const geom::Geometry& geometry, const BuildContext& ctx,
                       double anchorX, double anchorY);
    void buildLineMesh(MeshEntry& entry, const style::Style& style,
                       const geom::Geometry& geometry, const BuildContext& ctx,
                       double anchorX, double anchorY);
    void trimMeshCache();
    void clearPatternTextures();

    QOpenGLFunctions_3_3_Core* gl_ = nullptr;
    bool ready_ = false;
    bool enabled_ = true;
    bool drawnThisFrame_ = false;
    bool motionActive_ = false;
    std::shared_ptr<source::TerrainSource> terrain_;
    double verticalExaggeration_ = 1.5;
    /** 运动期 feature/style/geometry 前缀 → 复用的 meshCache_ key。 */
    QHash<QString, QString> motionKeyMap_;

    GLuint progFill_ = 0;
    GLuint progLine_ = 0;
    QHash<QString, MeshEntry> meshCache_;
    QHash<qint64, GLuint> patternTextures_;
    uint64_t dataSignature_ = 0;
    bool dataSignatureValid_ = false;
    quint64 useClock_ = 0;
    quint64 frameStartClock_ = 0;
    int meshCacheCapacity_ = 256;
};

} // namespace render
} // namespace maplite
