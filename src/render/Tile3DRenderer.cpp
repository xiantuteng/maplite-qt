#include "maplite/render/Tile3DRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/MapCamera.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/TileContent.h"
#include "maplite/source/Tiles3D/Tileset.h"

#include <QColor>
#include <QMatrix4x4>
#include <QVector3D>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace maplite {
namespace render {
namespace {

const char* kMeshVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorld;
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUV = aUV;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kInstancedVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
layout(location=4) in vec4 aI0;
layout(location=5) in vec4 aI1;
layout(location=6) in vec4 aI2;
layout(location=7) in vec4 aI3;
uniform mat4 uVP;
uniform mat4 uModel;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorld;
void main() {
    mat4 inst = mat4(aI0, aI1, aI2, aI3);
    mat4 M = uModel * inst;
    vec4 w = M * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vNormal = mat3(M) * aNormal;
    vUV = aUV;
    vColor = aColor;
    gl_Position = uVP * w;
}
)";

const char* kTileFS = R"(#version 330 core
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec3 vWorld;
out vec4 FragColor;
uniform vec4 uBaseColor;
uniform float uOpacity;
uniform int uHasTexture;
uniform int uUnlit;
uniform int uAlphaMode;
uniform float uAlphaCutoff;
uniform vec3 uLightDir;
uniform vec3 uAmbient;
uniform sampler2D uTex;
uniform vec2 uUvOffset;
uniform vec2 uUvScale;
void main() {
    vec4 base = uBaseColor * vColor;
    if (uHasTexture == 1) {
        base *= texture(uTex, vUV * uUvScale + uUvOffset);
    }
    float alpha = base.a * uOpacity;
    if (uAlphaMode == 1 && alpha < uAlphaCutoff) discard;
    if (alpha <= 0.001) discard;
    vec3 color = base.rgb;
    if (uUnlit == 0) {
        vec3 n = normalize(vNormal);
        float ndl = max(dot(n, normalize(uLightDir)), 0.0);
        color = base.rgb * (uAmbient + (1.0 - uAmbient) * ndl);
    }
    FragColor = vec4(color, alpha);
}
)";

const char* kPointVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
uniform mat4 uMVP;
uniform float uPointSize;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_PointSize = uPointSize;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kPointFS = R"(#version 330 core
in vec4 vColor;
out vec4 FragColor;
uniform float uOpacity;
void main() {
    vec2 d = gl_PointCoord - vec2(0.5);
    if (dot(d, d) > 0.25) discard;
    FragColor = vec4(vColor.rgb, vColor.a * uOpacity);
}
)";

GLuint compileShader(QOpenGLFunctions_3_3_Core* gl, GLenum type, const char* src)
{
    GLuint s = gl->glCreateShader(type);
    gl->glShaderSource(s, 1, &src, nullptr);
    gl->glCompileShader(s);
    return s;
}

bool linkProgram(QOpenGLFunctions_3_3_Core* gl, const char* vs, const char* fs, GLuint& out)
{
    GLuint v = compileShader(gl, GL_VERTEX_SHADER, vs);
    GLuint f = compileShader(gl, GL_FRAGMENT_SHADER, fs);
    out = gl->glCreateProgram();
    gl->glAttachShader(out, v);
    gl->glAttachShader(out, f);
    gl->glLinkProgram(out);
    gl->glDeleteShader(v);
    gl->glDeleteShader(f);
    GLint ok = 0;
    gl->glGetProgramiv(out, GL_LINK_STATUS, &ok);
    return ok == GL_TRUE;
}

} // namespace

bool Tile3DRenderer::initialize(QOpenGLFunctions_3_3_Core* gl)
{
    if (!gl) {
        return false;
    }
    release();
    gl_ = gl;
    if (!compilePrograms()) {
        release();
        return false;
    }
    QImage white(1, 1, QImage::Format_RGBA8888);
    white.fill(QColor(255, 255, 255, 255));
    whiteTexture_ = uploadTexture(white);
    ready_ = true;
    return true;
}

bool Tile3DRenderer::compilePrograms()
{
    if (!linkProgram(gl_, kMeshVS, kTileFS, progMesh_)) {
        return false;
    }
    if (!linkProgram(gl_, kInstancedVS, kTileFS, progInstanced_)) {
        return false;
    }
    if (!linkProgram(gl_, kPointVS, kPointFS, progPoints_)) {
        return false;
    }
    auto fill = [&](GLuint prog, Uniforms& u) {
        u.uMVP = gl_->glGetUniformLocation(prog, "uMVP");
        u.uModel = gl_->glGetUniformLocation(prog, "uModel");
        u.uVP = gl_->glGetUniformLocation(prog, "uVP");
        u.uBaseColor = gl_->glGetUniformLocation(prog, "uBaseColor");
        u.uOpacity = gl_->glGetUniformLocation(prog, "uOpacity");
        u.uHasTexture = gl_->glGetUniformLocation(prog, "uHasTexture");
        u.uUnlit = gl_->glGetUniformLocation(prog, "uUnlit");
        u.uAlphaMode = gl_->glGetUniformLocation(prog, "uAlphaMode");
        u.uAlphaCutoff = gl_->glGetUniformLocation(prog, "uAlphaCutoff");
        u.uLightDir = gl_->glGetUniformLocation(prog, "uLightDir");
        u.uAmbient = gl_->glGetUniformLocation(prog, "uAmbient");
        u.uTex = gl_->glGetUniformLocation(prog, "uTex");
        u.uUvOffset = gl_->glGetUniformLocation(prog, "uUvOffset");
        u.uUvScale = gl_->glGetUniformLocation(prog, "uUvScale");
        u.uPointSize = gl_->glGetUniformLocation(prog, "uPointSize");
    };
    fill(progMesh_, meshU_);
    fill(progInstanced_, instU_);
    fill(progPoints_, pointsU_);
    return true;
}

