#pragma once

#include <QImage>
#include <QString>
#include <QVector3D>
#include <QVector>
#include <algorithm>
#include <vector>

namespace maplite {
namespace source {

struct ModelVertex {
    float px = 0, py = 0, pz = 0;
    float nx = 0, ny = 0, nz = 1;
    float u = 0, v = 0;
};

struct AABB {
    QVector3D min{0, 0, 0};
    QVector3D max{0, 0, 0};
    bool valid = false;

    void expand(const QVector3D& p)
    {
        if (!valid) {
            min = max = p;
            valid = true;
            return;
        }
        min.setX(std::min(min.x(), p.x()));
        min.setY(std::min(min.y(), p.y()));
        min.setZ(std::min(min.z(), p.z()));
        max.setX(std::max(max.x(), p.x()));
        max.setY(std::max(max.y(), p.y()));
        max.setZ(std::max(max.z(), p.z()));
    }
};

struct ModelMaterial {
    QVector3D ambient{0.2f, 0.2f, 0.2f};
    QVector3D diffuse{0.8f, 0.8f, 0.8f};
    QVector3D specular{0.2f, 0.2f, 0.2f};
    float shininess = 32.f;
    QImage diffuseTexture;
};

struct ModelSubMesh {
    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;
    ModelMaterial material;
    AABB localBounds;
};

struct ModelAsset {
    QString sourcePath;
    std::vector<ModelSubMesh> meshes;
    AABB totalBounds;
};

struct ModelInstance {
    QString id;
    QString name;
    QString assetPath;
    double lon = 0.0;
    double lat = 0.0;
    double altitude = 0.0;
    bool clampToTerrain = true;
    double scale = 1.0;
    double heading = 0.0;
    double pitch = 0.0;
    double roll = 0.0;
    bool visible = true;
    bool selected = false;
};

} // namespace source
} // namespace maplite
