#include "GraphCanvasLayout.h"

#include <rapture/core/utils/ByteStream.h>
#include <rapture/core/utils/Log.h>

#include <cmath>

static constexpr uint32_t LAYOUT_BLOB_MAGIC = 0x4C434752; // "RGCL", identifies the blob as a graph canvas layout
static constexpr uint32_t LAYOUT_BLOB_VERSION = 1;
static constexpr size_t NODE_POSITION_BYTES = sizeof(uint32_t) + 2 * sizeof(float);

static void s_writePoint(Rapture::ByteWriter &writer, Amethyst::vec2 point)
{
    writer.write(point.x);
    writer.write(point.y);
}

static Amethyst::vec2 s_readPoint(Rapture::ByteReader &reader)
{
    const float x = reader.read<float>();
    const float y = reader.read<float>();
    return Amethyst::vec2(x, y);
}

static bool s_isFinite(Amethyst::vec2 point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

std::vector<uint8_t> GraphCanvasLayout::serialize() const
{
    Rapture::ByteWriter writer;
    writer.write(LAYOUT_BLOB_MAGIC);
    writer.write(LAYOUT_BLOB_VERSION);
    s_writePoint(writer, pan);
    writer.write(zoom);
    writer.write(static_cast<uint32_t>(nodePositions.size()));
    for (const auto &[nodeId, position] : nodePositions) {
        writer.write(nodeId);
        s_writePoint(writer, position);
    }
    return writer.take();
}

std::optional<GraphCanvasLayout> GraphCanvasLayout::deserialize(std::span<const uint8_t> blob)
{
    if (blob.empty()) {
        return std::nullopt;
    }

    Rapture::ByteReader reader(blob);
    if (reader.read<uint32_t>() != LAYOUT_BLOB_MAGIC || reader.read<uint32_t>() != LAYOUT_BLOB_VERSION) {
        RP_WARN("The saved graph layout is of an unknown format, the graph is laid out automatically");
        return std::nullopt;
    }

    GraphCanvasLayout layout;
    layout.pan = s_readPoint(reader);
    layout.zoom = reader.read<float>();
    bool valid = s_isFinite(layout.pan) && std::isfinite(layout.zoom);

    const uint32_t nodeCount = reader.readCount(NODE_POSITION_BYTES);
    for (uint32_t i = 0; i < nodeCount; ++i) {
        const uint32_t nodeId = reader.read<uint32_t>();
        const Amethyst::vec2 position = s_readPoint(reader);
        valid = valid && s_isFinite(position);
        layout.nodePositions[nodeId] = position;
    }

    if (reader.hasFailed() || !valid) {
        RP_WARN("The saved graph layout is damaged, the graph is laid out automatically");
        return std::nullopt;
    }
    return layout;
}
