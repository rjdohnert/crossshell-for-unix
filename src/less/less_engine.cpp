#include "less_engine.hpp"

#include "less_terminal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iostream>
#include <utility>

namespace {
std::string toLower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

std::string expandTabs(const std::string& input) {
    std::string result;
    for (char ch : input) {
        if (ch == '\t') {
            const size_t spaces = 4 - (result.size() % 4);
            result.append(spaces, ' ');
        } else if (static_cast<unsigned char>(ch) < 0x20 && ch != '\n') {
            result += '^';
            result += static_cast<char>(ch + 0x40);
        } else if (static_cast<unsigned char>(ch) == 0x7f) {
            result += "^?";
        } else {
            result += ch;
        }
    }
    return result;
}
}

TextPagerEngine::TextPagerEngine(std::vector<std::string> lines, std::string filename,
    LessOptions options)
    : lines_(std::move(lines)), filename_(std::move(filename)), options_(std::move(options)) {}

void TextPagerEngine::render() const {
    int width = 80;
    int height = 25;
    TerminalDisplay::getSize(width, height);
    const size_t viewHeight = static_cast<size_t>((std::max)(1, height - 1));
    std::string buffer = "\033[H\033[2J";
    for (size_t row = 0; row < viewHeight; ++row) {
        const size_t lineIndex = topIndex_ + row;
        if (lineIndex < lines_.size()) {
            std::string line = expandTabs(lines_[lineIndex]);
            if (options_.showLineNumbers) {
                char number[32];
                std::snprintf(number, sizeof(number), "\033[33m%6zu\033[0m ", lineIndex + 1);
                buffer += number;
            }
            if (!searchQuery_.empty()) {
                const std::string lowered = toLower(line);
                const std::string needle = toLower(searchQuery_);
                size_t position = 0;
                while (position < line.size()) {
                    const size_t match = lowered.find(needle, position);
                    if (match == std::string::npos) {
                        buffer += line.substr(position);
                        break;
                    }
                    buffer += line.substr(position, match - position);
                    buffer += "\033[7m" + line.substr(match, searchQuery_.size()) + "\033[0m";
                    position = match + searchQuery_.size();
                }
            } else {
                buffer += line;
            }
        } else {
            buffer += "~";
        }
        buffer += "\033[K\n";
    }

    buffer += "\033[7m";
    if (lines_.empty()) {
        buffer += " (END) - " + filename_;
    } else {
        const size_t maxTop = lines_.size() > viewHeight ? lines_.size() - viewHeight : 0;
        const size_t percent = maxTop == 0 ? 100 : (topIndex_ * 100) / maxTop;
        const size_t lastLine = (std::min)(lines_.size(), topIndex_ + viewHeight);
        buffer += " " + filename_ + " lines " + std::to_string(topIndex_ + 1) + "-" +
            std::to_string(lastLine) + "/" + std::to_string(lines_.size()) +
            " (" + std::to_string(percent) + "%)";
    }
    buffer += "\033[0m";
    std::cout << buffer << std::flush;
}

bool TextPagerEngine::search(bool forward, bool repeat) {
    int width = 80;
    int height = 25;
    TerminalDisplay::getSize(width, height);
    std::string query = searchQuery_;
    if (!repeat) {
        std::cout << "\033[" << height << ";1H\033[K" << (forward ? '/' : '?') << std::flush;
        if (!TerminalDisplay::readPromptLine(query) || query.empty()) return false;
        searchQuery_ = query;
    } else if (query.empty()) {
        return false;
    }
    searchForward_ = forward;

    const std::string needle = toLower(query);
    if (forward) {
        const size_t start = (std::min)(lines_.size(), topIndex_ + 1);
        for (size_t i = start; i < lines_.size(); ++i) {
            if (toLower(lines_[i]).find(needle) != std::string::npos) {
                topIndex_ = i;
                return true;
            }
        }
    } else {
        size_t i = (std::min)(topIndex_, lines_.size());
        while (i > 0) {
            --i;
            if (toLower(lines_[i]).find(needle) != std::string::npos) {
                topIndex_ = i;
                return true;
            }
        }
    }
    if (!options_.quiet) std::cout << "\a" << std::flush;
    return false;
}

void TextPagerEngine::run() {
    TerminalDisplay::enableVtMode();
    int width = 80;
    int height = 25;
    TerminalDisplay::getSize(width, height);
    render();
    for (;;) {
        const KeyCode key = TerminalDisplay::readKey();
        TerminalDisplay::getSize(width, height);
        const size_t currentView = static_cast<size_t>((std::max)(1, height - 1));
        const size_t maxTop = lines_.size() > currentView ? lines_.size() - currentView : 0;
        switch (key) {
        case KeyCode::QUIT:
            std::cout << "\033[H\033[2J\033[0m" << std::flush;
            return;
        case KeyCode::DOWN:
            if (topIndex_ < maxTop) ++topIndex_;
            break;
        case KeyCode::UP:
            if (topIndex_ > 0) --topIndex_;
            break;
        case KeyCode::PAGE_DOWN:
            topIndex_ = (std::min)(maxTop, topIndex_ + currentView);
            break;
        case KeyCode::PAGE_UP:
            topIndex_ = topIndex_ > currentView ? topIndex_ - currentView : 0;
            break;
        case KeyCode::HOME:
            topIndex_ = 0;
            break;
        case KeyCode::END:
            topIndex_ = maxTop;
            break;
        case KeyCode::SEARCH_FWD:
            search(true, false);
            break;
        case KeyCode::SEARCH_BWD:
            search(false, false);
            break;
        case KeyCode::SEARCH_NEXT:
            search(searchForward_, true);
            break;
        case KeyCode::SEARCH_PREV:
            search(!searchForward_, true);
            break;
        case KeyCode::HELP:
            std::cout << "\033[" << height << ";1H\033[Kq: quit  j/k: line  space/b: page  g/G: ends  /, ?: search"
                << std::flush;
            TerminalDisplay::readKey();
            break;
        default:
            break;
        }
        render();
    }
}