void Tile3DRenderer::destroyPrimitive(PrimitiveGpu& prim)
{
    if (!gl_) {
        prim = {};
        return;
    }
    if (prim.texture) {
        gl_->glDeleteTextures(1, &prim.texture);
    }
    if (prim.ebo) {
        gl_->glDeleteBuffers(1, &prim.ebo);
    }
    if (prim.vbo) {
        gl_->glDeleteBuffers(1, &prim.vbo);
    }
    if (prim.vao) {
        gl_->glDeleteVertexArrays(1, &prim.vao);
    }
    prim = {};
}

void Tile3DRenderer::destroyEntry(GpuEntry& entry)
{
    if (gl_) {
        for (PrimitiveGpu& p : entry.primitives) {
            destroyPrimitive(p);
        }
        if (entry.instanceVbo) {
            gl_->glDeleteBuffers(1, &entry.instanceVbo);
        }
        if (entry.pointVbo) {
            gl_->glDeleteBuffers(1, &entry.pointVbo);
        }
        if (entry.pointVao) {
            gl_->glDeleteVertexArrays(1, &entry.pointVao);
        }
    }
    if (gpuBytes_ >= entry.gpuBytes) {
        gpuBytes_ -= entry.gpuBytes;
    } else {
        gpuBytes_ = 0;
    }
    entry = {};
}

void Tile3DRenderer::release()
{
    clearCaches();
    if (gl_) {
        if (progMesh_) gl_->glDeleteProgram(progMesh_);
        if (progInstanced_) gl_->glDeleteProgram(progInstanced_);
        if (progPoints_) gl_->glDeleteProgram(progPoints_);
        if (whiteTexture_) gl_->glDeleteTextures(1, &whiteTexture_);
    }
    progMesh_ = progInstanced_ = progPoints_ = 0;
    whiteTexture_ = 0;
    ready_ = false;
    gl_ = nullptr;
}

void Tile3DRenderer::clearCaches()
{
    for (auto it = gpu_.begin(); it != gpu_.end(); ++it) {
        destroyEntry(it.value());
    }
    gpu_.clear();
    gpuBytes_ = 0;
    pickItems_.clear();
    pendingUploads_ = false;
}

void Tile3DRenderer::setLayers(const QVector<Tile3DLayerConfig>& configs)
{
    QSet<QString> keep;
    for (const Tile3DLayerConfig& cfg : configs) {
        if (cfg.layerId.isEmpty()) continue;
        keep.insert(cfg.layerId);
        auto it = layers_.find(cfg.layerId);
        if (it == layers_.end()) {
            LayerState st;
            st.config = cfg;
            st.lastPlacementKey = cfg.placement.key();
            if (cfg.source) {
                st.lastTileset = cfg.source->tileset();
            }
            layers_.insert(cfg.layerId, st);
        } else {
            LayerState& st = it.value();
            const bool sourceChanged = st.config.source != cfg.source;
            const uint64_t newKey = cfg.placement.key();
            const bool placementChanged = st.lastPlacementKey != newKey;
            st.config = cfg;
            if (sourceChanged) {
                // Destroy GPU entries for this layer.
                const QString prefix = cfg.layerId + QLatin1Char('|');
                for (auto git = gpu_.begin(); git != gpu_.end();) {
                    if (git.key().startsWith(prefix)) {
                        destroyEntry(git.value());
                        git = gpu_.erase(git);
                    } else {
                        ++git;
                    }
                }
                st.lastTileset = cfg.source ? cfg.source->tileset() : nullptr;
                st.lastPlacementKey = newKey;
            } else if (placementChanged) {
                if (cfg.source && cfg.source->tileset() && cfg.source->tileset()->root) {
                    source::invalidateTile3DSceneBounds(cfg.source->tileset()->root);
                }
                st.lastPlacementKey = newKey;
            }
            const auto curTs = cfg.source ? cfg.source->tileset() : nullptr;
            if (curTs != st.lastTileset) {
                st.lastTileset = curTs;
                if (curTs && curTs->root) {
                    source::invalidateTile3DSceneBounds(curTs->root);
                }
            }
        }
        gpuBudgetMB_ = std::max(gpuBudgetMB_, cfg.memoryBudgetMB);
    }
    // Remove layers that are gone.
    for (auto it = layers_.begin(); it != layers_.end();) {
        if (!keep.contains(it.key())) {
            const QString prefix = it.key() + QLatin1Char('|');
            for (auto git = gpu_.begin(); git != gpu_.end();) {
                if (git.key().startsWith(prefix)) {
                    destroyEntry(git.value());
                    git = gpu_.erase(git);
                } else {
                    ++git;
                }
            }
            it = layers_.erase(it);
        } else {
            ++it;
        }
    }
}

GLuint Tile3DRenderer::uploadTexture(const QImage& image)
{
    if (!gl_ || image.isNull()) {
        return 0;
    }
    QImage img = image.convertToFormat(QImage::Format_RGBA8888);
    // glTF UVs use top-left origin; uploading row 0 to texture v=0 matches directly.
    GLuint id = 0;
    gl_->glGenTextures(1, &id);
    gl_->glBindTexture(GL_TEXTURE_2D, id);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, img.constBits());
    gl_->glGenerateMipmap(GL_TEXTURE_2D);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

