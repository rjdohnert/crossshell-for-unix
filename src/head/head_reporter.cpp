#include "head_reporter.hpp"

#include <algorithm>
#include <cstring>
#include <iostream>

#ifdef _WIN32
#include <io.h>
#else
#include <sys/wait.h>
#endif

namespace {

std::string EscapeJsonByte(unsigned char byte) {
    static const char hex[] = "0123456789abcdef";
    std::string escaped = "\\u00";
    escaped += hex[(byte >> 4) & 0x0f];
    escaped += hex[byte & 0x0f];
    return escaped;
}

std::string EscapeJsonAscii(unsigned char byte) {
    switch (byte) {
        case '"': return "\\\"";
        case '\\': return "\\\\";
        case '\b': return "\\b";
        case '\f': return "\\f";
        case '\n': return "\\n";
        case '\r': return "\\r";
        case '\t': return "\\t";
        default:
            if (byte < 0x20) return EscapeJsonByte(byte);
            return std::string(1, static_cast<char>(byte));
    }
}

size_t Utf8SequenceLength(unsigned char lead) {
    if (lead >= 0xc2 && lead <= 0xdf) return 2;
    if (lead >= 0xe0 && lead <= 0xef) return 3;
    if (lead >= 0xf0 && lead <= 0xf4) return 4;
    return 0;
}

bool IsValidUtf8Sequence(const std::string& bytes, size_t offset, size_t length) {
    for (size_t i = 1; i < length; ++i) {
        const unsigned char byte = static_cast<unsigned char>(bytes[offset + i]);
        if ((byte & 0xc0) != 0x80) return false;
    }
    const unsigned char lead = static_cast<unsigned char>(bytes[offset]);
    if (length == 3) {
        const unsigned char second = static_cast<unsigned char>(bytes[offset + 1]);
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0)) return false;
    } else if (length == 4) {
        const unsigned char second = static_cast<unsigned char>(bytes[offset + 1]);
        if ((lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90)) return false;
    }
    return true;
}

} // namespace

HeadReporter::ReporterBuffer::ReporterBuffer(HeadReporter& owner) : m_owner(owner) {
    setp(m_storage, m_storage + sizeof(m_storage));
}

std::streamsize HeadReporter::ReporterBuffer::xsputn(const char* data, std::streamsize size) {
    if (size <= 0) return 0;
    const std::streamsize original_size = size;
    while (size > 0) {
        const std::streamsize available = epptr() - pptr();
        if (available == 0) {
            if (!flush_buffer()) return original_size - size;
            continue;
        }
        if (pptr() == pbase() && size >= static_cast<std::streamsize>(sizeof(m_storage))) {
            if (!m_owner.write(data, static_cast<size_t>(size))) return original_size - size;
            return original_size;
        }
        const std::streamsize count = (std::min)(available, size);
        std::memcpy(pptr(), data, static_cast<size_t>(count));
        pbump(static_cast<int>(count));
        data += count;
        size -= count;
    }
    return original_size;
}

HeadReporter::ReporterBuffer::int_type HeadReporter::ReporterBuffer::overflow(int_type ch) {
    if (!flush_buffer()) return traits_type::eof();
    if (traits_type::eq_int_type(ch, traits_type::eof())) return traits_type::not_eof(ch);
    const char byte = traits_type::to_char_type(ch);
    *pptr() = byte;
    pbump(1);
    return ch;
}

int HeadReporter::ReporterBuffer::sync() {
    return flush_buffer() && m_owner.flush_sink() ? 0 : -1;
}

bool HeadReporter::ReporterBuffer::flush_buffer() {
    const std::streamsize size = pptr() - pbase();
    if (size > 0 && !m_owner.write(pbase(), static_cast<size_t>(size))) return false;
    setp(m_storage, m_storage + sizeof(m_storage));
    return true;
}

HeadReporter::HeadReporter(int format, std::string pipe_command)
    : m_format(format),
      m_pipe_command(std::move(pipe_command)),
      m_buffer(*this),
      m_stream(&m_buffer) {}

HeadReporter::~HeadReporter() {
    if (m_pipe) {
#ifdef _WIN32
        _pclose(m_pipe);
#else
        pclose(m_pipe);
#endif
    }
}

