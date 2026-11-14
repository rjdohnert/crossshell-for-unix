#pragma once

#include "kgdb_types.hpp"

#include <cstddef>
#include <memory>
#include <string>

class KgdbEngine {
public:
    KgdbEngine();
    ~KgdbEngine();
    KgdbEngine(const KgdbEngine&) = delete;
    KgdbEngine& operator=(const KgdbEngine&) = delete;

    bool IsTargetActive() const;
    std::string GetActiveTarget() const;
    bool AttachLocal();
    bool AttachRemoteWin(const std::string& target);
    bool AttachAzure(const std::string& target);
    bool AttachBsd(const std::string& target);
    bool AttachWsl(const std::string& distro = "");
    bool AttachHyperV(const std::string& pipeName);
    bool AttachRemoteTcp(const std::string& host, int port);
    bool LoadDumpFile(const std::string& path);
    bool PrintRegisters();
    bool PrintBacktrace();
    bool PrintModules();
    bool AnalyzeBugCheck();
    bool HexDumpMemory(uint64_t address, size_t bytes);
    bool StepOrContinue(const std::string& action);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
