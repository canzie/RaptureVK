#ifndef RAPTURE__RESULT_H
#define RAPTURE__RESULT_H

#include <rapture/core/utils/rp_assert.h>

#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace Rapture {

/**
 * @brief Why a function could not do what it was asked
 */
struct Failure {
    explicit Failure(std::string reason) : reason(std::move(reason)) {}

    std::string reason;
};

/**
 * @brief What a function made, or why it could not
 *
 * A function returning this does not report the failure anywhere else, that is up to its caller.
 */
template <typename T>
class [[nodiscard]] Result {
  public:
    Result(T value) : m_outcome(std::in_place_index<0>, std::move(value)) {}
    Result(Failure failure) : m_outcome(std::in_place_index<1>, std::move(failure)) {}

    bool succeeded() const { return m_outcome.index() == 0; }
    bool failed() const { return !succeeded(); }

    /**
     * @brief What the function made, which must only be asked for if it succeeded
     */
    T &value() &
    {
        RP_ASSERT(succeeded(), "there is no value, {}", error());
        return *std::get_if<0>(&m_outcome);
    }

    const T &value() const &
    {
        RP_ASSERT(succeeded(), "there is no value, {}", error());
        return *std::get_if<0>(&m_outcome);
    }

    T value() &&
    {
        RP_ASSERT(succeeded(), "there is no value, {}", error());
        return std::move(*std::get_if<0>(&m_outcome));
    }

    /**
     * @brief Why the function failed, which must only be asked for if it did
     */
    const std::string &error() const
    {
        RP_ASSERT(failed(), "nothing failed, so there is no reason");
        return std::get_if<1>(&m_outcome)->reason;
    }

  private:
    std::variant<T, Failure> m_outcome;
};

/**
 * @brief Whether a function did what it was asked, and why not if it did not
 */
template <>
class [[nodiscard]] Result<void> {
  public:
    Result() = default;
    Result(Failure failure) : m_failure(std::move(failure)) {}

    bool succeeded() const { return !m_failure.has_value(); }
    bool failed() const { return m_failure.has_value(); }

    /**
     * @brief Why the function failed, which must only be asked for if it did
     */
    const std::string &error() const
    {
        RP_ASSERT(failed(), "nothing failed, so there is no reason");
        return m_failure->reason;
    }

  private:
    std::optional<Failure> m_failure;
};

} // namespace Rapture

#endif // RAPTURE__RESULT_H
