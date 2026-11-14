#include "app.hpp"

#include "cli.hpp"
#include "fold_engine.hpp"
#include "fold_format.hpp"
#include "options.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <io.h>
#include <windows.h>

namespace FoldUtility {
namespace {

class FilePipeBuffer final : public std::streambuf {
public:
    explicit FilePipeBuffer(FILE* file) : m_file(file) {}

protected:
    int_type overflow(int_type character) override {
        if (traits_type::eq_int_type(character, traits_type::eof())) {
            return traits_type::not_eof(character);
        }
        const char byte = traits_type::to_char_type(character);
        return std::fwrite(&byte, 1, 1, m_file) == 1
                   ? character
                   : traits_type::eof();
    }

    std::streamsize xsputn(const char* data, std::streamsize size) override {
        return static_cast<std::streamsize>(
            std::fwrite(data, 1, static_cast<std::size_t>(size), m_file));
    }

    int sync() override {
        return std::fflush(m_file) == 0 ? 0 : -1;
    }

private:
    FILE* m_file;
};

class CommandPipe {
public:
    explicit CommandPipe(const std::wstring& command)
        : m_file(_wpopen(command.c_str(), L"wb")), m_buffer(m_file), m_output(&m_buffer) {
        if (!m_file) {
            throw std::system_error(errno, std::system_category(),
                                    "could not start --pipe command");
        }
    }

    ~CommandPipe() {
        if (m_file) {
            _pclose(m_file);
        }
    }

    std::ostream& output() {
        return m_output;
    }

    void close() {
        m_output.flush();
        const bool output_failed = !m_output;
        const int status = _pclose(m_file);
        m_file = nullptr;

        if (output_failed) {
            throw std::runtime_error("failed while writing to --pipe command");
        }
        if (status == -1) {
            throw std::system_error(errno, std::system_category(),
                                    "could not retrieve --pipe command status");
        }
        if (status != 0) {
            throw std::runtime_error("--pipe command exited with a non-zero status");
        }
    }

private:
    FILE* m_file;
    FilePipeBuffer m_buffer;
    std::ostream m_output;
};

void report_file_error(const std::filesystem::path& path) {
    std::wcerr << L"fold: cannot open '" << path.native() << L"'\n";
}

void process_input(std::istream& input, const Options& options,
                   OutputFormatter& formatter) {
    FoldEngine::process(input, options,
                        [&formatter](std::string_view line, bool has_newline) {
                            formatter.write_line(line, has_newline);
                        });
}

}

int FoldApp::run(int argc, wchar_t* argv[]) {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    try {
        const Options options = CommandLine::parse(argc, argv);
        if (options.show_help) {
            CommandLine::print_help();
            return EXIT_SUCCESS;
        }
        if (options.show_version) {
            CommandLine::print_version();
            return EXIT_SUCCESS;
        }

        std::unique_ptr<CommandPipe> pipe;
        std::ostream* output = &std::cout;
        if (!options.pipe_command.empty()) {
            pipe = std::make_unique<CommandPipe>(options.pipe_command);
            output = &pipe->output();
        }

        const OutputFormat format =
            options.output_format == OutputFormat::raw && pipe
                ? OutputFormat::table
                : options.output_format;
        OutputFormatter formatter(*output, format);
        formatter.begin();

        int exit_code = EXIT_SUCCESS;
        if (options.files.empty()) {
            process_input(std::cin, options, formatter);
        } else {
            for (const std::filesystem::path& path : options.files) {
                if (path == L"-") {
                    process_input(std::cin, options, formatter);
                    continue;
                }

                std::ifstream input(path, std::ios::binary);
                if (!input) {
                    report_file_error(path);
                    exit_code = EXIT_FAILURE;
                    continue;
                }
                try {
                    process_input(input, options, formatter);
                } catch (const std::exception& error) {
                    std::cerr << "fold: " << error.what() << '\n';
                    exit_code = EXIT_FAILURE;
                }
            }
        }

        formatter.finish();
        output->flush();
        if (!*output) {
            throw std::runtime_error("failed while flushing output");
        }
        if (pipe) {
            pipe->close();
        }
        return exit_code;
    } catch (const std::exception& error) {
        std::cerr << "fold: error: " << error.what() << "\n";
        std::cerr << "Try 'fold --help' for more information.\n";
        return EXIT_FAILURE;
    }
}

}
