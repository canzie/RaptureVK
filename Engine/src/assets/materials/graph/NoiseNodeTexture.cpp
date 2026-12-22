#include <rapture/assets/materials/graph/NoiseNodeTexture.h>

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>
#include <rapture/core/utils/rp_assert.h>
#include <rapture/renderer/generators/textures/ProceduralTextures.h>

namespace Rapture {

static std::unique_ptr<ProceduralTexture> s_createGenerator(NodeTypeId type)
{
    switch (type) {
    case MNT_TEXTURE_WHITE_NOISE:
        return ProceduralTexture::createWhiteNoiseGenerator();
    case MNT_TEXTURE_PERLIN:
        return ProceduralTexture::createPerlinNoiseGenerator();
    case MNT_TEXTURE_SIMPLEX:
        return ProceduralTexture::createSimplexNoiseGenerator();
    case MNT_TEXTURE_RIDGED:
        return ProceduralTexture::createRidgedNoiseGenerator();
    default:
        return nullptr;
    }
}

NoiseNodeTexture::NoiseNodeTexture(NodeTypeId type) : m_type(type), m_generator(s_createGenerator(type))
{
    RP_ASSERT(isNoiseNode(type), "node type {} is no noise node", type);
}

NoiseNodeTexture::~NoiseNodeTexture() = default;

bool NoiseNodeTexture::isNoiseNode(NodeTypeId type)
{
    return type == MNT_TEXTURE_WHITE_NOISE || type == MNT_TEXTURE_PERLIN || type == MNT_TEXTURE_SIMPLEX ||
           type == MNT_TEXTURE_RIDGED;
}

bool NoiseNodeTexture::generate(std::span<const std::optional<PinValue>> settingValues)
{
    if (m_generator == nullptr) {
        return false;
    }

    const std::vector<PinDef> &settings = MaterialNodeRegistry::getNodeSet().findDefinition(m_type)->settings;
    RP_ASSERT(settings.size() == m_generator->getParameters().size(),
              "a noise node has one setting per parameter of its generator, in the same order");

    for (size_t i = 0; i < settings.size(); ++i) {
        const PinDef &setting = settings[i];
        const bool authored = i < settingValues.size() && settingValues[i].has_value();
        const PinValue value =
            Graph_clampPinValue(authored ? *settingValues[i] : setting.defaultValue, setting.type, setting.min, setting.max);
        if (setting.type == PinType::INT) {
            m_generator->setParameterInt(i, value.i);
        } else {
            m_generator->setParameterFloat(i, value.f);
        }
    }
    m_generator->generate();
    return true;
}

Ref<ATexture> NoiseNodeTexture::getTexture() const
{
    return m_generator != nullptr ? m_generator->getTextureAsset() : Ref<ATexture>{};
}

} // namespace Rapture
