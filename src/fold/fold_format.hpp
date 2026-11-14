#pragma once

#include "options.hpp"

#include <iosfwd>
#include <string_view>

namespace FoldUtility {

class OutputFormatter {
public:
    OutputFormatter(std::ostream& output, OutputFormat format);
    void begin();
    void write_line(std::string_view line, bool has_newline);
    void finish();

private:
    std::ostream& m_output;
    OutputFormat m_format;
    bool m_first_json_line = true;
};

}