bool HeadReporter::open(std::string& error) {
    if (m_opened) return true;
    m_opened = true;
    if (!m_pipe_command.empty()) {
#ifdef _WIN32
        m_pipe = _popen(m_pipe_command.c_str(), "w");
#else
        m_pipe = popen(m_pipe_command.c_str(), "w");
#endif
        if (!m_pipe) {
            error = "head: cannot open pipe command";
            set_error(error);
            return false;
        }
    }

    bool started = true;
    if (m_format == 1) started = write_sink("{\"output\":\"");
    else if (m_format == 2) started = write_sink("output\r\n\"");
    else if (m_format == 3) started = write_sink("OUTPUT\n------\n");
    if (!started) error = m_error;
    return started;
}

std::ostream& HeadReporter::stream() {
    return m_stream;
}

const std::string& HeadReporter::error() const {
    return m_error;
}

bool HeadReporter::finish(std::string& error) {
    if (m_finished) {
        if (m_failed) error = m_error;
        return !m_failed;
    }
    m_finished = true;
    m_stream.flush();
    if (!m_stream) set_error("head: error formatting output");
    if (!m_failed && m_format == 1) write_json(nullptr, 0, true);
    if (!m_failed && m_format == 1) write_sink("\"}\n");
    else if (!m_failed && m_format == 2) write_sink("\"\r\n");
    flush_sink();

    if (m_pipe) {
#ifdef _WIN32
        const int status = _pclose(m_pipe);
#else
        const int status = pclose(m_pipe);
#endif
        m_pipe = nullptr;
        if (status == -1) set_error("head: failed to close pipe command");
#ifdef _WIN32
        else if (status != 0) set_error("head: pipe command failed with exit status " + std::to_string(status));
#else
        else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            set_error("head: pipe command failed with exit status " +
                      std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : 128));
        }
#endif
    }

    if (m_failed) {
        error = m_error;
        return false;
    }
    return true;
}

bool HeadReporter::write(const char* data, size_t size) {
    if (m_failed) return false;
    if (m_format == 1) return write_json(data, size, false);
    if (m_format == 2) {
        std::string escaped;
        escaped.reserve(size);
        for (size_t i = 0; i < size; ++i) {
            if (data[i] == '"') escaped += "\"\"";
            else escaped += data[i];
        }
        return write_sink(escaped);
    }
    return write_sink(std::string(data, size));
}

bool HeadReporter::write_sink(const std::string& data) {
    if (m_failed) return false;
    if (data.empty()) return true;
    if (m_pipe) {
        const size_t written = std::fwrite(data.data(), 1, data.size(), m_pipe);
        if (written != data.size()) {
            set_error("head: failed writing to pipe command");
            return false;
        }
        return true;
    }
    std::cout.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!std::cout) {
        set_error("head: failed writing to standard output");
        return false;
    }
    return true;
}

bool HeadReporter::flush_sink() {
    if (m_failed) return false;
    if (m_pipe) {
        if (std::fflush(m_pipe) != 0 || std::ferror(m_pipe)) {
            set_error("head: failed flushing pipe command");
            return false;
        }
        return true;
    }
    std::cout.flush();
    if (!std::cout) {
        set_error("head: failed flushing standard output");
        return false;
    }
    return true;
}

bool HeadReporter::write_json(const char* data, size_t size, bool final) {
    if (size > 0) m_pending_utf8.append(data, size);
    std::string encoded;
    encoded.reserve(m_pending_utf8.size());
    size_t index = 0;
    while (index < m_pending_utf8.size()) {
        const unsigned char byte = static_cast<unsigned char>(m_pending_utf8[index]);
        if (byte < 0x80) {
            encoded += EscapeJsonAscii(byte);
            ++index;
            continue;
        }
        const size_t length = Utf8SequenceLength(byte);
        if (length == 0) {
            encoded += EscapeJsonByte(byte);
            ++index;
            continue;
        }
        if (m_pending_utf8.size() - index < length) {
            if (!final) break;
            encoded += EscapeJsonByte(byte);
            ++index;
            continue;
        }
        if (IsValidUtf8Sequence(m_pending_utf8, index, length)) {
            encoded.append(m_pending_utf8, index, length);
            index += length;
        } else {
            encoded += EscapeJsonByte(byte);
            ++index;
        }
    }
    m_pending_utf8.erase(0, index);
    return write_sink(encoded);
}

void HeadReporter::set_error(const std::string& message) {
    if (!m_failed) m_error = message;
    m_failed = true;
}
