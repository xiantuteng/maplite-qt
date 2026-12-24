#include "maplite/render/VectorGlRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/MapCamera.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/VectorSource.h"

#include <QColor>
#include <QMatrix4x4>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <functional>
#include <queue>
#include <vector>

namespace maplite {
namespace render {

namespace {

const char* kFillVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUv;
uniform mat4 uMVP;
out vec2 vUv;
void main(){
  vUv = aUv;
  vec4 p = uMVP * vec4(aPos, 1.0);
  p.z -= 0.00004 * p.w;
  gl_Position = p;
}
)";

const char* kFillFS = R"(#version 330 core
in vec2 vUv;
out vec4 FragColor;
uniform vec4 uColor;
uniform int uUsePattern;
uniform sampler2D uPattern;
void main(){
  vec4 c = uColor;
  if (uUsePattern == 1) {
    vec4 t = texture(uPattern, vUv);
    c = vec4(t.rgb, t.a * uColor.a);
  }
  if (c.a <= 0.001) discard;
  FragColor = c;
}
)";

const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aPrev;
layout(location=2) in vec3 aNext;
layout(location=3) in float aSide;
layout(location=4) in float aDist;
layout(location=5) in float aCap;
uniform mat4 uMVP;
uniform vec2 uViewport;
uniform float uWidthPx;
uniform float uCapExtendPx;
noperspective out float vSidePx;
out float vDist;
void main(){
  vec4 c0 = uMVP * vec4(aPos, 1.0);
  if (c0.w <= 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    vSidePx = 0.0;
    vDist = 0.0;
    return;
  }
  vec4 cp = uMVP * vec4(aPrev, 1.0);
  vec4 cn = uMVP * vec4(aNext, 1.0);
  vec2 halfVp = max(uViewport * 0.5, vec2(1.0));
  vec2 s0 = (c0.xy / c0.w) * halfVp;
  vec2 sp = (cp.w > 1e-4) ? (cp.xy / cp.w) * halfVp : s0;
  vec2 sn = (cn.w > 1e-4) ? (cn.xy / cn.w) * halfVp : s0;
  vec2 dPrev = s0 - sp;
  vec2 dNext = sn - s0;
  float lPrev = length(dPrev);
  float lNext = length(dNext);
  vec2 nPrev = lPrev > 1e-4 ? normalize(vec2(-dPrev.y, dPrev.x)) : vec2(0.0);
  vec2 nNext = lNext > 1e-4 ? normalize(vec2(-dNext.y, dNext.x)) : vec2(0.0);
  vec2 dirRef = lNext > 0.5 ? nNext : (lPrev > 0.5 ? nPrev : vec2(1.0, 0.0));
  vec2 nSum = nPrev + nNext;
  if (length(nSum) < 1e-4) nSum = dirRef;
  vec2 miterDir = normalize(nSum);
  float denom = dot(miterDir, dirRef);
  float miterScale = 1.0 / max(abs(denom), 0.35);
  float halfExtentPx = uWidthPx * 0.5 + 1.0;
  vec2 offsetPx = miterDir * aSide * halfExtentPx * miterScale;
  if (abs(aCap) > 0.5) {
    vec2 dirPx = (lNext > 1e-4) ? normalize(dNext) : ((lPrev > 1e-4) ? normalize(dPrev) : vec2(1.0, 0.0));
    // aCap=-1 at start extends opposite to outgoing direction, +1 at end along incoming direction.
    offsetPx += dirPx * aCap * uCapExtendPx;
  }
  vec2 ndc = c0.xy / c0.w + offsetPx * 2.0 / max(uViewport, vec2(1.0));
  gl_Position = vec4(ndc * c0.w, c0.z - 0.00004 * c0.w, c0.w);
  vSidePx = aSide * halfExtentPx;
  vDist = aDist;
}
)";

const char* kLineFS = R"(#version 330 core
noperspective in float vSidePx;
in float vDist;
out vec4 FragColor;
uniform vec4 uColor;
uniform float uWidthPx;
uniform float uInvResolution;
uniform int uDashCount;
uniform float uDash[8];
uniform float uDashOffset;
void main(){
  float halfW = uWidthPx * 0.5;
  float dist = abs(vSidePx);
  float coverage = clamp(halfW + 0.5 - dist, 0.0, 1.0);
  if (coverage <= 0.001) discard;
  if (uDashCount > 0) {
    float cycle = 0.0;
    for (int i = 0; i < uDashCount; ++i) cycle += uDash[i];
    if (cycle > 1e-4) {
      float dpos = mod(vDist * uInvResolution + uDashOffset, cycle);
      if (dpos < 0.0) dpos += cycle;
      float acc = 0.0;
      float visible = 1.0;
      for (int i = 0; i < uDashCount; ++i) {
        float seg = uDash[i];
        if (dpos >= acc && dpos < acc + seg) {
          visible = (i % 2 == 0) ? 1.0 : 0.0;
          break;
        }
        acc += seg;
      }
      if (visible < 0.5) discard;
    }
  }
  FragColor = vec4(uColor.rgb, uColor.a * coverage);
}
)";

