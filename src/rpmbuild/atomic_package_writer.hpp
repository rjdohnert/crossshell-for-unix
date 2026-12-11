#pragma once

#include "rpmbuild.hpp"
#include <atomic>

class AtomicPackageWriter {
public:
    AtomicPackageWriter() = default;
    AtomicPackageWriter(const AtomicPackageWriter&) = delete;
    AtomicPackageWriter& operator=(const AtomicPackageWriter&) = delete;

    ~AtomicPackageWriter() {
        if (stream.is_open()) stream.close();
        if (!published_ && !temporaryPath_.empty()) {
            std::error_code ec;
            fs::remove(temporaryPath_, ec);
        }
    }

    bool open(const fs::path& finalPath, std::string& error) {
        finalPath_ = finalPath;
        static std::atomic<uint64_t> sequence{0};
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            temporaryPath_ = finalPath_;
            temporaryPath_ += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
                               std::to_wstring(sequence.fetch_add(1));
            HANDLE handle = CreateFileW(temporaryPath_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                DWORD code = GetLastError();
                if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
                error = "cannot create temporary package file: " + temporaryPath_.string() +
                        " (Windows error " + std::to_string(code) + ")";
                temporaryPath_.clear();
                return false;
            }
            if (!CloseHandle(handle)) {
                DWORD code = GetLastError();
                std::error_code ec;
                fs::remove(temporaryPath_, ec);
                error = "cannot close temporary package file: " + temporaryPath_.string() +
                        " (Windows error " + std::to_string(code) + ")";
                temporaryPath_.clear();
                return false;
            }
            stream.open(temporaryPath_, std::ios::binary | std::ios::out | std::ios::trunc);
            if (!stream.is_open()) {
                error = "cannot open temporary package file for writing: " + temporaryPath_.string();
                std::error_code ec;
                fs::remove(temporaryPath_, ec);
                temporaryPath_.clear();
                return false;
            }
            error.clear();
            return true;
        }
        error = "cannot allocate a unique temporary package file beside " + finalPath_.string();
        temporaryPath_.clear();
        return false;
    }

    bool publish(std::string& error) {
        stream.flush();
        if (!stream) {
            error = "failed flushing temporary package file: " + temporaryPath_.string();
            stream.close();
            return false;
        }
        stream.close();
        if (stream.fail()) {
            error = "failed closing temporary package file: " + temporaryPath_.string();
            return false;
        }
        if (!MoveFileExW(temporaryPath_.c_str(), finalPath_.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            error = "failed publishing package " + finalPath_.string() +
                    " (Windows error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        published_ = true;
        error.clear();
        return true;
    }

    std::ofstream& output() { return stream; }

private:
    fs::path finalPath_;
    fs::path temporaryPath_;
    std::ofstream stream;
    bool published_ = false;
};
