#include "cng_crypto_engine.hpp"
#include "persistent_wal_journal.hpp"
#include "security_engine.hpp"

namespace {
fs::path journalDirectoryFor(const fs::path& root) {
    if (!root.empty() && root != "C:\\" && root != "C:/") {
        return root / "ProgramData" / "RPM" / "journal";
    }

    char path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_COMMON_APPDATA, NULL, 0, path))) {
        return fs::path(path) / "RPM" / "journal";
    }
    return "C:\\ProgramData\\RPM\\journal";
}

std::string encodePath(const fs::path& path) {
    static const char digits[] = "0123456789abcdef";
    std::string bytes = path.u8string();
    std::string encoded;
    encoded.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        encoded.push_back(digits[byte >> 4]);
        encoded.push_back(digits[byte & 0x0f]);
    }
    return encoded;
}

bool decodePath(const std::string& encoded, fs::path& path) {
    if (encoded.size() % 2 != 0) return false;
    std::string bytes;
    bytes.reserve(encoded.size() / 2);
    auto value = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < encoded.size(); i += 2) {
        int hi = value(encoded[i]);
        int lo = value(encoded[i + 1]);
        if (hi < 0 || lo < 0) return false;
        bytes.push_back(static_cast<char>((hi << 4) | lo));
    }
    path = fs::u8path(bytes);
    return true;
}

const char* actionName(WalAction action) {
    switch (action) {
        case WalAction::FileCreated: return "CREATE";
        case WalAction::FileReplaced: return "REPLACE";
        case WalAction::FileDeleted: return "DELETE";
        case WalAction::DirectoryCreated: return "MKDIR";
    }
    return "";
}

bool flushFile(const fs::path& path) {
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) return false;
    bool ok = FlushFileBuffers(handle) != FALSE;
    CloseHandle(handle);
    return ok;
}

bool appendDurable(const fs::path& path, const std::string& line) {
    HANDLE handle = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(handle, line.data(), static_cast<DWORD>(line.size()), &written, NULL) != FALSE &&
              written == line.size() && FlushFileBuffers(handle) != FALSE;
    CloseHandle(handle);
    return ok;
}

bool restoreWalRecord(const std::string& line, const fs::path& walPath) {
    if (line.empty() || line == "COMMIT") return true;
    WalAction action;
    fs::path target, backup;
    if (line.rfind("V2|", 0) == 0) {
        size_t first = line.find('|', 3);
        size_t second = first == std::string::npos ? first : line.find('|', first + 1);
        if (first == std::string::npos || second == std::string::npos) return false;
        std::string name = line.substr(3, first - 3);
        if (name == "CREATE") action = WalAction::FileCreated;
        else if (name == "REPLACE") action = WalAction::FileReplaced;
        else if (name == "DELETE") action = WalAction::FileDeleted;
        else if (name == "MKDIR") action = WalAction::DirectoryCreated;
        else return false;
        if (!decodePath(line.substr(first + 1, second - first - 1), target)) return false;
        if (!decodePath(line.substr(second + 1), backup)) return false;
    } else {
        size_t sep = line.find(':');
        if (sep == std::string::npos) return false;
        std::string name = line.substr(0, sep);
        std::string payload = line.substr(sep + 1);
        if (name == "CREATE") {
            action = WalAction::FileCreated;
            target = fs::u8path(payload);
        } else if (name == "REPLACE") {
            size_t bar = payload.find('|');
            if (bar == std::string::npos) return false;
            action = WalAction::FileReplaced;
            target = fs::u8path(payload.substr(0, bar));
            backup = fs::u8path(payload.substr(bar + 1));
        } else {
            return false;
        }
    }

    std::error_code ec;
    if (action == WalAction::FileCreated) {
        fs::remove(target, ec);
        return !ec;
    }
    if (action == WalAction::DirectoryCreated) {
        fs::remove(target, ec);
        return !ec;
    }
    if (!fs::exists(backup, ec) || ec) return false;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) return false;
    }
    return fs::copy_file(backup, target, fs::copy_options::overwrite_existing, ec) && !ec;
}
}

