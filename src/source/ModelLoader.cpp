#include "maplite/source/ModelLoader.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QVector2D>
#include <QtMath>
#include <cmath>
#include <unordered_map>

#if defined(MLQT_HAVE_ASSIMP) && MLQT_HAVE_ASSIMP
#  include <assimp/Importer.hpp>
#  include <assimp/postprocess.h>
#  include <assimp/scene.h>
#endif

namespace maplite {
namespace source {
namespace {

void finalizeBounds(ModelAsset& asset)
{
    asset.totalBounds = {};
    for (ModelSubMesh& mesh : asset.meshes) {
        mesh.localBounds = {};
        for (const ModelVertex& v : mesh.vertices) {
            mesh.localBounds.expand(QVector3D(v.px, v.py, v.pz));
        }
        if (mesh.localBounds.valid) {
            asset.totalBounds.expand(mesh.localBounds.min);
            asset.totalBounds.expand(mesh.localBounds.max);
        }
    }
}

QVector3D parseVec3(const QStringList& parts, int start)
{
    return QVector3D(parts.value(start).toFloat(), parts.value(start + 1).toFloat(),
                     parts.value(start + 2).toFloat());
}

} // namespace

bool ObjModelLoader::canLoad(const QString& path) const
{
    return path.endsWith(QLatin1String(".obj"), Qt::CaseInsensitive);
}

std::shared_ptr<ModelAsset> ObjModelLoader::load(const QString& path) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return nullptr;
    }

    auto asset = std::make_shared<ModelAsset>();
    asset->sourcePath = path;

    QVector<QVector3D> positions;
    QVector<QVector3D> normals;
    QVector<QVector2D> uvs;
    std::unordered_map<std::string, ModelMaterial> materials;
    QString currentMtl;

    // First pass materials from sidecar mtl if present.
    const QFileInfo fi(path);
    const QString mtlPath = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".mtl");
    QFile mtlFile(mtlPath);
    if (mtlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream ms(&mtlFile);
        ModelMaterial* cur = nullptr;
        while (!ms.atEnd()) {
            const QString line = ms.readLine().trimmed();
            if (line.startsWith(QLatin1String("newmtl "))) {
                currentMtl = line.mid(7).trimmed();
                materials[currentMtl.toStdString()] = ModelMaterial{};
                cur = &materials[currentMtl.toStdString()];
            } else if (cur && line.startsWith(QLatin1String("Kd "))) {
                const QStringList p = line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                                 Qt::SkipEmptyParts
#else
                                                 QString::SkipEmptyParts
#endif
                );
                cur->diffuse = parseVec3(p, 1);
            } else if (cur && line.startsWith(QLatin1String("Ka "))) {
                const QStringList p = line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                                 Qt::SkipEmptyParts
#else
                                                 QString::SkipEmptyParts
#endif
                );
                cur->ambient = parseVec3(p, 1);
            } else if (cur && line.startsWith(QLatin1String("Ks "))) {
                const QStringList p = line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                                 Qt::SkipEmptyParts
#else
                                                 QString::SkipEmptyParts
#endif
                );
                cur->specular = parseVec3(p, 1);
            } else if (cur && line.startsWith(QLatin1String("Ns "))) {
                cur->shininess = line.section(QLatin1Char(' '), 1).toFloat();
            }
        }
    }

    ModelSubMesh mesh;
    currentMtl.clear();
    auto flushMesh = [&]() {
        if (mesh.vertices.empty()) {
            return;
        }
        if (!currentMtl.isEmpty() && materials.count(currentMtl.toStdString())) {
            mesh.material = materials[currentMtl.toStdString()];
        }
        asset->meshes.push_back(mesh);
        mesh = ModelSubMesh{};
    };

    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList parts = line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                             Qt::SkipEmptyParts
#else
                                             QString::SkipEmptyParts
