#include "scripting/lua/LuaScriptRunManager.h"

#include <rapture/core/utils/rp_assert.h>

#include <algorithm>

namespace Rapture::scripting {

std::shared_ptr<EventConnection> LuaEventConnectionStore::keep(EventConnection connection)
{
    if (m_connections.size() >= m_nextPrune) {
        dropDisconnected();
        m_nextPrune = m_connections.size() * 2 + 64;
    }

    auto held = std::make_shared<EventConnection>(std::move(connection));
    m_connections.push_back(held);
    return held;
}

void LuaEventConnectionStore::disconnectAll()
{
    for (const std::shared_ptr<EventConnection> &connection : m_connections) {
        connection->disconnect();
    }
    m_connections.clear();
}

void LuaEventConnectionStore::dropDisconnected()
{
    std::erase_if(m_connections, [](const std::shared_ptr<EventConnection> &connection) { return !connection->connected(); });
}

LuaScriptRun &LuaScriptRunManager::beginRun(const ScriptComponent &script, LuaScriptIdentity identity, sol::environment environment)
{
    RP_ASSERT(!hasRun(script), "a script has one run at a time");

    std::unique_ptr<LuaScriptRun> &run = m_runs[&script];
    run = std::make_unique<LuaScriptRun>(std::move(identity), std::move(environment));
    return *run;
}

void LuaScriptRunManager::endRun(const ScriptComponent &script)
{
    endRun(m_runs.find(&script));
}

void LuaScriptRunManager::endRun(const LuaScriptRun &run)
{
    endRun(std::ranges::find_if(m_runs, [&run](const auto &entry) { return entry.second.get() == &run; }));
}

void LuaScriptRunManager::endRun(RunMap::iterator found)
{
    if (found == m_runs.end()) {
        return;
    }

    std::unique_ptr<LuaScriptRun> run = std::move(found->second);
    m_runs.erase(found);
    run->connections.disconnectAll();

    if (m_currentRun != nullptr) {
        m_endedRuns.push_back(std::move(run));
    }
}

LuaScriptRun *LuaScriptRunManager::enterRun(LuaScriptRun &run)
{
    LuaScriptRun *caller = m_currentRun;
    if (caller == nullptr) {
        m_timeLimit.restart();
    }
    m_currentRun = &run;
    return caller;
}

void LuaScriptRunManager::leaveRun(LuaScriptRun *caller)
{
    m_currentRun = caller;
    if (m_currentRun == nullptr) {
        m_endedRuns.clear();
    }
}

} // namespace Rapture::scripting
