#include <rapture/scene/instances/Terrain3D.h>

#include "scene/components/TerrainComponent.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/scene/Scene.h>

namespace Rapture {

static constexpr std::string_view KEY_TERRAIN = "terrain";

Terrain3D::Terrain3D(Scene &scene, std::string_view name) : Node3D(scene, name)
{
    m_entity.set<TerrainComponent>();
}

const TypeInfo &Terrain3D::staticType()
{
    static const TypeInfo type("Terrain3D", &Node3D::staticType());
    return type;
}

const TypeInfo &Terrain3D::type() const
{
    return staticType();
}

void Terrain3D::setTerrain(AssetHandle terrain)
{
    if (m_terrain == terrain) {
        return;
    }

    Ref<ATerrain> resolved;
    if (terrain != INVALID_ASSET_HANDLE) {
        resolved = AssetManager::getAsset<ATerrain>(terrain);
        if (!resolved) {
            RP_CORE_ERROR("terrain {} could not be resolved for '{}'", terrain, name());
            return;
        }
    }

    m_entity.write<TerrainComponent>()->terrain = std::move(resolved);
    m_terrain = terrain;
}

void Terrain3D::serialize(WriteNode node) const
{
    Node3D::serialize(node);
    node.set(KEY_TERRAIN, m_terrain);
}

void Terrain3D::deserialize(ReadNode node)
{
    Node3D::deserialize(node);
    setTerrain(node.child(KEY_TERRAIN).asU64(INVALID_ASSET_HANDLE));
}

} // namespace Rapture
