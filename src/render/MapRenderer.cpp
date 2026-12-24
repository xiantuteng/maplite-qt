#include "maplite/render/MapRenderer.h"
#include "maplite/layer/GpuPointLayer.h"

#include "maplite/core/Ecef.h"
#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/RayPicker.h"
#include "maplite/render/TerrainMeshBuilder.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/TileCoord.h"
#include "maplite/source/VectorSource.h"

#include <QImage>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace maplite {
namespace render {
namespace {

const char* kSkyVS = R"(#version 330 core
layout(location=0) in vec2 aPos;
out vec2 vUV;
void main(){
  vUV = aPos * 0.5 + 0.5;
  gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char* kSkyFS = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform vec3 uTop;
uniform vec3 uBottom;
void main(){
  float h = smoothstep(0.42, 1.0, vUV.y);
  FragColor = vec4(mix(uBottom, uTop, h), 1.0);
}
)";

const char* kTerrainVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
uniform mat4 uMVP;
uniform vec4 uUvRect;
out vec3 vN;
out vec2 vUV;
out float vElev;
out float vDist;
out float vScreenY;
void main(){
  vN = aNormal;
  vUV = uUvRect.xy + aUV * uUvRect.zw;
  vElev = aPos.z;
  vDist = length(aPos.xy);
  vec4 clip = uMVP * vec4(aPos, 1.0);
  vScreenY = (clip.y / max(clip.w, 1e-4)) * 0.5 + 0.5;
  gl_Position = clip;
}
)";

const char* kTerrainFS = R"(#version 330 core
in vec3 vN;
in vec2 vUV;
in float vElev;
in float vDist;
in float vScreenY;
out vec4 FragColor;
uniform sampler2D uTex;
uniform int uMode; // 0 imagery, 1 hypsometric, 2 hillshade
uniform vec3 uLightDir;
uniform float uOpacity;
uniform int uFogEnabled;
uniform float uFogStartY;
uniform float uHorizonY;
uniform float uHorizonStrength;
uniform vec3 uSkyTop;
uniform vec3 uSkyBottom;
void main(){
  vec3 n = normalize(vN);
  float ndl = max(dot(n, normalize(uLightDir)), 0.15);
  vec4 tex = texture(uTex, vUV);
  vec3 hypo = mix(vec3(0.15,0.45,0.20), vec3(0.85,0.75,0.55), clamp(vElev/800.0, 0.0, 1.0));
  vec3 color;
  if (uMode == 1) color = hypo * ndl;
  else if (uMode == 2) color = vec3(ndl);
  else color = tex.rgb * ndl;
  float alpha = uOpacity * (uMode == 0 ? tex.a : 1.0);
  if (uFogEnabled == 1) {
    // Soft Amap-style horizon haze. Low tilt keeps a pale, translucent wash over
    // the map; steeper tilt widens the band and blends into the sky backdrop.
    float rawT = smoothstep(uFogStartY, uHorizonY, vScreenY);
    float fogT = rawT * uHorizonStrength;
    float skyH = smoothstep(0.42, 1.0, clamp(vScreenY, 0.0, 1.0));
    vec3 skyCol = mix(uSkyBottom, uSkyTop, skyH);
    color = mix(color, skyCol, fogT);
    float skyFade = smoothstep(0.55, 1.0, uHorizonStrength);
    alpha *= (1.0 - smoothstep(0.55, 1.0, rawT) * skyFade);
  }
  FragColor = vec4(color, alpha);
}
)";

const char* kModelVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vN;
out vec2 vUV;
out vec3 vWorld;
void main(){
  vec4 w = uModel * vec4(aPos, 1.0);
  vWorld = w.xyz;
  vN = mat3(uModel) * aNormal;
  vUV = aUV;
  gl_Position = uMVP * w;
}
)";

const char* kModelFS = R"(#version 330 core
in vec3 vN;
in vec2 vUV;
in vec3 vWorld;
out vec4 FragColor;
uniform vec3 uDiffuse;
uniform vec3 uAmbient;
uniform vec3 uSpecular;
uniform float uShininess;
uniform vec3 uLightDir;
uniform vec3 uEye;
uniform int uSelected;
void main(){
  vec3 n = normalize(vN);
  vec3 l = normalize(uLightDir);
  float ndl = max(dot(n, l), 0.0);
  vec3 v = normalize(uEye - vWorld);
  vec3 h = normalize(l + v);
  float spec = pow(max(dot(n, h), 0.0), uShininess);
  vec3 color = uAmbient + uDiffuse * ndl + uSpecular * spec;
  if (uSelected == 1) color = mix(color, vec3(1.0, 0.85, 0.2), 0.35);
  FragColor = vec4(color, 1.0);
}
)";

const char* kGlobeVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
uniform mat4 uMVP;
out vec3 vN;
out vec3 vPos;
out vec2 vUV;
void main(){
  vN = aNormal;
  vPos = aPos;
  vUV = aUV;
  gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kGlobeFS = R"(#version 330 core
in vec3 vN;
in vec3 vPos;
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uTex;
uniform vec4 uUvRect;
uniform vec3 uLightDir;
uniform vec3 uEye;
uniform float uOpacity;
uniform int uHasTerrain;
void main(){
  vec3 n = normalize(vN);
  vec3 l = normalize(uLightDir);
  vec3 v = normalize(uEye - vPos);
  float ndl = max(dot(n, l), 0.0);
  float rim = pow(1.0 - max(dot(n, v), 0.0), 3.0);
  vec2 uv = uUvRect.xy + vUV * uUvRect.zw;
  vec3 tex = texture(uTex, uv).rgb;
  vec3 col;
  if (uHasTerrain == 1) {
    float hillshade = 0.38 + 0.72 * ndl;
    vec3 shadeTint = mix(vec3(0.82, 0.89, 1.03), vec3(1.04, 1.02, 0.97), ndl);
    float slope = 1.0 - max(dot(n, normalize(vPos)), 0.0);
    float ao = 1.0 - clamp(slope * 0.70, 0.0, 0.34);
    col = tex * hillshade * shadeTint * ao + vec3(0.28, 0.56, 0.98) * rim * 0.35;
  } else {
    float light = 0.68 + 0.32 * ndl;
    col = tex * light + vec3(0.28, 0.56, 0.98) * rim * 0.35;
  }
  FragColor = vec4(col, uOpacity);
}
)";

const char* kAtmoVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
uniform mat4 uMVP;
out vec3 vN;
out vec3 vPos;
void main(){
  vN = aNormal;
  vPos = aPos;
  gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kAtmoFS = R"(#version 330 core
in vec3 vN;
in vec3 vPos;
out vec4 FragColor;
uniform vec3 uEye;
void main(){
  vec3 n = normalize(vN);
  vec3 v = normalize(uEye - vPos);
  float intensity = pow(clamp(0.65 - dot(-n, v), 0.0, 1.0), 3.0);
  FragColor = vec4(0.32, 0.62, 1.0, intensity * 0.75);
}
)";

const char* kStarVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aColor;
layout(location=2) in float aSize;
uniform mat4 uVP;
uniform float uPointScale;
out vec3 vColor;
out float vSize;
void main(){
  vColor = aColor;
  vSize = aSize;
  gl_PointSize = aSize * uPointScale;
  vec4 clip = uVP * vec4(aPos, 1.0);
  gl_Position = clip;
}
)";

const char* kStarFS = R"(#version 330 core
in vec3 vColor;
in float vSize;
uniform int uMode; // 0 star dot, 1 galaxy glow, 2 hover ring
out vec4 FragColor;
void main(){
  vec2 d = gl_PointCoord - vec2(0.5);
  float r = length(d) * 2.0;
  if (r > 1.0) discard;
  if (uMode == 2) {
    float ring = smoothstep(0.70, 0.78, r) * (1.0 - smoothstep(0.86, 0.96, r));
    float core = exp(-r * r * 5.0) * 0.45;
    FragColor = vec4(mix(vColor, vec3(0.45, 0.90, 1.0), 0.75), clamp(ring + core, 0.0, 1.0));
  } else if (uMode == 1) {
    float halo = pow(1.0 - r, 1.8) * 0.85;
    float core = exp(-r * r * 10.0) * 1.1;
    vec3 col = mix(vColor, vec3(1.0), clamp(core * 0.55, 0.0, 0.7));
    FragColor = vec4(col, clamp(halo + core, 0.0, 1.0));
  } else {
    float halo = pow(1.0 - r, 1.15) * 0.8;
    float core = exp(-r * r * 8.0) * 1.0;
    FragColor = vec4(vColor, clamp(halo * 0.55 + core, 0.0, 1.0));
  }
}
)";

QVector3D spherePointFromLonLat(double lonDeg, double latDeg, double radius = 1.0)
{
    const double lon = lonDeg * proj::kPi / 180.0;
    const double lat = latDeg * proj::kPi / 180.0;
    const double cl = std::cos(lat);
    return QVector3D(static_cast<float>(radius * cl * std::cos(lon)),
                     static_cast<float>(radius * cl * std::sin(lon)),
                     static_cast<float>(radius * std::sin(lat)));
}

QVector3D ellipsoidPointFromLonLat(double lonDeg, double latDeg, double heightMeters = 0.0)
{
    const proj::Vec3d e = proj::ecefFromGeodetic(lonDeg, latDeg, heightMeters);
    const double invA = 1.0 / proj::kWgs84A;
    return QVector3D(static_cast<float>(e.x * invA), static_cast<float>(e.y * invA),
                     static_cast<float>(e.z * invA));
}

QVector3D geodeticUpVector(double lonDeg, double latDeg)
{
    const proj::Vec3d u = proj::geodeticUp(lonDeg, latDeg);
    return QVector3D(static_cast<float>(u.x), static_cast<float>(u.y), static_cast<float>(u.z));
}

double mercatorYToLatDeg(double yMerc)
{
    const double rad = yMerc / proj::kEarthRadius;
    return (2.0 * std::atan(std::exp(rad)) - proj::kPi * 0.5) * 180.0 / proj::kPi;
}

GLuint compileShader(QOpenGLFunctions_3_3_Core* gl, GLenum type, const char* src)
{
    GLuint s = gl->glCreateShader(type);
    gl->glShaderSource(s, 1, &src, nullptr);
    gl->glCompileShader(s);
    return s;
}

struct HorizonPalette {
    float reveal = 0.0f;
    float strength = 0.0f;
    float topR = 0.0f, topG = 0.0f, topB = 0.0f;
    float botR = 0.0f, botG = 0.0f, botB = 0.0f;
};

HorizonPalette horizonPalette(double pitchDeg)
{
    HorizonPalette p;
    const float pitchNorm =
        static_cast<float>(std::clamp(pitchDeg / 75.0, 0.0, 1.0));
    // Hold back the blue sky until the view is genuinely tilted; Amap-style
    // shallow/mid tilt is mostly a very pale mist wash over the map.
    const float t = std::clamp((pitchNorm - 0.33f) / 0.67f, 0.0f, 1.0f);
    p.reveal = t * t * (3.0f - 2.0f * t);
    // Translucent wash at shallow tilt, strengthening smoothly at steep tilt.
    p.strength = 0.15f + 0.85f * p.reveal;
    const float r = p.reveal;
    p.topR = 0.93f + (0.62f - 0.93f) * r;
    p.topG = 0.96f + (0.76f - 0.96f) * r;
    p.topB = 0.985f + (0.91f - 0.985f) * r;
    p.botR = 0.97f + (0.93f - 0.97f) * r;
    p.botG = 0.985f + (0.96f - 0.985f) * r;
    p.botB = 0.995f + (0.985f - 0.995f) * r;
    return p;
}

/** Wrap a tile X index into [0, count) so repeated world copies reuse canonical tiles. */
int wrapTileIndex(int index, int count)
{
    if (count <= 0) {
        return index;
    }
    const int m = index % count;
    return m < 0 ? m + count : m;
}

} // namespace

MapRenderer::~MapRenderer()
{
    release();
}

bool MapRenderer::compileProgram(const char* vs, const char* fs, GLuint& outProgram)
{
    const GLuint v = compileShader(gl_, GL_VERTEX_SHADER, vs);
    const GLuint f = compileShader(gl_, GL_FRAGMENT_SHADER, fs);
    outProgram = gl_->glCreateProgram();
    gl_->glAttachShader(outProgram, v);
    gl_->glAttachShader(outProgram, f);
    gl_->glLinkProgram(outProgram);
    gl_->glDeleteShader(v);
    gl_->glDeleteShader(f);
    GLint ok = 0;
    gl_->glGetProgramiv(outProgram, GL_LINK_STATUS, &ok);
    return ok == GL_TRUE;
}