bool Tile3DRenderer::ensureGpuEntry(const QString& key, const source::Tile3DSource* source,
                                    const QString& tileId,
                                    const QSharedPointer<const source::Tile3DContent>& content)
{
    Q_UNUSED(source);
    Q_UNUSED(tileId);
    if (!gl_ || !content) {
        return false;
    }
    if (gpu_.contains(key)) {
        return true;
    }
    GpuEntry entry;
    entry.content = content;
    size_t bytes = 0;

    const bool instanced = content->kind == source::Tile3DContent::Kind::Instanced
        && !content->instanceTransforms.empty() && !content->primitives.empty();
    if (instanced) {
        QVector<float> instData;
        instData.reserve(static_cast<int>(content->instanceTransforms.size() * 16));
        for (const Mat4d& inst : content->instanceTransforms) {
            const Mat4d m = inst * content->contentToTile;
            for (int i = 0; i < 16; ++i) {
                instData.push_back(static_cast<float>(m.m[i]));
            }
        }
        gl_->glGenBuffers(1, &entry.instanceVbo);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, entry.instanceVbo);
        gl_->glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(instData.size() * sizeof(float)),
                          instData.constData(), GL_STATIC_DRAW);
        entry.instanceCount = static_cast<int>(content->instanceTransforms.size());
        bytes += content->instanceTransforms.size() * sizeof(Mat4d);
    }

    for (const source::Tile3DMeshPrimitive& prim : content->primitives) {
        if (prim.vertices.empty() || prim.indices.empty()) {
            continue;
        }
        PrimitiveGpu pg;
        pg.material = prim.material;
        pg.bounds = prim.bounds;
        gl_->glGenVertexArrays(1, &pg.vao);
        gl_->glGenBuffers(1, &pg.vbo);
        gl_->glGenBuffers(1, &pg.ebo);
        gl_->glBindVertexArray(pg.vao);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, pg.vbo);
        gl_->glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(prim.vertices.size() * sizeof(source::Tile3DVertex)),
                          prim.vertices.data(), GL_STATIC_DRAW);
        gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, pg.ebo);
        gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(prim.indices.size() * sizeof(uint32_t)),
                          prim.indices.data(), GL_STATIC_DRAW);
        const GLsizei stride = static_cast<GLsizei>(sizeof(source::Tile3DVertex));
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DVertex, px)));
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DVertex, nx)));
        gl_->glEnableVertexAttribArray(2);
        gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DVertex, u)));
        gl_->glEnableVertexAttribArray(3);
        gl_->glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DVertex, r)));
        if (instanced && entry.instanceVbo) {
            gl_->glBindBuffer(GL_ARRAY_BUFFER, entry.instanceVbo);
            const GLsizei instStride = 16 * sizeof(float);
            for (int c = 0; c < 4; ++c) {
                const GLuint loc = 4 + static_cast<GLuint>(c);
                gl_->glEnableVertexAttribArray(loc);
                gl_->glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, instStride,
                                           reinterpret_cast<void*>(static_cast<uintptr_t>(c * 4 * sizeof(float))));
                gl_->glVertexAttribDivisor(loc, 1);
            }
        }
        pg.indexCount = static_cast<int>(prim.indices.size());
        if (pg.material.hasTexture && !pg.material.baseColorTexture.isNull()) {
            pg.texture = uploadTexture(pg.material.baseColorTexture);
            bytes += static_cast<size_t>(pg.material.baseColorTexture.width())
                * static_cast<size_t>(pg.material.baseColorTexture.height()) * 4;
        }
        bytes += prim.vertices.size() * sizeof(source::Tile3DVertex) + prim.indices.size() * 4;
        entry.primitives.push_back(pg);
    }

    if (!content->points.empty()) {
        gl_->glGenVertexArrays(1, &entry.pointVao);
        gl_->glGenBuffers(1, &entry.pointVbo);
        gl_->glBindVertexArray(entry.pointVao);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, entry.pointVbo);
        gl_->glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(content->points.size() * sizeof(source::Tile3DPoint)),
                          content->points.data(), GL_STATIC_DRAW);
        const GLsizei pstride = static_cast<GLsizei>(sizeof(source::Tile3DPoint));
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, pstride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DPoint, px)));
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, pstride,
                                   reinterpret_cast<void*>(offsetof(source::Tile3DPoint, r)));
        entry.pointCount = static_cast<int>(content->points.size());
        bytes += content->points.size() * sizeof(source::Tile3DPoint);
    }

    gl_->glBindVertexArray(0);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, 0);
    entry.gpuBytes = bytes;
    gpu_.insert(key, entry);
    gpuBytes_ += bytes;
    return true;
}

void Tile3DRenderer::trimGpuCache(const QSet<QString>& visibleKeys, size_t budgetBytes)
{
    while (gpuBytes_ > budgetBytes && !gpu_.isEmpty()) {
        QString victim;
        qint64 oldest = LLONG_MAX;
        for (auto it = gpu_.begin(); it != gpu_.end(); ++it) {
            if (visibleKeys.contains(it.key())) continue;
            if (it->lastUsed < oldest) {
                oldest = it->lastUsed;
                victim = it.key();
            }
        }
        if (victim.isEmpty()) {
            break;
        }
        auto it = gpu_.find(victim);
        if (it == gpu_.end()) break;
        destroyEntry(it.value());
        gpu_.erase(it);
    }
}

Mat4d Tile3DRenderer::tileBaseMatrix(const source::Tile3DNode& node,
                                     const source::Tile3DPlacement& p,
                                     const Coordinate& viewCenter) const
{
    Mat4d m = p.ecefToScene() * node.worldEcef;
    if (p.mode == source::Tile3DPlacementMode::LocalEnu) {
        m.m[12] += p.anchorMercX - viewCenter.x;
        m.m[13] += p.anchorMercY - viewCenter.y;
        m.m[14] += p.anchorHeightM * p.sceneScale;
    }
    return m;
}

