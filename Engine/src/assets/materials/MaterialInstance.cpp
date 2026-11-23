#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/textures/ATexture.h>

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/gpu/textures/Texture.h>

namespace Rapture {

static constexpr uint32_t INSTANCE_BLOB_MAGIC = 0x494D5052; // "RPMI", identifies the blob as a material instance

// Version packs major in the high 16 bits and minor in the low 16, matching the other asset blobs.
static constexpr uint16_t INSTANCE_BLOB_VERSION_MAJOR = 2;
static constexpr uint16_t INSTANCE_BLOB_VERSION_MINOR = 0;
static constexpr uint32_t INSTANCE_BLOB_VERSION =
    (static_cast<uint32_t>(INSTANCE_BLOB_VERSION_MAJOR) << 16) | INSTANCE_BLOB_VERSION_MINOR;

struct InstanceBlobHeader {
    uint32_t magic = INSTANCE_BLOB_MAGIC;
    uint32_t version = INSTANCE_BLOB_VERSION;
    uint32_t valueCount = 0;
    uint32_t textureCount = 0;
    uint32_t nameOffset = 0;
    uint32_t valuesOffset = 0;
    uint32_t texturesOffset = 0;
    uint32_t reserved = 0;
};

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

    GraphId graphId = m_baseMaterial->getGraphId();
    SurfaceGraphManager &graphs = MaterialManager::getSurfaceGraphManager();
    m_slice = graphs.getDefaults(graphId);

    m_data = MaterialData::createDefault();
    setGraph(graphId, m_slice, graphs.getTextureRefs(graphId));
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

void MaterialInstance::setGraph(GraphId graphId, const GraphInstanceData &data, std::vector<Ref<ATexture>> textures)
{
    // Retain the textures the slice indexes so they outlive eviction while this instance uses them
    m_graphTextureRefs = std::move(textures);

    // The slice size is graph specific, so a structural change reallocates from scratch
    MaterialManager::freeGraphData(m_graphData);

    uint32_t sizeBytes = static_cast<uint32_t>(data.size() * sizeof(uint32_t));
    if (sizeBytes > 0) {
        m_graphData = MaterialManager::allocateGraphData(sizeBytes);
        if (m_graphData.isValid()) {
            MaterialManager::writeGraphData(m_graphData, data);
        } else {
            RP_CORE_ERROR("No room for the {} bytes of material data of '{}', it draws with its domain's default material",
                          sizeBytes, m_name);
            graphId = INVALID_GRAPH_ID;
        }
    }

    m_data.graphId = graphId;
    m_data.graphDataOffset = static_cast<uint32_t>(m_graphData.getOffsetBytes() / sizeof(uint32_t));
    syncToGPU();
    AssetEvents::onMaterialInstanceChanged().publish(this);
}

void MaterialInstance::refreshFromBaseMaterial()
{
    std::map<ParameterId, ValueOverride> valueOverrides = std::move(m_valueOverrides);
    std::map<ParameterId, Ref<ATexture>> textureOverrides = std::move(m_textureOverrides);
    m_valueOverrides.clear();
    m_textureOverrides.clear();
    {
        std::lock_guard<std::mutex> lock(m_pendingTexturesMutex);
        m_pendingTextures.clear();
    }

    GraphId graphId = m_baseMaterial->getGraphId();
    SurfaceGraphManager &graphs = MaterialManager::getSurfaceGraphManager();
    m_slice = graphs.getDefaults(graphId);
    setGraph(graphId, m_slice, graphs.getTextureRefs(graphId));

    for (const auto &[id, override] : valueOverrides) {
        const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
        if (parameter == nullptr || parameter->type != override.type) {
            RP_CORE_INFO("'{}' drops its override of '{}', which its base material no longer has at the same type", m_name, id);
            continue;
        }
        setValueParameter(id, override.value, Graph_pinTypeComponents(parameter->type));
    }

    for (const auto &[id, texture] : textureOverrides) {
        const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
        if (parameter == nullptr || parameter->type != PinType::TEXTURE) {
            RP_CORE_INFO("'{}' drops its texture override of '{}', which its base material no longer has as a texture", m_name, id);
            continue;
        }
        setParameter(id, texture);
    }
}

Ref<ATexture> MaterialInstance::getTextureRef(const ParameterId &id) const
{
    auto it = m_textureOverrides.find(id);
    return it == m_textureOverrides.end() ? Ref<ATexture>{} : it->second;
}

void MaterialInstance::setValueParameter(const ParameterId &id, const PinValue &value, uint32_t components)
{
    const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
    if (parameter == nullptr) {
        return;
    }
    if (parameter->type == PinType::TEXTURE || Graph_pinTypeComponents(parameter->type) != components) {
        RP_CORE_ERROR("'{}' sets parameter '{}' with {} components, but it holds a {}", m_name, id, components,
                      Graph_pinTypeGlsl(parameter->type));
        return;
    }

    m_valueOverrides[id] = {value, parameter->type};

    // every member of the value shares its first bytes, so its leading words are the packed components
    uint32_t words[4] = {};
    std::memcpy(words, &value, components * sizeof(uint32_t));
    writeSlice(parameter->offset, words, components);
}

void MaterialInstance::setParameter(const ParameterId &id, Ref<ATexture> texturePtr)
{
    const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
    if (parameter == nullptr) {
        return;
    }
    if (parameter->type != PinType::TEXTURE) {
        RP_CORE_ERROR("'{}' sets a texture on parameter '{}', which holds a {}", m_name, id, Graph_pinTypeGlsl(parameter->type));
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_pendingTexturesMutex);
        std::erase_if(m_pendingTextures, [&id](const PendingTexture &pending) { return pending.parameterId == id; });
    }

