#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <istream>
#include <memory>
#include <string>
#include <vector>

namespace CmpUtil {

class IByteStream {
public:
    virtual ~IByteStream() = default;
    virtual bool open() = 0;
    virtual bool read_byte(uint8_t& byte) = 0;
    virtual void skip(uint64_t count) = 0;
    virtual bool is_eof() const = 0;
    virtual const std::string& get_name() const = 0;
    virtual bool has_error() const = 0;
};

class ChunkedStream final : public IByteStream {
public:
    explicit ChunkedStream(std::string name);

    bool open() override;
    bool read_byte(uint8_t& byte) override;
    void skip(uint64_t count) override;
    bool is_eof() const override;
    const std::string& get_name() const override;
    bool has_error() const override;

private:
    bool refill_buffer();

    static constexpr size_t BufferSize = 64 * 1024;
    std::string name_;
    std::istream* stream_{nullptr};
    std::unique_ptr<std::ifstream> fileStream_;
    std::vector<uint8_t> buffer_;
    size_t bufferPosition_{0};
    size_t bufferLength_{0};
    bool isStdin_{false};
    bool eofReached_{false};
    bool error_{false};
};

}
