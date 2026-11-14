#pragma once

#include "groups_types.hpp"

class GroupsApplication {
public:
    explicit GroupsApplication(CommandOptions options);
    int Run();

private:
    CommandOptions m_options;

    int ProcessSingleUser(const std::wstring& username, bool printPrefix);
    int ProcessInput();
};