bool MapRenderer::initialize(QOpenGLFunctions_3_3_Core* gl)
{
    if (!gl) {
        return false;
    }
    release();
    gl_ = gl;
    if (!compileProgram(kSkyVS, kSkyFS, progSky_)
        || !compileProgram(kTerrainVS, kTerrainFS, progTerrain_)
        || !compileProgram(kGlobeVS, kGlobeFS, progGlobe_)
        || !compileProgram(kAtmoVS, kAtmoFS, progAtmo_)
        || !compileProgram(kStarVS, kStarFS, progStars_)
        || !compileProgram(kModelVS, kModelFS, progModel_)) {
        release();
        return false;
    }
    {
        static const char* kGpuPointVS =
            "#version 330 core\n"
            "layout(location=0) in vec3 aPos;\n"
            "layout(location=1) in vec4 aColor;\n"
            "layout(location=2) in float aSize;\n"
            "uniform mat4 uVP;\n"
            "out vec4 vColor;\n"
            "void main(){ gl_Position = uVP * vec4(aPos, 1.0); gl_PointSize = aSize; vColor = aColor; }\n";
        static const char* kGpuPointFS =
            "#version 330 core\n"
            "in vec4 vColor;\n"
            "out vec4 fragColor;\n"
            "void main(){ vec2 d = gl_PointCoord - vec2(0.5); if (dot(d,d) > 0.25) discard; fragColor = vColor; }\n";
        if (!compileProgram(kGpuPointVS, kGpuPointFS, progGpuPoints_)) {
            release();
            return false;
        }
        gl_->glGenVertexArrays(1, &gpuPointVao_);
        gl_->glGenBuffers(1, &gpuPointVbo_);
        gl_->glBindVertexArray(gpuPointVao_);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, gpuPointVbo_);
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                                   reinterpret_cast<void*>(3 * sizeof(float)));
        gl_->glEnableVertexAttribArray(2);
        gl_->glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                                   reinterpret_cast<void*>(7 * sizeof(float)));
        gl_->glBindVertexArray(0);
    }
    if (!vectorGl_.initialize(gl_)) {
        release();
        return false;
    }
    if (!tile3d_.initialize(gl_)) {
        release();
        return false;
    }
    vectorGl_.setTerrainSource(terrain_);
    vectorGl_.setVerticalExaggeration(verticalExaggeration_);

    // Fullscreen quad for sky (-1..1)
    const float sky[] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
    gl_->glGenVertexArrays(1, &skyVao_);
    gl_->glGenBuffers(1, &skyVbo_);
    gl_->glBindVertexArray(skyVao_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, skyVbo_);
    gl_->glBufferData(GL_ARRAY_BUFFER, sizeof(sky), sky, GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

    // Unit tile quad in local XY with UV (positions filled per-tile via uniforms or dynamic VBO)
    gl_->glGenVertexArrays(1, &quadVao_);
    gl_->glGenBuffers(1, &quadVbo_);
    gl_->glBindVertexArray(quadVao_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    gl_->glBufferData(GL_ARRAY_BUFFER, 8 * 8 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(6 * sizeof(float)));

    atmosphereMesh_ = buildAtmosphereMesh(160, 80, 1.038f);
    northCapMesh_ = buildPolarCapMesh(true, 160);
    southCapMesh_ = buildPolarCapMesh(false, 160);
    initCelestialCatalog();
    // 检测各向异性过滤扩展，供高分屏倾斜视角下保持文字/纹理清晰。
    anisotropySupported_ = false;
    maxAnisotropy_ = 0.0f;
    GLint numExtensions = 0;
    gl_->glGetIntegerv(GL_NUM_EXTENSIONS, &numExtensions);
    for (GLint i = 0; i < numExtensions; ++i) {
        const auto* ext = reinterpret_cast<const char*>(gl_->glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (ext && std::strstr(ext, "GL_EXT_texture_filter_anisotropic")) {
            anisotropySupported_ = true;
            // 只查询一次最大各向异性值，避免每张瓦片上传时触发同步状态查询。
            GLfloat maxAniso = 1.f;
            gl_->glGetFloatv(0x84FF /*GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT*/, &maxAniso);
            maxAnisotropy_ = std::min<GLfloat>(8.f, maxAniso);
            break;
        }
    }
    ready_ = true;
    fadeTimer_.start();
    return true;
}

void MapRenderer::release()
{
    if (tile3d_.isReady()) {
        tile3d_.release();
    }
    if (vectorGl_.isReady()) {
        vectorGl_.release();
    }
    if (!gl_) {
        ready_ = false;
        return;
    }
    for (auto it = textureCache_.begin(); it != textureCache_.end(); ++it) {
        destroyTexture(it.value());
    }
    textureCache_.clear();
    for (auto it = terrainOverlayCache_.begin(); it != terrainOverlayCache_.end(); ++it) {
        destroyTexture(it.value());
    }
    terrainOverlayCache_.clear();
    for (auto it = terrainMeshCache_.begin(); it != terrainMeshCache_.end(); ++it) {
        destroyMesh(it->mesh);
    }
    terrainMeshCache_.clear();
    for (auto it = globeMeshCache_.begin(); it != globeMeshCache_.end(); ++it) {
        destroyMesh(it->mesh);
    }
    globeMeshCache_.clear();
    for (auto it = terrain2DMeshCache_.begin(); it != terrain2DMeshCache_.end(); ++it) {
        destroyMesh(it->mesh);
    }
    terrain2DMeshCache_.clear();
    destroyMesh(atmosphereMesh_);
    destroyMesh(northCapMesh_);
    destroyMesh(southCapMesh_);
    if (placeholderTexture_.id) {
        destroyTexture(placeholderTexture_);
    }
    placeholderTexture_ = {};
    deferredTileUploads_ = false;
    inlineUploadsThisFrame_ = 0;
    motionBaseZooms_.clear();
    if (starVbo_) {
        gl_->glDeleteBuffers(1, &starVbo_);
        starVbo_ = 0;
    }
    if (starVao_) {
        gl_->glDeleteVertexArrays(1, &starVao_);
        starVao_ = 0;
    }
    if (galaxyVbo_) {
        gl_->glDeleteBuffers(1, &galaxyVbo_);
        galaxyVbo_ = 0;
    }
    if (galaxyVao_) {
        gl_->glDeleteVertexArrays(1, &galaxyVao_);
        galaxyVao_ = 0;
    }
    starVertexCount_ = 0;
    for (ModelGpu& m : models_) {
        for (GpuMesh& mesh : m.meshes) {
            destroyMesh(mesh);
        }
    }
    models_.clear();

    auto delProg = [&](GLuint& p) {
        if (p) {
            gl_->glDeleteProgram(p);
            p = 0;
        }
    };
    delProg(progSky_);
    delProg(progTerrain_);
    delProg(progGlobe_);
    delProg(progAtmo_);
    delProg(progStars_);
    delProg(progModel_);
    delProg(progGpuPoints_);
    if (gpuPointVbo_) { gl_->glDeleteBuffers(1, &gpuPointVbo_); gpuPointVbo_ = 0; }
    if (gpuPointVao_) { gl_->glDeleteVertexArrays(1, &gpuPointVao_); gpuPointVao_ = 0; }

    auto delBuf = [&](GLuint& vao, GLuint& vbo) {
        if (vbo) {
            gl_->glDeleteBuffers(1, &vbo);
            vbo = 0;
        }
        if (vao) {
            gl_->glDeleteVertexArrays(1, &vao);
            vao = 0;
        }
    };
    delBuf(skyVao_, skyVbo_);
    delBuf(quadVao_, quadVbo_);

    ready_ = false;
    gl_ = nullptr;
    maxAnisotropy_ = 0.0f;
    anisotropySupported_ = false;
}

void MapRenderer::setMotionActive(bool active)
{
    if (motionActive_ == active) {
        return;
    }
    if (active) {
        // 记录进入运动期的当前层级：放大方向运动期间锁定该层级，
        // 仅在离开静止窗口后切换到目标层级，避免飞行途中逐层请求瓦片。
        motionBaseZooms_ = layerTileZooms_;
    } else {
        motionBaseZooms_.clear();
    }
    motionActive_ = active;
    vectorGl_.setMotionActive(active);
}

MapRenderer::GpuTexture* MapRenderer::ensurePlaceholderTexture()
{
    if (!gl_) {
        return nullptr;
    }
    if (placeholderTexture_.id == 0) {
        const int size = std::clamp(
            static_cast<int>(std::lround(256.0 * std::min(pixelRatio_, 2.0))), 256, 512);
        GpuTexture tex = uploadTexture(source::ProceduralTileGenerator::generateGrid(size));
        tex.isPlaceholder = true;
        placeholderTexture_ = tex;
    }
    return placeholderTexture_.id ? &placeholderTexture_ : nullptr;
}

bool MapRenderer::consumeInlineUploadBudget()
{
    if (inlineUploadUnlimited_) {
        ++inlineUploadsThisFrame_;
        return true;
    }
    const int maxUploads = motionActive_ ? 1 : 2;
    if (inlineUploadsThisFrame_ >= maxUploads) {
        return false;
    }
    const qint64 budgetNs = motionActive_ ? 1500000 : 2500000;
    if (inlineUploadsThisFrame_ > 0 && inlineUploadBudgetTimer_.nsecsElapsed() >= budgetNs) {
        return false;
    }
    ++inlineUploadsThisFrame_;
    return true;
}

void MapRenderer::destroyTexture(GpuTexture& tex)
{
    if (gl_ && tex.prevId) {
        gl_->glDeleteTextures(1, &tex.prevId);
    }
    if (gl_ && tex.id) {
        gl_->glDeleteTextures(1, &tex.id);
    }
    tex = {};
}

QString MapRenderer::textureKeyFor(const TileCoord& coord, const QString& layerKey) const
{
    if (layerKey.isEmpty()) {
        return QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
    }
    return QStringLiteral("%1/%2/%3/%4").arg(layerKey).arg(coord.z).arg(coord.x).arg(coord.y);
}

void MapRenderer::setTileLayers(const QVector<TileLayerConfig>& layers)
{
    tileLayers_ = layers;
    std::stable_sort(tileLayers_.begin(), tileLayers_.end(),
                     [](const TileLayerConfig& a, const TileLayerConfig& b) {
                         return a.zIndex < b.zIndex;
                     });
}

void MapRenderer::setBaseMapSource(source::XYZTileSource* source)
{
    if (!source) {
        tileLayers_.clear();
        return;
    }
    TileLayerConfig cfg;
    cfg.id = QString();
    cfg.source = source;
    cfg.opacity = 1.0;
    cfg.minZoom = 0.0;
    cfg.maxZoom = 22.0;
    cfg.zIndex = 0;
    tileLayers_ = {cfg};
}

void MapRenderer::updateTileTexture(const TileCoord& coord, const QImage& image)
{
    const QString layerId = tileLayers_.isEmpty() ? QString() : tileLayers_.first().id;
    updateTileTexture(layerId, coord, image);
}

void MapRenderer::updateTileTexture(const QString& layerId, const TileCoord& coord,
                                    const QImage& image)
{
    if (!gl_ || image.isNull()) {
        return;
    }
    if (!fadeTimer_.isValid()) {
        fadeTimer_.start();
    }
    const QString key = textureKeyFor(coord, layerId);
    GpuTexture next = uploadTexture(image);
    next.isPlaceholder = false;
    next.lastUsed = ++useClock_;
    auto it = textureCache_.find(key);
    const bool hasOld = it != textureCache_.end() && it.value().id != 0;
    if (hasOld && tileFadeEnabled()) {
        // 替换旧纹理：保留旧纹理做交叉淡入。
        if (it.value().prevId) {
            gl_->glDeleteTextures(1, &it.value().prevId);
        }
        next.prevId = it.value().id;
        next.fading = true;
        next.fadeStartMs = fadeTimer_.elapsed();
        it.value() = next;
    } else {
        if (!hasOld && tileFadeEnabled()) {
            next.fading = true;
            next.fadeStartMs = fadeTimer_.elapsed();
        }
        if (it != textureCache_.end()) {
            destroyTexture(it.value());
            it.value() = next;
        } else {
            textureCache_.insert(key, next);
        }
    }
}

void MapRenderer::clearTileTextures()
{
    layerTileZooms_.clear();
    motionBaseZooms_.clear();
    if (!gl_) {
        textureCache_.clear();
        return;
    }
    for (auto it = textureCache_.begin(); it != textureCache_.end();) {
        if (it.key() == QStringLiteral("__white__")
            || it.key() == QStringLiteral("__north_cap__")
            || it.key() == QStringLiteral("__south_cap__")) {
            ++it;
            continue;
        }
        destroyTexture(it.value());
        it = textureCache_.erase(it);
    }
}

QVector<MapRenderer::ScreenLabel> MapRenderer::takeScreenLabels()
{
    QVector<ScreenLabel> out;
    out.swap(screenLabels_);
    return out;
}

int MapRenderer::tilePixelSize() const
{
    return std::clamp(static_cast<int>(std::lround(256.0 * pixelRatio_)), 256, 1024);
}

void MapRenderer::collectTileLabels2D(const TileCoord& tc, const Extent& te, const QMatrix4x4& mvp,
                                      const QSize& vp, const Coordinate& origin, double priority,
                                      const QString& dstProjection)
{
    if (!activeSource_ || !screenLabelsEnabled_ || motionActive_) {
        return;
    }
    const QVector<source::TileLabel> labels = activeSource_->labelsForTile(tc);
    if (labels.isEmpty()) {
        return;
    }
    const bool reproject =
        dstProjection.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) != 0;
    const double spanX = te.maxX - te.minX;
    const double spanY = te.maxY - te.minY;
    for (const source::TileLabel& l : labels) {
        const double u = l.x / std::max(1.0, l.extent);
        const double v = l.y / std::max(1.0, l.extent);
        double wx = te.minX + u * spanX;
        double wy = te.maxY - v * spanY;
        if (reproject) {
            const Coordinate p =
                proj::transform(Coordinate(wx, wy), QStringLiteral("EPSG:3857"), dstProjection);
            if (!p.isFinite()) {
                continue;
            }
            wx = p.x;
            wy = p.y;
        }
        const QVector4D clip =
            mvp * QVector4D(static_cast<float>(wx - origin.x),
                            static_cast<float>(wy - origin.y), 0.f, 1.f);
        if (clip.w() <= 1e-6f) {
            continue;
        }
        const float nx = clip.x() / clip.w();
        const float ny = clip.y() / clip.w();
        if (nx < -1.05f || nx > 1.05f || ny < -1.05f || ny > 1.05f) {
            continue;
        }
        ScreenLabel sl;
        sl.pos = QPointF((nx * 0.5 + 0.5) * vp.width(), (1.0 - (ny * 0.5 + 0.5)) * vp.height());
        sl.text = l.text;
        sl.zoom = tc.z;
        sl.priority = priority;
        sl.fontSize = l.fontSize;
        sl.fontWeight = l.fontWeight;
        sl.textColor = l.textColor;
        sl.haloColor = l.haloColor;
        sl.haloWidth = l.haloWidth;
        sl.layerOrder = l.layerOrder;
        sl.sortKey = l.sortKey;
        sl.hasCustomStyle = l.hasCustomStyle;
        screenLabels_.append(sl);
    }
}

void MapRenderer::collectTileLabels3D(const TileCoord& tc, const Extent& te, const QMatrix4x4& mvp,
                                      const QSize& vp, const QVector3D& eye, double priority)
{
    if (!activeSource_ || !screenLabelsEnabled_ || motionActive_) {
        return;
    }
    const QVector<source::TileLabel> labels = activeSource_->labelsForTile(tc);
    if (labels.isEmpty()) {
        return;
    }
    const double spanX = te.maxX - te.minX;
    const double spanY = te.maxY - te.minY;
    for (const source::TileLabel& l : labels) {
        const double u = l.x / std::max(1.0, l.extent);
        const double v = l.y / std::max(1.0, l.extent);
        const double wx = te.minX + u * spanX;
        const double wy = te.maxY - v * spanY;
        const Coordinate ll = proj::toLonLat(Coordinate(wx, wy));
        const QVector3D normal = ellipsoidPointFromLonLat(ll.x, ll.y, 0.0);
        // 背面剔除：只保留朝向相机的半球上的注记。
        if (QVector3D::dotProduct(normal, eye - normal) <= 0.05f) {
            continue;
        }
        const QVector4D clip = mvp * QVector4D(normal.x(), normal.y(), normal.z(), 1.f);
        if (clip.w() <= 1e-6f) {
            continue;
        }
        const float nx = clip.x() / clip.w();
        const float ny = clip.y() / clip.w();
        if (nx < -1.05f || nx > 1.05f || ny < -1.05f || ny > 1.05f) {
            continue;
        }
        ScreenLabel sl;
        sl.pos = QPointF((nx * 0.5 + 0.5) * vp.width(), (1.0 - (ny * 0.5 + 0.5)) * vp.height());
        sl.text = l.text;
        sl.zoom = tc.z;
        sl.priority = priority;
        sl.fontSize = l.fontSize;
        sl.fontWeight = l.fontWeight;
        sl.textColor = l.textColor;
        sl.haloColor = l.haloColor;
        sl.haloWidth = l.haloWidth;
        sl.layerOrder = l.layerOrder;
        sl.sortKey = l.sortKey;
        sl.hasCustomStyle = l.hasCustomStyle;
        screenLabels_.append(sl);
    }
}

void MapRenderer::trimGpuCaches()
{
    if (!gl_) {
        return;
    }
    const auto isSpecialTexture = [](const QString& key) {
        return key == QLatin1String("__white__")
            || key == QLatin1String("__north_cap__")
            || key == QLatin1String("__south_cap__");
    };

    // Release fade backup textures for entries not rendered this frame.
    for (auto it = textureCache_.begin(); it != textureCache_.end(); ++it) {
        if (it.value().prevId && it.value().lastUsed <= frameStartClock_) {
            gl_->glDeleteTextures(1, &it.value().prevId);
            it.value().prevId = 0;
            it.value().fading = false;
        }
    }

    while (textureCache_.size() > tileTextureCacheCapacity_) {
        auto victim = textureCache_.end();
        quint64 oldest = std::numeric_limits<quint64>::max();
        for (auto it = textureCache_.begin(); it != textureCache_.end(); ++it) {
            if (isSpecialTexture(it.key()) || it.value().lastUsed > frameStartClock_) {
                continue;
            }
            if (it.value().lastUsed < oldest) {
                oldest = it.value().lastUsed;
                victim = it;
            }
        }
        if (victim == textureCache_.end()) {
            break;
        }
        destroyTexture(victim.value());
        textureCache_.erase(victim);
    }

    auto trimMeshes = [&](QHash<QString, CachedMesh>& cache, int capacity) {
        while (cache.size() > capacity) {
            auto victim = cache.end();
            quint64 oldest = std::numeric_limits<quint64>::max();
            for (auto it = cache.begin(); it != cache.end(); ++it) {
                if (it->lastUsed > frameStartClock_) {
                    continue;
                }
                if (it->lastUsed < oldest) {
                    oldest = it->lastUsed;
                    victim = it;
                }
            }
            if (victim == cache.end()) {
                break;
            }
            destroyMesh(victim->mesh);
            cache.erase(victim);
        }
    };
    trimMeshes(globeMeshCache_, globeMeshCacheCapacity_);
    trimMeshes(terrainMeshCache_, terrainMeshCacheCapacity_);
    trimMeshes(terrain2DMeshCache_, terrain2DMeshCacheCapacity_);
    while (terrainOverlayCache_.size() > tileTextureCacheCapacity_) {
        auto victim = terrainOverlayCache_.end();
        quint64 oldest = std::numeric_limits<quint64>::max();
        for (auto it = terrainOverlayCache_.begin(); it != terrainOverlayCache_.end(); ++it) {
            if (it->lastUsed > frameStartClock_) {
                continue;
            }
            if (it->lastUsed < oldest) {
                oldest = it->lastUsed;
                victim = it;
            }
        }
        if (victim == terrainOverlayCache_.end()) {
            break;
        }
        destroyTexture(victim.value());
        terrainOverlayCache_.erase(victim);
    }
}

void MapRenderer::destroyMesh(GpuMesh& mesh)
{
    if (!gl_) {
        mesh = {};
        return;
    }
    if (mesh.ebo) {
        gl_->glDeleteBuffers(1, &mesh.ebo);
    }
    if (mesh.vbo) {
        gl_->glDeleteBuffers(1, &mesh.vbo);
    }
    if (mesh.vao) {
        gl_->glDeleteVertexArrays(1, &mesh.vao);
    }
    mesh = {};
}

MapRenderer::GpuTexture MapRenderer::uploadTexture(const QImage& image)
{
    GpuTexture t;
    if (!gl_ || image.isNull()) {
        return t;
    }
    QImage img = image.convertToFormat(QImage::Format_RGBA8888);
    img = qt::flipVertical(img);
    gl_->glGenTextures(1, &t.id);
    gl_->glBindTexture(GL_TEXTURE_2D, t.id);
    // 打开 Mipmap，使高分屏缩放/倾斜时底图文字不闪烁、不发虚。
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, img.constBits());
    gl_->glGenerateMipmap(GL_TEXTURE_2D);
    if (anisotropySupported_ && maxAnisotropy_ > 1.f) {
        gl_->glTexParameterf(GL_TEXTURE_2D, 0x84FE /*GL_TEXTURE_MAX_ANISOTROPY_EXT*/,
                             maxAnisotropy_);
    }
    t.w = img.width();
    t.h = img.height();
    return t;
}

void MapRenderer::clearModels()
{
    for (ModelGpu& m : models_) {
        for (GpuMesh& mesh : m.meshes) {
            destroyMesh(mesh);
        }
    }
    models_.clear();
}

bool MapRenderer::removeModel(const QString& id)
{
    for (int i = 0; i < models_.size(); ++i) {
        if (models_.at(i).instance.id != id) {
            continue;
        }
        for (GpuMesh& mesh : models_[i].meshes) {
            destroyMesh(mesh);
        }
        models_.removeAt(i);
        return true;
    }
    return false;
}

void MapRenderer::addModel(const source::ModelInstance& instance,
                           std::shared_ptr<source::ModelAsset> asset)
{
    if (!ready_ || !asset) {
        return;
    }
    ModelGpu gpu;
    gpu.instance = instance;
    gpu.asset = std::move(asset);
    for (const source::ModelSubMesh& sm : gpu.asset->meshes) {
        GpuMesh mesh;
        gl_->glGenVertexArrays(1, &mesh.vao);
        gl_->glGenBuffers(1, &mesh.vbo);
        gl_->glGenBuffers(1, &mesh.ebo);
        gl_->glBindVertexArray(mesh.vao);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        gl_->glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(sm.vertices.size() * sizeof(source::ModelVertex)),
                          sm.vertices.data(), GL_STATIC_DRAW);
        gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
        gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(sm.indices.size() * sizeof(uint32_t)),
                          sm.indices.data(), GL_STATIC_DRAW);
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(source::ModelVertex), nullptr);
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(source::ModelVertex),
                                   reinterpret_cast<void*>(3 * sizeof(float)));
        gl_->glEnableVertexAttribArray(2);
        gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(source::ModelVertex),
                                   reinterpret_cast<void*>(6 * sizeof(float)));
        mesh.indexCount = static_cast<int>(sm.indices.size());
        gpu.meshes.push_back(mesh);
    }
    models_.push_back(std::move(gpu));
}

