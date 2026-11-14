#pragma once

#include "options.hpp"

#include <functional>
#include <iosfwd>
#include <string_view>

namespace FoldUtility {

using FoldedLineHandler = std::function<void(std::string_view, bool)>;

class FoldEngine {
public:
    static void process(std::istream& input, const Options& options,
                        const FoldedLineHandler& on_line);
};

}
