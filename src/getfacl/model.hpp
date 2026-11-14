#pragma once

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

namespace Getfacl {

namespace fs = std::filesystem;

struct Options {
    bool omitHeader = false;
    bool showAccess = true;
    bool showInheritable = false;
    bool numericIds = false;
    bool skipBaseOnly = false;
    bool recursive = false;
    bool followSymlinks = false;
    bool tabular = false;
    bool readStdin = false;
    bool showHelp = false;
    bool showVersion = false;
    std::vector<fs::path> paths;
};

enum class AceKind {
    Allow,
    Deny,
    Audit,
    Alarm,
    Other
};

enum class PrincipalKind {
    User,
    Group,
    Other
};

struct Ace {
    AceKind kind = AceKind::Other;
    PrincipalKind principalKind = PrincipalKind::Other;
    std::wstring typeName;
    std::wstring trusteeName;
    std::wstring trusteeSid;
    DWORD accessMask = 0;
    DWORD aceFlags = 0;
    std::wstring rwx;
    std::wstring rawData;
    bool hasTrustee = false;
    bool isInherited = false;
    bool isInheritable = false;
};

struct FileAclInfo {
    fs::path path;
    std::wstring ownerName;
    std::wstring groupName;
    std::wstring ownerSid;
    std::wstring groupSid;
    std::vector<Ace> entries;
    bool daclPresent = false;
    bool daclNull = false;
    bool daclProtected = false;
    bool isDirectory = false;
    bool hasExtendedAcl = false;
};

}  // namespace Getfacl
