#pragma once

#include "user_account.hpp"

class InputPipeline {
public:
    static bool IsPipeActive();
    static int ProcessBatchPipe(const UserAccount& defaults, bool verbose);
};
