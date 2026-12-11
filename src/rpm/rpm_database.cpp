#include "base64_codec.hpp"
#include "dependency.hpp"
#include "file_record.hpp"
#include "persistent_wal_journal.hpp"
#include "rpm_database.hpp"
#include "rpm_metadata.hpp"

RpmDatabase::RpmDatabase(const fs::path& root ) {
        if (!root.empty() && root != "C:\\" && root != "C:/") {
            dbDir = root / "ProgramData" / "RPM";
        } else {
            char path[MAX_PATH];
            if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_COMMON_APPDATA, NULL, 0, path))) {
                dbDir = fs::path(path) / "RPM";
            } else {
                dbDir = "C:\\ProgramData\\RPM";
            }
        }
        std::error_code ec;
        fs::create_directories(dbDir, ec);
        manifestPath = dbDir / "rpmdb.json";
        lockPath = dbDir / ".rpmdb.lock";
    }

bool RpmDatabase::lock() {
        std::error_code ec;
        fs::create_directories(dbDir, ec);
        hLock = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hLock == INVALID_HANDLE_VALUE) return false;
        OVERLAPPED ov{};
        if (!LockFileEx(hLock, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov)) {
            CloseHandle(hLock);
            hLock = INVALID_HANDLE_VALUE;
            return false;
        }
        return true;
    }

void RpmDatabase::unlock() {
        if (hLock != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            UnlockFileEx(hLock, 0, MAXDWORD, MAXDWORD, &ov);
            CloseHandle(hLock);
            hLock = INVALID_HANDLE_VALUE;
        }
    }

void RpmDatabase::load() {
        packages.clear();
        std::error_code ec;
        if (!fs::exists(manifestPath, ec)) return;

        std::ifstream file(manifestPath);
        if (!file.is_open()) return;

        std::string line;
        RpmMetadata curr;
        bool inPkg = false;

        while (std::getline(file, line)) {
            if (line.empty()) continue;
            if (line == "PKG_START") {
                curr = RpmMetadata();
                inPkg = true;
            } else if (line == "PKG_END") {
                if (inPkg && !curr.name.empty()) packages[curr.name] = curr;
                inPkg = false;
            } else if (inPkg) {
                auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                std::string k = line.substr(0, eq);
                std::string v = line.substr(eq + 1);

                if (k == "name") curr.name = v;
                else if (k == "version") curr.version = v;
                else if (k == "release") curr.release = v;
                else if (k == "epoch") curr.epoch = v;
                else if (k == "arch") curr.arch = v;
                else if (k == "summary") curr.summary = base64Decode(v);
                else if (k == "description") curr.description = base64Decode(v);
                else if (k == "vendor") curr.vendor = base64Decode(v);
                else if (k == "license") curr.license = v;
                else if (k == "group") curr.group = v;
                else if (k == "url") curr.url = v;
                else if (k == "os") curr.os = v;
                else if (k == "prein") curr.preInScript = base64Decode(v);
                else if (k == "postin") curr.postInScript = base64Decode(v);
                else if (k == "preun") curr.preUnScript = base64Decode(v);
                else if (k == "postun") curr.postUnScript = base64Decode(v);
                else if (k == "size") {
                    try { curr.size = static_cast<uint32_t>(std::stoul(v)); } catch (...) {}
                } else if (k == "buildtime") {
                    try { curr.buildTime = static_cast<uint32_t>(std::stoul(v)); } catch (...) {}
                } else if (k == "file") {
                    auto c1 = v.find('|');
                    if (c1 != std::string::npos) {
                        auto c2 = v.find('|', c1 + 1);
                        if (c2 != std::string::npos) {
                            auto c3 = v.find('|', c2 + 1);
                            FileRecord fr;
                            fr.path = v.substr(0, c1);
                            fr.sha256 = v.substr(c1 + 1, c2 - c1 - 1);
                            try {
                                if (c3 != std::string::npos) {
                                    fr.size = static_cast<uint32_t>(std::stoul(v.substr(c2 + 1, c3 - c2 - 1)));
                                    fr.mode = static_cast<uint32_t>(std::stoul(v.substr(c3 + 1)));
                                } else {
                                    fr.size = static_cast<uint32_t>(std::stoul(v.substr(c2 + 1)));
                                    fr.mode = 0644;
                                }
                            } catch (...) {}
                            curr.files.push_back(fr);
                        }
                    }
                } else if (k == "require") {
                    auto c1 = v.find('|');
                    if (c1 != std::string::npos) {
                        auto c2 = v.find('|', c1 + 1);
                        if (c2 != std::string::npos) {
                            Dependency dep;
                            dep.name = v.substr(0, c1);
                            dep.version = v.substr(c1 + 1, c2 - c1 - 1);
                            try { dep.flags = static_cast<uint32_t>(std::stoul(v.substr(c2 + 1))); } catch (...) {}
                            curr.requirements.push_back(dep);
                        }
                    }
                } else if (k == "provide") {
                    auto c1 = v.find('|');
                    if (c1 != std::string::npos) {
                        auto c2 = v.find('|', c1 + 1);
                        if (c2 != std::string::npos) {
                            Dependency dep;
                            dep.name = v.substr(0, c1);
                            dep.version = v.substr(c1 + 1, c2 - c1 - 1);
                            try { dep.flags = static_cast<uint32_t>(std::stoul(v.substr(c2 + 1))); } catch (...) {}
                            curr.provides.push_back(dep);
                        }
                    }
                }
            }
        }
    }

