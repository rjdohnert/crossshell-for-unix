#pragma once

#include "rpm_metadata.hpp"
#include "rpm.hpp"

class PersistentWalJournal;

class RpmDatabase {
private:
    fs::path dbDir;
    fs::path manifestPath;
    fs::path lockPath;
    HANDLE hLock = INVALID_HANDLE_VALUE;
    std::map<std::string, RpmMetadata> packages;

public:
    RpmDatabase(const fs::path& root = "");

    bool lock();

    void unlock();

    void load();

    bool save(PersistentWalJournal* journal = nullptr);

    bool isInstalled(const std::string& name);
    RpmMetadata* find(const std::string& name);
    const std::map<std::string, RpmMetadata>& all() const;
    bool add(const RpmMetadata& pkg, PersistentWalJournal* journal = nullptr);
    bool erase(const std::string& name, PersistentWalJournal* journal = nullptr);
};