PersistentWalJournal::PersistentWalJournal(const fs::path& root) {
    journalDir = journalDirectoryFor(root);
    std::error_code ec;
    fs::create_directories(journalDir, ec);
    if (ec) return;
    const std::string transaction = "tx_" + std::to_string(GetCurrentProcessId());
    stagingDir = journalDir / transaction;
    activeWalFile = journalDir / (transaction + ".wal");
    fs::create_directories(stagingDir, ec);
    if (ec) return;
    HANDLE wal = CreateFileW(activeWalFile.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, NULL, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    if (wal == INVALID_HANDLE_VALUE) return;
    ready = FlushFileBuffers(wal) != FALSE;
    CloseHandle(wal);
}

PersistentWalJournal::~PersistentWalJournal() {
    if (ready) rollback();
}

bool PersistentWalJournal::appendRecord(WalAction action, const fs::path& target, const fs::path& backup) {
    if (!ready) return false;
    std::string line = "V2|" + std::string(actionName(action)) + "|" + encodePath(target) + "|" +
                       encodePath(backup) + "\n";
    return appendDurable(activeWalFile, line);
}

bool PersistentWalJournal::backupExisting(const fs::path& target, fs::path& backup) {
    std::error_code ec;
    backup = stagingDir / ("bak_" + std::to_string(loggedActions.size()));
    if (!fs::copy_file(target, backup, fs::copy_options::none, ec) || ec) return false;
    if (!flushFile(backup)) {
        fs::remove(backup, ec);
        return false;
    }
    return true;
}

void PersistentWalJournal::recoverInterruptedTransactions(const fs::path& root) {
    fs::path journalDir = journalDirectoryFor(root);
    std::error_code ec;
    if (!fs::exists(journalDir, ec) || ec) return;

    for (const auto& entry : fs::directory_iterator(journalDir, ec)) {
        if (ec) return;
        if (entry.path().extension() != ".wal") continue;
        std::string fname = entry.path().stem().string();
        if (fname.rfind("tx_", 0) == 0) {
            try {
                DWORD pid = std::stoul(fname.substr(3));
                if (pid > 0) {
                    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                    if (process != NULL) {
                        DWORD exitCode = 0;
                        if (GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE) {
                            CloseHandle(process);
                            continue;
                        }
                        CloseHandle(process);
                    } else if (GetLastError() != ERROR_INVALID_PARAMETER) {
                        continue;
                    }
                }
            } catch (...) {}
        }

        std::ifstream wal(entry.path(), std::ios::binary);
        if (!wal.is_open()) continue;
        std::string contents((std::istreambuf_iterator<char>(wal)), std::istreambuf_iterator<char>());
        bool readError = wal.bad();
        wal.close();
        if (readError) continue;

        std::vector<std::string> records;
        size_t start = 0;
        while (true) {
            size_t newline = contents.find('\n', start);
            if (newline == std::string::npos) break;
            std::string line = contents.substr(start, newline - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) records.push_back(std::move(line));
            start = newline + 1;
        }

        bool committed = std::find(records.begin(), records.end(), "COMMIT") != records.end();
        bool recovered = true;
        if (!committed) {
            for (auto it = records.rbegin(); it != records.rend(); ++it) {
                if (*it == "COMMIT") continue;
                if (!restoreWalRecord(*it, entry.path())) {
                    recovered = false;
                    break;
                }
            }
        }
        if (!recovered) {
            std::cerr << "rpm: recovery incomplete for " << entry.path().string()
                      << "; journal retained for the next run.\n";
            continue;
        }
        fs::path staging = journalDir / entry.path().stem();
        fs::remove(entry.path(), ec);
        if (!ec) fs::remove_all(staging, ec);
    }
}

bool PersistentWalJournal::ensureDirectory(const fs::path& dir) {
    if (!ready || dir.empty()) return ready;
    std::error_code ec;
    if (fs::exists(dir, ec)) return !ec && fs::is_directory(dir, ec) && !ec;
    fs::path parent = dir.parent_path();
    if (!parent.empty() && parent != dir && !ensureDirectory(parent)) return false;
    if (!appendRecord(WalAction::DirectoryCreated, dir)) return false;
    if (!fs::create_directory(dir, ec) || ec) return false;
    loggedActions.push_back({WalAction::DirectoryCreated, {dir, {}}});
    return true;
}

bool PersistentWalJournal::safeWrite(const fs::path& dest, const std::vector<char>& data, uint32_t posixMode,
                                     std::string* outSha256) {
    if (!ready || dest.empty()) return false;
    if (dest.has_parent_path() && !ensureDirectory(dest.parent_path())) return false;

    std::error_code ec;
    bool existed = fs::exists(dest, ec);
    if (ec) return false;
    fs::path backup;
    WalAction action = existed ? WalAction::FileReplaced : WalAction::FileCreated;
    if (existed && !backupExisting(dest, backup)) return false;
    if (!appendRecord(action, dest, backup)) {
        if (existed) fs::remove(backup, ec);
        return false;
    }
    loggedActions.push_back({action, {dest, backup}});

    fs::path temporary = dest;
    temporary += L".rpm-tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(loggedActions.size());
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    size_t offset = 0;
    bool ok = true;
    while (offset < data.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - offset, MAXDWORD));
        DWORD written = 0;
        if (!WriteFile(file, data.data() + offset, chunk, &written, NULL) || written != chunk) {
            ok = false;
            break;
        }
        offset += written;
    }
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (!ok || !MoveFileExW(temporary.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fs::remove(temporary, ec);
        return false;
    }
    SecurityEngine::applyPosixPermissions(dest, posixMode);
    if (outSha256) *outSha256 = CngCryptoEngine::calculateFileSha256(dest);
    return true;
}

