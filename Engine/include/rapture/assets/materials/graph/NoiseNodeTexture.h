#ifndef RAPTURE__NOISE_NODE_TEXTURE_H
#define RAPTURE__NOISE_NODE_TEXTURE_H

#include <memory>
#include <optional>
#include <span>

#include <rapture/assets/textures/ATexture.h>
#include <rapture/graph/NodeSet.h>
#include <rapture/graph/PinTypes.h>

namespace Rapture {

class ProceduralTexture;

/**
 * @brief The texture a noise node of a material graph samples, generated from the node's settings
 */
class NoiseNodeTexture {
  public:
    /**
     * @brief Creates the texture without generating its contents
     * @param type The noise node type
     */
    explicit NoiseNodeTexture(NodeTypeId type);
    ~NoiseNodeTexture();

    /**
     * @brief Whether a material node type samples a texture generated from its settings
     * @param type The node type
     * @return True for a noise node
     */
    static bool isNoiseNode(NodeTypeId type);

    /**
     * @brief Generates the texture's contents
     * @param settingValues The node's authored settings, one left unset or missing takes its default
     * @return True if the texture now holds the noise
     */
    bool generate(std::span<const std::optional<PinValue>> settingValues);

    /**
     * @brief The texture asset
     * @return The texture, or empty if it could not be created
     */
    Ref<ATexture> getTexture() const;

  private:
    NodeTypeId m_type;
    std::unique_ptr<ProceduralTexture> m_generator;
};

} // namespace Rapture

#endif // RAPTURE__NOISE_NODE_TEXTURE_H