struct SimpleColor {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

SimpleColor colorFromQColor(const QColor& c, double opacityMul)
{
    return SimpleColor{static_cast<float>(c.redF()), static_cast<float>(c.greenF()),
                       static_cast<float>(c.blueF()),
                       static_cast<float>(std::clamp(c.alphaF() * opacityMul, 0.0, 1.0))};
}

bool fillHasContent(const style::Fill& fill)
{
    if (!fill.pattern.isNull()) {
        return true;
    }
    return fill.color.isValid() && fill.color.alpha() > 0;
}

QVector<Coordinate> densifyLine(const QVector<Coordinate>& coords, double step, bool closed)
{
    if (coords.size() < 2) {
        return coords;
    }
    QVector<Coordinate> src = coords;
    if (closed && !src.first().approximatelyEqual(src.last(), 1e-12)) {
        src.append(src.first());
    }
    const double s = std::max(1e-9, step);
    QVector<Coordinate> out;
    out.reserve(src.size() * 2);
    for (int i = 0; i + 1 < src.size(); ++i) {
        const Coordinate& a = src.at(i);
        const Coordinate& b = src.at(i + 1);
        out.append(a);
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (len > s && std::isfinite(len)) {
            int n = static_cast<int>(std::ceil(len / s));
            n = std::clamp(n, 1, 4096);
            for (int k = 1; k < n; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(n);
                out.append(Coordinate(a.x + dx * t, a.y + dy * t));
            }
        }
    }
    out.append(src.last());
    if (closed) {
        if (out.size() >= 2 && out.first().approximatelyEqual(out.last(), 1e-12)) {
            out.removeLast();
        }
    }
    return out;
}

struct DrapeVert {
    Coordinate c;
    double z = 0.0;
};

QVector<Coordinate> circleRingWorld(const geom::Circle& circle)
{
    QVector<Coordinate> ring;
    const double r = std::abs(circle.radius());
    if (!(r > 0.0) || !circle.center().isValid()) {
        return ring;
    }
    constexpr int kSegs = 72;
    ring.reserve(kSegs + 1);
    for (int i = 0; i <= kSegs; ++i) {
        const double a = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / kSegs;
        ring.append(Coordinate(circle.center().x + r * std::cos(a),
                               circle.center().y + r * std::sin(a)));
    }
    return ring;
}

} // namespace

bool VectorGlRenderer::compileProgram(const char* vs, const char* fs, GLuint& outProgram)
{
    if (!gl_) {
        return false;
    }
    auto compile = [&](GLenum type, const char* src) -> GLuint {
        GLuint s = gl_->glCreateShader(type);
        gl_->glShaderSource(s, 1, &src, nullptr);
        gl_->glCompileShader(s);
        GLint ok = 0;
        gl_->glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024] = {0};
            gl_->glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            gl_->glDeleteShader(s);
            return 0;
        }
        return s;
    };
    const GLuint v = compile(GL_VERTEX_SHADER, vs);
    const GLuint f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) {
        if (v) {
            gl_->glDeleteShader(v);
        }
        if (f) {
            gl_->glDeleteShader(f);
        }
        return false;
    }
    outProgram = gl_->glCreateProgram();
    gl_->glAttachShader(outProgram, v);
    gl_->glAttachShader(outProgram, f);
    gl_->glLinkProgram(outProgram);
    gl_->glDeleteShader(v);
    gl_->glDeleteShader(f);
    GLint linked = 0;
    gl_->glGetProgramiv(outProgram, GL_LINK_STATUS, &linked);
    if (!linked) {
        gl_->glDeleteProgram(outProgram);
        outProgram = 0;
        return false;
    }
    return true;
}

bool VectorGlRenderer::initialize(QOpenGLFunctions_3_3_Core* gl)
{
    if (!gl) {
        return false;
    }
    release();
    gl_ = gl;
    if (!compileProgram(kFillVS, kFillFS, progFill_)
        || !compileProgram(kLineVS, kLineFS, progLine_)) {
        release();
        return false;
    }
    ready_ = true;
    return true;
}

void VectorGlRenderer::clearPatternTextures()
{
    if (!gl_) {
        patternTextures_.clear();
        return;
    }
    for (auto it = patternTextures_.begin(); it != patternTextures_.end(); ++it) {
        GLuint id = it.value();
        if (id) {
            gl_->glDeleteTextures(1, &id);
        }
    }
    patternTextures_.clear();
}

void VectorGlRenderer::clearCaches()
{
    if (gl_) {
        for (auto it = meshCache_.begin(); it != meshCache_.end(); ++it) {
            destroyMeshEntry(it.value());
        }
    }
    meshCache_.clear();
    motionKeyMap_.clear();
    clearPatternTextures();
}

