#include "../archive_extraction_engine.hpp"
#include "../persistent_wal_journal.hpp"
#include "../rpm_database.hpp"

namespace {
int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string readText(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string hexPath(const fs::path& path) {
    static const char digits[] = "0123456789abcdef";
    std::string encoded;
    for (unsigned char byte : path.u8string()) {
        encoded.push_back(digits[byte >> 4]);
        encoded.push_back(digits[byte & 0x0f]);
    }
    return encoded;
}

void testUnsafePaths(const fs::path& root) {
    fs::path target;
    check(ArchiveExtractionEngine::sanitizePath(root, "./usr/bin/tool", target),
          "safe relative archive path is accepted");
    check(target.string().find(root.string()) == 0, "safe path resolves under selected root");
    check(!ArchiveExtractionEngine::sanitizePath(root, "C:\\Windows\\system.ini", target),
          "drive-absolute archive path is rejected");
    check(!ArchiveExtractionEngine::sanitizePath(root, "\\\\server\\share\\file", target),
          "UNC archive path is rejected");
    check(!ArchiveExtractionEngine::sanitizePath(root, "/etc/passwd", target),
          "rooted archive path is rejected");
    check(!ArchiveExtractionEngine::sanitizePath(root, "usr\\..\\outside", target),
          "traversal component is rejected");
    check(!ArchiveExtractionEngine::sanitizePath(root, "usr/../../outside", target),
          "repeated traversal components are rejected");

    std::error_code ec;
    fs::create_directories(root, ec);
    fs::path outside = root.parent_path() / "outside";
    fs::create_directories(outside, ec);
    bool linkCreated = CreateSymbolicLinkW((root / "linked").c_str(), outside.c_str(),
                                           SYMBOLIC_LINK_FLAG_DIRECTORY |
                                           SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != FALSE;
    if (!linkCreated) {
        ec.clear();
        fs::create_directory_symlink(outside, root / "linked", ec);
        linkCreated = !ec;
    }
    if (linkCreated) {
        check(!ArchiveExtractionEngine::sanitizePath(root, "linked\\escape", target),
              "resolved symlink path outside root is rejected");
    }
}

void testRollback(const fs::path& root) {
    fs::create_directories(root);
    fs::path existing = root / "existing.txt";
    fs::path deleted = root / "deleted.txt";
    {
        std::ofstream(existing) << "before";
        std::ofstream(deleted) << "restore";
    }
    PersistentWalJournal journal(root);
    check(journal.isReady(), "journal initializes under custom root");
    check(journal.safeWrite(existing, std::vector<char>{'a', 'f', 't', 'e', 'r'}, 0644),
          "journaled replacement succeeds");
    check(journal.safeDelete(deleted), "journaled deletion succeeds");
    check(journal.ensureDirectory(root / "created" / "nested"), "journaled directories are created");
    check(journal.rollback(), "transaction rollback succeeds");
    check(readText(existing) == "before", "rollback restores replaced file");
    check(readText(deleted) == "restore", "rollback restores deleted file");
    check(!fs::exists(root / "created"), "rollback removes newly created directories");
}

void testCustomRootRecovery(const fs::path& root) {
    fs::path target = root / "recover.txt";
    fs::path journalDir = root / "ProgramData" / "RPM" / "journal";
    fs::path staging = journalDir / "tx_0";
    fs::path backup = staging / "bak_0";
    fs::create_directories(staging);
    std::ofstream(target) << "after";
    std::ofstream(backup) << "before";
    std::ofstream(journalDir / "tx_0.wal", std::ios::binary)
        << "V2|REPLACE|" << hexPath(target) << "|" << hexPath(backup) << "\n";
    PersistentWalJournal::recoverInterruptedTransactions(root);
    check(readText(target) == "before", "custom-root recovery restores the target");
    check(!fs::exists(journalDir / "tx_0.wal"), "successful recovery removes its journal");

    fs::path committedTarget = root / "committed.txt";
    fs::path committedBackup = staging / "bak_1";
    std::ofstream(committedTarget) << "committed";
    std::ofstream(committedBackup) << "old";
    std::ofstream(journalDir / "tx_1.wal", std::ios::binary)
        << "V2|REPLACE|" << hexPath(committedTarget) << "|" << hexPath(committedBackup) << "\nCOMMIT\n";
    PersistentWalJournal::recoverInterruptedTransactions(root);
    check(readText(committedTarget) == "committed", "recovery preserves a committed transaction");
}

void testDatabasePersistence(const fs::path& root) {
    fs::create_directories(root);
    RpmMetadata metadata;
    metadata.name = "test-package";
    metadata.version = "1";
    metadata.release = "1";

    RpmDatabase database(root);
    {
        PersistentWalJournal journal(root);
        check(journal.isReady(), "database transaction journal initializes");
        check(database.add(metadata, &journal), "database save through journal succeeds");
        check(journal.rollback(), "database-only transaction rolls back");
    }
    RpmDatabase afterRollback(root);
    afterRollback.load();
    check(afterRollback.all().empty(), "database rollback removes an uncommitted manifest");

    RpmDatabase committed(root);
    {
        PersistentWalJournal journal(root);
        check(committed.add(metadata, &journal), "database save in committed transaction succeeds");
        check(journal.commit(), "database transaction commit succeeds");
    }
    RpmDatabase persisted(root);
    persisted.load();
    check(persisted.isInstalled("test-package"), "committed database manifest is readable");

    fs::path blockedRoot = root / "blocked";
    fs::create_directories(blockedRoot / "ProgramData" / "RPM");
    fs::create_directory(blockedRoot / "ProgramData" / "RPM" / "rpmdb.json");
    RpmDatabase blocked(blockedRoot);
    check(!blocked.add(metadata), "database write/replace failure is reported");
    check(blocked.all().empty(), "failed database save does not alter in-memory state");
}
}

int main() {
    fs::path testRoot = fs::current_path() / ".rpm_test_data";
    std::error_code ec;
    fs::remove_all(testRoot, ec);
    fs::create_directories(testRoot, ec);
    testUnsafePaths(testRoot / "unsafe");
    testRollback(testRoot / "rollback");
    testCustomRootRecovery(testRoot / "custom");
    testDatabasePersistence(testRoot / "database");
    fs::remove_all(testRoot, ec);
    if (failures != 0) return 1;
    std::cout << "All RPM tests passed.\n";
    return 0;
}
