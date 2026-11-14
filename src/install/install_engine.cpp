#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "install_engine.hpp"

#include "install_matcher.hpp"
#include "install_reporter.hpp"

#include <Windows.h>

#include <algorithm>
#include <climits>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <queue>
#include <system_error>
#include <thread>
#include <utility>

namespace fs = std::filesystem;

namespace {

bool PathComponentsEqual(const fs::path& left, const fs::path& right) {
    const std::wstring leftText = left.native();
    const std::wstring rightText = right.native();
    return leftText.size() <= static_cast<size_t>(INT_MAX) &&
           rightText.size() <= static_cast<size_t>(INT_MAX) &&
           CompareStringOrdinal(leftText.c_str(), static_cast<int>(leftText.size()),
                                rightText.c_str(), static_cast<int>(rightText.size()), TRUE) == CSTR_EQUAL;
}

bool IsSameOrAncestor(const fs::path& possibleParent, const fs::path& possibleChild) {
    auto parent = possibleParent.begin();
    auto child = possibleChild.begin();
    for (; parent != possibleParent.end(); ++parent, ++child) {
        if (child == possibleChild.end() || !PathComponentsEqual(*parent, *child)) return false;
    }
    return true;
}

bool ValidateNonOverlappingTrees(const fs::path& source, const fs::path& destination,
                                 fs::path& canonicalSource, fs::path& canonicalDestination,
                                 std::string& error) {
    std::error_code ec;
    canonicalSource = fs::weakly_canonical(source, ec);
    if (ec) {
        error = "cannot resolve source path: " + ec.message();
        return false;
    }
    canonicalDestination = fs::weakly_canonical(destination, ec);
    if (ec) {
        error = "cannot resolve destination path: " + ec.message();
        return false;
    }
    if (IsSameOrAncestor(canonicalSource, canonicalDestination) ||
        IsSameOrAncestor(canonicalDestination, canonicalSource)) {
        error = "source and destination directories cannot be the same or nested within one another";
        return false;
    }
    return true;
}

std::string PathText(const fs::path& path) {
    return path.u8string();
}

std::string ActionLabel(InstallFileAction action) {
    switch (action) {
    case InstallFileAction::CopyNew: return "New File";
    case InstallFileAction::CopyNewer: return "Newer";
    case InstallFileAction::CopyOlder: return "Older";
    case InstallFileAction::CopyChanged: return "Changed";
    case InstallFileAction::SkipSame: return "Same";
    }
    return "Copy";
}

}

class InstallEngineImpl {
public:
    explicit InstallEngineImpl(InstallOptions options)
        : options_(std::move(options)) {
        if (options_.mirror) {
            options_.allSubdirs = true;
            options_.purge = true;
        }
    }

    int Execute() {
        InstallReporter reporter;
        InstallStats stats;
        reporter.PrintHeader(options_);
        const auto started = std::chrono::steady_clock::now();

        const fs::path source(options_.source);
        const fs::path destination(options_.destination);
        std::error_code ec;
        const bool sourceExists = fs::exists(source, ec);
        if (ec || !sourceExists || !fs::is_directory(source, ec) || ec) {
            reporter.LogError("source directory is not accessible: " + options_.source +
                              (ec ? " (" + ec.message() + ")" : ""));
            return 16;
        }

        fs::path canonicalSource;
        fs::path canonicalDestination;
        std::string pathError;
        if (!ValidateNonOverlappingTrees(source, destination, canonicalSource, canonicalDestination, pathError)) {
            reporter.LogError(pathError);
            return 16;
        }

        if (!options_.dryRun) {
            const bool destinationExists = fs::exists(destination, ec);
            if (ec) {
                reporter.LogError("cannot inspect destination: " + ec.message());
                return 16;
            }
            if (!destinationExists) {
                fs::create_directories(destination, ec);
                if (ec) {
                    reporter.LogError("cannot create destination directory: " + ec.message());
                    return 16;
                }
                ++stats.dirsCopied;
            } else if (!fs::is_directory(destination, ec) || ec) {
                reporter.LogError("destination is not a directory: " + options_.destination);
                return 16;
            }
        }

        std::vector<std::thread> workers;
        try {
            for (int i = 0; i < options_.threads; ++i) {
                workers.emplace_back([this, &stats, &reporter]() { Worker(stats, reporter); });
            }
        } catch (const std::system_error& exception) {
            reporter.LogError("cannot start copy worker: " + std::string(exception.what()));
            if (workers.empty()) return 16;
        }

        std::vector<fs::path> sourceDirectories;
        ScanDirectory(source, destination, 0, stats, reporter, sourceDirectories);
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            producerFinished_ = true;
        }
        queueReady_.notify_all();
        for (auto& worker : workers) if (worker.joinable()) worker.join();