void VectorGlRenderer::release()
{
    clearCaches();
    if (gl_) {
        if (progFill_) {
            gl_->glDeleteProgram(progFill_);
            progFill_ = 0;
        }
        if (progLine_) {
            gl_->glDeleteProgram(progLine_);
            progLine_ = 0;
        }
    }
    ready_ = false;
    drawnThisFrame_ = false;
    gl_ = nullptr;
    dataSignatureValid_ = false;
}

void VectorGlRenderer::destroyMeshEntry(MeshEntry& entry)
{
    if (gl_) {
        if (entry.fillVbo) {
            gl_->glDeleteBuffers(1, &entry.fillVbo);
        }
        if (entry.fillVao) {
            gl_->glDeleteVertexArrays(1, &entry.fillVao);
        }
        if (entry.lineEbo) {
            gl_->glDeleteBuffers(1, &entry.lineEbo);
        }
        if (entry.lineVbo) {
            gl_->glDeleteBuffers(1, &entry.lineVbo);
        }
        if (entry.lineVao) {
            gl_->glDeleteVertexArrays(1, &entry.lineVao);
        }
    }
    entry = MeshEntry{};
}

uint64_t VectorGlRenderer::computeDataSignature(const Map& map) const
{
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&hash](uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ull;
    };
    auto mixString = [&](const QString& text) {
        for (const QChar ch : text) {
            mix(static_cast<uint64_t>(ch.unicode()));
        }
        mix(0x1f);
    };
    const View* view = map.view();
    mixString(view ? view->projectionCode() : QString());
    mix(static_cast<uint64_t>(std::llround(verticalExaggeration_ * 1000.0)));
    std::function<void(layer::BaseLayer*)> walk = [&](layer::BaseLayer* l) {
        if (!l) {
            return;
        }
        mix(0x9e3779b97f4a7c15ull);
        mix(static_cast<uint64_t>(l->layerType()));
        mixString(l->id());
        if (l->layerType() == LayerType::LayerGroup) {
            if (auto* group = dynamic_cast<layer::LayerGroup*>(l)) {
                for (const auto& child : group->layers()) {
                    walk(child.get());
                }
            }
        } else if (auto* vl = dynamic_cast<layer::VectorLayer*>(l)) {
            mix(reinterpret_cast<quintptr>(vl->source()));
            mix(vl->source() ? vl->source()->revision() : 0u);
            mix(vl->styleRevision());
        }
    };
    for (const auto& layer : map.layers()) {
        walk(layer.get());
    }
    return hash;
}

double VectorGlRenderer::sampleElevationZ(const Coordinate& viewCoord,
                                          const BuildContext& ctx) const
{
    if (!terrain_ || !terrain_->isValid()) {
        return 0.0;
    }
    const Coordinate ll = ctx.isWebMercator
        ? proj::toLonLat(viewCoord)
        : proj::transform(viewCoord, ctx.projectionCode, QStringLiteral("EPSG:4326"));
    if (!ll.isFinite()) {
        return 0.0;
    }
    float elev = 0.0f;
    if (!terrain_->sampleElevation(ll.x, ll.y, elev) || !std::isfinite(elev)) {
        return 0.0;
    }
    return static_cast<double>(elev) * ctx.verticalExaggeration;
}

GLuint VectorGlRenderer::patternTexture(const QImage& image, qint64* outKey)
{
    if (!gl_ || image.isNull()) {
        return 0;
    }
    const qint64 key = image.cacheKey();
    if (outKey) {
        *outKey = key;
    }
    auto it = patternTextures_.find(key);
    if (it != patternTextures_.end()) {
        return it.value();
    }
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    GLuint tex = 0;
    gl_->glGenTextures(1, &tex);
    gl_->glBindTexture(GL_TEXTURE_2D, tex);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba.width(), rgba.height(), 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, rgba.constBits());
    gl_->glGenerateMipmap(GL_TEXTURE_2D);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    patternTextures_.insert(key, tex);
    return tex;
}