bool MapRenderer::screenToGlobeRay(double sx, double sy, const QSize& viewport,
                                   QVector3D& origin, QVector3D& direction) const
{
    if (globeCamera_.valid && globeCamera_.viewport == viewport) {
        return globeCamera_.screenToRay(sx, sy, origin, direction);
    }
    if (!hasLastGlobeVP_ || viewport.width() <= 0 || viewport.height() <= 0) {
        return false;
    }
    bool ok = false;
    const QMatrix4x4 inv = lastGlobeRenderVP_.inverted(&ok);
    if (!ok) {
        return false;
    }
    const float ndcX = static_cast<float>((sx / viewport.width()) * 2.0 - 1.0);
    const float ndcY = static_cast<float>(1.0 - (sy / viewport.height()) * 2.0);
    const QVector3D nearP = inv.map(QVector3D(ndcX, ndcY, -1.f));
    const QVector3D farP = inv.map(QVector3D(ndcX, ndcY, 1.f));
    origin = nearP;
    direction = (farP - nearP).normalized();
    return direction.lengthSquared() > 1e-12f;
}

QString MapRenderer::pickModel(const Ray& ray) const
{
    QString hitId;
    float bestT = 1e30f;
    for (const ModelGpu& m : models_) {
        if (!m.instance.visible || !m.worldBounds.valid) {
            continue;
        }
        float tNear = 0.f;
        float tFar = 0.f;
        if (RayPicker::intersectAABB(ray, m.worldBounds, tNear, tFar) && tNear < bestT) {
            bestT = tNear;
            hitId = m.instance.id;
        }
    }
    return hitId;
}

Extent MapRenderer::visibleExtent(const Map& map, const MapCamera& camera) const
{
    Q_UNUSED(camera);
    const View* view = map.view();
    const double res = view->resolution();
    // Approximate from typical viewport; caller usually has camera size.
    const double halfW = 0.5 * 1024.0 * res;
    const double halfH = 0.5 * 768.0 * res;
    const Coordinate c = view->center();
    return Extent(c.x - halfW, c.y - halfH, c.x + halfW, c.y + halfH);
}

int MapRenderer::visibleZoom(const Map& map) const
{
    return std::clamp(static_cast<int>(std::lround(map.view()->zoom())), 0, 22);
}

void MapRenderer::drawSky(const MapCamera& camera, bool spaceBackdrop, double pitchDeg)
{
    Q_UNUSED(camera);
    gl_->glDisable(GL_DEPTH_TEST);
    gl_->glUseProgram(progSky_);
    if (spaceBackdrop) {
        gl_->glUniform3f(gl_->glGetUniformLocation(progSky_, "uTop"), 0.01f, 0.02f, 0.05f);
        gl_->glUniform3f(gl_->glGetUniformLocation(progSky_, "uBottom"), 0.03f, 0.06f, 0.13f);
    } else {
        // Amap-style soft atmospheric sky gradient: pale mist at shallow tilt,
        // gradually turning pale blue as the view tilts toward the horizon.
        const HorizonPalette pal = horizonPalette(pitchDeg);
        gl_->glUniform3f(gl_->glGetUniformLocation(progSky_, "uTop"),
                         pal.topR, pal.topG, pal.topB);
        gl_->glUniform3f(gl_->glGetUniformLocation(progSky_, "uBottom"),
                         pal.botR, pal.botG, pal.botB);
    }
    gl_->glBindVertexArray(skyVao_);
    gl_->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl_->glEnable(GL_DEPTH_TEST);
}

MapRenderer::GpuMesh MapRenderer::buildAtmosphereMesh(int lonSegs, int latSegs, float radius) const
{
    GpuMesh mesh;
    if (!gl_) {
        return mesh;
    }
    QVector<float> verts;
    QVector<uint32_t> indices;
    verts.reserve((lonSegs + 1) * (latSegs + 1) * 6);
    for (int iy = 0; iy <= latSegs; ++iy) {
        const double latDeg = -90.0 + 180.0 * static_cast<double>(iy) / latSegs;
        for (int ix = 0; ix <= lonSegs; ++ix) {
            const double lonDeg = -180.0 + 360.0 * static_cast<double>(ix) / lonSegs;
            const QVector3D n = spherePointFromLonLat(lonDeg, latDeg, 1.0);
            const QVector3D p = n * radius;
            verts << p.x() << p.y() << p.z() << n.x() << n.y() << n.z();
        }
    }
    const int stride = lonSegs + 1;
    for (int iy = 0; iy < latSegs; ++iy) {
        for (int ix = 0; ix < lonSegs; ++ix) {
            const uint32_t a = static_cast<uint32_t>(iy * stride + ix);
            const uint32_t b = a + 1;
            const uint32_t c = static_cast<uint32_t>((iy + 1) * stride + ix);
            const uint32_t d = c + 1;
            indices << a << b << c << b << d << c;
        }
    }
    gl_->glGenVertexArrays(1, &mesh.vao);
    gl_->glGenBuffers(1, &mesh.vbo);
    gl_->glGenBuffers(1, &mesh.ebo);
    gl_->glBindVertexArray(mesh.vao);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    gl_->glBufferData(GL_ARRAY_BUFFER, verts.size() * int(sizeof(float)),
                      verts.constData(), GL_STATIC_DRAW);
    gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * int(sizeof(uint32_t)),
                      indices.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glBindVertexArray(0);
    mesh.indexCount = indices.size();
    return mesh;
}

MapRenderer::GpuMesh MapRenderer::buildPolarCapMesh(bool north, int lonSegs) const
{
    GpuMesh mesh;
    if (!gl_) {
        return mesh;
    }
    const double edgeLat = north ? 85.05112878 : -85.05112878;
    const double poleLat = north ? 90.0 : -90.0;
    const QVector3D poleN = ellipsoidPointFromLonLat(0.0, poleLat, 0.0);

    QVector<float> verts;
    QVector<uint32_t> indices;
    verts.reserve((lonSegs + 2) * 8);
    // Vertex 0: pole
    verts << poleN.x() << poleN.y() << poleN.z()
          << poleN.x() << poleN.y() << poleN.z()
          << 0.5f << (north ? 1.f : 0.f);
    for (int i = 0; i <= lonSegs; ++i) {
        const double lonDeg = -180.0 + 360.0 * static_cast<double>(i) / lonSegs;
        const QVector3D p = ellipsoidPointFromLonLat(lonDeg, edgeLat, 0.0);
        const QVector3D n = geodeticUpVector(lonDeg, edgeLat);
        verts << p.x() << p.y() << p.z()
              << n.x() << n.y() << n.z()
              << static_cast<float>(i) / lonSegs << (north ? 0.99f : 0.01f);
    }
    for (int i = 1; i <= lonSegs; ++i) {
        if (north) {
            indices << 0 << static_cast<uint32_t>(i) << static_cast<uint32_t>(i + 1);
        } else {
            indices << 0 << static_cast<uint32_t>(i + 1) << static_cast<uint32_t>(i);
        }
    }
    gl_->glGenVertexArrays(1, &mesh.vao);
    gl_->glGenBuffers(1, &mesh.vbo);
    gl_->glGenBuffers(1, &mesh.ebo);
    gl_->glBindVertexArray(mesh.vao);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    gl_->glBufferData(GL_ARRAY_BUFFER, verts.size() * int(sizeof(float)),
                      verts.constData(), GL_STATIC_DRAW);
    gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * int(sizeof(uint32_t)),
                      indices.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(6 * sizeof(float)));
    gl_->glBindVertexArray(0);
    mesh.indexCount = indices.size();
    return mesh;
}

void MapRenderer::initCelestialCatalog()
{
    celestialObjects_.clear();
    if (!gl_) {
        return;
    }

    constexpr double kSkyRadius = 12.0;
    auto raDecToPos = [&](double raHours, double decDeg) -> QVector3D {
        const double lonDeg = raHours * 15.0;
        return spherePointFromLonLat(lonDeg, decDeg, kSkyRadius);
    };

    struct CatalogEntry {
        const char* id;
        const char* name;
        const char* type;
        const char* constellation;
        const char* distance;
        double raHours;
        double decDeg;
        float mag;
        float r, g, b;
        float size;
    };

    // Real J2000 equatorial coordinates for major galaxies & deep-space objects.
    static const CatalogEntry kCatalog[] = {
        {"M31", "M31 仙女座星系 (Andromeda)", "旋涡星系 (SA(s)b)", "仙女座", "254 万光年", 0.712, 41.269, 3.4f, 1.0f, 0.90f, 0.72f, 34.f},
        {"M33", "M33 三角座星系 (Triangulum)", "旋涡星系 (SA(s)cd)", "三角座", "273 万光年", 1.564, 30.660, 5.7f, 0.78f, 0.88f, 1.0f, 26.f},
        {"LMC", "大麦哲伦星系 (LMC)", "不规则矮星系", "剑鱼座/山案座", "16.3 万光年", 5.393, -69.756, 0.9f, 0.82f, 0.90f, 1.0f, 38.f},
        {"SMC", "小麦哲伦星系 (SMC)", "不规则矮星系", "杜鹃座", "20 万光年", 0.878, -72.800, 2.7f, 0.85f, 0.92f, 1.0f, 30.f},
        {"M51", "M51 涡状星系 (Whirlpool)", "旋涡星系 (SA(s)bc)", "猎犬座", "2300 万光年", 13.498, 47.195, 8.4f, 0.80f, 0.88f, 1.0f, 24.f},
        {"M81", "M81 波德星系 (Bode's)", "旋涡星系 (SA(s)ab)", "大熊座", "1200 万光年", 9.926, 69.065, 6.9f, 1.0f, 0.92f, 0.78f, 26.f},
        {"M82", "M82 雪茄星系 (Cigar)", "星暴星系 (I0)", "大熊座", "1200 万光年", 9.931, 69.680, 8.4f, 1.0f, 0.74f, 0.62f, 24.f},
        {"M101", "M101 风车星系 (Pinwheel)", "旋涡星系 (SAB(rs)cd)", "大熊座", "2100 万光年", 14.054, 54.349, 7.9f, 0.84f, 0.92f, 1.0f, 24.f},
        {"M104", "M104 草帽星系 (Sombrero)", "旋涡星系 (SA(s)a)", "室女座", "2900 万光年", 12.667, -11.623, 8.0f, 1.0f, 0.88f, 0.68f, 26.f},
        {"M87", "M87 室女座 A (Virgo A)", "巨椭圆星系 (E0)", "室女座", "5350 万光年", 12.514, 12.391, 8.6f, 1.0f, 0.82f, 0.64f, 24.f},
        {"NGC5128", "NGC 5128 半人马座 A", "透镜/射电星系", "半人马座", "1300 万光年", 13.424, -43.019, 6.8f, 1.0f, 0.86f, 0.70f, 26.f},
        {"NGC253", "NGC 253 玉夫座星系", "星暴旋涡星系", "玉夫座", "1140 万光年", 0.793, -25.288, 7.2f, 0.95f, 0.88f, 0.76f, 24.f},
        {"M42", "M42 猎户座大星云 (Orion)", "弥漫发射星云", "猎户座", "1344 光年", 5.588, -5.391, 4.0f, 1.0f, 0.68f, 0.84f, 32.f},
        {"M45", "M45 昴星团 (Pleiades)", "疏散星团", "金牛座", "444 光年", 3.784, 24.117, 1.6f, 0.70f, 0.86f, 1.0f, 30.f},
        {"M13", "M13 武仙座球状星团", "球状星团", "武仙座", "2.2 万光年", 16.695, 36.461, 5.8f, 1.0f, 0.94f, 0.80f, 26.f},
        {"M64", "M64 黑眼星系 (Black Eye)", "旋涡星系", "后发座", "1700 万光年", 12.945, 21.683, 8.5f, 0.96f, 0.88f, 0.74f, 22.f},
        {"M66", "M66 狮子座三重星系", "棒旋星系", "狮子座", "3100 万光年", 11.338, 12.991, 8.9f, 0.92f, 0.88f, 0.82f, 22.f},
        {"NGC6946", "NGC 6946 焰火星系", "中间旋涡星系", "仙王座/天鹅座", "2520 万光年", 20.581, 60.154, 9.6f, 0.84f, 0.92f, 1.0f, 22.f},
        {"M32", "M32 仙女座伴星系", "矮椭圆星系", "仙女座", "249 万光年", 0.712, 40.865, 8.1f, 1.0f, 0.92f, 0.78f, 20.f},
        {"NGC4565", "NGC 4565 针状星系", "侧向旋涡星系", "后发座", "4000 万光年", 12.606, 25.988, 9.6f, 1.0f, 0.90f, 0.74f, 22.f},
    };

    QVector<float> galaxyVerts;
    galaxyVerts.reserve(int(sizeof(kCatalog) / sizeof(kCatalog[0])) * 7);
    for (const CatalogEntry& e : kCatalog) {
        CelestialObject obj;
        obj.id = QString::fromLatin1(e.id);
        obj.name = QString::fromUtf8(e.name);
        obj.type = QString::fromUtf8(e.type);
        obj.constellation = QString::fromUtf8(e.constellation);
        obj.distance = QString::fromUtf8(e.distance);
        obj.raHours = e.raHours;
        obj.decDeg = e.decDeg;
        obj.magnitude = e.mag;
        obj.position = raDecToPos(e.raHours, e.decDeg);
        obj.color = QVector3D(e.r, e.g, e.b);
        obj.pointSize = e.size;
        celestialObjects_.append(obj);
        galaxyVerts << obj.position.x() << obj.position.y() << obj.position.z()
                    << obj.color.x() << obj.color.y() << obj.color.z()
                    << obj.pointSize;
    }

    gl_->glGenVertexArrays(1, &galaxyVao_);
    gl_->glGenBuffers(1, &galaxyVbo_);
    gl_->glBindVertexArray(galaxyVao_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, galaxyVbo_);
    gl_->glBufferData(GL_ARRAY_BUFFER, galaxyVerts.size() * int(sizeof(float)),
                      galaxyVerts.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                               reinterpret_cast<void*>(6 * sizeof(float)));

    // Deterministic background starfield (1000 stars concentrated subtly near galactic band).
    auto nextRand = [](uint32_t& state) -> float {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>((state >> 8) & 0xFFFFFF) / static_cast<float>(0x1000000);
    };
    uint32_t rng = 0x20261220u;
    constexpr int kStarCount = 1000;
    QVector<float> starVerts;
    starVerts.reserve(kStarCount * 7);
    for (int i = 0; i < kStarCount; ++i) {
        const float u = nextRand(rng);
        float z = nextRand(rng) * 2.f - 1.f;
        // Concentrate ~40% of stars near a tilted galactic plane.
        if (i % 5 < 2) {
            z *= 0.25f;
        }
        const double lon = u * 2.0 * proj::kPi;
        const double rxy = std::sqrt(std::max(0.0, 1.0 - double(z) * double(z)));
        QVector3D dir(static_cast<float>(rxy * std::cos(lon)),
                      static_cast<float>(rxy * std::sin(lon)), z);
        if (i % 5 < 2) {
            QMatrix4x4 tilt;
            tilt.rotate(60.f, 1, 0, 0);
            tilt.rotate(28.f, 0, 1, 0);
            dir = tilt.mapVector(dir).normalized();
        }
        const QVector3D pos = dir * static_cast<float>(kSkyRadius + 0.5);
        const float temp = nextRand(rng);
        const float brightness = 0.68f + 0.32f * nextRand(rng);
        QVector3D col;
        if (temp < 0.25f) {
            col = QVector3D(0.76f, 0.88f, 1.0f) * brightness;
        } else if (temp < 0.80f) {
            col = QVector3D(0.98f, 0.98f, 1.0f) * brightness;
        } else {
            col = QVector3D(1.0f, 0.86f, 0.68f) * brightness;
        }
        const float rSize = nextRand(rng);
        const float size = (rSize > 0.92f) ? 6.5f : ((rSize > 0.65f) ? 4.8f : 3.4f);
        starVerts << pos.x() << pos.y() << pos.z()
                  << col.x() << col.y() << col.z()
                  << size;
    }
    starVertexCount_ = kStarCount;

    gl_->glGenVertexArrays(1, &starVao_);
    gl_->glGenBuffers(1, &starVbo_);
    gl_->glBindVertexArray(starVao_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, starVbo_);
    gl_->glBufferData(GL_ARRAY_BUFFER, starVerts.size() * int(sizeof(float)),
                      starVerts.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                               reinterpret_cast<void*>(6 * sizeof(float)));
    gl_->glBindVertexArray(0);
}

