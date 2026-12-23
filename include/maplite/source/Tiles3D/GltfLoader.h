#pragma once

#include "maplite/source/Tiles3D/TileContent.h"

namespace maplite {
namespace source {

/** Rotate glTF Y-up content into 3D Tiles Z-up tile space (Rx(+90°)). */
Mat4d gltfYUpToZUp();

} // namespace source
} // namespace maplite
