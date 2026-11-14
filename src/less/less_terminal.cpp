#include "less_terminal.hpp"

#include <conio.h>
#include <windows.h>
#include <iostream>

void TerminalDisplay::enableVtMode() {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output == INVALID_HANDLE_VALUE) return;
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode)) {
        SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}

void TerminalDisplay::getSize(int& width, int& height) {
    CONSOLE_SCREEN_BUFFER_INFO info{};
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(output, &info)) {
        width = info.srWindow.Right - info.srWindow.Left + 1;
        height = info.srWindow.Bottom - info.srWindow.Top + 1;
    } else {
        width = 80;
        height = 25;
    }
}

KeyCode TerminalDisplay::readKey() {
    const int ch = _getch();
    if (ch == 0 || ch == 0xE0) {
        switch (_getch()) {
        case 72: return KeyCode::UP;
        case 80: return KeyCode::DOWN;
        case 73: return KeyCode::PAGE_UP;
        case 81: return KeyCode::PAGE_DOWN;
        case 71: return KeyCode::HOME;
        case 79: return KeyCode::END;
        default: return KeyCode::OTHER;
        }
    }
    switch (ch) {
    case 'q': case 'Q': return KeyCode::QUIT;
    case 'h': case 'H': return KeyCode::HELP;
    case 'j': case '\r': case '\n': return KeyCode::DOWN;
    case 'k': case 'y': return KeyCode::UP;
    case 'f': case ' ': return KeyCode::PAGE_DOWN;
    case 'b': return KeyCode::PAGE_UP;
    case 'g': return KeyCode::HOME;
    case 'G': return KeyCode::END;
    case '/': return KeyCode::SEARCH_FWD;
    case '?': return KeyCode::SEARCH_BWD;
    case 'n': return KeyCode::SEARCH_NEXT;
    case 'N': return KeyCode::SEARCH_PREV;
    default: return KeyCode::OTHER;
    }
}

bool TerminalDisplay::readPromptLine(std::string& line) {
    line.clear();
    for (;;) {
        const int ch = _getch();
        if (ch == 27) return false;
        if (ch == '\r' || ch == '\n') return true;
        if (ch == '\b') {
            if (!line.empty()) {
                line.pop_back();
                std::cout << "\b \b" << std::flush;
            }
        } else if (ch >= 0x20 && ch < 0x7f) {
            line.push_back(static_cast<char>(ch));
            std::cout << static_cast<char>(ch) << std::flush;
        }
    }
}