void MapRenderer::drawStarField(const QMatrix4x4& vp)
{
    if (!starFieldEnabled_ || !progStars_) {
        return;
    }
    gl_->glDisable(GL_DEPTH_TEST);
    gl_->glDepthMask(GL_FALSE);
    gl_->glEnable(GL_PROGRAM_POINT_SIZE);
    gl_->glUseProgram(progStars_);
    gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progStars_, "uVP"), 1, GL_FALSE,
                            vp.constData());
    gl_->glUniform1f(gl_->glGetUniformLocation(progStars_, "uPointScale"),
                     static_cast<float>(pixelRatio_));
    const GLint locMode = gl_->glGetUniformLocation(progStars_, "uMode");

    // 1. Background starfield
    if (starVao_ && starVertexCount_ > 0) {
        gl_->glUniform1i(locMode, 0);
        gl_->glBindVertexArray(starVao_);
        gl_->glDrawArrays(GL_POINTS, 0, starVertexCount_);
    }

    // 2. Real catalog galaxies (soft glow)
    if (galaxyVao_ && !celestialObjects_.isEmpty()) {
        gl_->glUniform1i(locMode, 1);
        gl_->glBindVertexArray(galaxyVao_);
        gl_->glDrawArrays(GL_POINTS, 0, celestialObjects_.size());

        // 3. Hover ring highlight when interactive mode is enabled
        if (starFieldInteractive_ && !hoveredCelestialId_.isEmpty()) {
            for (int i = 0; i < celestialObjects_.size(); ++i) {
                if (celestialObjects_[i].id == hoveredCelestialId_) {
                    gl_->glUniform1i(locMode, 2);
                    gl_->glPointSize((celestialObjects_[i].pointSize + 24.f)
                                     * static_cast<float>(pixelRatio_));
                    gl_->glDisable(GL_PROGRAM_POINT_SIZE);
                    gl_->glDrawArrays(GL_POINTS, i, 1);
                    gl_->glEnable(GL_PROGRAM_POINT_SIZE);
                    break;
                }
            }
        }
    }

    gl_->glDisable(GL_PROGRAM_POINT_SIZE);
    gl_->glDepthMask(GL_TRUE);
    gl_->glEnable(GL_DEPTH_TEST);
}

QString MapRenderer::pickCelestialObject(double sx, double sy, const QSize& viewport,
                                         QString* outName, QString* outInfo) const
{
    if (!starFieldEnabled_ || !starFieldInteractive_ || !hasLastGlobeVP_) {
        return QString();
    }
    const double w = std::max(1, viewport.width());
    const double h = std::max(1, viewport.height());

    // Reject hits occluded by the unit Earth sphere.
    const QVector3D rayO = lastGlobeEye_;
    bool invOk = false;
    const QMatrix4x4 invVP = lastGlobeVP_.inverted(&invOk);
    if (invOk) {
        const float ndcX = static_cast<float>((sx / w) * 2.0 - 1.0);
        const float ndcY = static_cast<float>(1.0 - (sy / h) * 2.0);
        const QVector3D farP = invVP.map(QVector3D(ndcX, ndcY, 1.f));
        const QVector3D rayD = (farP - rayO).normalized();
        const float b = QVector3D::dotProduct(rayO, rayD);
        const float c = QVector3D::dotProduct(rayO, rayO) - 1.0f;
        const float disc = b * b - c;
        if (disc >= 0.f && (-b - std::sqrt(disc)) > 0.f) {
            return QString();
        }
    }

    QString bestId;
    int bestIdx = -1;
    double bestDist2 = 24.0 * 24.0; // px^2 hit radius
    for (int i = 0; i < celestialObjects_.size(); ++i) {
        const CelestialObject& obj = celestialObjects_[i];
        const QVector4D clip4 = lastGlobeVP_ * QVector4D(obj.position, 1.f);
        if (clip4.w() <= 0.f) {
            continue;
        }
        const float ndcX = clip4.x() / clip4.w();
        const float ndcY = clip4.y() / clip4.w();
        const float ndcZ = clip4.z() / clip4.w();
        if (ndcZ < -1.f || ndcZ > 1.f) {
            continue;
        }
        const double px = (ndcX * 0.5 + 0.5) * w;
        const double py = (1.0 - (ndcY * 0.5 + 0.5)) * h;
        const double dx = px - sx;
        const double dy = py - sy;
        const double d2 = dx * dx + dy * dy;
        if (d2 < bestDist2) {
            bestDist2 = d2;
            bestId = obj.id;
            bestIdx = i;
        }
    }

    if (bestIdx >= 0) {
        const CelestialObject& obj = celestialObjects_[bestIdx];
        if (outName) {
            *outName = obj.name;
        }
        if (outInfo) {
            *outInfo = QStringLiteral("%1 | %2 | %3 | 星等 %4 | RA %5h Dec %6°")
                           .arg(obj.type)
                           .arg(obj.constellation)
                           .arg(obj.distance)
                           .arg(obj.magnitude, 0, 'f', 1)
                           .arg(obj.raHours, 0, 'f', 2)
                           .arg(obj.decDeg, 0, 'f', 1);
        }
    }
    return bestId;
}

MapRenderer::GpuMesh MapRenderer::buildGlobeTileMesh(const TileCoord& coord, int segments,
                                                     bool applyTerrain) const
{
    GpuMesh mesh;
    if (!gl_) {
        return mesh;
    }
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(coord);
    const int n = std::max(2, segments);

    QVector<float> verts;
    QVector<uint32_t> indices;
    verts.reserve((n + 1) * (n + 1) * 8);
    indices.reserve(n * n * 6);

    const int stride = n + 1;
    QVector<QVector3D> positions(stride * stride);
    QVector<QVector3D> radialNormals(stride * stride);
    bool anyElevation = false;

    QVector<float> gridElev;
    QVector<quint8> gridValid;
    const bool sampleTerrain = applyTerrain && terrain_ && terrain_->isValid()
        && terrain_->hasElevationForTile(coord);
    if (sampleTerrain) {
        gridElev.resize(stride * stride);
        gridValid.resize(stride * stride);
        terrain_->sampleTileGrid(coord, stride, gridElev.data(), gridValid.data());
    }

    for (int iy = 0; iy <= n; ++iy) {
        const double ty = static_cast<double>(iy) / n;
        // ty=0 is top (north, maxY), ty=1 is bottom (south, minY)
        const double yMerc = te.maxY + (te.minY - te.maxY) * ty;
        const double latDeg = mercatorYToLatDeg(yMerc);
        for (int ix = 0; ix <= n; ++ix) {
            const double tx = static_cast<double>(ix) / n;
            const double xMerc = te.minX + (te.maxX - te.minX) * tx;
            const double lonDeg = (xMerc / proj::kHalfWorld3857) * 180.0;

            double elevMeters = 0.0;
            if (sampleTerrain) {
                const int idxSample = iy * stride + ix;
                if (gridValid[idxSample]) {
                    elevMeters = static_cast<double>(gridElev[idxSample]) * verticalExaggeration_;
                    if (std::abs(elevMeters) > 1e-4) {
                        anyElevation = true;
                    }
                }
            }
            const QVector3D rNormal = geodeticUpVector(lonDeg, latDeg);
            const int idx = iy * stride + ix;
            radialNormals[idx] = rNormal;
            positions[idx] = ellipsoidPointFromLonLat(lonDeg, latDeg, elevMeters);
        }
    }

    for (int iy = 0; iy <= n; ++iy) {
        const double ty = static_cast<double>(iy) / n;
        const float v = static_cast<float>(1.0 - ty);
        for (int ix = 0; ix <= n; ++ix) {
            const double tx = static_cast<double>(ix) / n;
            const float u = static_cast<float>(tx);
            const int idx = iy * stride + ix;
            const QVector3D& pos = positions[idx];
            QVector3D normal = radialNormals[idx];
            if (anyElevation) {
                const QVector3D& pL = positions[iy * stride + std::max(ix - 1, 0)];
                const QVector3D& pR = positions[iy * stride + std::min(ix + 1, n)];
                const QVector3D& pU = positions[std::max(iy - 1, 0) * stride + ix];
                const QVector3D& pD = positions[std::min(iy + 1, n) * stride + ix];
                const QVector3D tEast = pR - pL;
                const QVector3D tSouth = pD - pU;
                QVector3D nCalc = QVector3D::crossProduct(tSouth, tEast);
                if (nCalc.lengthSquared() > 1e-16f) {
                    nCalc.normalize();
                    if (QVector3D::dotProduct(nCalc, radialNormals[idx]) < 0.0f) {
                        nCalc = -nCalc;
                    }
                    normal = nCalc;
                }
            }
            verts << pos.x() << pos.y() << pos.z()
                  << normal.x() << normal.y() << normal.z()
                  << u << v;
        }
    }

    for (int iy = 0; iy < n; ++iy) {
        for (int ix = 0; ix < n; ++ix) {
            const uint32_t a = static_cast<uint32_t>(iy * stride + ix);
            const uint32_t b = a + 1;
            const uint32_t c = static_cast<uint32_t>((iy + 1) * stride + ix);
            const uint32_t d = c + 1;
            indices << a << c << b << b << c << d;
        }
    }

    gl_->glGenVertexArrays(1, &mesh.vao);
    gl_->glGenBuffers(1, &mesh.vbo);
    gl_->glGenBuffers(1, &mesh.ebo);
    gl_->glBindVertexArray(mesh.vao);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    gl_->glBufferData(GL_ARRAY_BUFFER, verts.size() * int(sizeof(float)),
                      verts.constData(), GL_STATIC_DRAW);
    gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * int(sizeof(uint32_t)),
                      indices.constData(), GL_STATIC_DRAW);
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));
    gl_->glEnableVertexAttribArray(2);
    gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                               reinterpret_cast<void*>(6 * sizeof(float)));
    gl_->glBindVertexArray(0);
    mesh.indexCount = indices.size();
    return mesh;
}

void MapRenderer::drawGlobe3D(const Map& map, const MapCamera& camera)
{
    activeTileFades_ = false;
    const TileLayerConfig* chosen = nullptr;
    for (const TileLayerConfig& cfg : tileLayers_) {
        if (!cfg.source || cfg.opacity <= 0.0 || cfg.minZoom > cfg.maxZoom) {
            continue;
        }
        const double layerZoom = map.view() ? map.view()->zoom() : 0.0;
        if (layerZoom < cfg.minZoom || layerZoom > cfg.maxZoom) {
            continue;
        }
        chosen = &cfg;
    }
    if (chosen) {
        activeSource_ = chosen->source;
        activeLayerKey_ = chosen->id;
        activeLayerOpacity_ = std::clamp(chosen->opacity, 0.0, 1.0);
    } else {
        activeSource_ = nullptr;
        activeLayerKey_.clear();
        activeLayerOpacity_ = 1.0;
    }
    drawGlobe3DForLayer(map, camera);
    activeSource_ = nullptr;
    activeLayerKey_.clear();
    activeLayerOpacity_ = 1.0;
}

