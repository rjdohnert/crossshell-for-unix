#pragma once

#include "less_options.hpp"

#include <string>
#include <vector>

class TextPagerEngine {
public:
    TextPagerEngine(std::vector<std::string> lines, std::string filename, LessOptions options);
    void run();

private:
    std::vector<std::string> lines_;
    std::string filename_;
    LessOptions options_;
    size_t topIndex_{0};
    std::string searchQuery_;
    bool searchForward_{true};

    void render() const;
    bool search(bool forward, bool repeat);
};