bool PersistentWalJournal::safeDelete(const fs::path& dest) {
    if (!ready || dest.empty()) return false;
    std::error_code ec;
    bool exists = fs::exists(dest, ec);
    if (ec || !exists) return !ec;
    fs::path backup;
    if (!backupExisting(dest, backup)) return false;
    if (!appendRecord(WalAction::FileDeleted, dest, backup)) {
        fs::remove(backup, ec);
        return false;
    }
    loggedActions.push_back({WalAction::FileDeleted, {dest, backup}});
    return fs::remove(dest, ec) && !ec;
}

bool PersistentWalJournal::restoreActions() {
    bool restored = true;
    for (auto it = loggedActions.rbegin(); it != loggedActions.rend(); ++it) {
        std::error_code ec;
        WalAction action = it->first;
        const fs::path& target = it->second.first;
        const fs::path& backup = it->second.second;
        if (action == WalAction::FileCreated || action == WalAction::DirectoryCreated) {
            fs::remove(target, ec);
            if (ec) restored = false;
        } else {
            if (!fs::exists(backup, ec) || ec ||
                !fs::copy_file(backup, target, fs::copy_options::overwrite_existing, ec) || ec) {
                restored = false;
            }
        }
    }
    return restored;
}

bool PersistentWalJournal::rollback() {
    if (!ready) return false;
    if (!restoreActions()) return false;
    std::error_code ec;
    fs::remove(activeWalFile, ec);
    if (ec) return false;
    fs::remove_all(stagingDir, ec);
    if (ec) return false;
    loggedActions.clear();
    ready = false;
    return true;
}

bool PersistentWalJournal::commit() {
    if (!ready) return false;
    if (!appendDurable(activeWalFile, "COMMIT\n")) {
        ready = false;
        return false;
    }
    ready = false;
    std::error_code ec;
    fs::remove(activeWalFile, ec);
    if (ec) return true;
    fs::remove_all(stagingDir, ec);
    loggedActions.clear();
    return true;
}