QMatrix4x4 Tile3DRenderer::toQMatrix(const Mat4d& m) const
{
    QMatrix4x4 out;
    out.setToIdentity();
    m.rotationToFloat(out);
    out.setColumn(3, QVector4D(static_cast<float>(m.m[12]), static_cast<float>(m.m[13]),
                               static_cast<float>(m.m[14]), 1.0f));
    return out;
}

bool Tile3DRenderer::buildViewState(const Map& map, const MapCamera& camera,
                                    const source::Tile3DPlacement& placement,
                                    source::Tile3DViewState& out) const
{
    const View* view = map.view();
    if (!view) {
        return false;
    }
    if (placement.mode != source::Tile3DPlacementMode::LocalEnu) {
        return false;
    }
    if (view->projectionCode().compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) != 0) {
        return false;
    }
    const Coordinate center = view->center();
    const double anchorZ = placement.anchorHeightM * placement.sceneScale;
    const QVector3D anchorOffset(
        static_cast<float>(placement.anchorMercX - center.x),
        static_cast<float>(placement.anchorMercY - center.y),
        static_cast<float>(anchorZ));

    const bool ortho = view->pitch() < 1e-3;
    Vec3d eyeScene;
    if (ortho) {
        eyeScene = {center.x - placement.anchorMercX, center.y - placement.anchorMercY,
                    1e6 - anchorZ};
    } else {
        bool ok = false;
        const QMatrix4x4 inv = camera.viewMatrix().inverted(&ok);
        if (!ok) {
            return false;
        }
        const QVector3D eyeLocal = inv.map(QVector3D(0.f, 0.f, 0.f));
        eyeScene = {static_cast<double>(eyeLocal.x()) - anchorOffset.x(),
                    static_cast<double>(eyeLocal.y()) - anchorOffset.y(),
                    static_cast<double>(eyeLocal.z()) - anchorOffset.z()};
    }

    QMatrix4x4 anchorModel;
    anchorModel.setToIdentity();
    anchorModel.translate(anchorOffset);

    out.eyeScene = eyeScene;
    out.sceneToClip = camera.viewProjection() * anchorModel;
    const QSize vp = camera.viewportSize();
    out.viewportHeightPx = std::max(1, vp.height());
    out.fovYDeg = 45.0;
    out.orthographic = ortho;
    out.orthoResolutionMetersPerPx = view->resolution() / placement.sceneScale;
    out.maxDepth = 32;
    out.sceneToMeters = 1.0 / std::max(0.2, placement.sceneScale);
    return true;
}

void Tile3DRenderer::draw2D(const Map& map, const MapCamera& camera)
{
    if (!ready_ || !gl_) {
        return;
    }
    pickItems_.clear();
    pendingUploads_ = false;
    ++frameClock_;
    lastVisibleCount_ = 0;
    currentVP_ = camera.viewProjection();
    lastViewport_ = camera.viewportSize();

    QVector<BlendItem> blends;
    QSet<QString> visibleKeys;

    // Ensure GL state expected by 3D Tiles.
    gl_->glEnable(GL_DEPTH_TEST);
    gl_->glDepthFunc(GL_LEQUAL);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl_->glDisable(GL_CULL_FACE);

    for (auto it = layers_.begin(); it != layers_.end(); ++it) {
        const Tile3DLayerConfig& cfg = it.value().config;
        if (!cfg.visible || !cfg.source || !cfg.source->tileset()) {
            if (cfg.source) cfg.source->setPinnedTiles({});
            continue;
        }
        source::Tile3DViewState view;
        if (!buildViewState(map, camera, cfg.placement, view)) {
            if (cfg.source) cfg.source->setPinnedTiles({});
            continue;
        }
        view.maxScreenSpaceError = std::max(1, cfg.maxScreenSpaceError);
        view.maxVisibleTiles = std::max(1, cfg.maxVisibleTiles);
        drawLayer(cfg, view, camera.viewProjection(), map.view()->center(), map, blends,
                  visibleKeys);
    }

    // Transparent pass: placeholders first, then back-to-front, depth test on,
    // depth write off.
    if (!blends.isEmpty()) {
        std::sort(blends.begin(), blends.end(), [](const BlendItem& a, const BlendItem& b) {
            if (a.placeholder != b.placeholder) return a.placeholder;
            if (a.distance != b.distance) return a.distance > b.distance;
            if (a.key != b.key) return a.key < b.key;
            return a.primIndex < b.primIndex;
        });
        gl_->glDepthMask(GL_FALSE);
        for (const BlendItem& b : blends) {
            auto it = gpu_.find(b.key);
            if (it == gpu_.end()) continue;
            drawPrimitiveBlend(it.value(), b);
        }
        gl_->glDepthMask(GL_TRUE);
    }

    gl_->glDepthFunc(GL_LESS);
    gl_->glBindVertexArray(0);
    gl_->glUseProgram(0);
    trimGpuCache(visibleKeys, static_cast<size_t>(std::max(16, gpuBudgetMB_)) * 1024ULL * 1024ULL);
}

