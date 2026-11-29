#ifndef RAPTURE__ATERRAIN_H
#define RAPTURE__ATERRAIN_H

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/terrains/Terrain.h>

#include <memory>

namespace Rapture {

/**
 * @brief A terrain asset, one heightfield and the material it is shaded with
 */
class ATerrain : public Asset {
  public:
    explicit ATerrain(std::unique_ptr<Terrain> terrain);

    static const TypeInfo &staticType();
    const TypeInfo &type() const override;

    std::vector<uint8_t> serialize() const override;

    Terrain &terrain() { return *m_terrain; }
    const Terrain &terrain() const { return *m_terrain; }

    Terrain *operator->() const { return m_terrain.get(); }

  private:
    std::unique_ptr<Terrain> m_terrain;
};

} // namespace Rapture

#endif // RAPTURE__ATERRAIN_H
