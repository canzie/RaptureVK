#include <rapture/messages/MessageLog.h>

#include <rapture/core/utils/Log.h>

#include <deque>
#include <mutex>
#include <utility>

namespace Rapture {

static constexpr std::chrono::seconds REPEAT_WINDOW{1};

static std::mutex s_messagesMutex;
static std::deque<LoggedMessage> s_messages;
static uint64_t s_revision = 0;
static uint64_t s_nextId = 1;

static std::string s_describeLocation(const MessageLocation &location)
{
    if (const auto *script = std::get_if<ScriptLocation>(&location.location)) {
        return location.name + ":" + std::to_string(script->line);
    }
    if (const auto *node = std::get_if<GraphNodeLocation>(&location.location)) {
        return location.name + ", node " + std::to_string(node->nodeId);
    }
    return location.name;
}

static void s_writeToTextLog(MessageLevel level, std::string_view text, const MessageLocation &location,
                             const std::vector<MessageStackFrame> &callStack)
{
    std::string line(text);
    if (std::string where = s_describeLocation(location); !where.empty()) {
        line = where + ": " + line;
    }
    for (const MessageStackFrame &frame : callStack) {
        line += "\n    in " + frame.function;
        if (std::string where = s_describeLocation(frame.location); !where.empty()) {
            line += " (" + where + ")";
        }
    }

    switch (level) {
    case MESSAGE_LEVEL_INFO:
        Log::GetCoreLogger()->info("[INFO] {}", line);
        break;
    case MESSAGE_LEVEL_WARNING:
        Log::GetCoreLogger()->warn("[WARN] {}", line);
        break;
    case MESSAGE_LEVEL_ERROR:
    case MESSAGE_LEVEL_COUNT:
        Log::GetCoreLogger()->error("[ERROR] {}", line);
        break;
    }
}

/**
 * @brief The message a new one repeats, so a script failing every frame stays one message
 * @return The message, or nullptr if the new one is a message of its own
 */
static LoggedMessage *s_findRepeated(MessageLevel level, std::string_view text, const MessageLocation &location,
                                     std::chrono::system_clock::time_point now)
{
    for (auto it = s_messages.rbegin(); it != s_messages.rend(); ++it) {
        if (it->level == level && it->location == location && it->text == text && now - it->lastTime < REPEAT_WINDOW) {
            return &*it;
        }
        // info is a trace of what happened, which only reads right in the order it happened
        if (level == MESSAGE_LEVEL_INFO) {
            return nullptr;
        }
    }
    return nullptr;
}

void MessageLog::info(std::string text, MessageLocation location)
{
    add(MESSAGE_LEVEL_INFO, std::move(text), std::move(location), {});
}

void MessageLog::warning(std::string text, MessageLocation location)
{
    add(MESSAGE_LEVEL_WARNING, std::move(text), std::move(location), {});
}

void MessageLog::error(std::string text, MessageLocation location, std::vector<MessageStackFrame> callStack)
{
    add(MESSAGE_LEVEL_ERROR, std::move(text), std::move(location), std::move(callStack));
}

void MessageLog::add(MessageLevel level, std::string text, MessageLocation location, std::vector<MessageStackFrame> callStack)
{
    const auto now = std::chrono::system_clock::now();
    {
        std::lock_guard lock(s_messagesMutex);
        if (LoggedMessage *repeated = s_findRepeated(level, text, location, now)) {
            repeated->count++;
            repeated->lastTime = now;
            repeated->revision = ++s_revision;
            return;
        }

        s_messages.push_back({
            .id = s_nextId++,
            .revision = ++s_revision,
            .level = level,
            .text = text,
            .location = location,
            .callStack = callStack,
            .lastTime = now,
        });
        if (s_messages.size() > MAX_MESSAGES) {
            s_messages.pop_front();
        }
    }

    s_writeToTextLog(level, text, location, callStack);
}

uint64_t MessageLog::revision()
{
    std::lock_guard lock(s_messagesMutex);
    return s_revision;
}

std::vector<LoggedMessage> MessageLog::messagesSince(uint64_t revision)
{
    std::lock_guard lock(s_messagesMutex);

    std::vector<LoggedMessage> messages;
    for (const LoggedMessage &message : s_messages) {
        if (message.revision > revision) {
            messages.push_back(message);
        }
    }
    return messages;
}

} // namespace Rapture
