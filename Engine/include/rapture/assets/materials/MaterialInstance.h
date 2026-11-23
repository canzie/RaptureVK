#ifndef RAPTURE__MATERIAL_INSTANCE_H
#define RAPTURE__MATERIAL_INSTANCE_H

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/GraphInstanceData.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialData.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/core/events/AssetEvents.h>

#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace Rapture {

class Texture;

struct PendingTexture {
    ParameterId parameterId;
    Texture *texture;
};

class MaterialInstance {
  public:
    MaterialInstance(Ref<AMaterial> material, const std::string &name = "");
    ~MaterialInstance();

    BaseMaterial *getBaseMaterial() const { return m_baseMaterial ? &m_baseMaterial.get()->material() : nullptr; }
    AssetHandle getBaseMaterialHandle() const { return m_baseMaterial ? m_baseMaterial.get()->handle() : INVALID_ASSET_HANDLE; }

    std::vector<uint8_t> serialize() const;
    static std::unique_ptr<MaterialInstance> deserialize(std::span<const uint8_t> blob);

    const std::string &getName() const { return m_name; }
    uint32_t getBindlessIndex() const { return m_bindlessIndex; }
    const MaterialData &getData() const { return m_data; }
    uint32_t getFlags() const { return m_data.flags; }

    template <typename T>
    void setParameter(const ParameterId &id, const T &value)
    {
        setValueParameter(id, PinValue(value), static_cast<uint32_t>(sizeof(T) / sizeof(uint32_t)));
    }

    template <typename T>
    T getParameter(const ParameterId &id) const
    {
        T value{};
        const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
        if (parameter == nullptr) {
            return value;
        }
        if (parameter->offset + sizeof(T) / sizeof(uint32_t) <= m_slice.size()) {
            std::memcpy(&value, &m_slice[parameter->offset], sizeof(T));
        }
        return value;
    }

    /**
     * @brief Override a texture parameter, replacing any earlier override of it
     * @param id The texture parameter to set
     * @param texture The texture to bind, null to go back to the base material's default
     */
    void setParameter(const ParameterId &id, Ref<ATexture> texture);

    /**
     * @brief Binds the texture parameters whose texture has finished loading
     * @return Whether any texture parameter is still waiting on its texture
     */
    bool bindLoadedPendingTextures();

    /**
     * @brief The texture overriding a texture parameter, for reading a material back into a graph
     * @param id The texture parameter to look up
     * @return The overriding texture, or null if the parameter is not overridden
     */
    Ref<ATexture> getTextureRef(const ParameterId &id) const;

    /**
     * @brief Turn this instance into a graph material backed by a generated surface function
     * @param graphId The compiled graph the instance is shaded by
     * @param data Graph instance pool (compiler-assigned textures and values)
     * @param textures Textures the pool indexes, retained so they are not evicted while in use
     */
    void setGraph(GraphId graphId, const GraphInstanceData &data, std::vector<Ref<ATexture>> textures);

    /**
     * @brief Re-seed from the base material's current graph, keeping every override whose parameter still has its name and type
     */
    void refreshFromBaseMaterial();

  private:
    struct ValueOverride {
        PinValue value;
        PinType type = PinType::FLOAT;
    };

    void syncToGPU();
    void setValueParameter(const ParameterId &id, const PinValue &value, uint32_t components);
    void writeSlice(uint32_t offset, const uint32_t *words, uint32_t wordCount);
    void writeTextureIndex(const ParameterId &id, uint32_t bindlessIndex);

    std::string m_name;
    Ref<AMaterial> m_baseMaterial;
    uint32_t m_bindlessIndex;
    VirtualStorageBuffer::Allocation m_graphData;

    MaterialData m_data;
    GraphInstanceData m_slice;

    std::vector<PendingTexture> m_pendingTextures;
    std::mutex m_pendingTexturesMutex;
    bool m_awaitingTextures = false;

    std::map<ParameterId, ValueOverride> m_valueOverrides;
    std::map<ParameterId, Ref<ATexture>> m_textureOverrides;
    std::vector<Ref<ATexture>> m_graphTextureRefs;
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_INSTANCE_H
