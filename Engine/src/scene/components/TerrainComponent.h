#ifndef RAPTURE__TERRAIN_COMPONENT_H
#define RAPTURE__TERRAIN_COMPONENT_H

#include <rapture/assets/terrains/ATerrain.h>
#include <rapture/core/utils/Ref.h>

namespace Rapture {

/**
 * @brief A terrain drawn at its entity's position
 */
struct TerrainComponent {
    Ref<ATerrain> terrain;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_COMPONENT_H