        if (options_.moveAll && !options_.dryRun) {
            RemoveEmptySourceDirectories(sourceDirectories, stats, reporter);
        }

        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        if (!options_.noSummary) reporter.PrintSummary(stats, elapsed);

        int exitCode = 0;
        if (stats.filesCopied > 0 || stats.dirsCopied > 0) exitCode |= 1;
        if (stats.filesExtras > 0 || stats.dirsExtras > 0) exitCode |= 2;
        if (stats.filesMismatch > 0) exitCode |= 4;
        if (stats.filesFailed > 0 || stats.dirsFailed > 0) exitCode |= 8;
        return exitCode;
    }

private:
    void ScanDirectory(const fs::path& source, const fs::path& destination, int level,
                       InstallStats& stats, InstallReporter& reporter,
                       std::vector<fs::path>& sourceDirectories) {
        if (options_.maxLevel >= 0 && level > options_.maxLevel) return;
        ++stats.dirsTotal;
        sourceDirectories.push_back(source);
        if (!options_.noDirList) reporter.LogDirectory(PathText(source));

        std::error_code ec;
        const bool destinationExists = fs::exists(destination, ec);
        if (ec) {
            ++stats.dirsFailed;
            reporter.LogError("cannot inspect destination directory " + PathText(destination) + ": " + ec.message());
            return;
        }
        if (!destinationExists) {
            if (options_.dryRun) {
                ++stats.dirsPlanned;
            } else {
                fs::create_directories(destination, ec);
                if (ec) {
                    ++stats.dirsFailed;
                    reporter.LogError("cannot create destination directory " + PathText(destination) + ": " + ec.message());
                    return;
                }
                ++stats.dirsCopied;
            }
        } else if (!fs::is_directory(destination, ec) || ec) {
            ++stats.dirsFailed;
            reporter.LogError("destination path is not a directory: " + PathText(destination) +
                              (ec ? " (" + ec.message() + ")" : ""));
            return;
        }

        std::vector<fs::directory_entry> sourceFiles;
        std::vector<fs::directory_entry> subdirectories;
        fs::directory_iterator iterator(source, ec);
        if (ec) {
            ++stats.dirsFailed;
            reporter.LogError("cannot enumerate source directory " + PathText(source) + ": " + ec.message());
            return;
        }
        const fs::directory_iterator end;
        while (iterator != end) {
            const fs::directory_entry entry = *iterator;
            const fs::path namePath = entry.path().filename();
            const std::string name = PathText(namePath);
            std::error_code entryError;
            const fs::file_status linkStatus = entry.symlink_status(entryError);
            if (entryError) {
                ++stats.dirsFailed;
                reporter.LogError("cannot inspect source entry " + PathText(entry.path()) + ": " + entryError.message());
            } else if (fs::is_symlink(linkStatus)) {
                ++stats.filesFailed;
                reporter.LogError("symbolic links are not copied: " + PathText(entry.path()));
            } else if (fs::is_directory(linkStatus)) {
                if (!MatchesAny(options_.excludeDirs, name)) {
                    subdirectories.push_back(entry);
                }
            } else if (fs::is_regular_file(linkStatus)) {
                if (MatchesAny(options_.fileSpecs, name) && !MatchesAny(options_.excludeFiles, name)) {
                    sourceFiles.push_back(entry);
                }
            }
            iterator.increment(ec);
            if (ec) {
                ++stats.dirsFailed;
                reporter.LogError("error while enumerating source directory " + PathText(source) + ": " + ec.message());
                break;
            }
        }

        for (const auto& file : sourceFiles) {
            ++stats.filesTotal;
            std::error_code fileError;
            const uintmax_t size = file.file_size(fileError);
            if (fileError) {
                ++stats.filesFailed;
                reporter.LogError("cannot read file size for " + PathText(file.path()) + ": " + fileError.message());
                continue;
            }
            stats.bytesTotal += size;
            if (size < options_.minSize || size > options_.maxSize) {
                ++stats.filesSkipped;
                stats.bytesSkipped += size;
                continue;
            }

            const fs::file_time_type lastWrite = file.last_write_time(fileError);
            if (fileError) {
                ++stats.filesFailed;
                stats.bytesFailed += size;
                reporter.LogError("cannot read modification time for " + PathText(file.path()) + ": " + fileError.message());
                continue;
            }
            const fs::path target = destination / file.path().filename();
            InstallFileAction action{};
            if (!DetermineAction(file, target, size, lastWrite, action, stats, reporter)) continue;
            if (action == InstallFileAction::SkipSame) {
                ++stats.filesSkipped;
                stats.bytesSkipped += size;
                if (options_.verbose) reporter.LogFile("Same", size, PathText(file.path().filename()));
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(queueMutex_);
                tasks_.push({file.path(), target, action, size, lastWrite});
            }
            queueReady_.notify_one();
        }

        if (options_.purge && !options_.dryRun) {
            PurgeExtras(source, destination, stats, reporter);
        } else if (options_.purge) {
            PurgeExtras(source, destination, stats, reporter);
        }

        if (!options_.allSubdirs && !options_.subdirs) return;
        for (const auto& subdirectory : subdirectories) {
            if (options_.subdirs && !options_.allSubdirs) {
                std::error_code emptyError;
                const bool empty = fs::is_empty(subdirectory.path(), emptyError);
                if (emptyError) {
                    ++stats.dirsFailed;
                    reporter.LogError("cannot inspect directory " + PathText(subdirectory.path()) + ": " + emptyError.message());
                    continue;
                }
                if (empty) continue;
            }
            ScanDirectory(subdirectory.path(), destination / subdirectory.path().filename(),
                          level + 1, stats, reporter, sourceDirectories);
        }
    }

    bool DetermineAction(const fs::directory_entry& source, const fs::path& destination,
                         uintmax_t sourceSize, fs::file_time_type sourceTime, InstallFileAction& action,
                         InstallStats& stats, InstallReporter& reporter) {
        std::error_code ec;
        const bool exists = fs::exists(destination, ec);
        if (ec) {
            ++stats.filesFailed;
            stats.bytesFailed += sourceSize;
            reporter.LogError("cannot inspect destination file " + PathText(destination) + ": " + ec.message());
            return false;
        }
        if (!exists) {
            action = InstallFileAction::CopyNew;
            return true;
        }
        if (!fs::is_regular_file(destination, ec) || ec) {
            ++stats.filesFailed;
            stats.bytesFailed += sourceSize;
            reporter.LogError("destination entry is not a regular file: " + PathText(destination));
            return false;
        }
        const uintmax_t destinationSize = fs::file_size(destination, ec);
        if (ec) {
            ++stats.filesFailed;
            stats.bytesFailed += sourceSize;
            reporter.LogError("cannot read destination file size " + PathText(destination) + ": " + ec.message());
            return false;
        }
        const fs::file_time_type destinationTime = fs::last_write_time(destination, ec);
        if (ec) {
            ++stats.filesFailed;
            stats.bytesFailed += sourceSize;
            reporter.LogError("cannot read destination modification time " + PathText(destination) + ": " + ec.message());
            return false;
        }
        if (sourceSize == destinationSize && sourceTime == destinationTime) {
            action = InstallFileAction::SkipSame;
        } else if (sourceTime > destinationTime) {
            action = options_.excludeNewer ? InstallFileAction::SkipSame : InstallFileAction::CopyNewer;
        } else if (sourceTime < destinationTime) {
            action = options_.excludeOlder ? InstallFileAction::SkipSame : InstallFileAction::CopyOlder;
        } else if (sourceSize != destinationSize) {
            action = options_.excludeChanged ? InstallFileAction::SkipSame : InstallFileAction::CopyChanged;
        } else {
            action = InstallFileAction::CopyChanged;
        }
        return true;
    }

    void PurgeExtras(const fs::path& source, const fs::path& destination,
                     InstallStats& stats, InstallReporter& reporter) {
        std::error_code ec;
        const bool destinationExists = fs::exists(destination, ec);
        if (ec) {
            ++stats.dirsFailed;
            reporter.LogError("cannot inspect purge directory " + PathText(destination) + ": " + ec.message());
            return;
        }
        if (!destinationExists) return;
        fs::directory_iterator iterator(destination, ec);
        if (ec) {
            ++stats.dirsFailed;
            reporter.LogError("cannot enumerate purge directory " + PathText(destination) + ": " + ec.message());
            return;
        }
        struct ExtraEntry {
            fs::path path;
            bool directory;
            bool reparsePoint;
        };
        std::vector<ExtraEntry> extras;
        bool scanFailed = false;
        const fs::directory_iterator end;
        while (iterator != end) {
            const fs::directory_entry entry = *iterator;
            const fs::path correspondingSource = source / entry.path().filename();
            std::error_code entryError;
            const bool sourceExists = fs::exists(correspondingSource, entryError);
            if (entryError) {
                ++stats.dirsFailed;
                scanFailed = true;
                reporter.LogError("cannot check source entry " + PathText(correspondingSource) + ": " + entryError.message());
            } else if (!sourceExists) {
                const fs::file_status status = entry.symlink_status(entryError);
                if (entryError) {
                    ++stats.dirsFailed;
                    scanFailed = true;
                    reporter.LogError("cannot inspect destination entry " + PathText(entry.path()) + ": " + entryError.message());
                } else {
                    const DWORD attributes = GetFileAttributesW(entry.path().c_str());
                    if (attributes == INVALID_FILE_ATTRIBUTES) {
                        const DWORD winError = GetLastError();
                        ++stats.dirsFailed;
                        scanFailed = true;
                        reporter.LogError("cannot inspect destination attributes " + PathText(entry.path()) +
                                          " (Windows error " + std::to_string(winError) + ")");
                    } else {
                        const bool reparsePoint = fs::is_symlink(status) ||
                                                  (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                        const bool isDirectory = fs::is_directory(status) && !reparsePoint;
                        if (isDirectory) {
                            ++stats.dirsExtras;
                            if (!options_.noFileList) reporter.LogFile("*EXTRA Dir", 0, PathText(entry.path().filename()));
                            extras.push_back({entry.path(), true, false});
                        } else {
                            uintmax_t size = 0;
                            if (!reparsePoint) {
                                size = entry.file_size(entryError);
                                if (entryError) {
                                    ++stats.filesFailed;
                                    scanFailed = true;
                                    reporter.LogError("cannot read extra file size " + PathText(entry.path()) + ": " + entryError.message());
                                } else {
                                    ++stats.filesExtras;
                                    stats.bytesExtras += size;
                                    extras.push_back({entry.path(), false, false});
                                }
                            } else {
                                ++stats.filesExtras;
                                extras.push_back({entry.path(), false, true});
                            }
                            if (!scanFailed && !options_.noFileList) {
                                reporter.LogFile(reparsePoint ? "*EXTRA Link" : "*EXTRA File", size,
                                                 PathText(entry.path().filename()));
                            }
                        }
                    }
                }
            }
            iterator.increment(ec);
            if (ec) {
                ++stats.dirsFailed;
                scanFailed = true;
                reporter.LogError("error while enumerating purge directory " + PathText(destination) + ": " + ec.message());
                break;
            }
        }
        if (scanFailed || options_.dryRun) return;
        for (const ExtraEntry& extra : extras) {
            ec.clear();
            if (extra.directory) fs::remove_all(extra.path, ec);
            else fs::remove(extra.path, ec);
            if (ec) {
                if (extra.directory) ++stats.dirsFailed;
                else ++stats.filesFailed;
                reporter.LogError("cannot remove extra " +
                                  std::string(extra.reparsePoint ? "link " : extra.directory ? "directory " : "file ") +
                                  PathText(extra.path) + ": " + ec.message());
            }
        }
    }

    bool MatchesAny(const std::vector<std::string>& patterns, const std::string& name) const {
        return std::any_of(patterns.begin(), patterns.end(), [&name](const std::string& pattern) {
            return InstallWildcardMatcher::Match(pattern, name);
        });
    }

    void Worker(InstallStats& stats, InstallReporter& reporter) {
        for (;;) {
            InstallFileTask task;
            {
                std::unique_lock<std::mutex> lock(queueMutex_);
                queueReady_.wait(lock, [this]() { return !tasks_.empty() || producerFinished_; });
                if (tasks_.empty() && producerFinished_) return;
                task = std::move(tasks_.front());
                tasks_.pop();
            }
            ExecuteTask(task, stats, reporter);
        }
    }

    void ExecuteTask(const InstallFileTask& task, InstallStats& stats, InstallReporter& reporter) {
        const std::string label = options_.dryRun ? "Would Copy" : ActionLabel(task.action);
        if (!options_.noFileList) reporter.LogFile(label, task.size, PathText(task.source.filename()));
        if (options_.dryRun) {
            ++stats.filesPlanned;
            stats.bytesPlanned += task.size;
            return;
        }

        bool success = false;
        bool mismatch = false;
        std::string failureReason;
        for (int attempt = 0; attempt <= options_.retries; ++attempt) {
            if (attempt > 0) std::this_thread::sleep_for(std::chrono::seconds(options_.waitSeconds));
            std::error_code ec;
            if (options_.createZero) {
                std::ofstream output(task.destination, std::ios::binary | std::ios::trunc);
                if (!output) {
                    failureReason = "cannot create zero-length destination file";
                    continue;
                }
                output.flush();
                output.close();
                if (!output) {
                    failureReason = "failed closing zero-length destination file";
                    continue;
                }
            } else {
                fs::copy_file(task.source, task.destination, fs::copy_options::overwrite_existing, ec);
                if (ec) {
                    failureReason = ec.message();
                    continue;
                }
            }

            const uintmax_t expectedSize = options_.createZero ? 0 : task.size;
            const uintmax_t actualSize = fs::file_size(task.destination, ec);
            if (ec || actualSize != expectedSize) {
                mismatch = !ec;
                failureReason = ec ? ec.message() : "copied file size does not match the source";
                continue;
            }
            fs::last_write_time(task.destination, task.lastWrite, ec);
            if (ec) {
                failureReason = "cannot preserve modification time: " + ec.message();
                continue;
            }
            success = true;
            break;
        }

        if (!success) {
            ++stats.filesFailed;
            stats.bytesFailed += task.size;
            if (mismatch) ++stats.filesMismatch;
            reporter.LogError("failed to copy " + PathText(task.source) + ": " + failureReason);
            return;
        }

        ++stats.filesCopied;
        if (!options_.createZero) stats.bytesCopied += task.size;
        if (options_.moveFiles || options_.moveAll) {
            std::error_code ec;
            if (!fs::remove(task.source, ec) || ec) {
                ++stats.filesFailed;
                stats.bytesFailed += task.size;
                reporter.LogError("copied file but could not remove source " + PathText(task.source) +
                                  (ec ? ": " + ec.message() : ""));
            }
        }
    }

    void RemoveEmptySourceDirectories(const std::vector<fs::path>& directories,
                                      InstallStats& stats, InstallReporter& reporter) {
        std::vector<fs::path> ordered = directories;
        std::sort(ordered.begin(), ordered.end(), [](const fs::path& left, const fs::path& right) {
            return std::distance(left.begin(), left.end()) > std::distance(right.begin(), right.end());
        });
        for (const auto& directory : ordered) {
            std::error_code ec;
            fs::remove(directory, ec);
            if (ec && ec != std::errc::directory_not_empty && ec != std::errc::no_such_file_or_directory) {
                ++stats.dirsFailed;
                reporter.LogError("cannot remove source directory " + PathText(directory) + ": " + ec.message());
            }
        }
    }

    InstallOptions options_;
    std::queue<InstallFileTask> tasks_;
    std::mutex queueMutex_;
    std::condition_variable queueReady_;
    bool producerFinished_ = false;
};

InstallEngine::InstallEngine(InstallOptions options) : options_(std::move(options)) {}

int InstallEngine::Execute() {
    return InstallEngineImpl(std::move(options_)).Execute();
}