bool RpmDatabase::save(PersistentWalJournal* journal) {
        std::ostringstream content;
        for (const auto& [name, pkg] : packages) {
            content << "PKG_START\n";
            content << "name=" << pkg.name << "\n";
            content << "version=" << pkg.version << "\n";
            content << "release=" << pkg.release << "\n";
            content << "epoch=" << pkg.epoch << "\n";
            content << "arch=" << pkg.arch << "\n";
            content << "summary=" << base64Encode(pkg.summary) << "\n";
            content << "description=" << base64Encode(pkg.description) << "\n";
            content << "vendor=" << base64Encode(pkg.vendor) << "\n";
            content << "license=" << pkg.license << "\n";
            content << "group=" << pkg.group << "\n";
            content << "url=" << pkg.url << "\n";
            content << "os=" << pkg.os << "\n";
            content << "prein=" << base64Encode(pkg.preInScript) << "\n";
            content << "postin=" << base64Encode(pkg.postInScript) << "\n";
            content << "preun=" << base64Encode(pkg.preUnScript) << "\n";
            content << "postun=" << base64Encode(pkg.postUnScript) << "\n";
            content << "size=" << pkg.size << "\n";
            content << "buildtime=" << pkg.buildTime << "\n";

            for (const auto& f : pkg.files) {
                content << "file=" << f.path << "|" << f.sha256 << "|" << f.size << "|" << f.mode << "\n";
            }
            for (const auto& req : pkg.requirements) {
                content << "require=" << req.name << "|" << req.version << "|" << req.flags << "\n";
            }
            for (const auto& prov : pkg.provides) {
                content << "provide=" << prov.name << "|" << prov.version << "|" << prov.flags << "\n";
            }
            content << "PKG_END\n";
        }
        if (!content.good()) return false;
        std::string serialized = content.str();
        std::vector<char> data(serialized.begin(), serialized.end());
        if (journal) {
            return journal->safeWrite(manifestPath, data, 0644);
        }

        std::error_code ec;
        fs::create_directories(dbDir, ec);
        if (ec) return false;
        fs::path tmp = manifestPath;
        tmp += L".tmp-" + std::to_wstring(GetCurrentProcessId());
        HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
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
        if (!ok || !MoveFileExW(tmp.c_str(), manifestPath.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmp.c_str());
            return false;
        }
        return true;
    }

bool RpmDatabase::isInstalled(const std::string& name) { return find(name) != nullptr; }

RpmMetadata* RpmDatabase::find(const std::string& name) {
        auto it = packages.find(name);
        if (it != packages.end()) return &it->second;

        for (auto& [pkgName, pkgMeta] : packages) {
            std::string nvr = pkgMeta.name + "-" + pkgMeta.version + "-" + pkgMeta.release;
            std::string nvra = nvr + "." + pkgMeta.arch;
            std::string nv = pkgMeta.name + "-" + pkgMeta.version;
            if (name == nvra || name == nvr || name == nv) {
                return &pkgMeta;
            }
        }
        return nullptr;
    }

const std::map<std::string, RpmMetadata>& RpmDatabase::all() const { return packages; }

bool RpmDatabase::add(const RpmMetadata& pkg, PersistentWalJournal* journal) {
        auto previous = packages.find(pkg.name);
        bool hadPrevious = previous != packages.end();
        RpmMetadata old;
        if (hadPrevious) old = previous->second;
        packages[pkg.name] = pkg;
        if (save(journal)) return true;
        if (hadPrevious) packages[pkg.name] = std::move(old);
        else packages.erase(pkg.name);
        return false;
    }

bool RpmDatabase::erase(const std::string& name, PersistentWalJournal* journal) {
        RpmMetadata* found = find(name);
        if (found) {
            std::string actualName = found->name;
            auto it = packages.find(actualName);
            if (it == packages.end()) return false;
            RpmMetadata old = it->second;
            packages.erase(it);
            if (save(journal)) return true;
            packages[actualName] = std::move(old);
        }
        return false;
    }
