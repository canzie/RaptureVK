#include <rapture/assets/terrains/ATerrain.h>

#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

ATerrain::ATerrain(std::unique_ptr<Terrain> terrain) : m_terrain(std::move(terrain))
{
    RP_ASSERT(m_terrain != nullptr, "a terrain asset has to hold a terrain");
}

const TypeInfo &ATerrain::staticType()
{
    static const TypeInfo type("ATerrain", &Asset::staticType());
    return type;
}

const TypeInfo &ATerrain::type() const
{
    return staticType();
}

std::vector<uint8_t> ATerrain::serialize() const
{
    return m_terrain->serialize();
}

} // namespace Rapture
