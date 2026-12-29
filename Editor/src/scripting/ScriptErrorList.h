#ifndef RAPTURE__SCRIPT_ERROR_LIST_H
#define RAPTURE__SCRIPT_ERROR_LIST_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/events/Events.h>
#include <rapture/messages/MessageLog.h>

#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief An error in a script
 */
struct ScriptError {
    Rapture::AssetHandle script = Rapture::INVALID_ASSET_HANDLE;
    /// Counted from 1, 0 when it is about the script as a whole
    uint32_t line = 0;
    std::string message;

    bool operator==(const ScriptError &) const = default;
};

/**
 * @brief The errors in the project's scripts, from saving and running them
 */
class ScriptErrorList {
  public:
    ScriptErrorList();

    ScriptErrorList(const ScriptErrorList &) = delete;
    ScriptErrorList &operator=(const ScriptErrorList &) = delete;

    /**
     * @brief Takes over the script errors logged since the last call, except those a script was written after
     */
    void takeLoggedErrors();

    /**
     * @brief Adds an error, unless it is already listed
     * @param error The error
     */
    void addError(ScriptError error);

    /**
     * @brief Forgets the errors of one script
     * @param script The script
     */
    void clearErrors(Rapture::AssetHandle script);

    /**
     * @brief The errors, oldest first
     */
    const std::vector<ScriptError> &getErrors() const { return m_errors; }

    /**
     * @brief A number that grows with every change
     */
    uint64_t revision() const { return m_revision; }

  private:
    void clearErrors();

  private:
    std::vector<ScriptError> m_errors;
    uint64_t m_revision = 0;
    uint64_t m_takenMessageRevision = 0;
    Rapture::EventSubscription m_playStartingListener;
};

#endif // RAPTURE__SCRIPT_ERROR_LIST_H