void VectorGlRenderer::buildFillMesh(MeshEntry& entry, const style::Style& style,
                                     const geom::Geometry& geometry, const BuildContext& ctx,
                                     double anchorX, double anchorY)
{
    if (!style.fill || !fillHasContent(*style.fill)) {
        return;
    }
    const QImage pattern = style.fill->pattern;
    const double patternWorld =
        !pattern.isNull() ? std::max(1.0, static_cast<double>(pattern.width())) * ctx.zRes : 1.0;
    if (!pattern.isNull()) {
        entry.patternKey = pattern.cacheKey();
    }

    QVector<FillVertex> vertices;

    auto appendRings = [&](const QVector<QVector<Coordinate>>& rings) {
        if (rings.isEmpty() || rings.first().size() < 3) {
            return;
        }
        QVector<Coordinate> ring = rings.first();
        if (ring.size() >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) {
            ring.removeLast();
        }
        if (ring.size() < 3) {
            return;
        }
        if (geom::signedArea(ring) < 0.0) {
            std::reverse(ring.begin(), ring.end());
        }
        geom::Polygon poly(QVector<QVector<Coordinate>>{ring});
        const QVector<int> tris = poly.triangulate();
        if (tris.isEmpty()) {
            return;
        }

        struct Tri {
            DrapeVert v0;
            DrapeVert v1;
            DrapeVert v2;
            double maxEdge = 0.0;
            bool operator<(const Tri& other) const { return maxEdge < other.maxEdge; }
        };
        auto edgeLen = [](const DrapeVert& a, const DrapeVert& b) { return a.c.distance2D(b.c); };
        auto finish = [&](Tri& t) {
            t.maxEdge = std::max(edgeLen(t.v0, t.v1),
                                 std::max(edgeLen(t.v1, t.v2), edgeLen(t.v2, t.v0)));
        };
        auto makeVert = [&](const Coordinate& c) {
            DrapeVert v;
            v.c = c;
            v.z = sampleElevationZ(c, ctx);
            return v;
        };

        QVector<DrapeVert> ringVerts;
        ringVerts.reserve(ring.size());
        for (const Coordinate& c : ring) {
            ringVerts.append(makeVert(c));
        }

        const Extent ext = poly.extent();
        const double area = std::max(1e-12, ext.width() * ext.height());
        constexpr int kMaxTriangles = 16000;
        const double step = std::max(ctx.fillStep, std::sqrt(2.0 * area / kMaxTriangles));

        std::priority_queue<Tri> queue;
        for (int i = 0; i + 2 < tris.size(); i += 3) {
            Tri t;
            t.v0 = ringVerts.at(tris.at(i));
            t.v1 = ringVerts.at(tris.at(i + 1));
            t.v2 = ringVerts.at(tris.at(i + 2));
            finish(t);
            queue.push(t);
        }
        auto midpoint = [&](const DrapeVert& a, const DrapeVert& b) {
            Coordinate m((a.c.x + b.c.x) * 0.5, (a.c.y + b.c.y) * 0.5);
            DrapeVert v;
            v.c = m;
            v.z = sampleElevationZ(m, ctx);
            return v;
        };
        auto split = [&](const Tri& t) -> std::pair<Tri, Tri> {
            const double ab = edgeLen(t.v0, t.v1);
            const double bc = edgeLen(t.v1, t.v2);
            const double ca = edgeLen(t.v2, t.v0);
            Tri t1;
            Tri t2;
            if (ab >= bc && ab >= ca) {
                const DrapeVert m = midpoint(t.v0, t.v1);
                t1 = Tri{t.v0, m, t.v2, 0.0};
                t2 = Tri{m, t.v1, t.v2, 0.0};
            } else if (bc >= ca) {
                const DrapeVert m = midpoint(t.v1, t.v2);
                t1 = Tri{t.v0, t.v1, m, 0.0};
                t2 = Tri{t.v0, m, t.v2, 0.0};
            } else {
                const DrapeVert m = midpoint(t.v2, t.v0);
                t1 = Tri{t.v0, t.v1, m, 0.0};
                t2 = Tri{t.v1, t.v2, m, 0.0};
            }
            finish(t1);
            finish(t2);
            return {t1, t2};
        };
        while (!queue.empty() && static_cast<int>(queue.size()) < kMaxTriangles) {
            const Tri top = queue.top();
            if (top.maxEdge <= step) {
                break;
            }
            queue.pop();
            const auto children = split(top);
            queue.push(children.first);
            queue.push(children.second);
        }
        auto pushVert = [&](const DrapeVert& v) {
            FillVertex fv;
            const double lx = v.c.x - anchorX;
            const double ly = v.c.y - anchorY;
            fv.pos[0] = static_cast<float>(lx);
            fv.pos[1] = static_cast<float>(ly);
            fv.pos[2] = static_cast<float>(v.z);
            fv.uv[0] = pattern.isNull() ? 0.0f : static_cast<float>(lx / patternWorld);
            fv.uv[1] = pattern.isNull() ? 0.0f : static_cast<float>(-ly / patternWorld);
            vertices.append(fv);
        };
        while (!queue.empty()) {
            const Tri t = queue.top();
            queue.pop();
            pushVert(t.v0);
            pushVert(t.v1);
            pushVert(t.v2);
        }
    };

    auto visit = [&](const geom::Geometry& g, auto&& self) -> void {
        switch (g.type()) {
        case GeometryType::Polygon: {
            const auto& poly = static_cast<const geom::Polygon&>(g);
            appendRings(poly.rings());
            break;
        }
        case GeometryType::MultiPolygon: {
            const auto& mp = static_cast<const geom::MultiPolygon&>(g);
            for (const auto& rings : mp.polygons()) {
                appendRings(rings);
            }
            break;
        }
        case GeometryType::Circle: {
            const auto& circle = static_cast<const geom::Circle&>(g);
            const QVector<Coordinate> ring = circleRingWorld(circle);
            if (!ring.isEmpty()) {
                appendRings(QVector<QVector<Coordinate>>{ring});
            }
            break;
        }
        case GeometryType::GeometryCollection: {
            const auto& gc = static_cast<const geom::GeometryCollection&>(g);
            for (const auto& child : gc.geometries()) {
                if (child) {
                    self(*child, self);
                }
            }
            break;
        }
        default:
            break;
        }
    };
    visit(geometry, visit);
    if (vertices.isEmpty()) {
        return;
    }
    gl_->glGenVertexArrays(1, &entry.fillVao);
    gl_->glGenBuffers(1, &entry.fillVbo);
    gl_->glBindVertexArray(entry.fillVao);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, entry.fillVbo);
    gl_->glBufferData(GL_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(vertices.size() * sizeof(FillVertex)),
                      vertices.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(FillVertex),
                               reinterpret_cast<void*>(offsetof(FillVertex, pos)));
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(FillVertex),
                               reinterpret_cast<void*>(offsetof(FillVertex, uv)));
    gl_->glBindVertexArray(0);
    entry.fillVertexCount = vertices.size();
}

