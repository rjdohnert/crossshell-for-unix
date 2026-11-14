#ifndef CROSSSHELL_HEAD_REPORTER_HPP
#define CROSSSHELL_HEAD_REPORTER_HPP

#include <cstdio>
#include <ostream>
#include <streambuf>
#include <string>

class HeadReporter {
public:
    HeadReporter(int format, std::string pipe_command);
    ~HeadReporter();

    HeadReporter(const HeadReporter&) = delete;
    HeadReporter& operator=(const HeadReporter&) = delete;

    bool open(std::string& error);
    std::ostream& stream();
    bool finish(std::string& error);
    const std::string& error() const;

private:
    class ReporterBuffer : public std::streambuf {
    public:
        explicit ReporterBuffer(HeadReporter& owner);
    protected:
        std::streamsize xsputn(const char* data, std::streamsize size) override;
        int_type overflow(int_type ch) override;
        int sync() override;
    private:
        bool flush_buffer();
        HeadReporter& m_owner;
        char m_storage[8192]{};
    };

    bool write(const char* data, size_t size);
    bool write_sink(const std::string& data);
    bool flush_sink();
    bool write_json(const char* data, size_t size, bool final);
    void set_error(const std::string& message);

    int m_format;
    std::string m_pipe_command;
    FILE* m_pipe = nullptr;
    bool m_failed = false;
    bool m_opened = false;
    bool m_finished = false;
    std::string m_error;
    std::string m_pending_utf8;
    ReporterBuffer m_buffer;
    std::ostream m_stream;
};

#endif
