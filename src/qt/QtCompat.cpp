#include "maplite/qt/QtCompat.h"
#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"
#include "maplite/core/Projection.h"

#include <QMetaType>
#include <mutex>

namespace maplite {
namespace qt {

void registerMetaTypes()
{
    static std::once_flag once;
    std::call_once(once, [] {
        qRegisterMetaType<maplite::ViewMode>("maplite::ViewMode");
        qRegisterMetaType<maplite::GeometryType>("maplite::GeometryType");
        qRegisterMetaType<maplite::LayerType>("maplite::LayerType");
        qRegisterMetaType<maplite::TerrainRenderMode>("maplite::TerrainRenderMode");
        qRegisterMetaType<maplite::TileCoord>("maplite::TileCoord");
        qRegisterMetaType<maplite::Coordinate>("maplite::Coordinate");
        qRegisterMetaType<maplite::Extent>("maplite::Extent");
    });
}

} // namespace qt
} // namespace maplite

namespace maplite {
namespace proj {

void registerMetaTypes()
{
    maplite::qt::registerMetaTypes();
}

} // namespace proj
} // namespace maplite
