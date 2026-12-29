#include "assets/asset_manager/AssetHelpers.h"

#include "stb_image.h"

namespace Rapture {

static Failure s_imageFailure()
{
    return Failure(std::string("the image could not be read, ") + stbi_failure_reason());
}

/**
 * @brief Copies what stb decoded and frees it
 */
static DecodedImageData s_takePixels(stbi_uc *pixels, int width, int height)
{
    DecodedImageData image;
    image.width = static_cast<uint32_t>(width);
    image.height = static_cast<uint32_t>(height);
    image.pixels.assign(pixels, pixels + (static_cast<size_t>(width) * height * 4));
    stbi_image_free(pixels);
    return image;
}

Result<void> getImageDimensions(const std::filesystem::path &path, uint32_t &width, uint32_t &height)
{
    int w, h, channels;
    if (!stbi_info(path.string().c_str(), &w, &h, &channels)) {
        return s_imageFailure();
    }
    width = static_cast<uint32_t>(w);
    height = static_cast<uint32_t>(h);
    return {};
}

Result<DecodedImageData> decodeImageFile(const std::filesystem::path &path)
{
    int width, height, channels;
    stbi_uc *pixels = stbi_load(path.string().c_str(), &width, &height, &channels, 4);
    if (!pixels) {
        return s_imageFailure();
    }
    return s_takePixels(pixels, width, height);
}

Result<DecodedImageData> decodeImageMemory(std::span<const uint8_t> data)
{
    int width, height, channels;
    stbi_uc *pixels = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &width, &height, &channels, 4);
    if (!pixels) {
        return s_imageFailure();
    }
    return s_takePixels(pixels, width, height);
}

} // namespace Rapture
