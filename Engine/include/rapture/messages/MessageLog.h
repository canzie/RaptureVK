#ifndef RAPTURE__MESSAGE_LOG_H
#define RAPTURE__MESSAGE_LOG_H

#include <rapture/messages/MessageLocation.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Rapture {

/**
 * @brief How bad a message is, ordered least to most severe
 */
enum MessageLevel {
    MESSAGE_LEVEL_INFO,
    MESSAGE_LEVEL_WARNING,
    MESSAGE_LEVEL_ERROR,
    MESSAGE_LEVEL_COUNT
};

/**
 * @brief One function in the calls that led to a message
 */
struct MessageStackFrame {
    std::string function;
    MessageLocation location;
};

/**
 * @brief A message as the log holds it
 */
struct LoggedMessage {
    /// Never given to another message
    uint64_t id = 0;
    /// The log's revision when this was added or last repeated
    uint64_t revision = 0;
    MessageLevel level = MESSAGE_LEVEL_INFO;
    std::string text;
    MessageLocation location;
    /// Innermost first
    std::vector<MessageStackFrame> callStack;
    std::chrono::system_clock::time_point lastTime;
    uint32_t count = 1;
};

/**
 * @brief What the user of the engine has to know about their own project, safe to use from any thread
 *
 * Every message is written to the text log as well. What only matters to the engine itself belongs in Log.
 */
class MessageLog {
  public:
    /// How many messages are kept, the oldest go first
    static constexpr size_t MAX_MESSAGES = 1000;

    static void info(std::string text, MessageLocation location = {});
    static void warning(std::string text, MessageLocation location = {});

    /**
     * @brief Adds an error
     * @param text What went wrong
     * @param location Where in the project
     * @param callStack The calls that led to it, innermost first
     */
    static void error(std::string text, MessageLocation location = {}, std::vector<MessageStackFrame> callStack = {});

    /**
     * @brief Adds a message, or counts it as a repeat of one that was just added
     * @param level How bad it is
     * @param text What there is to know
     * @param location Where in the project
     * @param callStack The calls that led to it, innermost first
     */
    static void add(MessageLevel level, std::string text, MessageLocation location, std::vector<MessageStackFrame> callStack);

    /**
     * @brief A number that grows with every message and every repeat
     */
    static uint64_t revision();

    /**
     * @brief The messages added or repeated since a revision
     * @param revision The revision to start after, 0 for every message
     * @return Copies of the messages, in the order they were first added
     */
    static std::vector<LoggedMessage> messagesSince(uint64_t revision);
};

} // namespace Rapture

#endif // RAPTURE__MESSAGE_LOG_H
