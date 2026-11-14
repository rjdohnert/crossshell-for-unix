#pragma once

#include "userdel.hpp"

struct DeleteOptions {
    std::wstring username;
    bool removeHomeAndProfile = false;
    bool force = false;
    bool verbose = false;
    bool pipeMode = false;
};
