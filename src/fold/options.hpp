#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace FoldUtility {

enum class OutputFormat {
    raw,
    json,
    csv,
    table
};

struct Options {
    std::size_t width = 80;
    bool count_bytes = false;
    bool break_at_spaces = false;
    bool show_help = false;
    bool show_version = false;
    OutputFormat output_format = OutputFormat::raw;
    std::wstring pipe_command;
    std::vector<std::filesystem::path> files;
};

}