void VectorGlRenderer::buildLineMesh(MeshEntry& entry, const style::Style& style,
                                     const geom::Geometry& geometry, const BuildContext& ctx,
                                     double anchorX, double anchorY)
{
    if (!style.stroke || !(style.stroke->width > 0.0f) || !style.stroke->color.isValid()
        || style.stroke->color.alpha() <= 0) {
        return;
    }
    QVector<LineVertex> vertices;
    QVector<unsigned int> indices;

    struct LocalPos {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };
    auto appendPolyline = [&](const QVector<Coordinate>& rawCoords, bool closed) {
        const QVector<Coordinate> coords = densifyLine(rawCoords, ctx.lineStep, closed);
        if (coords.size() < 2) {
            return;
        }
        const int n = coords.size();
        QVector<LocalPos> local;
        local.reserve(n);
        for (const Coordinate& c : coords) {
            LocalPos p;
            p.x = static_cast<float>(c.x - anchorX);
            p.y = static_cast<float>(c.y - anchorY);
            p.z = static_cast<float>(sampleElevationZ(c, ctx));
            local.append(p);
        }
        QVector<double> dist(n, 0.0);
        for (int i = 1; i < n; ++i) {
            dist[i] = dist[i - 1] + coords.at(i - 1).distance2D(coords.at(i));
        }
        const int baseVertex = vertices.size();
        for (int i = 0; i < n; ++i) {
            LocalPos prev = local.at(i);
            LocalPos next = local.at(i);
            if (closed) {
                if (i > 0) {
                    prev = local.at(i - 1);
                }
                if (i + 1 < n) {
                    next = local.at(i + 1);
                }
            } else {
                if (i > 0) {
                    prev = local.at(i - 1);
                }
                if (i + 1 < n) {
                    next = local.at(i + 1);
                }
            }
            float cap = 0.0f;
            if (!closed) {
                if (i == 0) {
                    cap = -1.0f;
                } else if (i == n - 1) {
                    cap = 1.0f;
                }
            }
            for (int sideIdx = 0; sideIdx < 2; ++sideIdx) {
                LineVertex v;
                v.pos[0] = local.at(i).x;
                v.pos[1] = local.at(i).y;
                v.pos[2] = local.at(i).z;
                v.prev[0] = prev.x;
                v.prev[1] = prev.y;
                v.prev[2] = prev.z;
                v.next[0] = next.x;
                v.next[1] = next.y;
                v.next[2] = next.z;
                v.side = sideIdx == 0 ? -1.0f : 1.0f;
                v.dist = static_cast<float>(dist.at(i));
                v.cap = cap;
                vertices.append(v);
            }
        }
        const int segCount = closed ? n : n - 1;
        for (int i = 0; i < segCount; ++i) {
            const int i0 = baseVertex + i * 2;
            const int i1 = i0 + 1;
            const int ni = (i + 1 == n) ? 0 : (i + 1);
            const int i2 = baseVertex + ni * 2;
            const int i3 = i2 + 1;
            indices << static_cast<unsigned int>(i0) << static_cast<unsigned int>(i2)
                    << static_cast<unsigned int>(i1);
            indices << static_cast<unsigned int>(i1) << static_cast<unsigned int>(i2)
                    << static_cast<unsigned int>(i3);
        }
    };

    auto visit = [&](const geom::Geometry& g, auto&& self) -> void {
        switch (g.type()) {
        case GeometryType::LineString: {
            const auto& ls = static_cast<const geom::LineString&>(g);
            appendPolyline(ls.coordinates(), false);
            break;
        }
        case GeometryType::MultiLineString: {
            const auto& mls = static_cast<const geom::MultiLineString&>(g);
            for (const auto& line : mls.lines()) {
                appendPolyline(line, false);
            }
            break;
        }
        case GeometryType::Polygon: {
            const auto& poly = static_cast<const geom::Polygon&>(g);
            for (const auto& ring : poly.rings()) {
                appendPolyline(ring, true);
            }
            break;
        }
        case GeometryType::MultiPolygon: {
            const auto& mp = static_cast<const geom::MultiPolygon&>(g);
            for (const auto& rings : mp.polygons()) {
                for (const auto& ring : rings) {
                    appendPolyline(ring, true);
                }
            }
            break;
        }
        case GeometryType::Circle: {
            const auto& circle = static_cast<const geom::Circle&>(g);
            const QVector<Coordinate> ring = circleRingWorld(circle);
            if (!ring.isEmpty()) {
                appendPolyline(ring, true);
            }
            break;
        }
        case GeometryType::GeometryCollection: {
            const auto& gc = static_cast<const geom::GeometryCollection&>(g);
            for (const auto& child : gc.geometries()) {
                if (child) {
                    self(*child, self);
                }
            }
            break;
        }
        default:
            break;
        }
    };
    visit(geometry, visit);
    if (vertices.isEmpty() || indices.isEmpty()) {
        return;
    }
    gl_->glGenVertexArrays(1, &entry.lineVao);
    gl_->glGenBuffers(1, &entry.lineVbo);
    gl_->glGenBuffers(1, &entry.lineEbo);
    gl_->glBindVertexArray(entry.lineVao);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, entry.lineVbo);
    gl_->glBufferData(GL_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(vertices.size() * sizeof(LineVertex)),
                      vertices.constData(), GL_STATIC_DRAW);
    gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, entry.lineEbo);
    gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                      indices.constData(), GL_STATIC_DRAW);
    const GLsizei stride = static_cast<GLsizei>(sizeof(LineVertex));
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, pos)));
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, prev)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, next)));
    gl_->glEnableVertexAttribArray(3);
    gl_->glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, side)));
    gl_->glEnableVertexAttribArray(4);
    gl_->glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, dist)));
    gl_->glEnableVertexAttribArray(5);
    gl_->glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(offsetof(LineVertex, cap)));
    gl_->glBindVertexArray(0);
    entry.lineIndexCount = indices.size();
}