void MapRenderer::drawGlobe3DForLayer(const Map& map, const MapCamera& camera)
{
    if (!fadeTimer_.isValid()) {
        fadeTimer_.start();
    }
    const qint64 nowMs = fadeTimer_.elapsed();
    const bool fadeEnabled = tileFadeEnabled();

    const View* view = map.view();
    const Coordinate ll = proj::transform(view->center(), view->projectionCode(),
                                          QStringLiteral("EPSG:4326"));
    globeCamera_.updateFromView(*view, camera.viewportSize());
    const QVector3D surface = globeCamera_.surface;
    const QVector3D up = globeCamera_.up;
    const QVector3D east = globeCamera_.east;
    const QVector3D north = globeCamera_.north;
    const QVector3D eye = globeCamera_.eye;
    const QVector3D camUp = globeCamera_.camUp;
    const QSize vp = globeCamera_.viewport;
    const double altitude = globeCamera_.altitude;
    const QMatrix4x4 starProjMat = globeCamera_.starProjection;
    const QMatrix4x4 projMat = globeCamera_.projectionMatrix;
    const QMatrix4x4 viewMat = globeCamera_.viewMatrix;
    const QMatrix4x4 starMvp = globeCamera_.starViewProjection;
    const QMatrix4x4 mvp = globeCamera_.viewProjection;
    lastGlobeVP_ = starMvp;
    lastGlobeEye_ = eye;
    lastGlobeRenderVP_ = mvp;
    lastGlobeEyeScene_ = {eye.x(), eye.y(), eye.z()};
    lastGlobeAltitude_ = altitude;
    hasLastGlobeVP_ = true;

    // 0. Deep-space starfield & real galaxy catalog behind the globe
    drawStarField(starMvp);

    // 1. Atmospheric rim glow behind/around globe limb
    if (atmosphereMesh_.vao && atmosphereMesh_.indexCount > 0) {
        gl_->glEnable(GL_CULL_FACE);
        gl_->glCullFace(GL_FRONT);
        gl_->glDepthMask(GL_FALSE);
        gl_->glUseProgram(progAtmo_);
        gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progAtmo_, "uMVP"), 1, GL_FALSE,
                                mvp.constData());
        gl_->glUniform3f(gl_->glGetUniformLocation(progAtmo_, "uEye"), eye.x(), eye.y(), eye.z());
        gl_->glBindVertexArray(atmosphereMesh_.vao);
        gl_->glDrawElements(GL_TRIANGLES, atmosphereMesh_.indexCount, GL_UNSIGNED_INT, nullptr);
        gl_->glDepthMask(GL_TRUE);
        gl_->glCullFace(GL_BACK);
    }

    // 2. Textured globe tiles (aligned with View::kMaxZoom / TileGrid maxZoom = 22)
    // 栅格底图可通过缩放偏移请求更低层级瓦片，放大显示以获得更大的注记文字。
    int z = std::clamp(visibleZoom(map) - static_cast<int>(std::lround(tileZoomBias_)), 1, 22);
    if (motionActive_) {
        auto baseIt = motionBaseZooms_.find(activeLayerKey_);
        if (baseIt == motionBaseZooms_.end()) {
            motionBaseZooms_.insert(activeLayerKey_, z);
        } else if (z > baseIt.value()) {
            z = baseIt.value();
        }
    }
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const int maxTileIdx = (1 << z) - 1;
    const Coordinate merc = proj::fromLonLat(ll.x, ll.y);
    const double tileSpan = static_cast<double>(grid.tileSize()) * grid.resolution(z);
    const double centerTileX = (merc.x - grid.origin().x) / tileSpan;
    const double centerTileY = (grid.origin().y - merc.y) / tileSpan;

    if (activeSource_) {
        activeSource_->setFocusTile(z, centerTileX, centerTileY);
    }
    layerTileZooms_.insert(activeLayerKey_, z);

    const bool hasTerrain = terrain_ && terrain_->isValid() && view->pitch() > 10.0;
    if (hasTerrain) {
        terrain_->setActiveZoomHint(z);
    }
    const int segments = hasTerrain
        ? ((z <= 1) ? 48
            : ((z == 2) ? 36
            : ((z == 3) ? 28
            : ((z == 4) ? 20
            : ((z <= 7) ? 16 : ((z <= 14) ? 12 : 8))))))
        : ((z <= 1) ? 48
            : ((z == 2) ? 36
            : ((z == 3) ? 24
            : ((z == 4) ? 16
            : ((z <= 7) ? 10 : ((z <= 14) ? 4 : 2))))));

    gl_->glEnable(GL_DEPTH_TEST);
    gl_->glEnable(GL_CULL_FACE);
    gl_->glCullFace(GL_BACK);
    gl_->glUseProgram(progGlobe_);
    gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progGlobe_, "uMVP"), 1, GL_FALSE,
                            mvp.constData());
    const QVector3D lightDir = hasTerrain
        ? (eye * 0.55f + up * 0.72f - east * 0.88f).normalized()
        : (eye + up * 1.5f + east * 0.8f).normalized();
    gl_->glUniform3f(gl_->glGetUniformLocation(progGlobe_, "uLightDir"),
                     lightDir.x(), lightDir.y(), lightDir.z());
    gl_->glUniform3f(gl_->glGetUniformLocation(progGlobe_, "uEye"), eye.x(), eye.y(), eye.z());
    gl_->glUniform1i(gl_->glGetUniformLocation(progGlobe_, "uHasTerrain"), hasTerrain ? 1 : 0);
    const GLint locOpacity = gl_->glGetUniformLocation(progGlobe_, "uOpacity");
    const GLint locUvRect = gl_->glGetUniformLocation(progGlobe_, "uUvRect");
    gl_->glUniform1i(gl_->glGetUniformLocation(progGlobe_, "uTex"), 0);
    gl_->glUniform1f(locOpacity, 1.f);
    gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);

    auto getGlobeMesh = [&](const TileCoord& tc, int segs, bool applyTerrain) -> const GpuMesh* {
        applyTerrain = applyTerrain && hasTerrain;
        if (applyTerrain) {
            terrain_->prefetchTile(tc);
        }
        const uint64_t localRev = applyTerrain ? terrain_->localRevision(tc) : 0;
        const QString mKey = QStringLiteral("g/%1/%2/%3/%4/%5/%6/%7/%8")
                                 .arg(tc.z)
                                 .arg(tc.x)
                                 .arg(tc.y)
                                 .arg(segs)
                                 .arg(applyTerrain ? 1 : 0)
                                 .arg(localRev)
                                 .arg(applyTerrain ? verticalExaggerationEpoch_ : 0)
                                 .arg(applyTerrain ? terrainSourceEpoch_ : 0);
        auto it = globeMeshCache_.find(mKey);
        if (it == globeMeshCache_.end()) {
            CachedMesh entry;
            entry.mesh = buildGlobeTileMesh(tc, segs, applyTerrain);
            entry.lastUsed = ++useClock_;
            it = globeMeshCache_.insert(mKey, entry);
        } else {
            it->lastUsed = ++useClock_;
        }
        const GpuMesh& mesh = it->mesh;
        if (!mesh.vao || mesh.indexCount <= 0) {
            return nullptr;
        }
        return &mesh;
    };

    auto drawGlobeMesh = [&](const GpuMesh& mesh, GLuint texId,
                             float u0, float v0, float uScale, float vScale,
                             float opacity) {
        gl_->glUniform4f(locUvRect, u0, v0, uScale, vScale);
        gl_->glUniform1f(locOpacity, opacity * static_cast<float>(activeLayerOpacity_));
        gl_->glActiveTexture(GL_TEXTURE0);
        gl_->glBindTexture(GL_TEXTURE_2D, texId);
        gl_->glBindVertexArray(mesh.vao);
        gl_->glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
    };

    auto drawGlobeCachedPreview = [&](const TileCoord& tc, const GpuMesh& targetMesh, int segs) -> bool {
        if (!tilePreviewEnabled_) {
            return false;
        }
        // Preview 1 (zoom-in): reuse nearest cached real ancestor tile with cropped UVs.
        bool drewAncestor = false;
        for (int up = 1; up <= tc.z; ++up) {
            const source::ParentTileFallback fb = source::parentFallback(tc, up);
            const QString pKey = textureKeyFor(fb.parent, activeLayerKey_);
            auto pit = textureCache_.find(pKey);
            if (pit != textureCache_.end() && !pit->isPlaceholder) {
                pit->lastUsed = ++useClock_;
                // flipVertical puts tile top (localY=0) at v=1.0 in OpenGL texture space.
                const float v0 = 1.f - (fb.vOffset + fb.vScale);
                drawGlobeMesh(targetMesh, pit->id,
                              fb.uOffset, v0, fb.uScale, fb.vScale, 1.f);
                drewAncestor = true;
                break;
            }
        }
        // Preview 2 (zoom-out): overlay any cached real child tiles on top.
        bool drewAllChildren = false;
        for (int dz = 1; dz <= 3; ++dz) {
            const int cz = tc.z + dz;
            if (cz > 22) {
                break;
            }
            const int span = 1 << dz;
            const int totalChildren = span * span;
            const int startX = tc.x << dz;
            const int startY = tc.y << dz;
            int hitCount = 0;
            const int childSegs = std::max(2, segs / 2);
            for (int dx = 0; dx < span; ++dx) {
                for (int dy = 0; dy < span; ++dy) {
                    const TileCoord cc{cz, startX + dx, startY + dy};
                    const QString cKey = textureKeyFor(cc, activeLayerKey_);
                    auto cit = textureCache_.find(cKey);
                    if (cit != textureCache_.end() && !cit->isPlaceholder) {
                        if (const GpuMesh* childMesh = getGlobeMesh(cc, childSegs, true)) {
                            cit->lastUsed = ++useClock_;
                            drawGlobeMesh(*childMesh, cit->id, 0.f, 0.f, 1.f, 1.f, 1.f);
                            ++hitCount;
                        }
                    }
                }
            }
            if (hitCount > 0) {
                drewAllChildren = (hitCount == totalChildren);
                break;
            }
        }
        return drewAncestor || drewAllChildren;
    };

    // Draw full sphere at z <= 3; at higher zoom draw a solid global z=2 shell underneath
    // plus detailed patches around the camera center.
    auto ensureTileTexture = [&](const TileCoord& tc, double dist2) -> GpuTexture* {
        const QString tKey = textureKeyFor(tc, activeLayerKey_);
        if (!activeSource_) {
            return nullptr;
        }
        auto it = textureCache_.find(tKey);
        if (it == textureCache_.end()) {
            QImage img = activeSource_->getMemoryCachedTile(tc);
            if (!img.isNull() && consumeInlineUploadBudget()) {
                GpuTexture tex = uploadTexture(img);
                tex.isPlaceholder = false;
                tex.lastUsed = ++useClock_;
                if (fadeEnabled) {
                    tex.fading = true;
                    tex.fadeStartMs = nowMs;
                }
                it = textureCache_.insert(tKey, tex);
            } else {
                if (!img.isNull()) {
                    deferredTileUploads_ = true;
                } else {
                    activeSource_->requestTile(tc, dist2);
                }
                return ensurePlaceholderTexture();
            }
        } else if (it->isPlaceholder) {
            it->lastUsed = ++useClock_;
            QImage img = activeSource_->getMemoryCachedTile(tc);
            if (!img.isNull() && consumeInlineUploadBudget()) {
                GpuTexture& cur = it.value();
                GpuTexture next = uploadTexture(img);
                next.isPlaceholder = false;
                next.lastUsed = ++useClock_;
                if (fadeEnabled && cur.id != 0) {
                    if (cur.prevId) {
                        gl_->glDeleteTextures(1, &cur.prevId);
                    }
                    next.prevId = cur.id;
                    next.fading = true;
                    next.fadeStartMs = nowMs;
                    cur = next;
                } else {
                    destroyTexture(cur);
                    cur = next;
                }
            } else {
                if (!img.isNull()) {
                    deferredTileUploads_ = true;
                } else {
                    activeSource_->requestTile(tc, dist2);
                }
            }
        } else {
            it->lastUsed = ++useClock_;
        }
        it = textureCache_.find(tKey);
        return (it != textureCache_.end()) ? &it.value() : nullptr;
    };

    auto drawGlobePatch = [&](const TileCoord& tc, double dist2, int segs, bool usePreview,
                              bool applyTerrain = true) {
        const GpuMesh* mesh = getGlobeMesh(tc, segs, applyTerrain);
        if (!mesh) {
            return;
        }
        GpuTexture* tex = ensureTileTexture(tc, dist2);
        if (!tex) {
            return;
        }
        if (screenLabelsEnabled_ && activeSource_) {
            collectTileLabels3D(tc, grid.tileExtent(tc), mvp, vp, eye, dist2);
        }

        if (!tex->isPlaceholder) {
            if (tex->fading && fadeEnabled) {
                const float t = std::clamp(
                    static_cast<float>(nowMs - tex->fadeStartMs)
                        / static_cast<float>(tileFadeDurationMs_),
                    0.f, 1.f);
                const float inv = 1.f - t;
                const float opacity = 1.f - inv * inv * inv;
                if (t < 1.f) {
                    activeTileFades_ = true;
                    const bool hadPreview = usePreview && drawGlobeCachedPreview(tc, *mesh, segs);
                    if (!hadPreview) {
                        if (tex->prevId != 0) {
                            drawGlobeMesh(*mesh, tex->prevId, 0.f, 0.f, 1.f, 1.f, 1.f);
                        } else if (GpuTexture* ph = ensurePlaceholderTexture()) {
                            // 无旧纹理/预览时用共享占位网格垫底，避免淡入时透出天空白闪。
                            drawGlobeMesh(*mesh, ph->id, 0.f, 0.f, 1.f, 1.f, 1.f);
                        }
                    }
                    drawGlobeMesh(*mesh, tex->id, 0.f, 0.f, 1.f, 1.f, opacity);
                    return;
                }
                tex->fading = false;
                if (tex->prevId) {
                    gl_->glDeleteTextures(1, &tex->prevId);
                    tex->prevId = 0;
                }
            }
            drawGlobeMesh(*mesh, tex->id, 0.f, 0.f, 1.f, 1.f, 1.f);
            return;
        }

        if (!usePreview || !tilePreviewEnabled_) {
            drawGlobeMesh(*mesh, tex->id, 0.f, 0.f, 1.f, 1.f, 1.f);
            return;
        }

        // Only draw procedural blue grid if no cached ancestor/complete child preview exists.
        if (!drawGlobeCachedPreview(tc, *mesh, segs)) {
            drawGlobeMesh(*mesh, tex->id, 0.f, 0.f, 1.f, 1.f, 1.f);
        }
    };

    if (z <= 3) {
        struct PatchItem {
            TileCoord coord;
            double dist2;
        };
        QVector<PatchItem> items;
        for (int x = 0; x <= maxTileIdx; ++x) {
            for (int y = 0; y <= maxTileIdx; ++y) {
                const double dx = (x + 0.5) - centerTileX;
                const double dy = (y + 0.5) - centerTileY;
                items.append(PatchItem{TileCoord{z, x, y}, dx * dx + dy * dy});
            }
        }
        std::sort(items.begin(), items.end(),
                  [](const PatchItem& a, const PatchItem& b) { return a.dist2 < b.dist2; });
        for (const PatchItem& it : items) {
            drawGlobePatch(it.coord, it.dist2, segments, true);
        }
    } else {
        // Base global sphere shell at z=2 so the horizon/back of the Earth is always solid.
        // Keep the shell smooth and write no depth so coarse z=2 geometry can never poke
        // through or occlude the displaced high-detail terrain patches drawn next.
        gl_->glDepthMask(GL_FALSE);
        for (int x = 0; x < 4; ++x) {
            for (int y = 0; y < 4; ++y) {
                drawGlobePatch(TileCoord{2, x, y}, 1e5, 36, false, false);
            }
        }
        // Higher-detail patches around view center draped onto the exact terrain surface
        // with full depth writes so near peaks correctly occlude far valleys.
        gl_->glDepthMask(GL_TRUE);
        gl_->glDepthFunc(GL_LEQUAL);
        const int cxi = static_cast<int>(std::floor(centerTileX));
        const int cyi = static_cast<int>(std::floor(centerTileY));
        const int halfSpan = (z >= 10) ? 5 : 4;
        const int minX = std::clamp(cxi - halfSpan, 0, maxTileIdx);
        const int maxX = std::clamp(cxi + halfSpan, 0, maxTileIdx);
        const int minY = std::clamp(cyi - halfSpan, 0, maxTileIdx);
        const int maxY = std::clamp(cyi + halfSpan, 0, maxTileIdx);
        struct PatchItem {
            TileCoord coord;
            double dist2;
        };
        QVector<PatchItem> items;
        for (int x = minX; x <= maxX; ++x) {
            for (int y = minY; y <= maxY; ++y) {
                const double dx = (x + 0.5) - centerTileX;
                const double dy = (y + 0.5) - centerTileY;
                items.append(PatchItem{TileCoord{z, x, y}, dx * dx + dy * dy});
            }
        }
        std::sort(items.begin(), items.end(),
                  [](const PatchItem& a, const PatchItem& b) { return a.dist2 < b.dist2; });
        for (const PatchItem& it : items) {
            drawGlobePatch(it.coord, it.dist2, segments, true, true);
        }
        gl_->glDepthFunc(GL_LESS);
    }

    // 2.5 Close the Web Mercator ±85.0511° polar holes with solid polar caps
    gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);
    if (northCapMesh_.vao && northCapMesh_.indexCount > 0) {
        if (!textureCache_.contains(QStringLiteral("__north_cap__"))) {
            QImage cap(1, 1, QImage::Format_RGBA8888);
            cap.fill(QColor(215, 228, 240));
            textureCache_.insert(QStringLiteral("__north_cap__"), uploadTexture(cap));
        }
        gl_->glUniform1f(locOpacity, 1.f);
        gl_->glActiveTexture(GL_TEXTURE0);
        gl_->glBindTexture(GL_TEXTURE_2D, textureCache_[QStringLiteral("__north_cap__")].id);
        gl_->glBindVertexArray(northCapMesh_.vao);
        gl_->glDrawElements(GL_TRIANGLES, northCapMesh_.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    if (southCapMesh_.vao && southCapMesh_.indexCount > 0) {
        if (!textureCache_.contains(QStringLiteral("__south_cap__"))) {
            QImage cap(1, 1, QImage::Format_RGBA8888);
            cap.fill(QColor(235, 242, 248));
            textureCache_.insert(QStringLiteral("__south_cap__"), uploadTexture(cap));
        }
        gl_->glUniform1f(locOpacity, 1.f);
        gl_->glActiveTexture(GL_TEXTURE0);
        gl_->glBindTexture(GL_TEXTURE_2D, textureCache_[QStringLiteral("__south_cap__")].id);
        gl_->glBindVertexArray(southCapMesh_.vao);
        gl_->glDrawElements(GL_TRIANGLES, southCapMesh_.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);
    gl_->glUniform1f(locOpacity, 1.f);
    gl_->glDisable(GL_CULL_FACE);
}

void MapRenderer::drawTiles2D(const Map& map, const MapCamera& camera)
{
    activeTileFades_ = false;
    if (tileLayers_.isEmpty()) {
        return;
    }
    for (const TileLayerConfig& cfg : tileLayers_) {
        if (!cfg.source || cfg.opacity <= 0.0 || cfg.minZoom > cfg.maxZoom) {
            continue;
        }
        const double layerZoom = map.view() ? map.view()->zoom() : 0.0;
        if (layerZoom < cfg.minZoom || layerZoom > cfg.maxZoom) {
            continue;
        }
        activeSource_ = cfg.source;
        activeLayerKey_ = cfg.id;
        activeLayerOpacity_ = std::clamp(cfg.opacity, 0.0, 1.0);
        activeLayerGrid_ = cfg.tileGrid;
        activeLayerProjection_ = cfg.projectionCode;
        const bool useScissor = gl_ && !cfg.viewportClip.isEmpty();
        if (useScissor) {
            GLint vp[4] = {0, 0, 1, 1};
            gl_->glGetIntegerv(0x0BA2 /*GL_VIEWPORT*/, vp);
            const int x = static_cast<int>(std::lround(cfg.viewportClip.x() * vp[2]));
            const int y = static_cast<int>(std::lround((1.0 - cfg.viewportClip.bottom()) * vp[3]));
            const int w = std::max(0, static_cast<int>(std::lround(cfg.viewportClip.width() * vp[2])));
            const int h = std::max(0, static_cast<int>(std::lround(cfg.viewportClip.height() * vp[3])));
            gl_->glEnable(0x0C11 /*GL_SCISSOR_TEST*/);
            gl_->glScissor(x, y, w, h);
        }
        drawTiles2DForLayer(map, camera);
        if (useScissor) {
            gl_->glDisable(0x0C11 /*GL_SCISSOR_TEST*/);
        }
    }
    activeSource_ = nullptr;
    activeLayerKey_.clear();
    activeLayerOpacity_ = 1.0;
    activeLayerGrid_ = TileGrid();
    activeLayerProjection_.clear();
}

void MapRenderer::drawTiles2DForLayer(const Map& map, const MapCamera& camera)
{
    if (!activeSource_) {
        return;
    }
    if (!fadeTimer_.isValid()) {
        fadeTimer_.start();
    }
    const qint64 nowMs = fadeTimer_.elapsed();
    const bool fadeEnabled = tileFadeEnabled();
    const View* view = map.view();
    const QString viewProj = view->projectionCode();
    const QString mercProj = activeLayerProjection_.trimmed().isEmpty()
        ? QStringLiteral("EPSG:3857") : activeLayerProjection_.trimmed();
    const bool isReprojected = viewProj.compare(mercProj, Qt::CaseInsensitive) != 0;
    const proj::Projection viewProjInfo = proj::ProjectionRegistry::instance().get(viewProj);
    const bool isViewGeographic =
        viewProjInfo.units().compare(QStringLiteral("degrees"), Qt::CaseInsensitive) == 0;

    // 使用数据源自定义瓦片网格（如 512px/度制/自定义网格）；否则按投影默认网格。
    const TileGrid grid = activeLayerGrid_.resolutions().isEmpty()
        ? TileGrid::createForProjection(mercProj) : activeLayerGrid_;
    const QSize vp = camera.viewportSize();
    const double res = view->resolution();
    const double pitchDeg = view->pitch();
    const bool tilted = pitchDeg > 1.0;
    const double halfW = 0.5 * std::max(1, vp.width()) * res;
    const double halfH = 0.5 * std::max(1, vp.height()) * res;
    const Coordinate c = view->center();
    // Use viewport half-diagonal with margin so any 2D rotation angle (0..360 deg) stays fully covered.
    const double diag = std::hypot(halfW, halfH) * 1.25;
    double extMinX = c.x - diag;
    double extMaxX = c.x + diag;
    double extMinY = c.y - diag;
    double extMaxY = c.y + diag;
    if (tilted) {
        // Sample a denser screen grid and project to ground to approximate the actual
        // tilted frustum footprint (avoids the old symmetric max-reach square).
        const double maxReach = halfH * 4.5;
        constexpr int kCols = 5;
        constexpr int kRows = 5;
        bool any = false;
        double sMinX = c.x;
        double sMaxX = c.x;
        double sMinY = c.y;
        double sMaxY = c.y;
        for (int iy = 0; iy < kRows; ++iy) {
            const double sy = (static_cast<double>(vp.height()) - 1.0)
                * static_cast<double>(iy) / static_cast<double>(kRows - 1);
            for (int ix = 0; ix < kCols; ++ix) {
                const double sx = (static_cast<double>(vp.width()) - 1.0)
                    * static_cast<double>(ix) / static_cast<double>(kCols - 1);
                const Coordinate g = camera.screenToGround(sx, sy);
                if (!g.isFinite()) {
                    continue;
                }
                const double dx = std::clamp(g.x - c.x, -maxReach, maxReach);
                const double dy = std::clamp(g.y - c.y, -maxReach, maxReach);
                sMinX = std::min(sMinX, c.x + dx);
                sMaxX = std::max(sMaxX, c.x + dx);
                sMinY = std::min(sMinY, c.y + dy);
                sMaxY = std::max(sMaxY, c.y + dy);
                any = true;
            }
        }
        if (any) {
            const double padX = std::max((sMaxX - sMinX) * 0.05, halfW * 0.05);
            const double padY = std::max((sMaxY - sMinY) * 0.05, halfH * 0.05);
            extMinX = sMinX - padX;
            extMaxX = sMaxX + padX;
            extMinY = sMinY - padY;
            extMaxY = sMaxY + padY;
        }
    }
    const Extent viewExt(extMinX, extMinY, extMaxX, extMaxY);

    Coordinate mercCenter = c;
    Extent srcExt = viewExt;
    int z = 0;
    if (!isReprojected) {
        const double desiredRes = res * std::pow(2.0, static_cast<double>(std::lround(tileZoomBias_)));
        z = std::clamp(grid.zoomForResolution(desiredRes), grid.minZoom(),
                       std::min(grid.maxZoom(), 22));
    } else {
        mercCenter = proj::transform(c, viewProj, mercProj);
        if (!mercCenter.isFinite()) {
            mercCenter = Coordinate(0.0, 0.0);
        }
        // Estimate EPSG:3857 ground resolution near the view center so tile detail matches screen pixels.
        const double sampleStep = std::max(1e-9, res);
        Coordinate mercRight =
            proj::transform(Coordinate(c.x + sampleStep, c.y), viewProj, mercProj);
        double desiredMercRes = 0.0;
        if (mercRight.isFinite()) {
            double dx = mercRight.x - mercCenter.x;
            double dy = mercRight.y - mercCenter.y;
            if (std::abs(dx) > proj::kHalfWorld3857) {
                mercRight =
                    proj::transform(Coordinate(c.x - sampleStep, c.y), viewProj, mercProj);
                if (mercRight.isFinite()) {
                    dx = mercCenter.x - mercRight.x;
                    dy = mercCenter.y - mercRight.y;
                }
            }
            desiredMercRes = std::hypot(dx, dy);
        }
        if (!(desiredMercRes > 0.0) || !std::isfinite(desiredMercRes)) {
            desiredMercRes = grid.resolution(std::clamp(z, grid.minZoom(), grid.maxZoom()));
        }
        z = std::clamp(grid.zoomForResolution(
                           desiredMercRes * std::pow(2.0, static_cast<double>(std::lround(tileZoomBias_)))),
                       grid.minZoom(), std::min(grid.maxZoom(), 22));

        Extent clampedViewExt = viewExt;
        if (isViewGeographic) {
            clampedViewExt.minX = std::clamp(clampedViewExt.minX, -179.99, 179.99);
            clampedViewExt.maxX = std::clamp(clampedViewExt.maxX, -179.99, 179.99);
            clampedViewExt.minY =
                std::clamp(clampedViewExt.minY, -proj::kMaxMercatorLat, proj::kMaxMercatorLat);
            clampedViewExt.maxY =
                std::clamp(clampedViewExt.maxY, -proj::kMaxMercatorLat, proj::kMaxMercatorLat);
            if (clampedViewExt.minX > clampedViewExt.maxX) {
                clampedViewExt.minX = -179.99;
                clampedViewExt.maxX = 179.99;
            }
            if (clampedViewExt.minY > clampedViewExt.maxY) {
                clampedViewExt.minY = -proj::kMaxMercatorLat;
                clampedViewExt.maxY = proj::kMaxMercatorLat;
            }
        }
        srcExt = proj::transformExtent(clampedViewExt, viewProj, mercProj);
        if (!srcExt.isValid() || srcExt.isEmpty()) {
            srcExt = Extent::world3857();
        }
    }

    if (motionActive_) {
        // 放大方向运动期锁定进入运动时的层级：复用已有瓦片 GL 放大，
        // 不随连续缩放逐层请求新瓦片；离开静止窗口后再切换目标层级。
        auto baseIt = motionBaseZooms_.find(activeLayerKey_);
        if (baseIt == motionBaseZooms_.end()) {
            motionBaseZooms_.insert(activeLayerKey_, z);
        } else if (z > baseIt.value()) {
            z = baseIt.value();
        }
    }

    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    grid.tileRangeForExtent(srcExt, z, minX, maxX, minY, maxY);

    const double gridRes = grid.resolution(z);
    const double tileSpan = static_cast<double>(grid.tileSize()) * gridRes;
    const double centerTileX = (mercCenter.x - grid.origin().x) / tileSpan;
    const double centerTileY = (grid.origin().y - mercCenter.y) / tileSpan;

    // Horizontal world wrapping is available for projections that support it when
    // tiles are drawn directly in the view projection. Virtual tile X indices outside
    // [0, 2^z) are mapped back to canonical tiles for fetching/caching while being
    // drawn at their shifted world-copy extents.
    const double curGridRes = grid.resolution(z);
    int tilesX = (z >= 0 && z < 30) ? (1 << z) : 0;
    int tilesY = tilesX;
    if (grid.tileSize() > 0 && curGridRes > 0.0 && grid.extent().isValid()) {
        tilesX = std::max(1, static_cast<int>(std::llround(
            grid.extent().width() / (static_cast<double>(grid.tileSize()) * curGridRes))));
        tilesY = std::max(1, static_cast<int>(std::llround(
            grid.extent().height() / (static_cast<double>(grid.tileSize()) * curGridRes))));
    }
    const int tileCount = tilesX;
    const bool wrapX = !isReprojected && tileCount > 0 && viewProjInfo.canWrapX();

    // Cap tile count symmetrically around the center tile (wider when rotated/tilted).
    // When wrapping in X the range comes from the visible extent and must not be
    // clamped to a single world width (otherwise repeated copies would be dropped).
    const int maxHalfSpan = tilted ? 8 : 6;
    const int centerXi = static_cast<int>(std::floor(centerTileX));
    const int centerYi = static_cast<int>(std::floor(centerTileY));
    if (!wrapX) {
        minX = std::max(minX, centerXi - maxHalfSpan);
        maxX = std::min(maxX, centerXi + maxHalfSpan);
    }
    minY = std::max(minY, centerYi - maxHalfSpan);
    maxY = std::min(maxY, centerYi + maxHalfSpan);

    if (tileCount > 0) {
        const int maxXIdx = tilesX - 1;
        const int maxYIdx = std::max(0, tilesY - 1);
        if (!wrapX) {
            minX = std::clamp(minX, 0, maxXIdx);
            maxX = std::clamp(maxX, 0, maxXIdx);
        }
        minY = std::clamp(minY, 0, maxYIdx);
        maxY = std::clamp(maxY, 0, maxYIdx);
    }

    double focusTileX = centerTileX;
    if (wrapX) {
        focusTileX = std::fmod(focusTileX, static_cast<double>(tileCount));
        if (focusTileX < 0.0) {
            focusTileX += static_cast<double>(tileCount);
        }
    }
    activeSource_->setFocusTile(z, focusTileX, centerTileY);
    layerTileZooms_.insert(activeLayerKey_, z);

    struct PrioritizedTile {
        TileCoord coord; // canonical tile coord for fetching / cache keys
        Extent extent;   // possibly shifted world-copy extent used for drawing
        double dist2 = 0.0;
    };
    QVector<PrioritizedTile> tiles;
    tiles.reserve((maxX - minX + 1) * (maxY - minY + 1));
    for (int x = minX; x <= maxX; ++x) {
        for (int y = minY; y <= maxY; ++y) {
            const int canonicalX = wrapX ? wrapTileIndex(x, tileCount) : x;
            const TileCoord canonical{z, canonicalX, y};
            // grid.tileExtent() does not clamp X, so virtual X maps to the shifted copy.
            const Extent tileExt = grid.tileExtent(TileCoord{z, x, y});
            const double dx = (x + 0.5) - centerTileX;
            const double dy = (y + 0.5) - centerTileY;
            tiles.append(PrioritizedTile{canonical, tileExt, dx * dx + dy * dy});
        }
    }
    // Frustum culling of tiles in the (possibly tilted) square tile range.
    {
        const QMatrix4x4 cullMvp = camera.viewProjection();
        const double veForCull = std::max(0.5, verticalExaggeration_);
        const double minZ = (terrain_ && terrain_->isValid())
            ? std::min(0.0, static_cast<double>(terrain_->minElevation()) * veForCull) - 50000.0
            : -50000.0;
        const double maxZ = (terrain_ && terrain_->isValid())
            ? std::max(0.0, static_cast<double>(terrain_->maxElevation()) * veForCull) + 5000.0
            : 5000.0;
        auto potentiallyVisible = [&](const Extent& te) -> bool {
            const double xs[2] = {te.minX - c.x, te.maxX - c.x};
            const double ys[2] = {te.minY - c.y, te.maxY - c.y};
            const double zs[2] = {minZ, maxZ};
            bool allRight = true;
            bool allLeft = true;
            bool allTop = true;
            bool allBottom = true;
            for (double x : xs) {
                for (double y : ys) {
                    for (double z : zs) {
                        const QVector4D clip =
                            cullMvp * QVector4D(static_cast<float>(x), static_cast<float>(y),
                                                static_cast<float>(z), 1.0f);
                        if (!(clip.w() > 1e-4f)) {
                            return true; // conservative when crossing the near plane
                        }
                        const float lim = clip.w() * 1.02f;
                        if (!(clip.x() > lim)) {
                            allRight = false;
                        }
                        if (!(clip.x() < -lim)) {
                            allLeft = false;
                        }
                        if (!(clip.y() > lim)) {
                            allTop = false;
                        }
                        if (!(clip.y() < -lim)) {
                            allBottom = false;
                        }
                    }
                }
            }
            return !(allRight || allLeft || allTop || allBottom);
        };
        tiles.erase(std::remove_if(tiles.begin(), tiles.end(),
                                   [&](const PrioritizedTile& item) {
                                       return !potentiallyVisible(item.extent);
                                   }),
                    tiles.end());
    }
    std::sort(tiles.begin(), tiles.end(),
              [](const PrioritizedTile& a, const PrioritizedTile& b) { return a.dist2 < b.dist2; });

    const bool useTerrainRelief = terrain_ && terrain_->isValid() && pitchDeg > 10.0;
    if (useTerrainRelief) {
        terrain_->setActiveZoomHint(z);
    }
    const QMatrix4x4 mvp = camera.viewProjection();
    if (useTerrainRelief) {
        gl_->glEnable(GL_DEPTH_TEST);
        gl_->glDepthFunc(GL_LEQUAL);
        gl_->glDepthMask(GL_TRUE);
        // Skirts are visible from both sides; keep them unculled in 2D.
        gl_->glDisable(GL_CULL_FACE);
    } else {
        gl_->glDisable(GL_DEPTH_TEST);
    }
    gl_->glUseProgram(progTerrain_);
    const GLint locMVP = gl_->glGetUniformLocation(progTerrain_, "uMVP");
    const GLint locUvRect = gl_->glGetUniformLocation(progTerrain_, "uUvRect");
    gl_->glUniformMatrix4fv(locMVP, 1, GL_FALSE, mvp.constData());
    gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);
    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uMode"), 0);
    if (useTerrainRelief) {
        // NW cartographic sun for clear terrain relief lighting
        gl_->glUniform3f(gl_->glGetUniformLocation(progTerrain_, "uLightDir"), -0.45f, 0.45f, 0.77f);
    } else {
        gl_->glUniform3f(gl_->glGetUniformLocation(progTerrain_, "uLightDir"), 0.4f, 0.3f, 0.85f);
    }
    const GLint locOpacity = gl_->glGetUniformLocation(progTerrain_, "uOpacity");
    gl_->glUniform1f(locOpacity, 1.f);
    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uTex"), 0);
    // Straight horizontal horizon haze driven by tilt angle. Keep it hidden at
    // shallow tilts and reveal both strength and band height smoothly as pitch
    // grows, so a small tilt stays map-only and the blue horizon expands gradually.
    const float pitchNorm = static_cast<float>(std::clamp(pitchDeg / 75.0, 0.0, 1.0));
    const HorizonPalette pal = horizonPalette(pitchDeg);
    const float horizonY = 1.0f - 0.16f * pitchNorm;
    const float fogBand = (0.12f + 0.20f * pitchNorm) * pal.reveal;
    const float fogStartY = horizonY - fogBand;
    const bool fogEnabled = tilted && fogBand > 1e-3f;

    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uFogEnabled"),
                     fogEnabled ? 1 : 0);
    gl_->glUniform1f(gl_->glGetUniformLocation(progTerrain_, "uFogStartY"), fogStartY);
    gl_->glUniform1f(gl_->glGetUniformLocation(progTerrain_, "uHorizonY"), horizonY);
    gl_->glUniform1f(gl_->glGetUniformLocation(progTerrain_, "uHorizonStrength"),
                     pal.strength);
    gl_->glUniform3f(gl_->glGetUniformLocation(progTerrain_, "uSkyTop"),
                     pal.topR, pal.topG, pal.topB);
    gl_->glUniform3f(gl_->glGetUniformLocation(progTerrain_, "uSkyBottom"),
                     pal.botR, pal.botG, pal.botB);

    const auto buildTerrain2DMesh = [&](const TileCoord& tc, const Extent& te,
                                        double cx, double cy, int segs) -> GpuMesh {
        const int kSegs = std::max(2, segs);
        const int kStride = kSegs + 1;
        // Sample one extra cell around the tile so edge normals can use
        // symmetric central differences that match neighboring tiles exactly.
        // Without the margin, one-sided differences at tile borders are shifted
        // half a cell inward and produce visible lighting seams between tiles.
        const int kExtStride = kSegs + 3;
        const double margin = 1.0 / static_cast<double>(kSegs);
        QVector<float> elev(kExtStride * kExtStride, 0.f);
        QVector<quint8> valid(kExtStride * kExtStride, 0);
        terrain_->sampleTileGridWithMargin(tc, kExtStride, margin, elev.data(), valid.data());

        bool allValid = true;
        for (int i = 0; i < valid.size(); ++i) {
            if (!valid[i]) {
                allValid = false;
                break;
            }
        }
        // Keep edge continuity when a neighbor sample is missing: fill from the
        // 8-neighborhood, iterate until stable, then fall back to the nearest
        // valid sample / tile mean so no vertex drops to 0 when the tile has data.
        if (!allValid) {
            const QVector<float> origElev = elev;
            const QVector<quint8> origValid = valid;
            const int nb[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                                  {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
            bool changed = true;
            int guard = 0;
            const int maxPasses = kExtStride * kExtStride;
            while (changed && guard++ < maxPasses) {
                changed = false;
                QVector<float> filledElev = elev;
                QVector<quint8> filledValid = valid;
                for (int iy = 0; iy < kExtStride; ++iy) {
                    for (int ix = 0; ix < kExtStride; ++ix) {
                        const int idx = iy * kExtStride + ix;
                        if (valid[idx]) {
                            continue;
                        }
                        float sum = 0.f;
                        int count = 0;
                        for (const auto& d : nb) {
                            const int nx = ix + d[0];
                            const int ny = iy + d[1];
                            if (nx < 0 || ny < 0 || nx >= kExtStride || ny >= kExtStride) {
                                continue;
                            }
                            const int nidx = ny * kExtStride + nx;
                            if (valid[nidx]) {
                                sum += elev[nidx];
                                ++count;
                            }
                        }
                        if (count > 0) {
                            filledElev[idx] = sum / static_cast<float>(count);
                            filledValid[idx] = 1;
                            changed = true;
                        }
                    }
                }
                elev.swap(filledElev);
                valid.swap(filledValid);
            }

            float validSum = 0.f;
            int validCount = 0;
            for (int i = 0; i < origElev.size(); ++i) {
                if (origValid[i]) {
                    validSum += origElev[i];
                    ++validCount;
                }
            }
            const float tileMean = (validCount > 0)
                ? (validSum / static_cast<float>(validCount))
                : 0.f;
            for (int iy = 0; iy < kExtStride; ++iy) {
                for (int ix = 0; ix < kExtStride; ++ix) {
                    const int idx = iy * kExtStride + ix;
                    if (valid[idx]) {
                        continue;
                    }
                    int bestDist2 = std::numeric_limits<int>::max();
                    float nearest = tileMean;
                    bool found = false;
                    for (int jy = 0; jy < kExtStride; ++jy) {
                        for (int jx = 0; jx < kExtStride; ++jx) {
                            const int jidx = jy * kExtStride + jx;
                            if (!origValid[jidx]) {
                                continue;
                            }
                            const int dx = jx - ix;
                            const int dy = jy - iy;
                            const int dist2 = dx * dx + dy * dy;
                            if (dist2 < bestDist2) {
                                bestDist2 = dist2;
                                nearest = origElev[jidx];
                                found = true;
                            }
                        }
                    }
                    if (found || validCount > 0) {
                        elev[idx] = nearest;
                        valid[idx] = 1;
                    }
                }
            }
        }

        const double centerLatDeg = mercatorYToLatDeg(0.5 * (te.minY + te.maxY));
        const double cosLat = std::max(0.15, std::cos(qDegreesToRadians(centerLatDeg)));
        const double cellMetersX =
            std::max(1.0, (te.width() * cosLat) / static_cast<double>(kSegs));
        const double cellMetersY =
            std::max(1.0, (te.height() * cosLat) / static_cast<double>(kSegs));
        const double ve = std::max(0.5, verticalExaggeration_);
        const double spanX = te.maxX - te.minX;
        const double spanY = te.maxY - te.minY;
        const auto extAt = [&](int ey, int ex) -> double {
            const int idx = ey * kExtStride + ex;
            return valid[idx] ? static_cast<double>(elev[idx]) : 0.0;
        };
        double minElev = std::numeric_limits<double>::infinity();
        double maxElev = -std::numeric_limits<double>::infinity();
        double minEdgeElev = minElev;
        double maxEdgeElev = maxElev;
        for (int iy = 0; iy < kStride; ++iy) {
            for (int ix = 0; ix < kStride; ++ix) {
                const int idx = (iy + 1) * kExtStride + (ix + 1);
                if (!valid[idx]) {
                    continue;
                }
                const double e = static_cast<double>(elev[idx]);
                minElev = std::min(minElev, e);
                maxElev = std::max(maxElev, e);
                if (ix == 0 || iy == 0 || ix == kSegs || iy == kSegs) {
                    minEdgeElev = std::min(minEdgeElev, e);
                    maxEdgeElev = std::max(maxEdgeElev, e);
                }
            }
        }
        if (!std::isfinite(minElev) || !std::isfinite(maxElev)) {
            minElev = 0.0;
            maxElev = 0.0;
            minEdgeElev = 0.0;
            maxEdgeElev = 0.0;
        }
        const double baseSkirt = std::clamp(te.height() * 0.02, 50.0, 5000.0);
        const double edgeRelief = std::max(0.0, maxEdgeElev - minEdgeElev);
        const double absRelief = std::max(std::abs(minElev), std::abs(maxElev));
        double skirt = std::max(baseSkirt * ve, std::max(edgeRelief, absRelief) * ve);
        skirt = std::max(skirt, std::max(0.0, maxElev) * ve + baseSkirt);
        skirt = std::clamp(skirt, 50.0, 2.0e6);
        const float skirtDepth = static_cast<float>(skirt);
        const float skirtFloor =
            static_cast<float>(std::min(minElev * ve, 0.0) - baseSkirt);

        QVector<float> verts;
        verts.reserve((kStride * kStride + 4 * kStride) * 8);
        QVector<unsigned int> indices;
        indices.reserve(kSegs * kSegs * 6 + 4 * kSegs * 6);

        for (int iy = 0; iy < kStride; ++iy) {
            const double t = static_cast<double>(iy) / static_cast<double>(kSegs);
            const double sy = (iy == 0) ? te.maxY : ((iy == kSegs) ? te.minY : (te.maxY - t * spanY));
            const int ey = iy + 1;
            const float uvV = static_cast<float>(1.0 - t);
            for (int ix = 0; ix < kStride; ++ix) {
                const double u = static_cast<double>(ix) / static_cast<double>(kSegs);
                const double sx = (ix == 0) ? te.minX : ((ix == kSegs) ? te.maxX : (te.minX + u * spanX));
                const int ex = ix + 1;
                const int idx = ey * kExtStride + ex;
                const double eVal = valid[idx] ? (static_cast<double>(elev[idx]) * ve) : 0.0;

                float px = static_cast<float>(sx - cx);
                float py = static_cast<float>(sy - cy);
                if (isReprojected) {
                    const Coordinate dst =
                        proj::transform(Coordinate(sx, sy), mercProj, viewProj);
                    if (!dst.isFinite()) {
                        return {};
                    }
                    px = static_cast<float>(dst.x - cx);
                    py = static_cast<float>(dst.y - cy);
                }

                // Central differences centered on the vertex; for edge vertices
                // the stencil reaches one cell into the neighboring tile so the
                // normal is identical on both sides of a shared border.
                const double eL = extAt(ey, ex - 1);
                const double eR = extAt(ey, ex + 1);
                const double eU = extAt(ey - 1, ex);
                const double eD = extAt(ey + 1, ex);

                const double dzdx = ((eR - eL) * ve) / (2.0 * cellMetersX);
                const double dzdy = ((eU - eD) * ve) / (2.0 * cellMetersY);
                double nx = -dzdx;
                double ny = -dzdy;
                double nz = 1.0;
                const double invLen = 1.0 / std::sqrt(nx * nx + ny * ny + nz * nz);
                nx *= invLen;
                ny *= invLen;
                nz *= invLen;

                verts.append(px);
                verts.append(py);
                verts.append(static_cast<float>(eVal));
                verts.append(static_cast<float>(nx));
                verts.append(static_cast<float>(ny));
                verts.append(static_cast<float>(nz));
                verts.append(static_cast<float>(u));
                verts.append(uvV);
            }
        }

        for (int iy = 0; iy < kSegs; ++iy) {
            for (int ix = 0; ix < kSegs; ++ix) {
                const unsigned int i0 = static_cast<unsigned int>(iy * kStride + ix);
                const unsigned int i1 = i0 + 1;
                const unsigned int i2 = i0 + static_cast<unsigned int>(kStride);
                const unsigned int i3 = i2 + 1;
                // Winding order matching CCW upward normal (+Z)
                indices.append(i0);
                indices.append(i2);
                indices.append(i1);
                indices.append(i1);
                indices.append(i2);
                indices.append(i3);
            }
        }

        auto appendSkirtVertex = [&](int gridIdx) {
            const int src = gridIdx * 8;
            verts.append(verts[src + 0]);
            verts.append(verts[src + 1]);
            verts.append(std::min(verts[src + 2] - skirtDepth, skirtFloor));
            verts.append(verts[src + 3]);
            verts.append(verts[src + 4]);
            verts.append(verts[src + 5]);
            verts.append(verts[src + 6]);
            verts.append(verts[src + 7]);
        };
        auto addSkirt = [&](const QVector<int>& edge, bool reverse) {
            const unsigned int base = static_cast<unsigned int>(verts.size() / 8);
            for (int idx : edge) {
                appendSkirtVertex(idx);
            }
            for (int k = 0; k + 1 < edge.size(); ++k) {
                const unsigned int t0 = static_cast<unsigned int>(edge[k]);
                const unsigned int t1 = static_cast<unsigned int>(edge[k + 1]);
                const unsigned int b0 = base + static_cast<unsigned int>(k);
                const unsigned int b1 = b0 + 1;
                if (!reverse) {
                    indices.append(t0);
                    indices.append(b0);
                    indices.append(t1);
                    indices.append(t1);
                    indices.append(b0);
                    indices.append(b1);
                } else {
                    indices.append(t0);
                    indices.append(t1);
                    indices.append(b0);
                    indices.append(t1);
                    indices.append(b1);
                    indices.append(b0);
                }
            }
        };
        QVector<int> northEdge, southEdge, westEdge, eastEdge;
        northEdge.reserve(kStride);
        southEdge.reserve(kStride);
        westEdge.reserve(kStride);
        eastEdge.reserve(kStride);
        for (int i = 0; i < kStride; ++i) {
            northEdge.append(i);
            southEdge.append(kSegs * kStride + i);
            westEdge.append(i * kStride);
            eastEdge.append(i * kStride + kSegs);
        }
        // Reverse N/E so every skirt winds CCW with an outward normal.
        addSkirt(northEdge, true);
        addSkirt(southEdge, false);
        addSkirt(westEdge, false);
        addSkirt(eastEdge, true);

        GpuMesh mesh;
        gl_->glGenVertexArrays(1, &mesh.vao);
        gl_->glGenBuffers(1, &mesh.vbo);
        gl_->glGenBuffers(1, &mesh.ebo);
        gl_->glBindVertexArray(mesh.vao);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        gl_->glBufferData(GL_ARRAY_BUFFER, verts.size() * static_cast<int>(sizeof(float)),
                          verts.constData(), GL_STATIC_DRAW);
        gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
        gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                          indices.size() * static_cast<int>(sizeof(unsigned int)),
                          indices.constData(), GL_STATIC_DRAW);
        const GLsizei strideBytes = 8 * sizeof(float);
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, strideBytes,
                                   reinterpret_cast<void*>(0));
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, strideBytes,
                                   reinterpret_cast<void*>(3 * sizeof(float)));
        gl_->glEnableVertexAttribArray(2);
        gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, strideBytes,
                                   reinterpret_cast<void*>(6 * sizeof(float)));
        mesh.indexCount = indices.size();
        return mesh;
    };

    const auto terrain2DSegs = [&](const Extent& te) -> int {
        const double tileX = (0.5 * (te.minX + te.maxX) - grid.origin().x) / tileSpan;
        const double tileY = (grid.origin().y - 0.5 * (te.minY + te.maxY)) / tileSpan;
        const double dx = tileX - centerTileX;
        const double dy = tileY - centerTileY;
        const double dist2 = dx * dx + dy * dy;
        if (dist2 < 4.0) {
            return 16;
        }
        if (dist2 < 16.0) {
            return 8;
        }
        return 4;
    };

    qint64 terrainMeshBuildNanos = 0;
    int terrainMeshesBuiltThisFrame = 0;
    const auto getTerrain2DMesh = [&](const TileCoord& tc, const Extent& te,
                                      double& outCx, double& outCy) -> const GpuMesh* {
        if (!useTerrainRelief) {
            return nullptr;
        }
        if (!terrain_->hasElevationForTile(tc)) {
            return nullptr;
        }
        outCx = 0.5 * (te.minX + te.maxX);
        outCy = 0.5 * (te.minY + te.maxY);
        if (isReprojected) {
            const Coordinate dst =
                proj::transform(Coordinate(outCx, outCy), mercProj, viewProj);
            if (!dst.isFinite()) {
                return nullptr;
            }
            outCx = dst.x;
            outCy = dst.y;
        }
        const int segs = terrain2DSegs(te);
        const uint64_t localRev = terrain_->localRevision(tc);
        const QString mKey = QStringLiteral("t2d/%1/%2/%3/%4/%5/%6/%7/%8/%9")
                                 .arg(tc.z)
                                 .arg(tc.x)
                                 .arg(tc.y)
                                 .arg(segs)
                                 .arg(localRev)
                                 .arg(verticalExaggerationEpoch_)
                                 .arg(terrainSourceEpoch_)
                                 .arg(isReprojected ? 1 : 0)
                                 .arg(isReprojected ? viewProj : QString());
        auto it = terrain2DMeshCache_.find(mKey);
        if (it == terrain2DMeshCache_.end()) {
            if (motionActive_) {
                return nullptr; // 运动期不新建地形网格，回退到平面四边形，停手后补全
            }
            if (terrainMeshBuildBudgetMs_ > 0.0 && terrainMeshesBuiltThisFrame > 0
                && static_cast<double>(terrainMeshBuildNanos) * 1e-6
                    >= terrainMeshBuildBudgetMs_) {
                return nullptr; // keep frame smooth; build remaining meshes over next frames
            }
            QElapsedTimer buildTimer;
            buildTimer.start();
            CachedMesh entry;
            entry.mesh = buildTerrain2DMesh(tc, te, outCx, outCy, segs);
            terrainMeshBuildNanos += buildTimer.nsecsElapsed();
            ++terrainMeshesBuiltThisFrame;
            entry.lastUsed = ++useClock_;
            it = terrain2DMeshCache_.insert(mKey, entry);
        } else {
            it->lastUsed = ++useClock_;
        }
        if (!it->mesh.vao || it->mesh.indexCount <= 0) {
            return nullptr;
        }
        return &it->mesh;
    };

    TileCoord currentTileCoord{-1, 0, 0};

    auto drawQuad = [&](const Extent& te, GLuint texId,
                        float u0, float v0, float u1, float v1,
                        float opacity = 1.f) {
        gl_->glUniform1f(locOpacity, opacity * static_cast<float>(activeLayerOpacity_));
        gl_->glActiveTexture(GL_TEXTURE0);
        gl_->glBindTexture(GL_TEXTURE_2D, texId);
        if (useTerrainRelief && currentTileCoord.z >= 0) {
            double cx = 0.0;
            double cy = 0.0;
            if (const GpuMesh* mesh = getTerrain2DMesh(currentTileCoord, te, cx, cy)) {
                QMatrix4x4 tileMvp = mvp;
                tileMvp.translate(static_cast<float>(cx - c.x),
                                  static_cast<float>(cy - c.y), 0.f);
                gl_->glUniformMatrix4fv(locMVP, 1, GL_FALSE, tileMvp.constData());
                gl_->glUniform4f(locUvRect, u0, v0, u1 - u0, v1 - v0);
                gl_->glBindVertexArray(mesh->vao);
                gl_->glDrawElements(GL_TRIANGLES, mesh->indexCount, GL_UNSIGNED_INT, nullptr);
                gl_->glUniformMatrix4fv(locMVP, 1, GL_FALSE, mvp.constData());
                gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);
                return;
            }
        }
        gl_->glBindVertexArray(quadVao_);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
        if (!isReprojected) {
            const float x0 = static_cast<float>(te.minX - c.x);
            const float y0 = static_cast<float>(te.minY - c.y);
            const float x1 = static_cast<float>(te.maxX - c.x);
            const float y1 = static_cast<float>(te.maxY - c.y);
            // pos.xyz, normal.xyz, uv
            const float verts[] = {
                x0, y0, 0, 0, 0, 1, u0, v0, x1, y0, 0, 0, 0, 1, u1, v0,
                x0, y1, 0, 0, 0, 1, u0, v1, x1, y1, 0, 0, 0, 1, u1, v1,
            };
            gl_->glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
            gl_->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            return;
        }

        const int segs = (z <= 4) ? 12 : 6;
        const int stride = segs + 1;
        QVector<float> gridPosX(stride * stride);
        QVector<float> gridPosY(stride * stride);
        QVector<quint8> gridValid(stride * stride, 0);
        const double spanX = te.maxX - te.minX;
        const double spanY = te.maxY - te.minY;
        for (int iy = 0; iy <= segs; ++iy) {
            const double ty = static_cast<double>(iy) / static_cast<double>(segs);
            const double sy = te.minY + ty * spanY;
            for (int ix = 0; ix <= segs; ++ix) {
                const double tx = static_cast<double>(ix) / static_cast<double>(segs);
                const double sx = te.minX + tx * spanX;
                const Coordinate dst = proj::transform(Coordinate(sx, sy), mercProj, viewProj);
                const int idx = iy * stride + ix;
                if (dst.isFinite()) {
                    gridPosX[idx] = static_cast<float>(dst.x - c.x);
                    gridPosY[idx] = static_cast<float>(dst.y - c.y);
                    gridValid[idx] = 1;
                }
            }
        }

        QVector<float> verts;
        verts.reserve(segs * segs * 6 * 8);
        auto pushVert = [&](int idx, float u, float v) {
            verts.append(gridPosX[idx]);
            verts.append(gridPosY[idx]);
            verts.append(0.f);
            verts.append(0.f);
            verts.append(0.f);
            verts.append(1.f);
            verts.append(u);
            verts.append(v);
        };
        for (int iy = 0; iy < segs; ++iy) {
            const float tv0 = v0 + (v1 - v0) * (static_cast<float>(iy) / static_cast<float>(segs));
            const float tv1 =
                v0 + (v1 - v0) * (static_cast<float>(iy + 1) / static_cast<float>(segs));
            for (int ix = 0; ix < segs; ++ix) {
                const int i00 = iy * stride + ix;
                const int i10 = i00 + 1;
                const int i01 = i00 + stride;
                const int i11 = i01 + 1;
                if (!(gridValid[i00] && gridValid[i10] && gridValid[i01] && gridValid[i11])) {
                    continue;
                }
                if (isViewGeographic) {
                    const float maxDx = std::max({std::abs(gridPosX[i10] - gridPosX[i00]),
                                                  std::abs(gridPosX[i11] - gridPosX[i01]),
                                                  std::abs(gridPosX[i01] - gridPosX[i00])});
                    if (maxDx > 180.f) {
                        continue;
                    }
                }
                const float tu0 =
                    u0 + (u1 - u0) * (static_cast<float>(ix) / static_cast<float>(segs));
                const float tu1 =
                    u0 + (u1 - u0) * (static_cast<float>(ix + 1) / static_cast<float>(segs));
                pushVert(i00, tu0, tv0);
                pushVert(i10, tu1, tv0);
                pushVert(i11, tu1, tv1);
                pushVert(i00, tu0, tv0);
                pushVert(i11, tu1, tv1);
                pushVert(i01, tu0, tv1);
            }
        }
        if (verts.isEmpty()) {
            return;
        }
        gl_->glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(verts.size() * sizeof(float)),
                          verts.constData(), GL_STREAM_DRAW);
        gl_->glDrawArrays(GL_TRIANGLES, 0, verts.size() / 8);
    };

    auto drawCachedPreview = [&](const TileCoord& tc, const Extent& te,
                                 double wrapOffsetX) -> bool {
        if (!tilePreviewEnabled_) {
            return false;
        }
        // Preview 1 (zoom-in): reuse nearest cached real ancestor tile with cropped UVs.
        bool drewAncestor = false;
        for (int up = 1; up <= tc.z; ++up) {
            const source::ParentTileFallback fb = source::parentFallback(tc, up);
            const QString pKey = textureKeyFor(fb.parent, activeLayerKey_);
            auto pit = textureCache_.find(pKey);
            if (pit != textureCache_.end() && !pit->isPlaceholder) {
                pit->lastUsed = ++useClock_;
                const float u0 = fb.uOffset;
                const float u1 = fb.uOffset + fb.uScale;
                // flipVertical puts tile top (localY=0) at v=1.0 in OpenGL texture space.
                const float v0 = 1.f - (fb.vOffset + fb.vScale);
                const float v1 = 1.f - fb.vOffset;
                drawQuad(te, pit->id, u0, v0, u1, v1, 1.f);
                drewAncestor = true;
                break;
            }
        }
        // Preview 2 (zoom-out): overlay cached real child tiles on top of ancestor.
        bool drewAllChildren = false;
        for (int dz = 1; dz <= 3; ++dz) {
            const int cz = tc.z + dz;
            if (cz > 22) {
                break;
            }
            const int span = 1 << dz;
            const int totalChildren = span * span;
            const int startX = tc.x << dz;
            const int startY = tc.y << dz;
            int hitCount = 0;
            for (int dx = 0; dx < span; ++dx) {
                for (int dy = 0; dy < span; ++dy) {
                    const TileCoord cc{cz, startX + dx, startY + dy};
                    const QString cKey = textureKeyFor(cc, activeLayerKey_);
                    auto cit = textureCache_.find(cKey);
                    if (cit != textureCache_.end() && !cit->isPlaceholder) {
                        cit->lastUsed = ++useClock_;
                        if (useTerrainRelief) {
                            terrain_->prefetchTile(cc);
                        }
                        const TileCoord savedCoord = currentTileCoord;
                        currentTileCoord = cc;
                        Extent childExt = grid.tileExtent(cc);
                        if (wrapOffsetX != 0.0) {
                            childExt.minX += wrapOffsetX;
                            childExt.maxX += wrapOffsetX;
                        }
                        drawQuad(childExt, cit->id, 0.f, 0.f, 1.f, 1.f, 1.f);
                        currentTileCoord = savedCoord;
                        ++hitCount;
                    }
                }
            }
            if (hitCount > 0) {
                drewAllChildren = (hitCount == totalChildren);
                break;
            }
        }
        return drewAncestor || drewAllChildren;
    };

    for (const PrioritizedTile& item : tiles) {
        const TileCoord tc = item.coord;
        const Extent te = item.extent;
        const double wrapOffsetX = te.minX - grid.tileExtent(tc).minX;
        currentTileCoord = tc;
        if (useTerrainRelief) {
            terrain_->prefetchTile(tc);
        }
        const QString key = textureKeyFor(tc, activeLayerKey_);
        auto texIt = textureCache_.find(key);
        if (texIt == textureCache_.end()) {
            QImage img = activeSource_->getMemoryCachedTile(tc);
            if (!img.isNull() && consumeInlineUploadBudget()) {
                GpuTexture tex = uploadTexture(img);
                tex.isPlaceholder = false;
                tex.lastUsed = ++useClock_;
                if (fadeEnabled) {
                    tex.fading = true;
                    tex.fadeStartMs = nowMs;
                }
                texIt = textureCache_.insert(key, tex);
            } else {
                if (!img.isNull()) {
                    // 内存缓存已有数据但本帧上传预算已用完：下一帧继续（调用方续帧）。
                    deferredTileUploads_ = true;
                } else {
                    activeSource_->requestTile(tc, item.dist2);
                }
                if (screenLabelsEnabled_ && activeSource_) {
                    collectTileLabels2D(tc, te, mvp, vp, c, item.dist2, viewProj);
                }
                // 不再在渲染线程逐瓦片生成占位位图：优先祖先/子瓦片预览，否则共享占位网格。
                const bool drewPreview =
                    tilePreviewEnabled_ && drawCachedPreview(tc, te, wrapOffsetX);
                if (!drewPreview) {
                    if (GpuTexture* ph = ensurePlaceholderTexture()) {
                        drawQuad(te, ph->id, 0.f, 0.f, 1.f, 1.f, 1.f);
                    }
                }
                continue;
            }
        } else if (texIt->isPlaceholder) {
            texIt->lastUsed = ++useClock_;
            QImage img = activeSource_->getMemoryCachedTile(tc);
            if (!img.isNull() && consumeInlineUploadBudget()) {
                GpuTexture& cur = texIt.value();
                GpuTexture next = uploadTexture(img);
                next.isPlaceholder = false;
                next.lastUsed = ++useClock_;
                if (fadeEnabled && cur.id != 0) {
                    if (cur.prevId) {
                        gl_->glDeleteTextures(1, &cur.prevId);
                    }
                    next.prevId = cur.id;
                    next.fading = true;
                    next.fadeStartMs = nowMs;
                    cur = next;
                } else {
                    destroyTexture(cur);
                    cur = next;
                }
            } else {
                if (!img.isNull()) {
                    deferredTileUploads_ = true;
                } else {
                    // Re-prioritize still-loading tiles toward the current map center.
                    activeSource_->requestTile(tc, item.dist2);
                }
            }
        } else {
            texIt->lastUsed = ++useClock_;
        }
        if (screenLabelsEnabled_ && activeSource_) {
            collectTileLabels2D(tc, te, mvp, vp, c, item.dist2, viewProj);
        }
        GpuTexture& curTex = texIt.value();
        if (!curTex.isPlaceholder) {
            if (curTex.fading && fadeEnabled) {
                const float t = std::clamp(
                    static_cast<float>(nowMs - curTex.fadeStartMs)
                        / static_cast<float>(tileFadeDurationMs_),
                    0.f, 1.f);
                // Smooth cubic ease-out fade-in
                const float inv = 1.f - t;
                const float alpha = 1.f - inv * inv * inv;
                if (t < 1.f) {
                    activeTileFades_ = true;
                    const bool hadPreview = drawCachedPreview(tc, te, wrapOffsetX);
                    if (!hadPreview) {
                        if (curTex.prevId != 0) {
                            drawQuad(te, curTex.prevId, 0.f, 0.f, 1.f, 1.f, 1.f);
                        } else if (GpuTexture* ph = ensurePlaceholderTexture()) {
                            // 无旧纹理/预览时用共享占位网格垫底，避免淡入时透出天空白闪。
                            drawQuad(te, ph->id, 0.f, 0.f, 1.f, 1.f, 1.f);
                        }
                    }
                    drawQuad(te, curTex.id, 0.f, 0.f, 1.f, 1.f, alpha);
                    continue;
                }
                curTex.fading = false;
                if (curTex.prevId) {
                    gl_->glDeleteTextures(1, &curTex.prevId);
                    curTex.prevId = 0;
                }
            }
            drawQuad(te, curTex.id, 0.f, 0.f, 1.f, 1.f, 1.f);
            continue;
        }

        if (!tilePreviewEnabled_) {
            drawQuad(te, curTex.id, 0.f, 0.f, 1.f, 1.f, 1.f);
            continue;
        }

        // Draw placeholder underneath only if no ancestor preview fully covers the tile.
        if (!drawCachedPreview(tc, te, wrapOffsetX)) {
            drawQuad(te, curTex.id, 0.f, 0.f, 1.f, 1.f, 1.f);
        }
    }

    gl_->glUniform1f(locOpacity, 1.f);
    gl_->glUniform4f(locUvRect, 0.f, 0.f, 1.f, 1.f);
    gl_->glUniformMatrix4fv(locMVP, 1, GL_FALSE, mvp.constData());
    gl_->glEnable(GL_DEPTH_TEST);
}

