#include "assets/asset_manager/AssetCodec.h"

#include <rapture/assets/asset_manager/Asset.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <vector>

using Rapture::AssetCodec;

class AssetCodecToolDataTest : public ::testing::Test {
  protected:
    void SetUp() override
    {
        m_folder = std::filesystem::temp_directory_path() / "rapture_asset_codec_tool_data_test";
        std::filesystem::remove_all(m_folder);
        m_path = m_folder / "asset.rmat";
        m_metadata.assetType = Rapture::ASSET_MATERIAL;
        m_metadata.name = "asset";
    }

    void TearDown() override { std::filesystem::remove_all(m_folder); }

    std::filesystem::path m_folder;
    std::filesystem::path m_path;
    Rapture::AssetMetadata m_metadata;
    const Rapture::AssetHandle m_handle = Rapture::AssetHandle(1234);
    const std::vector<uint8_t> m_payload = {1, 2, 3, 4, 5};
    const std::vector<uint8_t> m_toolData = {9, 8, 7};
};

TEST_F(AssetCodecToolDataTest, ReadsBackTheToolDataWithoutChangingThePayload)
{
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, m_toolData));
    EXPECT_EQ(AssetCodec::readRaptureAssetPayload(m_path), m_payload);
    EXPECT_EQ(AssetCodec::readRaptureAssetToolData(m_path), m_toolData);
}

TEST_F(AssetCodecToolDataTest, HasNoToolDataUntilSomeIsWritten)
{
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload));
    EXPECT_TRUE(AssetCodec::readRaptureAssetToolData(m_path).empty());
}

TEST_F(AssetCodecToolDataTest, KeepsTheToolDataWhenAWriteDoesNotGiveAny)
{
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, m_toolData));
    const std::vector<uint8_t> newPayload = {6, 6};
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, newPayload));
    EXPECT_EQ(AssetCodec::readRaptureAssetPayload(m_path), newPayload);
    EXPECT_EQ(AssetCodec::readRaptureAssetToolData(m_path), m_toolData);
}

TEST_F(AssetCodecToolDataTest, DropsTheToolDataWhenGivenNoneExplicitlyOrWrittenForAnotherAsset)
{
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, m_toolData));
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, Rapture::AssetHandle(99), m_metadata, m_payload));
    EXPECT_TRUE(AssetCodec::readRaptureAssetToolData(m_path).empty());

    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, m_toolData));
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, std::vector<uint8_t>{}));
    EXPECT_TRUE(AssetCodec::readRaptureAssetToolData(m_path).empty());
}

TEST_F(AssetCodecToolDataTest, StillReadsThePayloadWhenTheToolDataIsCutOff)
{
    ASSERT_TRUE(AssetCodec::writeRaptureAsset(m_path, m_handle, m_metadata, m_payload, m_toolData));
    std::filesystem::resize_file(m_path, std::filesystem::file_size(m_path) - 1);
    EXPECT_EQ(AssetCodec::readRaptureAssetPayload(m_path), m_payload);
    EXPECT_TRUE(AssetCodec::readRaptureAssetToolData(m_path).empty());
}
