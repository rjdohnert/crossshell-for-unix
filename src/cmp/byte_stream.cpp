#include "byte_stream.hpp"

#include <cstdio>
#include <iostream>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace CmpUtil {

ChunkedStream::ChunkedStream(std::string name)
    : name_(std::move(name)), buffer_(BufferSize), isStdin_(name_ == "-") {}

bool ChunkedStream::open() {
    if (isStdin_) {
#ifdef _WIN32
        if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
            error_ = true;
            return false;
        }
#endif
        stream_ = &std::cin;
        return true;
    }

    fileStream_ = std::make_unique<std::ifstream>(name_, std::ios::binary);
    if (!fileStream_->is_open()) {
        error_ = true;
        return false;
    }
    stream_ = fileStream_.get();
    return true;
}

bool ChunkedStream::read_byte(uint8_t& byte) {
    if (error_) return false;
    if (bufferPosition_ >= bufferLength_ &&
        (eofReached_ || !refill_buffer())) return false;
    byte = buffer_[bufferPosition_++];
    return true;
}

void ChunkedStream::skip(uint64_t count) {
    uint8_t ignored = 0;
    while (count > 0 && read_byte(ignored)) --count;
}

bool ChunkedStream::is_eof() const {
    return eofReached_ && bufferPosition_ >= bufferLength_;
}

const std::string& ChunkedStream::get_name() const {
    return name_;
}

bool ChunkedStream::has_error() const {
    return error_;
}

bool ChunkedStream::refill_buffer() {
    if (!stream_ || eofReached_ || error_) return false;

    stream_->read(reinterpret_cast<char*>(buffer_.data()),
        static_cast<std::streamsize>(buffer_.size()));
    const std::streamsize bytesRead = stream_->gcount();

    if (stream_->bad() || (stream_->fail() && !stream_->eof())) {
        error_ = true;
    }
    if (stream_->eof()) eofReached_ = true;
    if (bytesRead <= 0) return false;

    bufferPosition_ = 0;
    bufferLength_ = static_cast<size_t>(bytesRead);
    return true;
}

}