void MapRenderer::drawTerrain3D(const Map& map, const MapCamera& camera)
{
    const View* view = map.view();
    const Coordinate c = view->center();
    const Coordinate ll =
        proj::transform(c, view->projectionCode(), QStringLiteral("EPSG:4326"));
    std::shared_ptr<source::TerrainSource> terrain = terrain_;
    if (!terrain || !terrain->isValid()) {
        terrain = std::make_shared<source::ProceduralTerrainSource>(600.f);
    }

    // Base imagery draped when available; otherwise hypsometric.
    source::TileSource* firstTileSource = tileLayers_.isEmpty() ? nullptr : tileLayers_.first().source;
    if (firstTileSource && terrainMode_ == TerrainRenderMode::ImageryDrape) {
        // Draw draped tile meshes.
    }

    const int z = std::clamp(visibleZoom(map), 8, 14);
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const QSize vp = camera.viewportSize();
    const double res = view->resolution();
    const double halfW = 0.5 * std::max(1, vp.width()) * res;
    const double halfH = 0.5 * std::max(1, vp.height()) * res;
    const Extent ext(c.x - halfW * 1.1, c.y - halfH * 1.1, c.x + halfW * 1.1, c.y + halfH * 1.1);
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    grid.tileRangeForExtent(ext, z, minX, maxX, minY, maxY);
    maxX = std::min(maxX, minX + 4);
    maxY = std::min(maxY, minY + 4);

    TerrainMeshOptions opt;
    opt.resolution = 33;
    opt.verticalExaggeration = verticalExaggeration_;
    opt.centerLatDeg = ll.y;

    const QMatrix4x4 mvp = camera.viewProjection();
    gl_->glUseProgram(progTerrain_);
    gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progTerrain_, "uMVP"), 1, GL_FALSE,
                            mvp.constData());
    gl_->glUniform4f(gl_->glGetUniformLocation(progTerrain_, "uUvRect"), 0.f, 0.f, 1.f, 1.f);
    const int mode = terrainMode_ == TerrainRenderMode::Hillshade
                         ? 2
                         : (terrainMode_ == TerrainRenderMode::Hypsometric ? 1 : 1);
    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uMode"), mode);
    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uTex"), 0);
    gl_->glUniform3f(gl_->glGetUniformLocation(progTerrain_, "uLightDir"), 0.35f, 0.25f, 0.9f);
    gl_->glUniform1f(gl_->glGetUniformLocation(progTerrain_, "uOpacity"), 1.f);
    gl_->glUniform1i(gl_->glGetUniformLocation(progTerrain_, "uFogEnabled"), 0);

    // 1x1 white texture fallback for non-imagery modes
    static const uchar white[] = {255, 255, 255, 255};
    GpuTexture fallback;
    if (!textureCache_.contains(QStringLiteral("__white__"))) {
        QImage img(white, 1, 1, QImage::Format_RGBA8888);
        textureCache_.insert(QStringLiteral("__white__"), uploadTexture(img.copy()));
    }
    fallback = textureCache_[QStringLiteral("__white__")];

    for (int x = minX; x <= maxX; ++x) {
        for (int y = minY; y <= maxY; ++y) {
            const TileCoord tc{z, x, y};
            const QString key = QStringLiteral("tm/%1/%2/%3/%4")
                                    .arg(z)
                                    .arg(x)
                                    .arg(y)
                                    .arg(terrain->revision());
            auto mit = terrainMeshCache_.find(key);
            if (mit == terrainMeshCache_.end()) {
                const Extent te = grid.tileExtent(tc);
                TerrainMesh mesh = TerrainMeshBuilder::buildTileMesh(tc, te, *terrain, opt);
                // Convert absolute mercator to RTE local
                for (TerrainVertex& v : mesh.vertices) {
                    v.x = static_cast<float>(static_cast<double>(v.x) - c.x);
                    v.y = static_cast<float>(static_cast<double>(v.y) - c.y);
                }
                GpuMesh gpu;
                gl_->glGenVertexArrays(1, &gpu.vao);
                gl_->glGenBuffers(1, &gpu.vbo);
                gl_->glGenBuffers(1, &gpu.ebo);
                gl_->glBindVertexArray(gpu.vao);
                gl_->glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
                gl_->glBufferData(GL_ARRAY_BUFFER,
                                  mesh.vertices.size() * int(sizeof(TerrainVertex)),
                                  mesh.vertices.constData(), GL_STATIC_DRAW);
                gl_->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ebo);
                gl_->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                                  mesh.indices.size() * int(sizeof(uint32_t)),
                                  mesh.indices.constData(), GL_STATIC_DRAW);
                gl_->glEnableVertexAttribArray(0);
                gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex), nullptr);
                gl_->glEnableVertexAttribArray(1);
                gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                                           reinterpret_cast<void*>(3 * sizeof(float)));
                gl_->glEnableVertexAttribArray(2);
                gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                                           reinterpret_cast<void*>(6 * sizeof(float)));
                gpu.indexCount = mesh.indices.size();
                CachedMesh entry;
                entry.mesh = gpu;
                entry.lastUsed = ++useClock_;
                mit = terrainMeshCache_.insert(key, entry);
            } else {
                mit->lastUsed = ++useClock_;
            }
            const GpuMesh& gpu = mit->mesh;
            gl_->glActiveTexture(GL_TEXTURE0);
            gl_->glBindTexture(GL_TEXTURE_2D, fallback.id);
            gl_->glBindVertexArray(gpu.vao);
            gl_->glDrawElements(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_INT, nullptr);
        }
    }
}

