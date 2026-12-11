#pragma once

#include "rpm.hpp"

enum class WalAction : uint32_t { FileCreated = 1, FileReplaced = 2, FileDeleted = 3, DirectoryCreated = 4 };

class PersistentWalJournal {
private:
    fs::path journalDir;
    fs::path activeWalFile;
    fs::path stagingDir;
    std::vector<std::pair<WalAction, std::pair<fs::path, fs::path>>> loggedActions;
    bool ready = false;

    bool appendRecord(WalAction action, const fs::path& target, const fs::path& backup = {});
    bool backupExisting(const fs::path& target, fs::path& backup);
    bool restoreActions();

public:
    PersistentWalJournal(const fs::path& root = "");

    ~PersistentWalJournal();

    static void recoverInterruptedTransactions(const fs::path& root = "");

    bool safeWrite(const fs::path& dest, const std::vector<char>& data, uint32_t posixMode, std::string* outSha256 = nullptr);

    bool safeDelete(const fs::path& dest);
    bool ensureDirectory(const fs::path& dir);
    bool rollback();

    bool commit();
    bool isReady() const { return ready; }
};
