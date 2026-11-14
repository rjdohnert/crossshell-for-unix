#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

enum class HostmapFormat {
    Text,
    Json,
    Csv,
    Table
};

struct HostmapOptions {
    bool showSystem = false;
    bool showCpu = false;
    bool showMemory = false;
    bool showNetwork = false;
    HostmapFormat format = HostmapFormat::Text;
    std::string pipeCommand;
    bool showHelp = false;
    bool showVersion = false;
};

struct HostSystemInfo {
    std::string computerName;
    std::string dnsHostname;
    std::string dnsDomain;
    std::string osName;
    std::string osVersion;
    std::string osBuild;
    std::string uptime;
    std::string bootTime;
};

struct HostCpuInfo {
    std::string processorModel;
    std::string architecture;
    uint32_t logicalProcessors = 0;
    std::optional<uint32_t> physicalCores;
    std::optional<uint32_t> processorPackages;
    uint32_t pageSizeBytes = 0;
};

struct HostMemoryInfo {
    uint64_t totalPhysicalBytes = 0;
    uint64_t availablePhysicalBytes = 0;
    uint64_t usedPhysicalBytes = 0;
    uint64_t totalPageFileBytes = 0;
    uint64_t availablePageFileBytes = 0;
    uint32_t memoryLoadPercent = 0;
};

struct NetworkAdapterInfo {
    std::string name;
    std::string description;
    std::string macAddress;
    std::string status;
    std::vector<std::string> ipv4Addresses;
    std::vector<std::string> ipv6Addresses;
    std::vector<std::string> gateways;
    std::vector<std::string> dnsServers;
};

struct HostmapSnapshot {
    std::optional<HostSystemInfo> system;
    std::optional<HostCpuInfo> cpu;
    std::optional<HostMemoryInfo> memory;
    std::optional<std::vector<NetworkAdapterInfo>> networkAdapters;
    std::vector<std::string> errors;
};