void MapRenderer::drawModels(const Map& map, const MapCamera& camera)
{
    Q_UNUSED(map);
    const Coordinate origin = camera.origin();
    const QMatrix4x4 vp = camera.viewProjection();
    gl_->glUseProgram(progModel_);
    gl_->glUniform3f(gl_->glGetUniformLocation(progModel_, "uLightDir"), 0.4f, 0.2f, 0.9f);
    gl_->glUniform3f(gl_->glGetUniformLocation(progModel_, "uEye"), 0.f, 0.f,
                      static_cast<float>(camera.cameraDistance()));

    for (ModelGpu& m : models_) {
        if (!m.instance.visible) {
            continue;
        }
        const Coordinate merc = proj::fromLonLat(m.instance.lon, m.instance.lat);
        float elev = static_cast<float>(m.instance.altitude);
        if (m.instance.clampToTerrain && terrain_ && terrain_->isValid()) {
            float e = 0.f;
            if (terrain_->sampleElevation(m.instance.lon, m.instance.lat, e)) {
                elev = e * static_cast<float>(verticalExaggeration_);
            }
        }
        const float scale = static_cast<float>(m.instance.scale);
        const float latScale = static_cast<float>(1.0 / std::max(0.2, std::cos(m.instance.lat * proj::kPi / 180.0)));

        QMatrix4x4 model;
        model.translate(static_cast<float>(merc.x - origin.x),
                        static_cast<float>(merc.y - origin.y), elev);
        model.rotate(static_cast<float>(m.instance.heading), 0, 0, 1);
        model.rotate(static_cast<float>(m.instance.pitch), 1, 0, 0);
        model.rotate(static_cast<float>(m.instance.roll), 0, 1, 0);
        // Y-up asset -> Z-up world
        model.rotate(-90.f, 1, 0, 0);
        model.scale(scale * latScale, scale, scale);

        m.worldBounds = {};
        if (m.asset && m.asset->totalBounds.valid) {
            const QVector3D corners[8] = {
                {m.asset->totalBounds.min.x(), m.asset->totalBounds.min.y(), m.asset->totalBounds.min.z()},
                {m.asset->totalBounds.max.x(), m.asset->totalBounds.min.y(), m.asset->totalBounds.min.z()},
                {m.asset->totalBounds.min.x(), m.asset->totalBounds.max.y(), m.asset->totalBounds.min.z()},
                {m.asset->totalBounds.max.x(), m.asset->totalBounds.max.y(), m.asset->totalBounds.min.z()},
                {m.asset->totalBounds.min.x(), m.asset->totalBounds.min.y(), m.asset->totalBounds.max.z()},
                {m.asset->totalBounds.max.x(), m.asset->totalBounds.min.y(), m.asset->totalBounds.max.z()},
                {m.asset->totalBounds.min.x(), m.asset->totalBounds.max.y(), m.asset->totalBounds.max.z()},
                {m.asset->totalBounds.max.x(), m.asset->totalBounds.max.y(), m.asset->totalBounds.max.z()},
            };
            for (const QVector3D& p : corners) {
                m.worldBounds.expand(model.map(p));
            }
        }

        gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progModel_, "uMVP"), 1, GL_FALSE,
                                vp.constData());
        gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progModel_, "uModel"), 1, GL_FALSE,
                                model.constData());
        gl_->glUniform1i(gl_->glGetUniformLocation(progModel_, "uSelected"),
                         m.instance.selected ? 1 : 0);

        for (int i = 0; i < m.meshes.size(); ++i) {
            const source::ModelMaterial mat =
                (m.asset && i < static_cast<int>(m.asset->meshes.size()))
                    ? m.asset->meshes[static_cast<size_t>(i)].material
                    : source::ModelMaterial{};
            gl_->glUniform3f(gl_->glGetUniformLocation(progModel_, "uDiffuse"), mat.diffuse.x(),
                             mat.diffuse.y(), mat.diffuse.z());
            gl_->glUniform3f(gl_->glGetUniformLocation(progModel_, "uAmbient"), mat.ambient.x(),
                             mat.ambient.y(), mat.ambient.z());
            gl_->glUniform3f(gl_->glGetUniformLocation(progModel_, "uSpecular"), mat.specular.x(),
                             mat.specular.y(), mat.specular.z());
            gl_->glUniform1f(gl_->glGetUniformLocation(progModel_, "uShininess"), mat.shininess);
            gl_->glBindVertexArray(m.meshes[i].vao);
            gl_->glDrawElements(GL_TRIANGLES, m.meshes[i].indexCount, GL_UNSIGNED_INT, nullptr);
        }
    }
}

