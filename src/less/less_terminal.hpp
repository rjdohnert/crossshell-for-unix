#pragma once

#include <string>

enum class KeyCode {
    NONE,
    UP,
    DOWN,
    PAGE_UP,
    PAGE_DOWN,
    HOME,
    END,
    QUIT,
    HELP,
    SEARCH_FWD,
    SEARCH_BWD,
    SEARCH_NEXT,
    SEARCH_PREV,
    OTHER
};

class TerminalDisplay {
public:
    static void enableVtMode();
    static void getSize(int& width, int& height);
    static KeyCode readKey();
    static bool readPromptLine(std::string& line);
};
