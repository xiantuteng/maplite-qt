#pragma once

#include "qtopenlayers/source/ModelAsset.h"

#include <QString>
#include <memory>

namespace ol {
namespace source {

class ModelLoader {
public:
    virtual ~ModelLoader() = default;
    virtual bool canLoad(const QString& path) const = 0;
    virtual std::shared_ptr<ModelAsset> load(const QString& path) const = 0;
};

class ObjModelLoader : public ModelLoader {
public:
    bool canLoad(const QString& path) const override;
    std::shared_ptr<ModelAsset> load(const QString& path) const override;
};

#if defined(QTOL_HAVE_ASSIMP) && QTOL_HAVE_ASSIMP
class AssimpModelLoader : public ModelLoader {
public:
    bool canLoad(const QString& path) const override;
    std::shared_ptr<ModelAsset> load(const QString& path) const override;
};
#endif

/** Prefer Assimp when available, otherwise OBJ. */
std::shared_ptr<ModelAsset> loadModelFile(const QString& path);

} // namespace source
} // namespace ol