    if (!texturePtr) {
        m_textureOverrides.erase(id);
        GraphInstanceData defaults = MaterialManager::getSurfaceGraphManager().getDefaults(m_baseMaterial->getGraphId());
        if (parameter->offset < defaults.size()) {
            writeSlice(parameter->offset, &defaults[parameter->offset], 1);
        }
        return;
    }

    m_textureOverrides[id] = texturePtr;
    Texture *texture = texturePtr.operator->();

    if (texture->isReady()) {
        writeTextureIndex(id, texture->getBindlessIndex());
        return;
    }

    bool startsAwaiting = false;
    {
        std::lock_guard<std::mutex> lock(m_pendingTexturesMutex);
        m_pendingTextures.push_back({id, texture});
        startsAwaiting = !m_awaitingTextures;
        m_awaitingTextures = true;
    }

    // registered outside the instance lock, since the manager takes its own lock before this one
    if (startsAwaiting) {
        MaterialManager::addInstanceAwaitingTextures(this);
    }
}

bool MaterialInstance::bindLoadedPendingTextures()
{
    std::lock_guard<std::mutex> lock(m_pendingTexturesMutex);

    m_pendingTextures.erase(std::remove_if(m_pendingTextures.begin(), m_pendingTextures.end(),
                                           [this](const PendingTexture &pending) {
                                               if (!pending.texture || !pending.texture->isReady()) {
                                                   return false;
                                               }

                                               writeTextureIndex(pending.parameterId, pending.texture->getBindlessIndex());
                                               return true;
                                           }),
                            m_pendingTextures.end());

    m_awaitingTextures = !m_pendingTextures.empty();
    return m_awaitingTextures;
}

void MaterialInstance::writeTextureIndex(const ParameterId &id, uint32_t bindlessIndex)
{
    const CompiledParameter *parameter = m_baseMaterial->findParameter(id);
    if (parameter != nullptr) {
        writeSlice(parameter->offset, &bindlessIndex, 1);
    }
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
    AssetEvents::onMaterialInstanceChanged().publish(this);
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

    std::vector<uint8_t> valueSection;
    for (const auto &[param, override] : m_valueOverrides) {
        appendString(valueSection, param);
        appendBytes(valueSection, &override.value, sizeof(PinValue));
    }

    std::vector<uint8_t> textureSection;
    for (const auto &[param, texture] : m_textureOverrides) {
        appendString(textureSection, param);
        appendU64(textureSection, texture ? texture.get()->handle() : INVALID_ASSET_HANDLE);
    }

    InstanceBlobHeader header;
    header.valueCount = static_cast<uint32_t>(m_valueOverrides.size());
    header.textureCount = static_cast<uint32_t>(m_textureOverrides.size());
    header.nameOffset = static_cast<uint32_t>(sizeof(InstanceBlobHeader) + baseSection.size());
    header.valuesOffset = static_cast<uint32_t>(header.nameOffset + nameSection.size());
    header.texturesOffset = static_cast<uint32_t>(header.valuesOffset + valueSection.size());

    std::vector<uint8_t> blob(sizeof(InstanceBlobHeader));
    std::memcpy(blob.data(), &header, sizeof(InstanceBlobHeader));
    blob.insert(blob.end(), baseSection.begin(), baseSection.end());
    blob.insert(blob.end(), nameSection.begin(), nameSection.end());
    blob.insert(blob.end(), valueSection.begin(), valueSection.end());
    blob.insert(blob.end(), textureSection.begin(), textureSection.end());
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

    offset = header.valuesOffset;
    std::vector<std::pair<ParameterId, PinValue>> values;
    values.reserve(header.valueCount);
    for (uint32_t i = 0; i < header.valueCount; ++i) {
        std::string param;
        PinValue value;
        if (!readString(param) || !read(&value, sizeof(PinValue))) {
            return nullptr;
        }
        values.emplace_back(std::move(param), value);
    }

    offset = header.texturesOffset;
    std::vector<std::pair<ParameterId, AssetHandle>> textureDeps;
    textureDeps.reserve(header.textureCount);
    for (uint32_t i = 0; i < header.textureCount; ++i) {
        std::string param;
        AssetHandle textureHandle = INVALID_ASSET_HANDLE;
        if (!readString(param) || !readU64(textureHandle)) {
            return nullptr;
        }
        textureDeps.emplace_back(std::move(param), textureHandle);
    }

    auto instance = std::make_unique<MaterialInstance>(base, name);

    for (const auto &[param, value] : values) {
        const CompiledParameter *parameter = base->findParameter(param);
        if (parameter == nullptr) {
            RP_CORE_WARN("Material instance '{}' overrides '{}', which its base material no longer exposes", name, param);
            continue;
        }
        instance->setValueParameter(param, value, Graph_pinTypeComponents(parameter->type));
    }

    for (const auto &[param, textureHandle] : textureDeps) {
        if (textureHandle == INVALID_ASSET_HANDLE) {
            continue;
        }

        Ref<ATexture> textureAsset = AssetManager::getAsset<ATexture>(textureHandle);
        if (!textureAsset) {
            RP_CORE_ERROR("Material instance '{}' references a missing texture {} for parameter '{}'", name, textureHandle, param);
            continue;
        }
        instance->setParameter(param, std::move(textureAsset));
    }

    return instance;
}

} // namespace Rapture
