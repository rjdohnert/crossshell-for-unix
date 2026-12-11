#ifndef CONEXEC_SECURITY_ENGINE_H
#define CONEXEC_SECURITY_ENGINE_H

#include "conexec.h"
#include "isolation_level.h"

// Windows Security & ACL Management for AppContainer sandboxing.
class SecurityEngine {
public:
    // Apply a private DACL and low-integrity label to a writable workspace.
    static bool ConfigureWorkspace(
        const fs::path& workspacePath,
        PSID appContainerSid,
        std::wstring& error);

    // Ensure an executable is readable/executable by the specific
    // AppContainer, without changing permissions that already allow it.
    static bool GrantAppContainerAccess(
        const fs::path& targetPath,
        PSID appContainerSid,
        DWORD permissions,
        std::wstring& error);

    static bool EnsureBinaryReadable(
        const std::wstring& command,
        PSID appContainerSid,
        std::wstring& error);

    // Build an environment block with TEMP/TMP/LOCALAPPDATA redirected into the
    // sandbox workspace.
    static std::vector<wchar_t> CreateSandboxedEnvironmentBlock(const fs::path& workspacePath);

    // Create a Job Object with limits appropriate to the isolation level.
    // Returns nullptr for Normal level. For sandboxed levels, returns nullptr
    // ONLY on failure -- callers must treat nullptr-for-sandbox as fatal
    // (fail-closed) rather than launching without limits.
    static HANDLE CreateJobSandbox(IsolationLevel level);
};

#endif // CONEXEC_SECURITY_ENGINE_H