void MapRenderer::drawGpuPointLayers(const Map& map, const MapCamera& camera)
{
    if (!gl_ || !progGpuPoints_ || !gpuPointVao_ || !gpuPointVbo_) return;
    const double zoom = map.view() ? map.view()->zoom() : 0.0;
    QVector<float> verts;
    std::function<void(const std::shared_ptr<layer::BaseLayer>&, double)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& l, double op) {
            if (!l || !l->visible()) return;
            const double opacity = op * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto g = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
                    for (const auto& c : g->layers()) walk(c, opacity);
                }
            } else if (auto* pl = dynamic_cast<layer::GpuPointLayer*>(l.get())) {
                if (zoom < pl->minZoom() || zoom > pl->maxZoom() || opacity <= 0.0) return;
                for (const GpuPoint& pt : pl->points()) {
                    if (!pt.coord.isFinite()) continue;
                    const QColor c = pl->effectiveColor(pt);
                    verts.append(static_cast<float>(pt.coord.x - camera.origin().x));
                    verts.append(static_cast<float>(pt.coord.y - camera.origin().y));
                    verts.append(0.0f);
                    verts.append(static_cast<float>(c.redF()));
                    verts.append(static_cast<float>(c.greenF()));
                    verts.append(static_cast<float>(c.blueF()));
                    verts.append(static_cast<float>(c.alphaF() * opacity));
                    verts.append(pl->effectiveSize(pt));
                }
            }
        };
    for (const auto& l : map.layers()) walk(l, 1.0);
    if (verts.isEmpty()) return;
    const int count = verts.size() / 8;
    gl_->glDisable(GL_DEPTH_TEST);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl_->glEnable(GL_PROGRAM_POINT_SIZE);
    gl_->glUseProgram(progGpuPoints_);
    gl_->glUniformMatrix4fv(gl_->glGetUniformLocation(progGpuPoints_, "uVP"), 1, GL_FALSE,
                            camera.viewProjection().constData());
    gl_->glBindVertexArray(gpuPointVao_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, gpuPointVbo_);
    gl_->glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)),
                      verts.constData(), GL_STREAM_DRAW);
    gl_->glDrawArrays(GL_POINTS, 0, count);
    gl_->glBindVertexArray(0);
    gl_->glEnable(GL_DEPTH_TEST);
}

void MapRenderer::render(const Map& map, const MapCamera& camera)
{
    if (!ready_ || !gl_) {
        return;
    }
    frameStartClock_ = useClock_;
    screenLabels_.clear();
    deferredTileUploads_ = false;
    inlineUploadsThisFrame_ = 0;
    inlineUploadBudgetTimer_.start();
    const bool mode3d = map.view()->mode() == ViewMode::Mode3D;
    gl_->glClearColor(mode3d ? 0.01f : 0.08f, mode3d ? 0.02f : 0.12f,
                      mode3d ? 0.05f : 0.18f, 1.f);
    gl_->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl_->glEnable(GL_DEPTH_TEST);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    drawSky(camera, mode3d, map.view()->pitch());

    if (mode3d) {
        drawGlobe3D(map, camera);
        tile3d_.drawGlobe(map, globeCamera_.viewProjection,
                          {globeCamera_.eye.x(), globeCamera_.eye.y(), globeCamera_.eye.z()},
                          globeCamera_.altitude, proj::kWgs84A);
    } else {
        drawTiles2D(map, camera);
        tile3d_.draw2D(map, camera);
        vectorGl_.draw(map, camera);
        drawGpuPointLayers(map, camera);
        drawModels(map, camera);
    }
    trimGpuCaches();
}

} // namespace render
} // namespace maplite