VectorGlRenderer::MeshEntry& VectorGlRenderer::ensureMesh(
    const Map& map, const Feature& feature, int styleIndex, const style::Style& style,
    const geom::Geometry& geometry, const QString& featureKey, const BuildContext& ctx,
    double anchorX, double anchorY)
{
    Q_UNUSED(map);
    Q_UNUSED(feature);
    QString prefix = featureKey;
    prefix += QLatin1Char('|');
    prefix += QString::number(styleIndex);
    prefix += QLatin1Char('|');
    prefix += QString::number(reinterpret_cast<quintptr>(&geometry), 16);
    prefix += QLatin1Char('|');
    if (motionActive_) {
        // 运动期：复用同一要素已缓存的任意 LOD，避免随连续缩放步长每帧重建。
        auto m = motionKeyMap_.constFind(prefix);
        if (m != motionKeyMap_.constEnd()) {
            auto cached = meshCache_.find(m.value());
            if (cached != meshCache_.end()) {
                cached.value().lastUsed = ++useClock_;
                return cached.value();
            }
            motionKeyMap_.erase(m);
        }
        for (auto it = meshCache_.begin(); it != meshCache_.end(); ++it) {
            if (it.key().startsWith(prefix)) {
                it.value().lastUsed = ++useClock_;
                motionKeyMap_.insert(prefix, it.key());
                return it.value();
            }
        }
    }
    QString key = prefix;
    key += QString::number(std::llround(ctx.fillStep * 100.0));
    key += QLatin1Char('|');
    key += QString::number(ctx.terrainRevision);
    auto it = meshCache_.find(key);
    if (it != meshCache_.end()) {
        it.value().lastUsed = ++useClock_;
        if (motionActive_) {
            motionKeyMap_.insert(prefix, key);
        }
        return it.value();
    }
    MeshEntry entry;
    entry.anchorX = anchorX;
    entry.anchorY = anchorY;
    entry.lastUsed = ++useClock_;
    buildFillMesh(entry, style, geometry, ctx, anchorX, anchorY);
    buildLineMesh(entry, style, geometry, ctx, anchorX, anchorY);
    auto inserted = meshCache_.insert(key, entry);
    if (motionActive_) {
        motionKeyMap_.insert(prefix, key);
    }
    return inserted.value();
}

void VectorGlRenderer::trimMeshCache()
{
    while (meshCache_.size() > meshCacheCapacity_) {
        auto victim = meshCache_.end();
        quint64 oldest = std::numeric_limits<quint64>::max();
        for (auto it = meshCache_.begin(); it != meshCache_.end(); ++it) {
            if (it.value().lastUsed > frameStartClock_) {
                continue;
            }
            if (it.value().lastUsed < oldest) {
                oldest = it.value().lastUsed;
                victim = it;
            }
        }
        if (victim == meshCache_.end()) {
            break;
        }
        destroyMeshEntry(victim.value());
        meshCache_.erase(victim);
    }
}

