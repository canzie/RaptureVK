#ifndef RAPTURE__TERRAIN3D_H
#define RAPTURE__TERRAIN3D_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/scene/instances/Node3D.h>

namespace Rapture {

/**
 * @brief A terrain asset placed in the scene, its ground starting at this object's position
 *
 * Only the position applies, rotation and scale leave the terrain as it is.
 */
class Terrain3D : public Node3D {
  public:
    Terrain3D(Scene &scene, std::string_view name);

    static const TypeInfo &staticType();
    const TypeInfo &type() const override;

    AssetHandle terrain() const { return m_terrain; }

    /**
     * @brief Places a terrain asset at this object
     * @param terrain The terrain asset, or INVALID_ASSET_HANDLE for none
     */
    void setTerrain(AssetHandle terrain);

    void serialize(WriteNode node) const override;
    void deserialize(ReadNode node) override;

  private:
    AssetHandle m_terrain = INVALID_ASSET_HANDLE;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN3D_H
