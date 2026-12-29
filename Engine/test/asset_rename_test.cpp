#include "asset_manager_fixture.h"

#include "assets/asset_manager/AssetCodec.h"

#include <rapture/core/events/AssetEvents.h>

using Rapture::AssetHandle;
using Rapture::AssetImportFileRequest;
using Rapture::AssetManager;
using Rapture::AssetRef;

class AssetRenameTest : public AssetManagerFixture {
  protected:
    AssetHandle importScript(std::string_view luaName, const std::filesystem::path &outputFolder)
    {
        AssetRef script = AssetManager::importAsset(
            AssetImportFileRequest{.source = writeScratchFile(luaName, "return 1"), .output = outputFolder});
        EXPECT_TRUE(script);
        const AssetHandle handle = script->handle();
        runAssetManagerFrames(1);
        return handle;
    }

    bool exists(std::string_view fileName) const { return std::filesystem::exists(m_scratchFolder / fileName); }
};

TEST_F(AssetRenameTest, AScriptTakesItsLuaFileAlong)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);

    ASSERT_TRUE(AssetManager::renameAsset(handle, "Front Gate"));

    EXPECT_FALSE(exists("Door.lua"));
    EXPECT_FALSE(exists("Door.rscript"));
    EXPECT_TRUE(exists("Front Gate.lua"));
    EXPECT_EQ(AssetManager::findAssetByPath(m_scratchFolder / "Front_Gate.rscript"), handle);
    EXPECT_EQ(AssetManager::findAssetByPath(m_scratchFolder / "Door.rscript"), Rapture::INVALID_ASSET_HANDLE);

    const auto info = Rapture::AssetCodec::readRaptureAssetInfo(m_scratchFolder / "Front_Gate.rscript");
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->uuid, handle);
    EXPECT_EQ(info->metadata->getName(), "Front Gate");
    EXPECT_EQ(info->metadata->getSourcePath(), m_scratchFolder / "Front Gate.lua");
}

TEST_F(AssetRenameTest, OnlyARenameThatWorkedIsAnnounced)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);
    writeScratchFile("Taken.lua", "return 2");
    Rapture::EventQueue::getInstance().deliverPending();

    std::vector<AssetHandle> renamed;
    const Rapture::EventSubscription listener =
        Rapture::AssetEvents::onAssetRenamed().addListener([&renamed](AssetHandle asset) { renamed.push_back(asset); });

    EXPECT_FALSE(AssetManager::renameAsset(handle, "Taken"));
    EXPECT_TRUE(AssetManager::renameAsset(handle, "Gate"));
    Rapture::EventQueue::getInstance().deliverPending();
    EXPECT_EQ(renamed, std::vector<AssetHandle>{handle});
}

TEST_F(AssetRenameTest, ToolDataIsKept)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);
    AssetRef script = AssetManager::getAsset(handle);
    const std::vector<uint8_t> toolData = {1, 2, 3};
    ASSERT_TRUE(AssetManager::saveAsset(handle, m_scratchFolder, toolData));

    ASSERT_TRUE(AssetManager::renameAsset(handle, "Gate"));

    EXPECT_EQ(AssetManager::readToolData(handle), toolData);
}

TEST_F(AssetRenameTest, ATakenLuaNameChangesNothing)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);
    writeScratchFile("Gate.lua", "return 2");

    EXPECT_FALSE(AssetManager::renameAsset(handle, "Gate"));

    EXPECT_TRUE(exists("Door.lua"));
    EXPECT_EQ(AssetManager::findAssetByPath(m_scratchFolder / "Door.rscript"), handle);
    EXPECT_EQ(AssetManager::getAssetMetadata(handle).getName(), "Door");
}

TEST_F(AssetRenameTest, ADamagedFileChangesNothing)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);
    writeScratchFile("Door.rscript", "not an asset");

    EXPECT_FALSE(AssetManager::renameAsset(handle, "Gate"));

    EXPECT_TRUE(exists("Door.lua"));
    EXPECT_FALSE(exists("Gate.rscript"));
    EXPECT_EQ(AssetManager::getAssetMetadata(handle).getName(), "Door");
    EXPECT_EQ(AssetManager::getAssetMetadata(handle).getSourcePath(), m_scratchFolder / "Door.lua");
}

TEST_F(AssetRenameTest, ALuaFileKeptElsewhereIsLeftAlone)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder / "imported");

    ASSERT_TRUE(AssetManager::renameAsset(handle, "Gate"));

    EXPECT_TRUE(exists("Door.lua"));
    EXPECT_TRUE(exists("imported/Gate.rscript"));
}

TEST_F(AssetRenameTest, ANameWithAPathInItIsRefused)
{
    const AssetHandle handle = importScript("Door.lua", m_scratchFolder);

    EXPECT_FALSE(AssetManager::renameAsset(handle, "../Gate"));
    EXPECT_FALSE(AssetManager::renameAsset(handle, ""));
}

TEST_F(AssetRenameTest, AssetsInARenamedFolderAreFoundAgain)
{
    std::filesystem::create_directories(m_scratchFolder / "Old");
    const AssetHandle handle = importScript("Old/Door.lua", m_scratchFolder / "Old");

    std::filesystem::rename(m_scratchFolder / "Old", m_scratchFolder / "New");
    AssetManager::registerAssetDirectory(m_scratchFolder / "New");

    EXPECT_EQ(AssetManager::findAssetByPath(m_scratchFolder / "New/Door.rscript"), handle);
    EXPECT_EQ(AssetManager::getAssetMetadata(handle).getSourcePath(), m_scratchFolder / "New/Door.lua");
}