void VectorGlRenderer::draw(const Map& map, const MapCamera& camera)
{
    drawnThisFrame_ = false;
    if (!ready_ || !enabled_ || !gl_ || !terrain_ || !terrain_->isValid()) {
        return;
    }
    const View* view = map.view();
    if (!view || view->mode() != ViewMode::Mode2D || view->pitch() <= 10.0) {
        return;
    }
    const QSize viewport = camera.viewportSize();
    if (viewport.width() <= 0 || viewport.height() <= 0) {
        return;
    }
    drawnThisFrame_ = true;
    frameStartClock_ = useClock_;

    const uint64_t sig = computeDataSignature(map);
    if (!dataSignatureValid_ || sig != dataSignature_) {
        clearCaches();
        dataSignature_ = sig;
        dataSignatureValid_ = true;
    }

    const int z = std::clamp(static_cast<int>(std::lround(view->zoom())), 0, 22);
    const double zRes = view->resolution() * std::pow(2.0, view->zoom() - static_cast<double>(z));
    BuildContext ctx;
    ctx.projectionCode = view->projectionCode();
    ctx.isWebMercator =
        ctx.projectionCode.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) == 0;
    ctx.verticalExaggeration = verticalExaggeration_;
    ctx.zRes = std::max(1e-9, zRes);
    ctx.fillStep = ctx.zRes * 14.0;
    ctx.lineStep = ctx.zRes * 8.0;
    ctx.terrainRevision = terrain_->revision();

    struct LayerEntry {
        layer::VectorLayer* layer = nullptr;
        double opacity = 1.0;
    };
    QVector<LayerEntry> entries;
    std::function<void(layer::BaseLayer*, double, bool)> collect =
        [&](layer::BaseLayer* l, double parentOpacity, bool parentVisible) {
            if (!l || !l->visible() || !parentVisible) {
                return;
            }
            const double opacity = parentOpacity * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto* group = dynamic_cast<layer::LayerGroup*>(l)) {
                    for (const auto& child : group->layers()) {
                        collect(child.get(), opacity, true);
                    }
                }
            } else if (auto* vl = dynamic_cast<layer::VectorLayer*>(l)) {
                entries.append(LayerEntry{vl, opacity});
            }
        };
    for (const auto& layer : map.layers()) {
        collect(layer.get(), 1.0, true);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const LayerEntry& a, const LayerEntry& b) {
                         return a.layer->zIndex() < b.layer->zIndex();
                     });

    gl_->glEnable(GL_DEPTH_TEST);
    gl_->glDepthFunc(GL_LEQUAL);
    gl_->glDepthMask(GL_FALSE);
    gl_->glDisable(GL_CULL_FACE);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl_->glEnable(GL_POLYGON_OFFSET_FILL);
    gl_->glPolygonOffset(-1.0f, -1.0f);

    const double styleResolution = std::max(1e-12, view->resolution());
    const double zoomForRange = view->zoom();
    const GLint fillLocMvp = gl_->glGetUniformLocation(progFill_, "uMVP");
    const GLint fillLocColor = gl_->glGetUniformLocation(progFill_, "uColor");
    const GLint fillLocUsePattern = gl_->glGetUniformLocation(progFill_, "uUsePattern");
    const GLint fillLocPattern = gl_->glGetUniformLocation(progFill_, "uPattern");
    const GLint lineLocMvp = gl_->glGetUniformLocation(progLine_, "uMVP");
    const GLint lineLocViewport = gl_->glGetUniformLocation(progLine_, "uViewport");
    const GLint lineLocWidth = gl_->glGetUniformLocation(progLine_, "uWidthPx");
    const GLint lineLocCapExtend = gl_->glGetUniformLocation(progLine_, "uCapExtendPx");
    const GLint lineLocColor = gl_->glGetUniformLocation(progLine_, "uColor");
    const GLint lineLocInvRes = gl_->glGetUniformLocation(progLine_, "uInvResolution");
    const GLint lineLocDashCount = gl_->glGetUniformLocation(progLine_, "uDashCount");
    const GLint lineLocDash = gl_->glGetUniformLocation(progLine_, "uDash[0]");
    const GLint lineLocDashOffset = gl_->glGetUniformLocation(progLine_, "uDashOffset");

    for (const LayerEntry& le : entries) {
        layer::VectorLayer* vl = le.layer;
        if (!vl || !vl->source() || le.opacity <= 0.0) {
            continue;
        }
        if (zoomForRange < vl->minZoom() || zoomForRange > vl->maxZoom()) {
            continue;
        }
        for (const auto& feature : vl->source()->features()) {
            if (!feature || !feature->geometry() || feature->geometry()->isEmpty()) {
                continue;
            }
            if (!vl->acceptsFeature(*feature, map.view() ? map.view()->resolution() : 1.0)) {
                continue;
            }
            const geom::Geometry& geometry = *feature->geometry();
            if (geometry.type() == GeometryType::Point || geometry.type() == GeometryType::MultiPoint) {
                continue;
            }
            const Extent ext = geometry.extent();
            const Coordinate anchor = ext.isValid() ? ext.center() : Coordinate(0.0, 0.0);
            style::StyleList styles = vl->resolveStyles(*feature, styleResolution);
            if (styles.isEmpty()) {
                continue;
            }
            if (styles.size() > 1) {
                std::stable_sort(styles.begin(), styles.end(),
                                 [](const style::Style& a, const style::Style& b) {
                                     return a.zIndex < b.zIndex;
                                 });
            }
            const QString featureKey = !feature->id().isEmpty()
                ? feature->id()
                : QString::number(reinterpret_cast<quintptr>(feature.get()), 16);
            for (int si = 0; si < styles.size(); ++si) {
                const style::Style& st = styles.at(si);
                const bool needFill = st.fill && fillHasContent(*st.fill);
                const bool needLine = st.stroke && st.stroke->width > 0.0f
                    && st.stroke->color.isValid() && st.stroke->color.alpha() > 0;
                if (!needFill && !needLine) {
                    continue;
                }
                MeshEntry& entry = ensureMesh(map, *feature, si, st, geometry, featureKey, ctx,
                                              anchor.x, anchor.y);
                entry.lastUsed = ++useClock_;
                QMatrix4x4 mvp = camera.viewProjection();
                mvp.translate(static_cast<float>(anchor.x - camera.origin().x),
                              static_cast<float>(anchor.y - camera.origin().y), 0.0f);

                if (entry.fillVertexCount > 0 && needFill) {
                    gl_->glUseProgram(progFill_);
                    gl_->glUniformMatrix4fv(fillLocMvp, 1, GL_FALSE, mvp.constData());
                    gl_->glUniform1i(fillLocPattern, 0);
                    if (!st.fill->pattern.isNull()) {
                        const GLuint tex = patternTexture(st.fill->pattern, nullptr);
                        gl_->glActiveTexture(GL_TEXTURE0);
                        gl_->glBindTexture(GL_TEXTURE_2D, tex);
                        gl_->glUniform1i(fillLocUsePattern, 1);
                        gl_->glUniform4f(fillLocColor, 1.0f, 1.0f, 1.0f,
                                         static_cast<float>(le.opacity));
                    } else {
                        const SimpleColor c = colorFromQColor(st.fill->color, le.opacity);
                        gl_->glUniform1i(fillLocUsePattern, 0);
                        gl_->glUniform4f(fillLocColor, c.r, c.g, c.b, c.a);
                    }
                    gl_->glBindVertexArray(entry.fillVao);
                    gl_->glDrawArrays(GL_TRIANGLES, 0, entry.fillVertexCount);
                }
                if (entry.lineIndexCount > 0 && needLine) {
                    gl_->glUseProgram(progLine_);
                    gl_->glUniformMatrix4fv(lineLocMvp, 1, GL_FALSE, mvp.constData());
                    gl_->glUniform2f(lineLocViewport, static_cast<float>(viewport.width()),
                                     static_cast<float>(viewport.height()));
                    gl_->glUniform1f(lineLocWidth, st.stroke->width);
                    const bool roundishCap = st.stroke->lineCap != Qt::FlatCap;
                    gl_->glUniform1f(lineLocCapExtend, roundishCap ? st.stroke->width * 0.5f : 0.0f);
                    const SimpleColor c = colorFromQColor(st.stroke->color, le.opacity);
                    gl_->glUniform4f(lineLocColor, c.r, c.g, c.b, c.a);
                    gl_->glUniform1f(lineLocInvRes, static_cast<float>(1.0 / styleResolution));
                    float dash[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                    int dashCount = std::min(8, static_cast<int>(st.stroke->lineDash.size()));
                    for (int i = 0; i < dashCount; ++i) {
                        dash[i] = std::max(0.0f, st.stroke->lineDash.at(i));
                    }
                    if (dashCount > 0 && (dashCount % 2) == 1 && dashCount < 8) {
                        dash[dashCount] = dash[dashCount - 1];
                        ++dashCount;
                    }
                    gl_->glUniform1i(lineLocDashCount, dashCount);
                    if (dashCount > 0) {
                        gl_->glUniform1fv(lineLocDash, dashCount, dash);
                    }
                    gl_->glUniform1f(lineLocDashOffset, st.stroke->lineDashOffset);
                    gl_->glBindVertexArray(entry.lineVao);
                    gl_->glDrawElements(GL_TRIANGLES, entry.lineIndexCount, GL_UNSIGNED_INT,
                                        nullptr);
                }
            }
        }
    }

    gl_->glBindVertexArray(0);
    gl_->glUseProgram(0);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glDisable(GL_POLYGON_OFFSET_FILL);
    gl_->glDepthMask(GL_TRUE);
    trimMeshCache();
}

} // namespace render
} // namespace maplite
