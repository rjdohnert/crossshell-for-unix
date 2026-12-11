#pragma once

#include "xorriso.hpp"

class Win32Handle {
    HANDLE h_ = INVALID_HANDLE_VALUE;
public:
    Win32Handle(HANDLE h);
    Win32Handle(const Win32Handle&) = delete;
    Win32Handle& operator=(const Win32Handle&) = delete;
    ~Win32Handle();
    bool isValid() const;
    operator HANDLE() const;
};
