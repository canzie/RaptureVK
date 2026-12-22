#ifndef RAPTURE__BYTE_STREAM_H
#define RAPTURE__BYTE_STREAM_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Rapture {

/**
 * @brief Appends values to a growing byte buffer
 */
class ByteWriter {
  public:
    /**
     * @brief Append a value's bytes
     * @param value The value to append
     */
    template <typename T>
    void write(const T &value)
    {
        static_assert(std::is_trivially_copyable_v<T>, "only plain data is written byte for byte");
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&value);
        m_bytes.insert(m_bytes.end(), bytes, bytes + sizeof(T));
    }

    /**
     * @brief Append a string, preceded by its length
     * @param text The string to append
     */
    void writeString(std::string_view text)
    {
        write(static_cast<uint32_t>(text.size()));
        m_bytes.insert(m_bytes.end(), text.begin(), text.end());
    }

    /**
     * @brief Append bytes as they are
     * @param bytes The bytes to append
     */
    void writeBytes(std::span<const uint8_t> bytes) { m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end()); }

    /**
     * @brief Take everything written, leaving the writer empty
     * @return The bytes
     */
    std::vector<uint8_t> take() { return std::exchange(m_bytes, {}); }

  private:
    std::vector<uint8_t> m_bytes;
};

/**
 * @brief Reads values back out of a byte buffer, never past its end
 *
 * A read that does not fit marks the reader as failed and returns an empty value, as does every read after it.
 */
class ByteReader {
  public:
    /**
     * @brief Read from the start of a buffer
     * @param bytes The bytes to read, which must outlive the reader
     */
    explicit ByteReader(std::span<const uint8_t> bytes) : m_bytes(bytes) {}

    /**
     * @brief Read a value written by ByteWriter::write
     * @return The value, or an empty one if it does not fit
     */
    template <typename T>
    T read()
    {
        static_assert(std::is_trivially_copyable_v<T>, "only plain data is read byte for byte");
        T value{};
        if (canRead(sizeof(T))) {
            std::memcpy(&value, m_bytes.data() + m_position, sizeof(T));
            m_position += sizeof(T);
        }
        return value;
    }

    /**
     * @brief Read a string written by ByteWriter::writeString
     * @return The string, or an empty one if it does not fit
     */
    std::string readString()
    {
        const uint32_t length = read<uint32_t>();
        if (!canRead(length)) {
            return {};
        }
        std::string text(reinterpret_cast<const char *>(m_bytes.data() + m_position), length);
        m_position += length;
        return text;
    }

    /**
     * @brief Read how many elements follow, failing when that many cannot fit in the bytes left
     * @param minElementBytes The fewest bytes one element takes
     * @return The count, or 0 if it does not fit
     */
    uint32_t readCount(size_t minElementBytes)
    {
        const uint32_t count = read<uint32_t>();
        return canRead(static_cast<size_t>(count) * minElementBytes) ? count : 0;
    }

    /**
     * @brief The bytes not read yet
     * @return The remaining bytes
     */
    std::span<const uint8_t> getRemaining() const { return m_bytes.subspan(m_position); }

    /**
     * @brief Whether any read did not fit
     * @return True if a read failed
     */
    bool hasFailed() const { return m_failed; }

  private:
    bool canRead(size_t size)
    {
        m_failed = m_failed || size > m_bytes.size() - m_position;
        return !m_failed;
    }

  private:
    std::span<const uint8_t> m_bytes;
    size_t m_position = 0;
    bool m_failed = false;
};

} // namespace Rapture

#endif // RAPTURE__BYTE_STREAM_H