#endif
        );
        if (parts.isEmpty()) {
            continue;
        }
        if (parts[0] == QLatin1String("v") && parts.size() >= 4) {
            positions.push_back(parseVec3(parts, 1));
        } else if (parts[0] == QLatin1String("vn") && parts.size() >= 4) {
            normals.push_back(parseVec3(parts, 1));
        } else if (parts[0] == QLatin1String("vt") && parts.size() >= 3) {
            uvs.push_back(QVector2D(parts[1].toFloat(), parts[2].toFloat()));
        } else if (parts[0] == QLatin1String("usemtl") && parts.size() >= 2) {
            flushMesh();
            currentMtl = parts[1];
        } else if (parts[0] == QLatin1String("f") && parts.size() >= 4) {
            QVector<uint32_t> faceIdx;
            for (int i = 1; i < parts.size(); ++i) {
                const QStringList idx = parts[i].split(QLatin1Char('/'));
                int pi = idx.value(0).toInt();
                int ti = idx.size() > 1 ? idx.value(1).toInt() : 0;
                int ni = idx.size() > 2 ? idx.value(2).toInt() : 0;
                if (pi < 0) {
                    pi = positions.size() + pi + 1;
                }
                if (ti < 0) {
                    ti = uvs.size() + ti + 1;
                }
                if (ni < 0) {
                    ni = normals.size() + ni + 1;
                }
                ModelVertex v;
                if (pi >= 1 && pi <= positions.size()) {
                    const QVector3D p = positions[pi - 1];
                    v.px = p.x();
                    v.py = p.y();
                    v.pz = p.z();
                }
                if (ti >= 1 && ti <= uvs.size()) {
                    v.u = uvs[ti - 1].x();
                    v.v = uvs[ti - 1].y();
                }
                if (ni >= 1 && ni <= normals.size()) {
                    const QVector3D n = normals[ni - 1];
                    v.nx = n.x();
                    v.ny = n.y();
                    v.nz = n.z();
                }
                const uint32_t index = static_cast<uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back(v);
                faceIdx.push_back(index);
            }
            // Fan triangulation
            for (int i = 1; i + 1 < faceIdx.size(); ++i) {
                mesh.indices.push_back(faceIdx[0]);
                mesh.indices.push_back(faceIdx[i]);
                mesh.indices.push_back(faceIdx[i + 1]);
            }
        }
    }
    flushMesh();

    // Generate flat normals if missing.
    for (ModelSubMesh& m : asset->meshes) {
        bool hasNormals = false;
        for (const ModelVertex& v : m.vertices) {
            if (std::abs(v.nx) + std::abs(v.ny) + std::abs(v.nz) > 1e-6f) {
                hasNormals = true;
                break;
            }
        }
        if (!hasNormals) {
            for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
                ModelVertex& a = m.vertices[m.indices[i]];
                ModelVertex& b = m.vertices[m.indices[i + 1]];
                ModelVertex& c = m.vertices[m.indices[i + 2]];
                const QVector3D n = QVector3D::crossProduct(
                    QVector3D(b.px - a.px, b.py - a.py, b.pz - a.pz),
                    QVector3D(c.px - a.px, c.py - a.py, c.pz - a.pz)).normalized();
                for (ModelVertex* vv : {&a, &b, &c}) {
                    vv->nx = n.x();
                    vv->ny = n.y();
                    vv->nz = n.z();
                }
            }
        }
    }

    finalizeBounds(*asset);
    if (asset->meshes.empty()) {
        return nullptr;
    }
    return asset;
}

#if defined(MLQT_HAVE_ASSIMP) && MLQT_HAVE_ASSIMP
bool AssimpModelLoader::canLoad(const QString& path) const
{
    Q_UNUSED(path);
    return true;
}

std::shared_ptr<ModelAsset> AssimpModelLoader::load(const QString& path) const
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(
        path.toStdString(),
        aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_PreTransformVertices
            | aiProcess_FlipUVs);
    if (!scene || !scene->mRootNode) {
        return nullptr;
    }

    auto asset = std::make_shared<ModelAsset>();
    asset->sourcePath = path;
    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        ModelSubMesh out;
        out.vertices.reserve(mesh->mNumVertices);
        for (unsigned i = 0; i < mesh->mNumVertices; ++i) {
            ModelVertex v;
            v.px = mesh->mVertices[i].x;
            v.py = mesh->mVertices[i].y;
            v.pz = mesh->mVertices[i].z;
            if (mesh->HasNormals()) {
                v.nx = mesh->mNormals[i].x;
                v.ny = mesh->mNormals[i].y;
                v.nz = mesh->mNormals[i].z;
            }
            if (mesh->HasTextureCoords(0)) {
                v.u = mesh->mTextureCoords[0][i].x;
                v.v = mesh->mTextureCoords[0][i].y;
            }
            out.vertices.push_back(v);
        }
        for (unsigned f = 0; f < mesh->mNumFaces; ++f) {
            const aiFace& face = mesh->mFaces[f];
            for (unsigned idx = 0; idx < face.mNumIndices; ++idx) {
                out.indices.push_back(face.mIndices[idx]);
            }
        }
        if (mesh->mMaterialIndex < scene->mNumMaterials) {
            aiColor3D color(0.8f, 0.8f, 0.8f);
            scene->mMaterials[mesh->mMaterialIndex]->Get(AI_MATKEY_COLOR_DIFFUSE, color);
            out.material.diffuse = QVector3D(color.r, color.g, color.b);
        }
        asset->meshes.push_back(std::move(out));
    }
    finalizeBounds(*asset);
    return asset->meshes.empty() ? nullptr : asset;
}
#endif

std::shared_ptr<ModelAsset> loadModelFile(const QString& path)
{
#if defined(MLQT_HAVE_ASSIMP) && MLQT_HAVE_ASSIMP
    AssimpModelLoader assimp;
    if (auto asset = assimp.load(path)) {
        return asset;
    }
#endif
    ObjModelLoader obj;
    if (obj.canLoad(path)) {
        return obj.load(path);
    }
    return nullptr;
}

} // namespace source
} // namespace maplite
