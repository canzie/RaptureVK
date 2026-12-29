#include "assets/asset_manager/AssetCodec.h"

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetRegistry.h>
#include <rapture/core/utils/ByteStream.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/PathUtils.h>
#include <rapture/scene/instances/InstanceRegistry.h>

#include <fstream>
#include <string_view>

namespace Rapture {

/**
 * @brief Whether an asset type names the authored class it holds
 * @param type The asset type to test
 * @return True if the type records a class name in its metadata
 */
static bool s_recordsClass(AssetType type)
{
    return type == ASSET_MODULE;
}

static constexpr uint32_t RASSET_MAGIC = 0x54534152; // "RAST"
static constexpr uint16_t RASSET_VERSION_MAJOR = 1;
static constexpr uint16_t RASSET_VERSION_MINOR = 1;
static constexpr uint32_t RASSET_VERSION = (static_cast<uint32_t>(RASSET_VERSION_MAJOR) << 16) | RASSET_VERSION_MINOR;

// Fixed 64-byte header at the start of every asset file. The metadata section follows immediately,
// then the payload, then the tool data. The reserved tail absorbs backward-compatible additions, a breaking change
// bumps the major version.
struct RaptureAssetHeader {
    uint32_t magic = RASSET_MAGIC;
    uint32_t version = RASSET_VERSION;
    uint64_t uuid = 0;
    uint32_t assetTypeCode = 0;
    uint32_t flags = 0;
    uint64_t metadataSize = 0;
    uint64_t payloadSize = 0;
    uint32_t metadataChecksum = 0;
    uint32_t payloadChecksum = 0;
    uint64_t toolDataSize = 0;
    uint32_t toolDataChecksum = 0;
    uint32_t reserved = 0;
};

static_assert(sizeof(RaptureAssetHeader) == 64, "the asset file header is a fixed 64-byte block");

// FNV-1a, enough to catch a truncated or corrupted section
static uint32_t s_checksum(std::span<const uint8_t> bytes)
{
    uint32_t hash = 2166136261u;
    for (uint8_t b : bytes) {
        hash ^= b;
        hash *= 16777619u;
    }
    return hash;
}

// TODO: importConfig (variant) is not encoded yet; assets reload from the payload, reimport config comes later
static std::vector<uint8_t> s_serializeMetadata(const AssetMetadata &metadata, const std::filesystem::path &assetFolder)
{
    ByteWriter writer;
    writer.write(AssetRegistry::fileMagic(metadata.assetType));
    writer.write(static_cast<uint32_t>(metadata.storageType));
    writer.write(static_cast<uint32_t>(metadata.evictionPolicy));
    writer.write(metadata.sizeHintBytes);
    writer.writeString(metadata.name);

    bool hasProvenance = metadata.provenance.has_value();
    writer.write(static_cast<uint8_t>(hasProvenance ? 1 : 0));
    if (hasProvenance) {
        // relative to the asset file, so a project keeps its sources when it is moved or checked out elsewhere
        writer.writeString(Path_relativeToFolder(metadata.provenance->sourcePath, assetFolder).generic_string());
        bool hasSubIndex = metadata.provenance->sourceSubIndex.has_value();
        writer.write(static_cast<uint8_t>(hasSubIndex ? 1 : 0));
        writer.write(hasSubIndex ? *metadata.provenance->sourceSubIndex : uint32_t{0});
    }

    // only the authored types record a class, so no file written before the type existed is asked to read one
    if (s_recordsClass(metadata.assetType)) {
        writer.writeString(metadata.authoredClass != nullptr ? metadata.authoredClass->name : std::string_view{});
    }
    return writer.take();
}

static std::unique_ptr<AssetMetadata> s_deserializeMetadata(std::span<const uint8_t> bytes, const std::filesystem::path &assetFolder)
{
    ByteReader reader(bytes);
    auto metadata = std::make_unique<AssetMetadata>();
    const AssetClass *assetClass = AssetRegistry::findByFileMagic(reader.read<uint32_t>());
    metadata->assetType = assetClass != nullptr ? assetClass->assetType : ASSET_NONE;
    metadata->storageType = static_cast<AssetStorageType>(reader.read<uint32_t>());
    metadata->evictionPolicy = static_cast<AssetEvictionPolicy>(reader.read<uint32_t>());
    metadata->sizeHintBytes = reader.read<uint64_t>();
    metadata->name = reader.readString();

    if (reader.read<uint8_t>() != 0) {
        AssetProvenance provenance;
        provenance.sourcePath = Path_resolveFromFolder(reader.readString(), assetFolder);
        bool hasSubIndex = reader.read<uint8_t>() != 0;
        uint32_t subIndex = reader.read<uint32_t>();
        if (hasSubIndex) {
            provenance.sourceSubIndex = subIndex;
        }
        metadata->provenance = std::move(provenance);
    }

    if (s_recordsClass(metadata->assetType)) {
        std::string className = reader.readString();
        metadata->authoredClass = InstanceRegistry::find(className);
        if (metadata->authoredClass == nullptr) {
            RP_CORE_WARN("no class named '{}', '{}' cannot be loaded", className, metadata->name);
        }
    }

    if (reader.hasFailed()) {
        return nullptr;
    }
    return metadata;
}

static bool s_readHeader(std::ifstream &file, const std::filesystem::path &path, RaptureAssetHeader &header)
{
    file.read(reinterpret_cast<char *>(&header), sizeof(header));
    if (!file || header.magic != RASSET_MAGIC) {
        RP_CORE_ERROR("Rasset '{0}' has an invalid header", path.string());
        return false;
    }

    uint16_t major = static_cast<uint16_t>(header.version >> 16);
    if (major != RASSET_VERSION_MAJOR) {
        RP_CORE_ERROR("Rasset '{0}' major version {1} is incompatible with {2}", path.string(), major, RASSET_VERSION_MAJOR);
        return false;
    }
    return true;
}

/**
 * @brief Reads one section of an asset file, checking it against its checksum
 * @param file The open file
 * @param path The file's path, for error messages
 * @param sectionName What the section is called in error messages
 * @param offset Where the section starts
 * @param size How many bytes it takes
 * @param checksum The checksum the header holds for it
 * @return The bytes, or empty if the section is truncated or damaged
 */
static std::optional<std::vector<uint8_t>> s_readSection(std::ifstream &file, const std::filesystem::path &path,
                                                         std::string_view sectionName, uint64_t offset, uint64_t size,
                                                         uint32_t checksum)
{
    // checked before the bytes are allocated, since a damaged header can claim any size
    std::error_code ec;
    const uint64_t fileSize = std::filesystem::file_size(path, ec);
    if (ec || offset > fileSize || size > fileSize - offset) {
        RP_CORE_ERROR("Rasset '{0}' {1} is truncated", path.string(), sectionName);
        return std::nullopt;
    }

    std::vector<uint8_t> bytes(size);
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(size));
    if (!file) {
        RP_CORE_ERROR("Rasset '{0}' {1} could not be read", path.string(), sectionName);
        return std::nullopt;
    }
    if (s_checksum(bytes) != checksum) {
        RP_CORE_ERROR("Rasset '{0}' {1} checksum mismatch", path.string(), sectionName);
        return std::nullopt;
    }
    return bytes;
}

