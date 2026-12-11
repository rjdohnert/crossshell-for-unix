#pragma once

#include "rpmbuild.hpp"

class CpioCompiler {
public:
    static bool appendFile(std::ostream& out, const std::string& archivePath, const fs::path& sourceFile,
                           uint32_t mode, std::string& error);

    static bool appendTrailer(std::ostream& out, std::string& error);
};