void Tile3DRenderer::drawGlobe(const Map& map,
                               const QMatrix4x4& globeViewProjection,
                               const Vec3d& globeEyeScene,
                               double globeAltitudeScene,
                               double sceneToMeters)
{
    Q_UNUSED(globeAltitudeScene);
    if (!ready_ || !gl_) {
        return;
    }
    pickItems_.clear();
    pendingUploads_ = false;
    ++frameClock_;
    lastVisibleCount_ = 0;
    currentVP_ = globeViewProjection;
    lastViewport_ = QSize(std::max(1, map.viewportWidth()), std::max(1, map.viewportHeight()));

    QVector<BlendItem> blends;
    QSet<QString> visibleKeys;

    gl_->glEnable(GL_DEPTH_TEST);
    gl_->glDepthFunc(GL_LEQUAL);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl_->glDisable(GL_CULL_FACE);

    for (auto it = layers_.begin(); it != layers_.end(); ++it) {
        const Tile3DLayerConfig& cfg = it.value().config;
        if (!cfg.visible || !cfg.source || !cfg.source->tileset()) {
            if (cfg.source) cfg.source->setPinnedTiles({});
            continue;
        }
        if (cfg.placement.mode != source::Tile3DPlacementMode::Globe) {
            if (cfg.source) cfg.source->setPinnedTiles({});
            continue;
        }
        source::Tile3DViewState view;
        view.eyeScene = globeEyeScene;
        view.sceneToClip = globeViewProjection;
        view.viewportHeightPx = std::max(1, map.viewportHeight());
        view.fovYDeg = 45.0;
        view.orthographic = false;
        view.maxScreenSpaceError = std::max(1, cfg.maxScreenSpaceError);
        view.maxVisibleTiles = std::max(1, cfg.maxVisibleTiles);
        view.maxDepth = 32;
        view.sceneToMeters = sceneToMeters > 0.0 ? sceneToMeters : 1.0;
        drawLayer(cfg, view, globeViewProjection, Coordinate(0, 0), map, blends, visibleKeys);
    }

    if (!blends.isEmpty()) {
        std::sort(blends.begin(), blends.end(), [](const BlendItem& a, const BlendItem& b) {
            if (a.placeholder != b.placeholder) return a.placeholder;
            if (a.distance != b.distance) return a.distance > b.distance;
            if (a.key != b.key) return a.key < b.key;
            return a.primIndex < b.primIndex;
        });
        gl_->glDepthMask(GL_FALSE);
        for (const BlendItem& b : blends) {
            auto it = gpu_.find(b.key);
            if (it == gpu_.end()) continue;
            drawPrimitiveBlend(it.value(), b);
        }
        gl_->glDepthMask(GL_TRUE);
    }

    gl_->glDepthFunc(GL_LESS);
    gl_->glBindVertexArray(0);
    gl_->glUseProgram(0);
    trimGpuCache(visibleKeys, static_cast<size_t>(std::max(16, gpuBudgetMB_)) * 1024ULL * 1024ULL);
}

void Tile3DRenderer::drawLayer(const Tile3DLayerConfig& cfg,
                               const source::Tile3DViewState& view,
                               const QMatrix4x4& vp,
                               const Coordinate& viewCenter,
                               const Map& map,
                               QVector<BlendItem>& blends,
                               QSet<QString>& visibleKeys)
{
    Q_UNUSED(map);
    source::Tile3DSource* source = cfg.source;
    if (!source) return;
    const auto tileset = source->tileset();
    if (!tileset || !tileset->root) return;

    auto readyFn = [source](const QString& tileId) { return source->hasContent(tileId); };
    const source::Tile3DTraversalResult traversal =
        source::traverseTile3DTree(tileset, cfg.placement, view, readyFn, true);

    QSet<QString> visibleIds;
    for (const source::Tile3DRequest& req : traversal.requests) {
        if (req.node) {
            source->requestTile(req.node->id, req.priority);
            // Also keep requested tiles pinned: their content may arrive between
            // frames, and evicting it immediately would cause a reload loop.
            visibleIds.insert(req.node->id);
        }
    }

    int uploadsThisFrame = 0;
    // Two passes: placeholder (ancestor) tiles first with a larger positive
    // polygon offset, then regular tiles. The parent keeps covering holes while
    // children load, but is pushed behind ready children to avoid z-fighting.
    for (int pass = 0; pass < 2; ++pass) {
        const bool placeholderPass = (pass == 0);
        if (placeholderPass) {
            gl_->glEnable(GL_POLYGON_OFFSET_FILL);
            gl_->glPolygonOffset(2.0f, 2.0f);
        } else if (cfg.polygonOffset) {
            gl_->glEnable(GL_POLYGON_OFFSET_FILL);
            gl_->glPolygonOffset(1.0f, 1.0f);
        } else {
            gl_->glDisable(GL_POLYGON_OFFSET_FILL);
        }
        for (const source::Tile3DRenderItem& item : traversal.items) {
            if (!item.node) continue;
            if (item.placeholder != placeholderPass) continue;
            const QSharedPointer<source::Tile3DNode>& node = item.node;
            visibleIds.insert(node->id);
            const QString key = cfg.layerId + QLatin1Char('|') + node->id;
            const QSharedPointer<const source::Tile3DContent> content = source->content(node->id);
            if (!content) {
                continue;
            }
            if (!gpu_.contains(key)) {
                if (uploadsThisFrame >= maxUploadsPerFrame_) {
                    pendingUploads_ = true;
                    continue;
                }
                if (!ensureGpuEntry(key, source, node->id, content)) {
                    continue;
                }
                ++uploadsThisFrame;
            }
            source->touchTile(node->id);
            auto git = gpu_.find(key);
            if (git == gpu_.end()) continue;
            GpuEntry& entry = git.value();
            entry.lastUsed = ++useClock_;
            visibleKeys.insert(key);
            ++lastVisibleCount_;

            const Mat4d base = tileBaseMatrix(*node, cfg.placement, viewCenter);
            const Mat4d contentModel = base * content->contentToTile;
            const bool hasInstances = content->kind == source::Tile3DContent::Kind::Instanced
                && !content->instanceTransforms.empty() && entry.instanceCount > 0;

            // Record pick item; skip placeholders so picking prefers children.
            if (!item.placeholder) {
                PickItem pick;
                pick.layerId = cfg.layerId;
                pick.tileId = node->id;
                pick.node = node;
                pick.content = content;
                pick.baseToLocal = base;
                pick.placement = cfg.placement;
                pickItems_.push_back(pick);
            }

            const double opacity = std::clamp(cfg.opacity, 0.0, 1.0);
            if (entry.pointCount > 0 && !content->points.empty()) {
                const QMatrix4x4 qmodel = toQMatrix(contentModel);
                const QMatrix4x4 mvp = vp * qmodel;
                drawPoints(entry, qmodel, mvp, opacity, cfg.pointSize);
            }

            if (!entry.primitives.isEmpty()) {
                if (hasInstances) {
                    const QMatrix4x4 baseQ = toQMatrix(base);
                    for (int pi = 0; pi < entry.primitives.size(); ++pi) {
                        const PrimitiveGpu& prim = entry.primitives.at(pi);
                        const bool isBlend = prim.material.alphaMode == source::Tile3DAlphaMode::Blend
                            || opacity < 0.999;
                        if (isBlend) {
                            BlendItem b;
                            b.key = key;
                            b.layerId = cfg.layerId;
                            b.tileId = node->id;
                            b.primIndex = pi;
                            b.model = base;
                            b.distance = item.distanceMeters;
                            b.opacity = opacity;
                            b.instanceIndex = -2; // all instances
                            b.placeholder = item.placeholder;
                            blends.push_back(b);
                        } else {
                            gl_->glUseProgram(progInstanced_);
                            gl_->glUniformMatrix4fv(instU_.uVP, 1, GL_FALSE, vp.constData());
                            gl_->glUniformMatrix4fv(instU_.uModel, 1, GL_FALSE, baseQ.constData());
                            setMaterialUniforms(instU_, prim, opacity);
                            gl_->glBindVertexArray(prim.vao);
                            gl_->glDrawElementsInstanced(GL_TRIANGLES, prim.indexCount,
                                                         GL_UNSIGNED_INT, nullptr,
                                                         entry.instanceCount);
                        }
                    }
                } else {
                    const QMatrix4x4 qmodel = toQMatrix(contentModel);
                    const QMatrix4x4 mvp = vp * qmodel;
                    for (int pi = 0; pi < entry.primitives.size(); ++pi) {
                        const PrimitiveGpu& prim = entry.primitives.at(pi);
                        const bool isBlend = prim.material.alphaMode == source::Tile3DAlphaMode::Blend
                            || opacity < 0.999;
                        if (isBlend) {
                            BlendItem b;
                            b.key = key;
                            b.layerId = cfg.layerId;
                            b.tileId = node->id;
                            b.primIndex = pi;
                            b.model = contentModel;
                            b.distance = item.distanceMeters;
                            b.opacity = opacity;
                            b.instanceIndex = -1;
                            b.placeholder = item.placeholder;
                            blends.push_back(b);
                        } else {
                            drawPrimitiveOpaque(entry, pi, qmodel, mvp, opacity, false);
                        }
                    }
                }
            }
        }
    }

    gl_->glDisable(GL_POLYGON_OFFSET_FILL);
    // Keep currently visible tiles in the CPU cache; otherwise dense scenes
    // exceed the memory budget and thrash (evict -> reload -> flicker).
    source->setPinnedTiles(visibleIds);
}