static std::vector<uint8_t> s_readToolData(std::ifstream &file, const std::filesystem::path &path, const RaptureAssetHeader &header)
{
    if (header.toolDataSize == 0) {
        return {};
    }
    return s_readSection(file, path, "tool data", sizeof(RaptureAssetHeader) + header.metadataSize + header.payloadSize,
                         header.toolDataSize, header.toolDataChecksum)
        .value_or(std::vector<uint8_t>{});
}

/**
 * @brief The tool data an asset already has in a file, empty when the file is missing or another asset's
 */
static std::vector<uint8_t> s_readToolDataOf(const std::filesystem::path &path, AssetHandle uuid)
{
    std::ifstream file(path, std::ios::binary);
    RaptureAssetHeader header;
    if (!file || !s_readHeader(file, path, header) || header.uuid != uuid) {
        return {};
    }
    return s_readToolData(file, path, header);
}

bool AssetCodec::writeRaptureAsset(const std::filesystem::path &path, AssetHandle uuid, const AssetMetadata &metadata,
                                   std::span<const uint8_t> payload, std::optional<std::span<const uint8_t>> toolData)
{
    std::vector<uint8_t> keptToolData;
    if (!toolData.has_value()) {
        keptToolData = s_readToolDataOf(path, uuid);
        toolData = keptToolData;
    }

    std::vector<uint8_t> metadataBytes = s_serializeMetadata(metadata, path.parent_path());

    RaptureAssetHeader header;
    header.uuid = uuid;
    header.assetTypeCode = AssetRegistry::fileMagic(metadata.assetType);
    header.metadataSize = metadataBytes.size();
    header.payloadSize = payload.size();
    header.metadataChecksum = s_checksum(metadataBytes);
    header.payloadChecksum = s_checksum(payload);
    header.toolDataSize = toolData->size();
    header.toolDataChecksum = s_checksum(*toolData);

    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        RP_CORE_ERROR("Failed to open '{0}' for writing", path.string());
        return false;
    }

    file.write(reinterpret_cast<const char *>(&header), sizeof(header));
    file.write(reinterpret_cast<const char *>(metadataBytes.data()), static_cast<std::streamsize>(metadataBytes.size()));
    file.write(reinterpret_cast<const char *>(payload.data()), static_cast<std::streamsize>(payload.size()));
    file.write(reinterpret_cast<const char *>(toolData->data()), static_cast<std::streamsize>(toolData->size()));
    if (!file) {
        RP_CORE_ERROR("Failed to write '{0}'", path.string());
        return false;
    }

    return true;
}

