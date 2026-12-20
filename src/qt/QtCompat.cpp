#include "qtopenlayers/qt/QtCompat.h"
#include "qtopenlayers/core/Coordinate.h"
#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/Types.h"
#include "qtopenlayers/core/Projection.h"

#include <QMetaType>
#include <mutex>

namespace ol {
namespace qt {

void registerMetaTypes()
{
    static std::once_flag once;
    std::call_once(once, [] {
        qRegisterMetaType<ol::ViewMode>("ol::ViewMode");
        qRegisterMetaType<ol::GeometryType>("ol::GeometryType");
        qRegisterMetaType<ol::LayerType>("ol::LayerType");
        qRegisterMetaType<ol::TerrainRenderMode>("ol::TerrainRenderMode");
        qRegisterMetaType<ol::TileCoord>("ol::TileCoord");
        qRegisterMetaType<ol::Coordinate>("ol::Coordinate");
        qRegisterMetaType<ol::Extent>("ol::Extent");
    });
}

} // namespace qt
} // namespace ol

namespace ol {
namespace proj {

void registerMetaTypes()
{
    ol::qt::registerMetaTypes();
}

} // namespace proj
} // namespace ol