void Tile3DRenderer::setMaterialUniforms(const Uniforms& u, const PrimitiveGpu& prim,
                                         double opacity)
{
    const source::Tile3DMaterial& m = prim.material;
    gl_->glUniform4f(u.uBaseColor, m.baseColorFactor.x(), m.baseColorFactor.y(),
                     m.baseColorFactor.z(), m.alphaFactor);
    gl_->glUniform1f(u.uOpacity, static_cast<float>(opacity));
    gl_->glUniform1i(u.uHasTexture, prim.texture ? 1 : 0);
    gl_->glUniform1i(u.uUnlit, m.unlit ? 1 : 0);
    gl_->glUniform1i(u.uAlphaMode,
                     m.alphaMode == source::Tile3DAlphaMode::Mask ? 1
                     : (m.alphaMode == source::Tile3DAlphaMode::Blend ? 2 : 0));
    gl_->glUniform1f(u.uAlphaCutoff, m.alphaCutoff);
    const QVector3D light = QVector3D(0.35f, 0.25f, 0.9f).normalized();
    gl_->glUniform3f(u.uLightDir, light.x(), light.y(), light.z());
    gl_->glUniform1f(u.uAmbient, 0.55f);
    gl_->glUniform1i(u.uTex, 0);
    gl_->glUniform2f(u.uUvOffset, m.uvOffset[0], m.uvOffset[1]);
    gl_->glUniform2f(u.uUvScale, m.uvScale[0], m.uvScale[1]);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, prim.texture ? prim.texture : whiteTexture_);
}

void Tile3DRenderer::drawPrimitiveOpaque(const GpuEntry& entry, int primIndex,
                                         const QMatrix4x4& model, const QMatrix4x4& mvp,
                                         double opacity, bool instanced)
{
    Q_UNUSED(entry);
    Q_UNUSED(instanced);
    const PrimitiveGpu& prim = entry.primitives.at(primIndex);
    gl_->glUseProgram(progMesh_);
    gl_->glUniformMatrix4fv(meshU_.uMVP, 1, GL_FALSE, mvp.constData());
    gl_->glUniformMatrix4fv(meshU_.uModel, 1, GL_FALSE, model.constData());
    setMaterialUniforms(meshU_, prim, opacity);
    gl_->glBindVertexArray(prim.vao);
    gl_->glDrawElements(GL_TRIANGLES, prim.indexCount, GL_UNSIGNED_INT, nullptr);
}

