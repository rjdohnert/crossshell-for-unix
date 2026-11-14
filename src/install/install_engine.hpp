#pragma once

#include "install_types.hpp"

class InstallEngine {
public:
    explicit InstallEngine(InstallOptions options);
    int Execute();

private:
    InstallOptions options_;
};
