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
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Rapture {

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

    /**
     * @brief Override a parameter of the base material
     * @param id The parameter to set
     * @param value The value to set it to
     */
    template <typename T>
    void setParameter(const ParameterId &id, const T &value)
    {
        overrideParameter(id, PinValue(value), Graph_pinTypeOf<T>());
    }

    /**
     * @brief The value a parameter holds, overridden or the base material's default
     * @param id The parameter to read
     * @return The value, or a zeroed one if the parameter does not exist or holds another type
     */
    template <typename T>
    T getParameter(const ParameterId &id) const
    {
        T value{};
        std::optional<uint32_t> index = m_baseMaterial->findParameterIndex(id);
        if (!index.has_value() || *index >= m_parameters.size()) {
            return value;
        }
        if (m_baseMaterial->getCompiledParameters()[*index].type != Graph_pinTypeOf<T>()) {
            return value;
        }
        std::memcpy(&value, &m_parameters[*index].value, sizeof(T));
        return value;
    }

    /**
     * @brief Whether this instance overrides a parameter of its base material
     * @param id The parameter to look up
     * @return True if this instance overrides it
     */
    bool isParameterOverridden(const ParameterId &id) const;

    /**
     * @brief Drop this instance's override of a parameter, going back to the base material's default
     * @param id The parameter to reset
     */
    void resetParameter(const ParameterId &id);

    /**
     * @brief Binds the textures that have finished loading
     * @return Whether any texture is still loading
     */
    bool bindLoadedPendingTextures();

    /**
     * @brief Shade this instance with a compiled graph
     * @param graphId The compiled graph the instance is shaded by
     */
    void setGraph(GraphId graphId);

    /**
     * @brief Re-seed from the base material's current graph, keeping the overrides it still allows
     * @param previousParameters The parameters the base exposed before its graph changed
     */
    void refreshFromBaseMaterial(const std::vector<CompiledParameter> &previousParameters);

  private:
    struct InstanceParameter {
        PinValue value;
        bool overridden = false;
    };

    struct PendingOverride {
        ParameterId id;
        PinValue value;
    };

    struct SliceTexture {
        GraphBufferOffset offset = 0;
        Ref<ATexture> texture;
        bool bound = false;
    };

    void syncToGPU();
    void seedParametersFromBaseMaterial();
    void overrideParameter(const ParameterId &id, const PinValue &value, PinType type);

    /**
     * @brief Apply an override read from a file, or hold on to it while the base material has no compiled graph
     * @param id The parameter the file overrides
     * @param value The value it holds
     */
    void restoreOverride(const ParameterId &id, const PinValue &value);
    void writeParameterToSlice(uint32_t index);
    void setSliceTexture(GraphBufferOffset offset, AssetHandle texture);
    uint32_t bindSliceTexture(SliceTexture &sliceTexture);
    void writeSlice(uint32_t offset, const uint32_t *words, uint32_t wordCount);

    std::string m_name;
    Ref<AMaterial> m_baseMaterial;
    uint32_t m_bindlessIndex;
    VirtualStorageBuffer::Allocation m_graphData;

    MaterialData m_data;
    GraphInstanceData m_slice;

    std::vector<InstanceParameter> m_parameters;
    std::vector<PendingOverride> m_pendingOverrides; // read before any graph of the base material compiled

    std::vector<SliceTexture> m_sliceTextures;
    std::mutex m_sliceTexturesMutex;
    bool m_awaitingTextures = false;
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_INSTANCE_H
