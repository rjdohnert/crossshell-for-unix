#pragma once

#include "cmp_types.hpp"

namespace CmpUtil {

class FileComparator {
public:
    explicit FileComparator(Options options);
    ExitCode run();

private:
    Options options_;
};

}
