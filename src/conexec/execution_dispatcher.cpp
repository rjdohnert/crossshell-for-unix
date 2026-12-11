#include "execution_dispatcher.h"
#include "security_engine.h"
#include "handle_closer.h"

namespace {
bool GetPathAttributes(const fs::path& path, DWORD& attributes, std::wstring& error) {
    attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) return true;
    error = L"GetFileAttributesW failed for ";
    error += path.wstring();
    error += L" (Win32 error ";
    error += std::to_wstring(GetLastError());
    error += L")";
    return false;
}

bool CopyRegularFileNoFollow(
    const fs::path& source,
    const fs::path& destination,
    std::wstring& error) {
    ScopedHandle sourceHandle(CreateFileW(
        source.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr));
    if (!sourceHandle) {
        error = L"Unable to open source file ";
        error += source.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO sourceInfo = {};
    if (!GetFileInformationByHandleEx(
            sourceHandle.get(), FileAttributeTagInfo, &sourceInfo, sizeof(sourceInfo))) {
        error = L"Unable to inspect source file ";
        error += source.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }
    if ((sourceInfo.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
        error = L"Refusing to copy a directory or reparse point: ";
        error += source.wstring();
        return false;
    }

    ScopedHandle destinationHandle(CreateFileW(
        destination.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        CREATE_NEW,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr));
    if (!destinationHandle) {
        error = L"Unable to create destination file ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO destinationInfo = {};
    if (!GetFileInformationByHandleEx(
            destinationHandle.get(), FileAttributeTagInfo, &destinationInfo, sizeof(destinationInfo))) {
        error = L"Unable to inspect destination file ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }
    if ((destinationInfo.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
        error = L"Refusing to overwrite a directory or reparse point: ";
        error += destination.wstring();
        return false;
    }

    BYTE buffer[64 * 1024];
    for (;;) {
        DWORD bytesRead = 0;
        if (!ReadFile(sourceHandle.get(), buffer, sizeof(buffer), &bytesRead, nullptr)) {
            error = L"Unable to read source file ";
            error += source.wstring();
            error += L" (Win32 error ";
            error += std::to_wstring(GetLastError());
            error += L")";
            return false;
        }
        if (bytesRead == 0) break;

        DWORD offset = 0;
        while (offset < bytesRead) {
            DWORD bytesWritten = 0;
            if (!WriteFile(
                    destinationHandle.get(),
                    buffer + offset,
                    bytesRead - offset,
                    &bytesWritten,
                    nullptr) ||
                bytesWritten == 0) {
                error = L"Unable to write destination file ";
                error += destination.wstring();
                error += L" (Win32 error ";
                error += std::to_wstring(GetLastError());
                error += L")";
                return false;
            }
            offset += bytesWritten;
        }
    }

    if (!FlushFileBuffers(destinationHandle.get())) {
        error = L"Unable to flush destination file ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }
    return true;
}

bool CopyRegularFileAtomically(
    const fs::path& source,
    const fs::path& destination,
    std::wstring& error) {
    wchar_t temporaryPath[MAX_PATH] = {};
    fs::path parent = destination.parent_path();
    if (GetTempFileNameW(parent.c_str(), L"cex", 0, temporaryPath) == 0) {
        error = L"Unable to allocate a temporary commit file beside ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }

    fs::path temporaryFile(temporaryPath);
    if (!DeleteFileW(temporaryFile.c_str())) {
        DWORD code = GetLastError();
        error = L"Unable to prepare temporary commit file ";
        error += temporaryFile.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(code);
        error += L")";
        return false;
    }
    if (!CopyRegularFileNoFollow(source, temporaryFile, error)) {
        DeleteFileW(temporaryFile.c_str());
        return false;
    }
    if (!MoveFileExW(
            temporaryFile.c_str(),
            destination.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD code = GetLastError();
        DeleteFileW(temporaryFile.c_str());
        error = L"Unable to atomically replace destination ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(code);
        error += L")";
        return false;
    }
    return true;
}

bool CopyStagedEntry(const fs::path& source, const fs::path& destination, std::wstring& error) {
    DWORD attributes = 0;
    if (!GetPathAttributes(source, attributes, error)) return false;
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        std::wcerr << L"[!] Skipping reparse point while staging: " << source.wstring() << L"\n";
        return true;
    }

    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        if (!CreateDirectoryW(destination.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
            error = L"Unable to create staged directory ";
            error += destination.wstring();
            error += L" (Win32 error ";
            error += std::to_wstring(GetLastError());
            error += L")";
            return false;
        }
        DWORD destinationAttributes = GetFileAttributesW(destination.c_str());
        if (destinationAttributes == INVALID_FILE_ATTRIBUTES ||
            (destinationAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (destinationAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            error = L"Staged directory destination is not a regular directory: ";
            error += destination.wstring();
            return false;
        }

        std::error_code ec;
        fs::directory_iterator iterator(source, ec);
        if (ec) {
            error = L"Unable to enumerate staged directory ";
            error += source.wstring();
            error += L" (filesystem error ";
            error += std::to_wstring(ec.value());
            error += L")";
            return false;
        }
        for (const fs::directory_iterator end; iterator != end; iterator.increment(ec)) {
            if (ec) {
                error = L"Unable to continue enumerating staged directory ";
                error += source.wstring();
                error += L" (filesystem error ";
                error += std::to_wstring(ec.value());
                error += L")";
                return false;
            }
            if (!CopyStagedEntry(iterator->path(), destination / iterator->path().filename(), error)) {
                return false;
            }
        }
        if (ec) {
            error = L"Unable to finish enumerating staged directory ";
            error += source.wstring();
            error += L" (filesystem error ";
            error += std::to_wstring(ec.value());
            error += L")";
            return false;
        }
        return true;
    }

    std::error_code ec;
    if (!fs::is_regular_file(source, ec) || ec) {
        if (ec) {
            error = L"Unable to inspect staged entry ";
            error += source.wstring();
            error += L" (filesystem error ";
            error += std::to_wstring(ec.value());
            error += L")";
        } else {
            std::wcerr << L"[!] Skipping unsupported staged entry: " << source.wstring() << L"\n";
        }
        return !ec;
    }

    DWORD destinationAttributes = GetFileAttributesW(destination.c_str());
    if (destinationAttributes != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    DWORD destinationError = GetLastError();
    if (destinationError != ERROR_FILE_NOT_FOUND && destinationError != ERROR_PATH_NOT_FOUND) {
        error = L"Unable to inspect staged destination ";
        error += destination.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(destinationError);
        error += L")";
        return false;
    }
    return CopyRegularFileNoFollow(source, destination, error);
}

bool CollectRegularFiles(const fs::path& root, std::vector<fs::path>& files, std::wstring& error) {
    std::error_code ec;
    fs::recursive_directory_iterator iterator(root, fs::directory_options::none, ec);
    if (ec) {
        error = L"Unable to enumerate workspace ";
        error += root.wstring();
        error += L" (filesystem error ";
        error += std::to_wstring(ec.value());
        error += L")";
        return false;
    }

    for (const fs::recursive_directory_iterator end; iterator != end; iterator.increment(ec)) {
        if (ec) {
            error = L"Unable to continue enumerating workspace ";
            error += root.wstring();
            error += L" (filesystem error ";
            error += std::to_wstring(ec.value());
            error += L")";
            return false;
        }

        DWORD attributes = 0;
        if (!GetPathAttributes(iterator->path(), attributes, error)) return false;
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            std::wcerr << L"[!] Ignoring workspace reparse point: " << iterator->path().wstring() << L"\n";
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) iterator.disable_recursion_pending();
            continue;
        }
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            std::error_code typeError;
            if (fs::is_regular_file(iterator->path(), typeError) && !typeError) {
                files.push_back(iterator->path());
            } else if (typeError) {
                error = L"Unable to inspect workspace file ";
                error += iterator->path().wstring();
                error += L" (filesystem error ";
                error += std::to_wstring(typeError.value());
                error += L")";
                return false;
            }
        }
    }
    if (ec) {
        error = L"Unable to finish enumerating workspace ";
        error += root.wstring();
        error += L" (filesystem error ";
        error += std::to_wstring(ec.value());
        error += L")";
        return false;
    }
    return true;
}

bool IsPathWithin(const fs::path& root, const fs::path& candidate) {
    auto rootPart = root.begin();
    auto candidatePart = candidate.begin();
    for (; rootPart != root.end(); ++rootPart, ++candidatePart) {
        if (candidatePart == candidate.end() ||
            CompareStringOrdinal(
                rootPart->c_str(), -1, candidatePart->c_str(), -1, TRUE) != CSTR_EQUAL) {
            return false;
        }
    }
    return true;
}

bool OpenValidatedDirectory(const fs::path& path, std::vector<ScopedHandle>& locks, std::wstring& error) {
    HANDLE handle = CreateFileW(
        path.c_str(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = L"Unable to open destination directory ";
        error += path.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(GetLastError());
        error += L")";
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO info = {};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof(info))) {
        DWORD code = GetLastError();
        CloseHandle(handle);
        error = L"Unable to inspect destination directory ";
        error += path.wstring();
        error += L" (Win32 error ";
        error += std::to_wstring(code);
        error += L")";
        return false;
    }
    if ((info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        CloseHandle(handle);
        error = L"Destination path contains a non-directory or reparse point: ";
        error += path.wstring();
        return false;
    }

    locks.emplace_back(handle);
    return true;
}

bool LockDestinationParent(
    const fs::path& root,
    const fs::path& parent,
    std::vector<ScopedHandle>& locks,
    std::wstring& error) {
    if (!IsPathWithin(root, parent)) {
        error = L"Destination parent escapes the selected output directory";
        return false;
    }
    if (!OpenValidatedDirectory(root, locks, error)) return false;

    fs::path relative = parent.lexically_relative(root);
    fs::path current = root;
    for (const fs::path& component : relative) {
        if (component.empty() || component == L".") continue;
        if (component == L"..") {
            error = L"Destination parent contains a parent-directory component";
            return false;
        }
        current /= component;

        DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            DWORD code = GetLastError();
            if ((code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) ||
                (!CreateDirectoryW(current.c_str(), nullptr) &&
                 GetLastError() != ERROR_ALREADY_EXISTS)) {
                error = L"Unable to create destination directory ";
                error += current.wstring();
                error += L" (Win32 error ";
                error += std::to_wstring(GetLastError());
                error += L")";
                return false;
            }
        } else if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            error = L"Destination parent is not a directory: ";
            error += current.wstring();
            return false;
        }

        if (!OpenValidatedDirectory(current, locks, error)) return false;
    }
    return true;
}
}

int ExecutionDispatcher::Execute(const RunconConfig& cfg) {
    RunconConfig localCfg = cfg;
    localCfg.command = ResolveExecutableInCommand(cfg.command);

    std::error_code pathError;
    fs::path destDir = localCfg.workingDirectory.empty()
        ? fs::current_path(pathError)
        : fs::path(localCfg.workingDirectory);
    if (pathError) {
        std::wcerr << L"\033[31m[-] Unable to resolve the current directory (filesystem error "
                   << pathError.value() << L").\033[0m\n";
        return 1;
    }

    fs::path targetDir = destDir;
    fs::path tempWorkspace;
    std::map<fs::path, FileSnapshot> initialSnapshot;
    std::vector<wchar_t> sandboxedEnv;

    if (localCfg.level != IsolationLevel::Normal) {
        auto epoch = std::chrono::steady_clock::now().time_since_epoch().count();
        std::error_code workspaceError;
        fs::path tempRoot = fs::temp_directory_path(workspaceError);
        if (workspaceError) {
            std::wcerr << L"\033[31m[-] Unable to resolve the temporary directory (filesystem error "
                       << workspaceError.value() << L").\033[0m\n";
            return 1;
        }
        tempWorkspace = tempRoot /
            (L"runcon_ws_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(epoch));
        if (!fs::create_directory(tempWorkspace, workspaceError) || workspaceError) {
            std::wcerr << L"\033[31m[-] Unable to create sandbox workspace (filesystem error "
                       << (workspaceError ? workspaceError.value() : ERROR_ALREADY_EXISTS)
                       << L").\033[0m\n";
            return 1;
        }

        {
            std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
            GlobalState::activeWorkspace = tempWorkspace;
        }

        targetDir = tempWorkspace;
    }

    // Create the sandbox job. For sandboxed levels this MUST succeed; a null
    // job here means we cannot enforce limits, so we fail closed.
    ScopedHandle hJob(SecurityEngine::CreateJobSandbox(localCfg.level));
    if (localCfg.level != IsolationLevel::Normal && !hJob.get()) {
        std::wcerr << L"\033[31m[-] Fatal: Failed to create or configure the sandbox Job Object (Win32 error "
                   << GetLastError() << L"). Execution aborted (fail-closed).\033[0m\n";
        SafeRemoveAll(tempWorkspace);
        std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
        GlobalState::activeWorkspace.clear();
        return 1;
    }
    {
        std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
        GlobalState::activeJob = hJob.get();
    }

    PSID appContainerSid = nullptr;
    std::wstring acProfileName;
    std::vector<SID_AND_ATTRIBUTES> capabilities;
    PSID pNetClientSid = nullptr;
    PSID pNetClientServerSid = nullptr;
    PSID pPrivateNetworkClientServerSid = nullptr;

    // Shared cleanup for any fatal launch failure: frees SIDs, deletes the
    // AppContainer profile, removes the workspace, and clears global state.
    auto cleanupOnFailure = [&]() {
        if (pNetClientSid) LocalFree(pNetClientSid);
        if (pNetClientServerSid) LocalFree(pNetClientServerSid);
        if (pPrivateNetworkClientServerSid) LocalFree(pPrivateNetworkClientServerSid);
        if (appContainerSid) {
            FreeSid(appContainerSid);
            DeleteAppContainerProfile(acProfileName.c_str());
        }
        SafeRemoveAll(tempWorkspace);
        std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
        GlobalState::activeJob = nullptr;
        GlobalState::activeWorkspace.clear();
        GlobalState::appContainerProfileName.clear();
    };

    if (localCfg.level != IsolationLevel::Normal) {
        acProfileName = L"runcon_ac_" + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count());
        {
            std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
            GlobalState::appContainerProfileName = acProfileName;
        }

        HRESULT hr = CreateAppContainerProfile(acProfileName.c_str(), acProfileName.c_str(), acProfileName.c_str(), nullptr, 0, &appContainerSid);
        if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
            DeriveAppContainerSidFromAppContainerName(acProfileName.c_str(), &appContainerSid);
        }

        // Strict Fail-Closed Security Policy
        if (!appContainerSid) {
            std::wcerr << L"\033[31m[-] Fatal: Failed to initialize AppContainer security context (HRESULT: "
                       << std::hex << hr << L"). Execution aborted.\033[0m\n";
            cleanupOnFailure();
            return 1;
        }

        std::wstring securityError;
        if (!SecurityEngine::ConfigureWorkspace(tempWorkspace, appContainerSid, securityError)) {
            std::wcerr << L"\033[31m[-] Fatal: Failed to secure sandbox workspace: "
                       << securityError << L". Execution aborted (fail-closed).\033[0m\n";
            cleanupOnFailure();
            return 1;
        }

        if (localCfg.stageCurrentDir) {
            if (localCfg.verbose) std::wcout << L"\033[33m[*] Staging workspace directory into sandbox...\033[0m\n";
            std::error_code stagingError;
            fs::directory_iterator entry(destDir, stagingError);
            for (const fs::directory_iterator end; entry != end; entry.increment(stagingError)) {
                if (stagingError) break;
                if (entry->path() == tempWorkspace) continue;

                std::wstring copyError;
                if (!CopyStagedEntry(
                        entry->path(),
                        tempWorkspace / entry->path().filename(),
                        copyError)) {
                    std::wcerr << L"\033[31m[-] Staging failed: " << copyError
                               << L". Execution aborted (fail-closed).\033[0m\n";
                    cleanupOnFailure();
                    return 1;
                }
            }
            if (stagingError) {
                std::wcerr << L"\033[31m[-] Unable to enumerate staging directory (filesystem error "
                           << stagingError.value() << L"). Execution aborted (fail-closed).\033[0m\n";
                cleanupOnFailure();
                return 1;
            }
        }

        if (!SecurityEngine::EnsureBinaryReadable(localCfg.command, appContainerSid, securityError)) {
            std::wcerr << L"\033[31m[-] Fatal: Failed to authorize the target executable: "
                       << securityError << L". Execution aborted (fail-closed).\033[0m\n";
            cleanupOnFailure();
            return 1;
        }

        if (localCfg.level == IsolationLevel::PromptCommit) {
            std::vector<fs::path> stagedFiles;
            std::wstring snapshotError;
            if (!CollectRegularFiles(tempWorkspace, stagedFiles, snapshotError)) {
                std::wcerr << L"\033[31m[-] Unable to snapshot sandbox workspace: "
                           << snapshotError << L". Execution aborted.\033[0m\n";
                cleanupOnFailure();
                return 1;
            }
            for (const fs::path& file : stagedFiles) {
                std::error_code ec;
                auto writeTime = fs::last_write_time(file, ec);
                auto size = ec ? 0 : fs::file_size(file, ec);
                if (ec) {
                    std::wcerr << L"\033[31m[-] Unable to snapshot "
                               << file.wstring() << L" (filesystem error " << ec.value()
                               << L"). Execution aborted.\033[0m\n";
                    cleanupOnFailure();
                    return 1;
                }
                initialSnapshot[file.lexically_relative(tempWorkspace)] = { writeTime, size };
            }
        }

        sandboxedEnv = SecurityEngine::CreateSandboxedEnvironmentBlock(tempWorkspace);
        if (sandboxedEnv.empty()) {
            std::wcerr << L"\033[31m[-] Fatal: Failed to create the sandbox environment block. "
                       L"Execution aborted (fail-closed).\033[0m\n";
            cleanupOnFailure();
            return 1;
        }

        if (localCfg.level != IsolationLevel::TotalLockdown) {
            if (ConvertStringSidToSidW(L"S-1-15-3-1", &pNetClientSid)) { // internetClient capability
                SID_AND_ATTRIBUTES sa = { 0 };
                sa.Sid = pNetClientSid;
                sa.Attributes = SE_GROUP_ENABLED;
                capabilities.push_back(sa);
            }
            if (ConvertStringSidToSidW(L"S-1-15-3-2", &pNetClientServerSid)) { // internetClientServer capability
                SID_AND_ATTRIBUTES sa = { 0 };
                sa.Sid = pNetClientServerSid;
                sa.Attributes = SE_GROUP_ENABLED;
                capabilities.push_back(sa);
            }
            if (ConvertStringSidToSidW(L"S-1-15-3-3", &pPrivateNetworkClientServerSid)) { // privateNetworkClientServer capability
                SID_AND_ATTRIBUTES sa = { 0 };
                sa.Sid = pPrivateNetworkClientServerSid;
                sa.Attributes = SE_GROUP_ENABLED;
                capabilities.push_back(sa);
            }
        }

        if (localCfg.verbose) {
            if (localCfg.level == IsolationLevel::TotalLockdown) {
                std::wcout << L"\033[32m[+] Network Lockdown: Zero-Capability AppContainer active (WFP socket blocking).\033[0m\n";
            } else {
                std::wcout << L"\033[32m[+] AppContainer active with internetClient capability.\033[0m\n";
            }
        }
    }

    // Validate Standard Handles
    std::vector<HANDLE> validInheritHandles;
    for (DWORD stdId : { STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE }) {
        HANDLE h = GetStdHandle(stdId);
        if (h && h != INVALID_HANDLE_VALUE) {
            SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            validInheritHandles.push_back(h);
        }
    }

    DWORD attrCount = 0;
    if (appContainerSid) attrCount++;
    if (!validInheritHandles.empty()) attrCount++;

    SIZE_T attrSize = 0;
    if (attrCount > 0) {
        InitializeProcThreadAttributeList(nullptr, attrCount, 0, &attrSize);
    }

    std::vector<BYTE> attrBuffer(attrSize);
    PPROC_THREAD_ATTRIBUTE_LIST pAttrList = attrSize ? reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(attrBuffer.data()) : nullptr;
    SECURITY_CAPABILITIES secCaps = { 0 };

    if (pAttrList) {
        // Fail-closed: if we cannot build the attribute list, the AppContainer
        // security capabilities would not be applied, so abort the launch.
        if (!InitializeProcThreadAttributeList(pAttrList, attrCount, 0, &attrSize)) {
            std::wcerr << L"\033[31m[-] Fatal: InitializeProcThreadAttributeList failed (Win32 error "
                       << GetLastError() << L"). Execution aborted (fail-closed).\033[0m\n";
            cleanupOnFailure();
            return 1;
        }

        if (!validInheritHandles.empty()) {
            if (!UpdateProcThreadAttribute(pAttrList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, validInheritHandles.data(),
                                           validInheritHandles.size() * sizeof(HANDLE), nullptr, nullptr)) {
                std::wcerr << L"\033[31m[-] Fatal: Failed to set handle-inheritance attribute (Win32 error "
                           << GetLastError() << L"). Execution aborted (fail-closed).\033[0m\n";
                DeleteProcThreadAttributeList(pAttrList);
                cleanupOnFailure();
                return 1;
            }
        }

        if (appContainerSid) {
            secCaps.AppContainerSid = appContainerSid;
            secCaps.Capabilities = capabilities.empty() ? nullptr : capabilities.data();
            secCaps.CapabilityCount = static_cast<DWORD>(capabilities.size());
            if (!UpdateProcThreadAttribute(pAttrList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &secCaps, sizeof(secCaps), nullptr, nullptr)) {
                std::wcerr << L"\033[31m[-] Fatal: Failed to set AppContainer security capabilities (Win32 error "
                           << GetLastError() << L"). Execution aborted (fail-closed).\033[0m\n";
                DeleteProcThreadAttributeList(pAttrList);
                cleanupOnFailure();
                return 1;
            }
        }
    }

    STARTUPINFOEXW siEx = { 0 };
    siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    siEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    siEx.StartupInfo.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
    siEx.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    siEx.StartupInfo.hStdError  = GetStdHandle(STD_ERROR_HANDLE);
    siEx.lpAttributeList = pAttrList;

    PROCESS_INFORMATION pi = { 0 };
    std::vector<wchar_t> cmdLine(localCfg.command.begin(), localCfg.command.end());
    cmdLine.push_back(L'\0');

    DWORD creationFlags = CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | (pAttrList ? EXTENDED_STARTUPINFO_PRESENT : 0);
    LPVOID pEnvironment = sandboxedEnv.empty() ? nullptr : sandboxedEnv.data();

    if (localCfg.verbose) {
        std::wcout << L"[*] Target Command: " << localCfg.command << L"\n";
        std::wcout << L"[*] Active Sandbox Directory: " << targetDir.wstring() << L"\n";
    }

    BOOL bCreated = CreateProcessW(
        nullptr, cmdLine.data(), nullptr, nullptr, TRUE,
        creationFlags, pEnvironment, targetDir.c_str(), &siEx.StartupInfo, &pi
    );

    if (!bCreated) {
        DWORD err = GetLastError();
        std::wcerr << L"\033[31m[-] Execution failed with Win32 Error: " << err << L"\033[0m\n";
        if (pAttrList) DeleteProcThreadAttributeList(pAttrList);
        cleanupOnFailure();
        return 1;
    }

    ScopedHandle hProc(pi.hProcess);
    ScopedHandle hThrd(pi.hThread);

    if (hJob.get() && !AssignProcessToJobObject(hJob.get(), pi.hProcess)) {
        std::wcerr << L"\033[31m[-] Failed to assign process to the sandbox job (Win32 error "
                   << GetLastError() << L"). Execution aborted (fail-closed).\033[0m\n";
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
        if (pAttrList) DeleteProcThreadAttributeList(pAttrList);
        cleanupOnFailure();
        return 1;
    }

    // Resume process execution
    if (ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
        std::wcerr << L"\033[31m[-] Failed to resume process thread (Win32 error "
                   << GetLastError() << L"). Execution aborted.\033[0m\n";
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
        if (pAttrList) DeleteProcThreadAttributeList(pAttrList);
        cleanupOnFailure();
        return 1;
    }

    // Await process termination
    WaitForSingleObject(pi.hProcess, INFINITE);

    DWORD exitCode = 0;
    if (!GetExitCodeProcess(pi.hProcess, &exitCode)) {
        exitCode = 1;
    }

    // The direct process may have spawned descendants. Terminate the job tree,
    // then drain it fully before deleting the AppContainer profile or workspace.
    if (hJob.get()) {
        TerminateJobObject(hJob.get(), exitCode);
        // After TerminateJobObject all processes are being killed; allow a
        // generous drain so we do not delete the profile/workspace out from
        // under still-exiting descendants.
        DrainJobObject(hJob.get(), 10000);
    }

    // Cleanup AppContainer profile and capabilities
    if (pNetClientSid) LocalFree(pNetClientSid);
    if (pNetClientServerSid) LocalFree(pNetClientServerSid);
    if (pPrivateNetworkClientServerSid) LocalFree(pPrivateNetworkClientServerSid);
    if (appContainerSid) {
        FreeSid(appContainerSid);
        DeleteAppContainerProfile(acProfileName.c_str());
    }
    if (pAttrList) {
        DeleteProcThreadAttributeList(pAttrList);
    }

    {
        std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
        GlobalState::activeJob = nullptr;
        GlobalState::appContainerProfileName.clear();
    }

    std::wcout << L"\n\033[36m[*] Process terminated with exit code: \033[0m" << exitCode << L"\n";

    // Post-execution output policy handling
    bool dispositionSucceeded =
        ProcessOutputDispositions(localCfg, tempWorkspace, destDir, initialSnapshot);

    // Clear the workspace global now that disposition handling is done.
    {
        std::lock_guard<std::mutex> lock(GlobalState::cleanupMutex);
        GlobalState::activeWorkspace.clear();
    }

    return dispositionSucceeded ? static_cast<int>(exitCode) : 1;
}

bool ExecutionDispatcher::ProcessOutputDispositions(
    const RunconConfig& cfg,
    const fs::path& stageDir,
    const fs::path& destDir,
    const std::map<fs::path, FileSnapshot>& initialSnapshot)
{
    if (stageDir.empty()) return true;

    std::error_code ec;
    if (!fs::exists(stageDir, ec)) {
        if (ec) {
            std::wcerr << L"\033[31m[-] Unable to inspect sandbox workspace (filesystem error "
                       << ec.value() << L").\033[0m\n";
            return false;
        }
        return true;
    }

    std::vector<fs::path> workspaceFiles;
    std::wstring enumerationError;
    if (!CollectRegularFiles(stageDir, workspaceFiles, enumerationError)) {
        std::wcerr << L"\033[31m[-] Unable to inspect sandbox outputs: "
                   << enumerationError << L".\033[0m\n";
        return false;
    }

    std::vector<fs::path> changedFiles;
    for (const fs::path& file : workspaceFiles) {
        fs::path relativePath = file.lexically_relative(stageDir);
        auto it = initialSnapshot.find(relativePath);
        if (it == initialSnapshot.end()) {
            changedFiles.push_back(relativePath);
            continue;
        }
        auto writeTime = fs::last_write_time(file, ec);
        if (ec) {
            std::wcerr << L"\033[31m[-] Unable to inspect output "
                       << file.wstring() << L" (filesystem error " << ec.value() << L").\033[0m\n";
            return false;
        }
        auto size = fs::file_size(file, ec);
        if (ec) {
            std::wcerr << L"\033[31m[-] Unable to inspect output "
                       << file.wstring() << L" (filesystem error " << ec.value() << L").\033[0m\n";
            return false;
        }
        if (writeTime != it->second.lastWrite || size != it->second.size) {
            changedFiles.push_back(relativePath);
        }
    }

    switch (cfg.level) {
    case IsolationLevel::TotalLockdown:
    case IsolationLevel::EphemeralNet: {
        std::wcout << L"\033[33m[*] Policy Action: Discarded " << changedFiles.size() << L" transient modification(s).\033[0m\n";
        SafeRemoveAll(stageDir);
        return true;
    }

    case IsolationLevel::TempWorkspace: {
        std::wcout << L"\033[32m[*] Level -4 Policy: Sandboxed output preserved in:\033[0m\n    "
                   << stageDir.wstring() << L"\n";
        return true;
    }

    case IsolationLevel::PromptCommit: {
        if (changedFiles.empty()) {
            std::wcout << L"[*] No file modifications or outputs detected.\n";
            SafeRemoveAll(stageDir);
            return true;
        }

        std::wcout << L"\n\033[93m[?] Staged Changes Summary (" << changedFiles.size() << L" file(s) modified/created):\033[0m\n";
        for (const auto& rel : changedFiles) {
            std::error_code sizeError;
            auto size = fs::file_size(stageDir / rel, sizeError);
            if (sizeError) {
                std::wcerr << L"\033[31m[-] Unable to inspect staged output "
                           << rel.wstring() << L" (filesystem error "
                           << sizeError.value() << L").\033[0m\n";
                return false;
            }
            std::wcout << L"    [+] " << rel.wstring() << L" (" << size << L" bytes)\n";
        }

        std::wcout << L"\n\033[93m[?] Commit staged modifications back to " << destDir.wstring() << L"? [y/N]: \033[0m";
        std::wstring choice;
        std::wcin >> choice;

        if (choice != L"y" && choice != L"Y") {
            std::wcout << L"\033[31m[-] Discarding all sandboxed modifications.\033[0m\n";
            SafeRemoveAll(stageDir);
            return true;
        }

        std::error_code canonicalError;
        fs::path canonDest = fs::weakly_canonical(destDir, canonicalError);
        if (canonicalError) {
            std::wcerr << L"\033[31m[-] Unable to canonicalize commit destination (filesystem error "
                       << canonicalError.value() << L"). Staged outputs remain at "
                       << stageDir.wstring() << L".\033[0m\n";
            return false;
        }

        size_t committed = 0;
        size_t failed = 0;
        for (const fs::path& rel : changedFiles) {
            bool invalidRelativePath = rel.empty() || rel.is_absolute() ||
                                       rel.has_root_name() || rel.has_root_directory();
            for (const fs::path& component : rel) {
                if (component == L".." || component == L".") {
                    invalidRelativePath = true;
                    break;
                }
            }
            if (invalidRelativePath) {
                std::wcerr << L"\033[31m[-] Rejecting invalid staged path: "
                           << rel.wstring() << L"\033[0m\n";
                failed++;
                continue;
            }

            fs::path source = stageDir / rel;
            fs::path target = canonDest / rel;
            std::error_code parentError;
            fs::path canonicalParent = fs::weakly_canonical(target.parent_path(), parentError);
            if (parentError || !IsPathWithin(canonDest, canonicalParent)) {
                std::wcerr << L"\033[31m[-] Rejecting destination outside output directory: "
                           << rel.wstring() << L"\033[0m\n";
                failed++;
                continue;
            }

            std::vector<ScopedHandle> directoryLocks;
            std::wstring copyError;
            if (!LockDestinationParent(canonDest, target.parent_path(), directoryLocks, copyError)) {
                std::wcerr << L"\033[31m[-] Unable to validate destination for "
                           << rel.wstring() << L": " << copyError << L"\033[0m\n";
                failed++;
                continue;
            }

            DWORD targetAttributes = GetFileAttributesW(target.c_str());
            if (targetAttributes != INVALID_FILE_ATTRIBUTES &&
                (targetAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
                std::wcerr << L"\033[31m[-] Refusing to overwrite a directory or reparse point: "
                           << target.wstring() << L"\033[0m\n";
                failed++;
                continue;
            }
            if (!CopyRegularFileAtomically(source, target, copyError)) {
                std::wcerr << L"\033[31m[-] Failed to commit " << rel.wstring()
                           << L": " << copyError << L"\033[0m\n";
                failed++;
                continue;
            }
            committed++;
        }

        if (failed != 0) {
            std::wcerr << L"\033[31m[-] Commit incomplete: " << committed
                       << L" file(s) committed, " << failed
                       << L" failed. Staged outputs remain at "
                       << stageDir.wstring() << L".\033[0m\n";
            return false;
        }
        std::wcout << L"\033[32m[+] Successfully committed " << committed
                   << L" staged file(s).\033[0m\n";
        SafeRemoveAll(stageDir);
        return true;
    }

    default:
        return true;
    }
}
