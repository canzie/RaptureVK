#include "scripting/ScriptErrorList.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/events/GameEvents.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <utility>
#include <variant>

static bool s_wasWrittenAfter(Rapture::AssetHandle script, std::chrono::system_clock::time_point time)
{
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(Rapture::AssetManager::getAssetMetadata(script).getSourcePath(), ec);
    return !ec && std::chrono::file_clock::to_sys(written) > time;
}

ScriptErrorList::ScriptErrorList()
{
    m_playStartingListener = Rapture::GameEvents::onWorldPlayStarting().addListener([this](Rapture::World &) {
        clearErrors();
        // what was logged before this run and not taken yet is just as old
        m_takenMessageRevision = Rapture::MessageLog::revision();
    });
}

void ScriptErrorList::takeLoggedErrors()
{
    const uint64_t logRevision = Rapture::MessageLog::revision();
    if (logRevision == m_takenMessageRevision) {
        return;
    }

    const std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(m_takenMessageRevision);
    m_takenMessageRevision = logRevision;
    for (const Rapture::LoggedMessage &message : messages) {
        m_takenMessageRevision = std::max(m_takenMessageRevision, message.revision);

        const auto *location = std::get_if<Rapture::ScriptLocation>(&message.location.location);
        const bool isScriptError = message.level == Rapture::MESSAGE_LEVEL_ERROR && location != nullptr;
        if (isScriptError && !s_wasWrittenAfter(location->script, message.lastTime)) {
            addError({.script = location->script, .line = location->line, .message = message.text});
        }
    }
}

void ScriptErrorList::addError(ScriptError error)
{
    if (std::ranges::find(m_errors, error) == m_errors.end()) {
        m_errors.push_back(std::move(error));
        m_revision++;
    }
}

void ScriptErrorList::clearErrors()
{
    if (!m_errors.empty()) {
        m_errors.clear();
        m_revision++;
    }
}

void ScriptErrorList::clearErrors(Rapture::AssetHandle script)
{
    if (std::erase_if(m_errors, [script](const ScriptError &error) { return error.script == script; }) > 0) {
        m_revision++;
    }
}
