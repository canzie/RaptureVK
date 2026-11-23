#include "windowless_application_environment.h"

#include "core/jobs/JobSystem.h"
#include "renderer/generators/textures/TextureCompressor.h"

#include <rapture/gpu/textures/Texture.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

static constexpr uint32_t SOURCE_SIZE = 64;
static constexpr uint32_t CONCURRENT_COMPRESSIONS = 8;
static constexpr std::chrono::seconds COMPRESSION_TIMEOUT = std::chrono::seconds(30);

class TextureCompression : public WindowlessGpuTest {};

// The jobs run on the default 64 KB stack, so this also checks that the encoder compile happens elsewhere
TEST_F(TextureCompression, ConcurrentCompressionsFromSmallFibersAllFinish)
{
    std::array<std::unique_ptr<Rapture::Texture>, CONCURRENT_COMPRESSIONS> destinations;
    std::atomic<uint32_t> succeeded{0};
    std::atomic<uint32_t> finished{0};

    for (uint32_t i = 0; i < CONCURRENT_COMPRESSIONS; i++) {
        Rapture::TextureSpecification spec;
        spec.width = SOURCE_SIZE;
        spec.height = SOURCE_SIZE;
        spec.format = Rapture::TextureFormat::BC1_RGBA;
        spec.srgb = false;
        spec.mipLevels = Rapture::calculateMaxMipLevels(SOURCE_SIZE, SOURCE_SIZE);
        destinations[i] = Rapture::Texture::createPlaceholder(spec);

        Rapture::Texture *destination = destinations[i].get();
        Rapture::jobs().run(Rapture::JobDeclaration(
            [destination, &succeeded, &finished](Rapture::JobContext &jctx) {
                std::vector<uint8_t> pixels(SOURCE_SIZE * SOURCE_SIZE * 4, 128);
                Rapture::TextureCompressor compressor(std::move(pixels), SOURCE_SIZE, SOURCE_SIZE);
                if (compressor.isValid() && compressor.compressToBC1(jctx, *destination)) {
                    succeeded.fetch_add(1, std::memory_order_acq_rel);
                }
                finished.fetch_add(1, std::memory_order_acq_rel);
            },
            Rapture::JobPriority::NORMAL, Rapture::QueueAffinity::BACKGROUND, nullptr, "Test compression"));
    }

    auto deadline = std::chrono::steady_clock::now() + COMPRESSION_TIMEOUT;
    // batched submissions only reach the GPU when the frame loop flushes them, which this test stands in for
    while (finished.load(std::memory_order_acquire) != CONCURRENT_COMPRESSIONS && std::chrono::steady_clock::now() < deadline) {
        vulkanContext().getGraphicsQueue()->flush();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    ASSERT_EQ(finished.load(), CONCURRENT_COMPRESSIONS) << "compressions did not finish in time";
    EXPECT_EQ(succeeded.load(), CONCURRENT_COMPRESSIONS);
    for (const auto &destination : destinations) {
        EXPECT_TRUE(destination->isReady());
    }

    vulkanContext().waitIdle();
}