bool AssetCodec::rewriteRaptureAsset(const std::filesystem::path &source, const std::filesystem::path &destination,
                                     const AssetMetadata &metadata)
{
    std::ifstream file(source, std::ios::binary);
    RaptureAssetHeader header;
    if (!file || !s_readHeader(file, source, header)) {
        RP_CORE_ERROR("Failed to read '{0}'", source.string());
        return false;
    }

    const uint64_t payloadOffset = sizeof(RaptureAssetHeader) + header.metadataSize;
    std::optional<std::vector<uint8_t>> payload =
        s_readSection(file, source, "payload", payloadOffset, header.payloadSize, header.payloadChecksum);
    std::optional<std::vector<uint8_t>> toolData = s_readSection(
        file, source, "tool data", payloadOffset + header.payloadSize, header.toolDataSize, header.toolDataChecksum);
    if (!payload.has_value() || !toolData.has_value()) {
        return false;
    }
    file.close();

    return writeRaptureAsset(destination, header.uuid, metadata, *payload, *toolData);
}

std::optional<AssetCodec::RaptureAssetInfo> AssetCodec::readRaptureAssetInfo(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        RP_CORE_ERROR("Failed to open '{0}'", path.string());
        return std::nullopt;
    }

    RaptureAssetHeader header;
    if (!s_readHeader(file, path, header)) {
        return std::nullopt;
    }

    std::optional<std::vector<uint8_t>> metadataBytes =
        s_readSection(file, path, "metadata", sizeof(RaptureAssetHeader), header.metadataSize, header.metadataChecksum);
    if (!metadataBytes.has_value()) {
        return std::nullopt;
    }

    std::unique_ptr<AssetMetadata> metadata = s_deserializeMetadata(*metadataBytes, path.parent_path());
    if (!metadata) {
        RP_CORE_ERROR("Rasset '{0}' metadata is malformed", path.string());
        return std::nullopt;
    }

    return RaptureAssetInfo{header.uuid, std::move(metadata)};
}

std::vector<uint8_t> AssetCodec::readRaptureAssetPayload(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        RP_CORE_ERROR("Failed to open '{0}'", path.string());
        return {};
    }

    RaptureAssetHeader header;
    if (!s_readHeader(file, path, header)) {
        return {};
    }
    return s_readSection(file, path, "payload", sizeof(RaptureAssetHeader) + header.metadataSize, header.payloadSize,
                         header.payloadChecksum)
        .value_or(std::vector<uint8_t>{});
}

std::vector<uint8_t> AssetCodec::readRaptureAssetToolData(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        RP_CORE_ERROR("Failed to open '{0}'", path.string());
        return {};
    }

    RaptureAssetHeader header;
    if (!s_readHeader(file, path, header)) {
        return {};
    }
    return s_readToolData(file, path, header);
}

} // namespace Rapture
