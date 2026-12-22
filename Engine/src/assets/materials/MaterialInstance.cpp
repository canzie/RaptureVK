#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/textures/ATexture.h>

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/gpu/textures/Texture.h>

#include <algorithm>
#include <utility>

namespace Rapture {

static constexpr uint32_t INSTANCE_BLOB_MAGIC = 0x494D5052; // "RPMI", identifies the blob as a material instance

// Version packs major in the high 16 bits and minor in the low 16, matching the other asset blobs.
static constexpr uint16_t INSTANCE_BLOB_VERSION_MAJOR = 3;
static constexpr uint16_t INSTANCE_BLOB_VERSION_MINOR = 0;
static constexpr uint32_t INSTANCE_BLOB_VERSION =
    (static_cast<uint32_t>(INSTANCE_BLOB_VERSION_MAJOR) << 16) | INSTANCE_BLOB_VERSION_MINOR;

struct InstanceBlobHeader {
    uint32_t magic = INSTANCE_BLOB_MAGIC;
    uint32_t version = INSTANCE_BLOB_VERSION;
    uint32_t overrideCount = 0;
    uint32_t nameOffset = 0;
    uint32_t overridesOffset = 0;
    uint32_t reserved[3] = {};
};

static Ref<ATexture> s_getTextureAsset(AssetHandle handle)
{
    if (handle == INVALID_ASSET_HANDLE) {
        return {};
    }
    return AssetManager::getAsset<ATexture>(handle);
}

MaterialInstance::MaterialInstance(Ref<AMaterial> material, const std::string &name)
    : m_baseMaterial(std::move(material)), m_bindlessIndex(UINT32_MAX)
{
    if (!m_baseMaterial) {
        RP_CORE_ERROR("MaterialInstance created from an asset that is not a base material");
        return;
    }

    m_name = name.empty() ? m_baseMaterial->getName() + "_instance" : name;
    m_bindlessIndex = MaterialManager::allocateSlot();
    MaterialManager::registerInstance(this);

    m_data = MaterialData::createDefault();
    seedParametersFromBaseMaterial();
    setGraph(m_baseMaterial->getGraphId());
}

MaterialInstance::~MaterialInstance()
{
    if (m_baseMaterial) {
        MaterialManager::unregisterInstance(this);
    }
    MaterialManager::removeInstanceAwaitingTextures(this);
    if (m_bindlessIndex != UINT32_MAX) {
        MaterialManager::freeSlot(m_bindlessIndex);
    }
    MaterialManager::freeGraphData(m_graphData);
}

void MaterialInstance::setGraph(GraphId graphId)
{
    // The slice size is graph specific, so a structural change reallocates from scratch
    MaterialManager::freeGraphData(m_graphData);

    SurfaceGraphManager &graphs = MaterialManager::getSurfaceGraphManager();
    m_slice = graphs.getDefaults(graphId);

    bool startsAwaiting = false;
    {
        std::lock_guard<std::mutex> lock(m_sliceTexturesMutex);
        m_sliceTextures.clear();
        bool awaitingTextures = false;
        for (const GraphTextureSlot &slot : graphs.getTextureSlots(graphId)) {
            SliceTexture &sliceTexture = m_sliceTextures.emplace_back(SliceTexture{.offset = slot.offset, .texture = s_getTextureAsset(slot.texture)});
            uint32_t bindlessIndex = bindSliceTexture(sliceTexture);
            if (slot.offset < m_slice.size()) {
                m_slice[slot.offset] = bindlessIndex;
            }
            awaitingTextures = awaitingTextures || !sliceTexture.bound;
        }
        startsAwaiting = awaitingTextures && !m_awaitingTextures;
        m_awaitingTextures = awaitingTextures;
    }

    // registered outside the instance lock, since the manager takes its own lock before this one
    if (startsAwaiting) {
        MaterialManager::addInstanceAwaitingTextures(this);
    }

    uint32_t sizeBytes = static_cast<uint32_t>(m_slice.size() * sizeof(uint32_t));
    if (sizeBytes > 0) {
        m_graphData = MaterialManager::allocateGraphData(sizeBytes);
        if (m_graphData.isValid()) {
            MaterialManager::writeGraphData(m_graphData, m_slice);
        } else {
            RP_CORE_ERROR("No room for the {} bytes of material data of '{}', it draws with its domain's default material",
                          sizeBytes, m_name);
            graphId = INVALID_GRAPH_ID;
        }
    }

    m_data.graphId = graphId;
    m_data.graphDataOffset = static_cast<uint32_t>(m_graphData.getOffsetBytes() / sizeof(uint32_t));
    syncToGPU();
    AssetEvents::onMaterialInstanceChanged().publish(m_bindlessIndex);
}

void MaterialInstance::seedParametersFromBaseMaterial()
{
    m_parameters.clear();
    for (const CompiledParameter &parameter : m_baseMaterial->getCompiledParameters()) {
        m_parameters.push_back({.value = parameter.defaultValue});
    }
}

void MaterialInstance::refreshFromBaseMaterial(const std::vector<CompiledParameter> &previousParameters)
{
    std::vector<InstanceParameter> previous = std::move(m_parameters);

    // held across the re-seed so a texture an override keeps is not released and loaded again
    std::vector<SliceTexture> previousSliceTextures;
    {
        std::lock_guard<std::mutex> lock(m_sliceTexturesMutex);
        previousSliceTextures = m_sliceTextures;
    }

    seedParametersFromBaseMaterial();
    setGraph(m_baseMaterial->getGraphId());

    const std::vector<CompiledParameter> &parameters = m_baseMaterial->getCompiledParameters();
    for (uint32_t i = 0; i < previous.size() && i < previousParameters.size(); ++i) {
        if (!previous[i].overridden) {
            continue;
        }
        const CompiledParameter &previousParameter = previousParameters[i];
        std::optional<uint32_t> index = m_baseMaterial->findParameterIndex(previousParameter.name);
        if (!index.has_value() || parameters[*index].type != previousParameter.type || parameters[*index].locked) {
            RP_CORE_INFO("'{}' drops its override of '{}', which its base material no longer lets it override at the same type",
                         m_name, previousParameter.name);
            continue;
        }
        const PinValue kept = Graph_clampPinValue(previous[i].value, parameters[*index].type, parameters[*index].min, parameters[*index].max);
        m_parameters[*index] = {.value = kept, .overridden = true};
        writeParameterToSlice(*index);
    }

    for (const PendingOverride &pending : std::exchange(m_pendingOverrides, {})) {
        restoreOverride(pending.id, pending.value);
    }
}

void MaterialInstance::restoreOverride(const ParameterId &id, const PinValue &value)
{
    if (m_baseMaterial->getGraphId() == INVALID_GRAPH_ID) {
        m_pendingOverrides.push_back({.id = id, .value = value});
        return;
    }
    const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
    if (parameter == nullptr) {
        RP_CORE_WARN("Material instance '{}' overrides '{}', which its base material no longer exposes", m_name, id);
        return;
    }
    overrideParameter(id, value, parameter->type);
}

bool MaterialInstance::isParameterOverridden(const ParameterId &id) const
{
    std::optional<uint32_t> index = m_baseMaterial->findParameterIndex(id);
    return index.has_value() && *index < m_parameters.size() && m_parameters[*index].overridden;
}

void MaterialInstance::resetParameter(const ParameterId &id)
{
    std::optional<uint32_t> index = m_baseMaterial->findParameterIndex(id);
    if (!index.has_value() || *index >= m_parameters.size()) {
        return;
    }
    m_parameters[*index] = {.value = m_baseMaterial->getCompiledParameters()[*index].defaultValue};
    writeParameterToSlice(*index);
}

void MaterialInstance::overrideParameter(const ParameterId &id, const PinValue &value, PinType type)
{
    std::optional<uint32_t> index = m_baseMaterial->findParameterIndex(id);
    if (!index.has_value() || *index >= m_parameters.size()) {
        return;
    }
    const CompiledParameter &parameter = m_baseMaterial->getCompiledParameters()[*index];
    if (parameter.locked) {
        RP_CORE_WARN("'{}' cannot override '{}', its base material locks it", m_name, id);
        return;
    }
    if (parameter.type != type) {
        RP_CORE_ERROR("'{}' sets parameter '{}' to a {}, but it holds a {}", m_name, id, Graph_pinTypeGlsl(type),
                      Graph_pinTypeGlsl(parameter.type));
        return;
    }

    m_parameters[*index] = {.value = Graph_clampPinValue(value, parameter.type, parameter.min, parameter.max), .overridden = true};
    writeParameterToSlice(*index);
}

void MaterialInstance::writeParameterToSlice(uint32_t index)
{
    const CompiledParameter &parameter = m_baseMaterial->getCompiledParameters()[index];
    const PinValue &value = m_parameters[index].value;
    if (parameter.type == PinType::TEXTURE) {
        setSliceTexture(parameter.offset, value.texture);
        return;
    }

    // every member of the value shares its first bytes, so its leading words are the packed components
    uint32_t components = Graph_pinTypeComponents(parameter.type);
    uint32_t words[4] = {};
    std::memcpy(words, &value, components * sizeof(uint32_t));
    writeSlice(parameter.offset, words, components);
}

void MaterialInstance::setSliceTexture(GraphBufferOffset offset, AssetHandle texture)
{
    Ref<ATexture> textureAsset = s_getTextureAsset(texture);
    uint32_t bindlessIndex = 0;
    bool startsAwaiting = false;
    {
        std::lock_guard<std::mutex> lock(m_sliceTexturesMutex);
        auto it = std::find_if(m_sliceTextures.begin(), m_sliceTextures.end(),
                               [offset](const SliceTexture &sliceTexture) { return sliceTexture.offset == offset; });
        if (it == m_sliceTextures.end()) {
            RP_CORE_ERROR("'{}' has no texture at slot {}", m_name, offset);
            return;
        }
        it->texture = std::move(textureAsset);
        bindlessIndex = bindSliceTexture(*it);
        if (!it->bound) {
            startsAwaiting = !m_awaitingTextures;
            m_awaitingTextures = true;
        }
    }

    writeSlice(offset, &bindlessIndex, 1);

    // registered outside the instance lock, since the manager takes its own lock before this one
    if (startsAwaiting) {
        MaterialManager::addInstanceAwaitingTextures(this);
    }
}

uint32_t MaterialInstance::bindSliceTexture(SliceTexture &sliceTexture)
{
    bool hasTexture = static_cast<bool>(sliceTexture.texture);
    sliceTexture.bound = !hasTexture || sliceTexture.texture->isReady();
    if (sliceTexture.bound && hasTexture) {
        return sliceTexture.texture->getBindlessIndex();
    }
    return MaterialManager::getDefaultTextureIndex();
}

bool MaterialInstance::bindLoadedPendingTextures()
{
    std::lock_guard<std::mutex> lock(m_sliceTexturesMutex);

    bool awaitingTextures = false;
    for (SliceTexture &sliceTexture : m_sliceTextures) {
        if (sliceTexture.bound) {
            continue;
        }
        uint32_t bindlessIndex = bindSliceTexture(sliceTexture);
        if (sliceTexture.bound) {
            writeSlice(sliceTexture.offset, &bindlessIndex, 1);
        } else {
            awaitingTextures = true;
        }
    }

    m_awaitingTextures = awaitingTextures;
    return awaitingTextures;
}

void MaterialInstance::writeSlice(uint32_t offset, const uint32_t *words, uint32_t wordCount)
{
    if (offset + wordCount > m_slice.size()) {
        RP_CORE_ERROR("'{}' writes {} slots at slot {}, past the {} slots its graph reserved", m_name, wordCount, offset,
                      m_slice.size());
        return;
    }
    std::memcpy(&m_slice[offset], words, wordCount * sizeof(uint32_t));

    if (m_graphData.isValid()) {
        MaterialManager::writeGraphData(m_graphData, std::span<const uint32_t>(&m_slice[offset], wordCount), offset);
    }
    AssetEvents::onMaterialInstanceChanged().publish(m_bindlessIndex);
}

void MaterialInstance::syncToGPU()
{
    MaterialManager::writeSlot(m_bindlessIndex, m_data);
}

std::vector<uint8_t> MaterialInstance::serialize() const
{
    auto appendBytes = [](std::vector<uint8_t> &out, const void *data, size_t size) {
        const uint8_t *bytes = static_cast<const uint8_t *>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
    auto appendU32 = [&](std::vector<uint8_t> &out, uint32_t v) { appendBytes(out, &v, sizeof(v)); };
    auto appendU64 = [&](std::vector<uint8_t> &out, uint64_t v) { appendBytes(out, &v, sizeof(v)); };
    auto appendString = [&](std::vector<uint8_t> &out, std::string_view s) {
        appendU32(out, static_cast<uint32_t>(s.size()));
        appendBytes(out, s.data(), s.size());
    };

    AssetHandle baseHandle = m_baseMaterial ? m_baseMaterial.get()->handle() : INVALID_ASSET_HANDLE;

    std::vector<uint8_t> baseSection;
    appendU64(baseSection, baseHandle);

    std::vector<uint8_t> nameSection;
    appendString(nameSection, m_name);

    std::vector<uint8_t> overrideSection;
    uint32_t overrideCount = 0;
    if (m_baseMaterial) {
        const std::vector<CompiledParameter> &parameters = m_baseMaterial->getCompiledParameters();
        for (uint32_t i = 0; i < m_parameters.size() && i < parameters.size(); ++i) {
            if (!m_parameters[i].overridden) {
                continue;
            }
            appendString(overrideSection, parameters[i].name);
            appendBytes(overrideSection, &m_parameters[i].value, sizeof(PinValue));
            ++overrideCount;
        }
    }
    for (const PendingOverride &pending : m_pendingOverrides) {
        appendString(overrideSection, pending.id);
        appendBytes(overrideSection, &pending.value, sizeof(PinValue));
        ++overrideCount;
    }

    InstanceBlobHeader header;
    header.overrideCount = overrideCount;
    header.nameOffset = static_cast<uint32_t>(sizeof(InstanceBlobHeader) + baseSection.size());
    header.overridesOffset = static_cast<uint32_t>(header.nameOffset + nameSection.size());

    std::vector<uint8_t> blob(sizeof(InstanceBlobHeader));
    std::memcpy(blob.data(), &header, sizeof(InstanceBlobHeader));
    blob.insert(blob.end(), baseSection.begin(), baseSection.end());
    blob.insert(blob.end(), nameSection.begin(), nameSection.end());
    blob.insert(blob.end(), overrideSection.begin(), overrideSection.end());
    return blob;
}

std::unique_ptr<MaterialInstance> MaterialInstance::deserialize(std::span<const uint8_t> blob)
{
    if (blob.size() < sizeof(InstanceBlobHeader)) {
        RP_CORE_ERROR("Material instance blob is smaller than its header");
        return nullptr;
    }

    InstanceBlobHeader header;
    std::memcpy(&header, blob.data(), sizeof(InstanceBlobHeader));
    if (header.magic != INSTANCE_BLOB_MAGIC) {
        RP_CORE_ERROR("Material instance blob has an invalid magic");
        return nullptr;
    }
    if ((header.version >> 16) != INSTANCE_BLOB_VERSION_MAJOR) {
        RP_CORE_ERROR("Material instance blob major version {} is unsupported", header.version >> 16);
        return nullptr;
    }

    size_t offset = 0;
    auto read = [&](void *dst, size_t size) -> bool {
        if (offset + size > blob.size()) {
            return false;
        }
        std::memcpy(dst, blob.data() + offset, size);
        offset += size;
        return true;
    };
    auto readU32 = [&](uint32_t &v) { return read(&v, sizeof(v)); };
    auto readU64 = [&](uint64_t &v) { return read(&v, sizeof(v)); };
    auto readString = [&](std::string &s) -> bool {
        uint32_t length = 0;
        if (!readU32(length) || offset + length > blob.size()) {
            return false;
        }
        s.assign(reinterpret_cast<const char *>(blob.data() + offset), length);
        offset += length;
        return true;
    };

    offset = sizeof(InstanceBlobHeader);
    AssetHandle baseHandle = INVALID_ASSET_HANDLE;
    if (!readU64(baseHandle)) {
        return nullptr;
    }

    Ref<AMaterial> base = AssetManager::getAsset<AMaterial>(baseHandle);
    if (!base) {
        RP_CORE_ERROR("Material instance references a missing base material");
        return nullptr;
    }

    offset = header.nameOffset;
    std::string name;
    if (!readString(name)) {
        return nullptr;
    }

    auto instance = std::make_unique<MaterialInstance>(base, name);

    offset = header.overridesOffset;
    for (uint32_t i = 0; i < header.overrideCount; ++i) {
        std::string id;
        PinValue value;
        if (!readString(id) || !read(&value, sizeof(PinValue))) {
            RP_CORE_ERROR("Material instance '{}' blob is truncated", name);
            return nullptr;
        }
        instance->restoreOverride(id, value);
    }

    return instance;
}

} // namespace Rapture