void Tile3DRenderer::drawPrimitiveBlend(const GpuEntry& entry, const BlendItem& item)
{
    if (item.primIndex < 0 || item.primIndex >= entry.primitives.size()) {
        return;
    }
    const PrimitiveGpu& prim = entry.primitives.at(item.primIndex);
    const bool instanced = item.instanceIndex == -2 && entry.instanceCount > 0;
    if (item.placeholder) {
        // Push placeholder transparency behind ready child tiles.
        gl_->glEnable(GL_POLYGON_OFFSET_FILL);
        gl_->glPolygonOffset(2.0f, 2.0f);
    }
    gl_->glDepthMask(GL_FALSE);
    if (instanced) {
        const QMatrix4x4 baseQ = toQMatrix(item.model);
        gl_->glUseProgram(progInstanced_);
        gl_->glUniformMatrix4fv(instU_.uVP, 1, GL_FALSE, currentVP_.constData());
        gl_->glUniformMatrix4fv(instU_.uModel, 1, GL_FALSE, baseQ.constData());
        setMaterialUniforms(instU_, prim, item.opacity);
        gl_->glBindVertexArray(prim.vao);
        gl_->glDrawElementsInstanced(GL_TRIANGLES, prim.indexCount, GL_UNSIGNED_INT, nullptr,
                                     entry.instanceCount);
    } else {
        const QMatrix4x4 qmodel = toQMatrix(item.model);
        const QMatrix4x4 mvp = currentVP_ * qmodel;
        gl_->glUseProgram(progMesh_);
        gl_->glUniformMatrix4fv(meshU_.uMVP, 1, GL_FALSE, mvp.constData());
        gl_->glUniformMatrix4fv(meshU_.uModel, 1, GL_FALSE, qmodel.constData());
        setMaterialUniforms(meshU_, prim, item.opacity);
        gl_->glBindVertexArray(prim.vao);
        gl_->glDrawElements(GL_TRIANGLES, prim.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    if (item.placeholder) {
        gl_->glDisable(GL_POLYGON_OFFSET_FILL);
    }
    gl_->glDepthMask(GL_TRUE);
}

void Tile3DRenderer::drawPoints(const GpuEntry& entry, const QMatrix4x4& model,
                                const QMatrix4x4& mvp, double opacity, float pointSize)
{
    Q_UNUSED(model);
    if (!entry.pointVao || entry.pointCount <= 0) return;
    gl_->glUseProgram(progPoints_);
    gl_->glUniformMatrix4fv(pointsU_.uMVP, 1, GL_FALSE, mvp.constData());
    gl_->glUniform1f(pointsU_.uOpacity, static_cast<float>(opacity));
    gl_->glUniform1f(pointsU_.uPointSize, std::max(1.0f, pointSize));
    gl_->glEnable(GL_PROGRAM_POINT_SIZE);
    gl_->glBindVertexArray(entry.pointVao);
    gl_->glDrawArrays(GL_POINTS, 0, entry.pointCount);
    gl_->glDisable(GL_PROGRAM_POINT_SIZE);
}

bool Tile3DRenderer::rayTriangle(const QVector3D& origin, const QVector3D& dir,
                                 const QVector3D& v0, const QVector3D& v1,
                                 const QVector3D& v2, float& outT) const
{
    const QVector3D e1 = v1 - v0;
    const QVector3D e2 = v2 - v0;
    const QVector3D p = QVector3D::crossProduct(dir, e2);
    const float det = QVector3D::dotProduct(e1, p);
    if (std::abs(det) < 1e-9f) {
        return false;
    }
    const float invDet = 1.0f / det;
    const QVector3D tvec = origin - v0;
    const float u = QVector3D::dotProduct(tvec, p) * invDet;
    if (u < 0.0f || u > 1.0f) return false;
    const QVector3D q = QVector3D::crossProduct(tvec, e1);
    const float v = QVector3D::dotProduct(dir, q) * invDet;
    if (v < 0.0f || u + v > 1.0f) return false;
    const float t = QVector3D::dotProduct(e2, q) * invDet;
    if (t < 1e-4f) return false;
    outT = t;
    return true;
}

bool Tile3DRenderer::pickInternal(const QVector3D& rayOrigin, const QVector3D& rayDir,
                                  const QPointF& pixel, const QMatrix4x4& vp,
                                  Tile3DPickResult& out) const
{
    Tile3DPickResult best;
    best.distance = 1e30f;
    const QVector3D dirN = rayDir.normalized();
    for (const PickItem& item : pickItems_) {
        if (!item.content || !item.node) continue;
        const Mat4d contentModel = item.baseToLocal * item.content->contentToTile;
        const bool hasInstances = item.content->kind == source::Tile3DContent::Kind::Instanced
            && !item.content->instanceTransforms.empty();
        if (hasInstances) {
            for (size_t ii = 0; ii < item.content->instanceTransforms.size(); ++ii) {
                const Mat4d m = item.baseToLocal * item.content->instanceTransforms[ii]
                    * item.content->contentToTile;
                const Mat4d inv = m.inverse();
                const Vec3d o = inv.transformPoint({rayOrigin.x(), rayOrigin.y(), rayOrigin.z()});
                const Vec3d d = inv.transformVector({dirN.x(), dirN.y(), dirN.z()});
                const QVector3D lo(static_cast<float>(o.x), static_cast<float>(o.y),
                                   static_cast<float>(o.z));
                const QVector3D ld(static_cast<float>(d.x), static_cast<float>(d.y),
                                   static_cast<float>(d.z));
                for (const source::Tile3DMeshPrimitive& prim : item.content->primitives) {
                    for (size_t i = 0; i + 2 < prim.indices.size(); i += 3) {
                        const auto& a = prim.vertices[prim.indices[i]];
                        const auto& b = prim.vertices[prim.indices[i + 1]];
                        const auto& c = prim.vertices[prim.indices[i + 2]];
                        float t = 0.f;
                        if (rayTriangle(lo, ld, QVector3D(a.px, a.py, a.pz),
                                        QVector3D(b.px, b.py, b.pz),
                                        QVector3D(c.px, c.py, c.pz), t)) {
                            const Vec3d localHit{o.x + d.x * t, o.y + d.y * t, o.z + d.z * t};
                            const Vec3d ecef = item.node->worldEcef.transformPoint(
                                item.content->contentToTile.transformPoint(localHit));
                            double lon = 0, lat = 0, h = 0;
                            proj::geodeticFromEcef(ecef, lon, lat, h);
                            const float worldDist = t * static_cast<float>(d.length());
                            if (worldDist < best.distance) {
                                best.hit = true;
                                best.layerId = item.layerId;
                                best.tileId = item.tileId;
                                best.lon = lon;
                                best.lat = lat;
                                best.elev = h;
                                best.distance = worldDist;
                            }
                        }
                    }
                }
            }
            continue;
        }

        const Mat4d inv = contentModel.inverse();
        const Vec3d o = inv.transformPoint({rayOrigin.x(), rayOrigin.y(), rayOrigin.z()});
        const Vec3d d = inv.transformVector({dirN.x(), dirN.y(), dirN.z()});
        const QVector3D lo(static_cast<float>(o.x), static_cast<float>(o.y), static_cast<float>(o.z));
        const QVector3D ld(static_cast<float>(d.x), static_cast<float>(d.y), static_cast<float>(d.z));
        for (const source::Tile3DMeshPrimitive& prim : item.content->primitives) {
            for (size_t i = 0; i + 2 < prim.indices.size(); i += 3) {
                const auto& a = prim.vertices[prim.indices[i]];
                const auto& b = prim.vertices[prim.indices[i + 1]];
                const auto& c = prim.vertices[prim.indices[i + 2]];
                float t = 0.f;
                if (rayTriangle(lo, ld, QVector3D(a.px, a.py, a.pz),
                                QVector3D(b.px, b.py, b.pz),
                                QVector3D(c.px, c.py, c.pz), t)) {
                    const Vec3d localHit{o.x + d.x * t, o.y + d.y * t, o.z + d.z * t};
                    const Vec3d ecef = item.node->worldEcef.transformPoint(
                        item.content->contentToTile.transformPoint(localHit));
                    double lon = 0, lat = 0, h = 0;
                    proj::geodeticFromEcef(ecef, lon, lat, h);
                    const float worldDist = t * static_cast<float>(d.length());
                    if (worldDist < best.distance) {
                        best.hit = true;
                        best.layerId = item.layerId;
                        best.tileId = item.tileId;
                        best.lon = lon;
                        best.lat = lat;
                        best.elev = h;
                        best.distance = worldDist;
                    }
                }
            }
        }
        // Point cloud pick: project points to screen, find nearest within 8 px.
        if (!item.content->points.empty()) {
            const QMatrix4x4 qmodel = toQMatrix(contentModel);
            const QMatrix4x4 mvp = vp * qmodel;
            const double vw = std::max(1, lastViewport_.width());
            const double vh = std::max(1, lastViewport_.height());
            double bestPx = 8.0;
            Vec3d bestWorld;
            double bestDist = 1e30;
            for (const source::Tile3DPoint& p : item.content->points) {
                const QVector4D clip = mvp * QVector4D(p.px, p.py, p.pz, 1.0f);
                if (clip.w() <= 1e-5f) continue;
                const float ndcX = clip.x() / clip.w();
                const float ndcY = clip.y() / clip.w();
                const float ndcZ = clip.z() / clip.w();
                if (ndcZ < -1.0f || ndcZ > 1.0f) continue;
                const double sx = (ndcX * 0.5 + 0.5) * vw;
                const double sy = (1.0 - (ndcY * 0.5 + 0.5)) * vh;
                const double pxDist = std::hypot(sx - pixel.x(), sy - pixel.y());
                if (pxDist < bestPx) {
                    bestPx = pxDist;
                    bestWorld = item.node->worldEcef.transformPoint(
                        item.content->contentToTile.transformPoint(
                            {p.px, p.py, p.pz}));
                    bestDist = clip.w();
                }
            }
            if (bestPx < 8.0) {
                double lon = 0, lat = 0, h = 0;
                proj::geodeticFromEcef(bestWorld, lon, lat, h);
                if (bestDist < best.distance) {
                    best.hit = true;
                    best.layerId = item.layerId;
                    best.tileId = item.tileId;
                    best.lon = lon;
                    best.lat = lat;
                    best.elev = h;
                    best.distance = bestDist;
                }
            }
        }
    }
    if (best.hit) {
        out = best;
        return true;
    }
    return false;
}

bool Tile3DRenderer::pick2D(const Map& map, const MapCamera& camera, const QPointF& pixel,
                            Tile3DPickResult& out) const
{
    Q_UNUSED(map);
    const Ray ray = camera.screenToRay(pixel.x(), pixel.y());
    return pickInternal(ray.origin, ray.direction, pixel, camera.viewProjection(), out);
}

bool Tile3DRenderer::pickGlobe(const QMatrix4x4& globeViewProjection, const QVector3D& rayOrigin,
                               const QVector3D& rayDir, const QPointF& pixel,
                               Tile3DPickResult& out) const
{
    return pickInternal(rayOrigin, rayDir, pixel, globeViewProjection, out);
}

} // namespace render
} // namespace maplite
