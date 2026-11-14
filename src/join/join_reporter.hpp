#pragma once

#include <string>

class JoinReporter {
public:
    static int dispatch(const std::wstring& content, int format, const std::wstring& pipeCommand);
};
