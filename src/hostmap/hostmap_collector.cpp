#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include "hostmap_collector.hpp"

#include "hostmap_format.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <string>
#include <vector>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace {

class RegistryKey {
public:
    RegistryKey() : m_key(nullptr) {}
    ~RegistryKey() {
        if (m_key) RegCloseKey(m_key);
    }
    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;
    HKEY* ReceiveHandle() { return &m_key; }
    HKEY Get() const { return m_key; }

private:
    HKEY m_key;
};

void AddError(std::vector<std::string>& errors, const std::string& message) {
    errors.push_back(message);
}

bool ReadRegistryString(const wchar_t* subkey, const wchar_t* valueName,
                        std::string& result, std::string& error) {
    RegistryKey key;
    LONG status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0,
                                KEY_QUERY_VALUE | KEY_WOW64_64KEY, key.ReceiveHandle());
    if (status != ERROR_SUCCESS) {
        status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, KEY_QUERY_VALUE, key.ReceiveHandle());
    }
    if (status != ERROR_SUCCESS) {
        error = HostmapFormatUtils::Win32Error("Registry key read", status);
        return false;
    }

    DWORD type = 0;
    DWORD byteCount = 0;
    status = RegQueryValueExW(key.Get(), valueName, nullptr, &type, nullptr, &byteCount);
    if (status != ERROR_SUCCESS) {
        error = HostmapFormatUtils::Win32Error("Registry value read", status);
        return false;
    }
    if (type != REG_SZ && type != REG_EXPAND_SZ) {
        error = "Registry value has an unsupported type";
        return false;
    }
    if (byteCount < sizeof(wchar_t) || byteCount > 65536 ||
        byteCount % sizeof(wchar_t) != 0) {
        error = "Registry string has an invalid or excessive size";
        return false;
    }

    std::vector<wchar_t> buffer(static_cast<size_t>(byteCount / sizeof(wchar_t)) + 1, L'\0');
    status = RegQueryValueExW(key.Get(), valueName, nullptr, &type,
                              reinterpret_cast<LPBYTE>(buffer.data()), &byteCount);
    if (status != ERROR_SUCCESS) {
        error = HostmapFormatUtils::Win32Error("Registry value read", status);
        return false;
    }
    buffer.back() = L'\0';
    std::wstring value(buffer.data());
    if (type == REG_EXPAND_SZ) {
        const DWORD expandedSize = ExpandEnvironmentStringsW(value.c_str(), nullptr, 0);
        if (expandedSize == 0 || expandedSize > 65536) {
            error = HostmapFormatUtils::Win32Error("Registry string expansion", GetLastError());
            return false;
        }
        std::vector<wchar_t> expanded(expandedSize, L'\0');
        if (ExpandEnvironmentStringsW(value.c_str(), expanded.data(), expandedSize) == 0) {
            error = HostmapFormatUtils::Win32Error("Registry string expansion", GetLastError());
            return false;
        }
        value.assign(expanded.data());
    }
    if (!HostmapFormatUtils::WideToUtf8(value, result)) {
        error = "Registry string contains invalid UTF-16";
        return false;
    }
    return true;
}

bool GetComputerName(COMPUTER_NAME_FORMAT format, std::wstring& value, DWORD& errorCode) {
    DWORD required = 0;
    SetLastError(ERROR_SUCCESS);
    if (GetComputerNameExW(format, nullptr, &required) || GetLastError() != ERROR_MORE_DATA ||
        required > 1024) {
        errorCode = GetLastError();
        return false;
    }
    if (required == 0) {
        value.clear();
        return true;
    }
    std::vector<wchar_t> buffer(static_cast<size_t>(required) + 1, L'\0');
    DWORD size = static_cast<DWORD>(buffer.size());
    if (!GetComputerNameExW(format, buffer.data(), &size)) {
        errorCode = GetLastError();
        return false;
    }
    value.assign(buffer.data(), size);
    return true;
}

std::string ReadRegistryOrUnknown(const wchar_t* subkey, const wchar_t* valueName,
                                  const std::string& label, std::vector<std::string>& errors) {
    std::string value;
    std::string error;
    if (!ReadRegistryString(subkey, valueName, value, error)) {
        AddError(errors, label + ": " + error);
        return "Unknown";
    }
    return value;
}

HostSystemInfo CollectSystemInfo(std::vector<std::string>& errors) {
    HostSystemInfo info;
    DWORD errorCode = ERROR_SUCCESS;
    std::wstring wideValue;

    if (GetComputerName(ComputerNameNetBIOS, wideValue, errorCode)) {
        if (!HostmapFormatUtils::WideToUtf8(wideValue, info.computerName)) {
            AddError(errors, "Computer name contains invalid UTF-16");
        }
    } else {
        AddError(errors, HostmapFormatUtils::Win32Error("NetBIOS computer name", errorCode));
        info.computerName = "Unknown";
    }

    wideValue.clear();
    if (GetComputerName(ComputerNameDnsHostname, wideValue, errorCode)) {
        if (!HostmapFormatUtils::WideToUtf8(wideValue, info.dnsHostname)) {
            AddError(errors, "DNS hostname contains invalid UTF-16");
            info.dnsHostname = "Unknown";
        }
    } else {
        AddError(errors, HostmapFormatUtils::Win32Error("DNS hostname", errorCode));
        info.dnsHostname = info.computerName;
    }

    wideValue.clear();
    if (GetComputerName(ComputerNameDnsDomain, wideValue, errorCode)) {
        if (wideValue.empty()) {
            info.dnsDomain = "<None / Workgroup>";
        } else if (!HostmapFormatUtils::WideToUtf8(wideValue, info.dnsDomain)) {
            AddError(errors, "DNS domain contains invalid UTF-16");
            info.dnsDomain = "Unknown";
        }
    } else {
        AddError(errors, HostmapFormatUtils::Win32Error("DNS domain", errorCode));
        info.dnsDomain = "Unknown";
    }

    const wchar_t* osKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    info.osName = ReadRegistryOrUnknown(osKey, L"ProductName", "Windows product name", errors);
    std::string versionError;
    if (!ReadRegistryString(osKey, L"DisplayVersion", info.osVersion, versionError)) {
        std::string fallbackError;
        if (!ReadRegistryString(osKey, L"ReleaseId", info.osVersion, fallbackError)) {
            AddError(errors, "Windows display version: " + versionError +
                             "; fallback ReleaseId: " + fallbackError);
            info.osVersion = "Unknown";
        }
    }
    info.osBuild = ReadRegistryOrUnknown(osKey, L"CurrentBuildNumber", "Windows build number", errors);

    const uint64_t uptimeMs = GetTickCount64();
    info.uptime = HostmapFormatUtils::Uptime(uptimeMs);
    const auto bootTime = std::chrono::system_clock::now() - std::chrono::milliseconds(uptimeMs);
    const std::time_t bootTimeValue = std::chrono::system_clock::to_time_t(bootTime);
    std::tm localTime = {};
    if (localtime_s(&localTime, &bootTimeValue) == 0) {
        std::array<char, 64> buffer = {};
        if (std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d %H:%M:%S", &localTime) != 0) {
            info.bootTime = buffer.data();
        } else {
            AddError(errors, "Could not format system boot time");
            info.bootTime = "Unknown";
        }
    } else {
        AddError(errors, "Could not convert system boot time");
        info.bootTime = "Unknown";
    }
    return info;
}

bool CountProcessorRelationships(HostCpuInfo& info, std::vector<std::string>& errors) {
    DWORD bufferSize = 0;
    SetLastError(ERROR_SUCCESS);
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &bufferSize);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bufferSize == 0) {
        AddError(errors, HostmapFormatUtils::Win32Error("Processor topology size query", GetLastError()));
        return false;
    }

    std::vector<BYTE> buffer(bufferSize);
    if (!GetLogicalProcessorInformationEx(
            RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
            &bufferSize)) {
        AddError(errors, HostmapFormatUtils::Win32Error("Processor topology query", GetLastError()));
        return false;
    }

    uint32_t coreCount = 0;
    uint32_t packageCount = 0;
    DWORD offset = 0;
    while (offset < bufferSize) {
        const DWORD remaining = bufferSize - offset;
        if (remaining < offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor)) {
            AddError(errors, "Processor topology data is truncated");
            return false;
        }
        const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
            buffer.data() + offset);
        if (entry->Size < offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor) ||
            entry->Size > remaining) {
            AddError(errors, "Processor topology data contains an invalid entry size");
            return false;
        }
        if (entry->Relationship == RelationProcessorCore) ++coreCount;
        else if (entry->Relationship == RelationProcessorPackage) ++packageCount;
        offset += entry->Size;
    }
    info.physicalCores = coreCount;
    info.processorPackages = packageCount;
    return true;
}

HostCpuInfo CollectCpuInfo(std::vector<std::string>& errors) {
    HostCpuInfo info;
    SYSTEM_INFO systemInfo = {};
    GetNativeSystemInfo(&systemInfo);
    info.architecture = HostmapFormatUtils::Architecture(systemInfo.wProcessorArchitecture);
    info.logicalProcessors = systemInfo.dwNumberOfProcessors;
    info.pageSizeBytes = systemInfo.dwPageSize;
    info.processorModel = ReadRegistryOrUnknown(
        L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
        "Processor model", errors);
    CountProcessorRelationships(info, errors);
    return info;
}

std::optional<HostMemoryInfo> CollectMemoryInfo(std::vector<std::string>& errors) {
    MEMORYSTATUSEX memoryStatus = {};
    memoryStatus.dwLength = sizeof(memoryStatus);
    if (!GlobalMemoryStatusEx(&memoryStatus)) {
        AddError(errors, HostmapFormatUtils::Win32Error("Memory status query", GetLastError()));
        return std::nullopt;
    }

    HostMemoryInfo info;
    info.totalPhysicalBytes = memoryStatus.ullTotalPhys;
    info.availablePhysicalBytes = memoryStatus.ullAvailPhys;
    if (memoryStatus.ullAvailPhys > memoryStatus.ullTotalPhys) {
        AddError(errors, "Memory status reported available physical memory greater than total");
    }
    info.usedPhysicalBytes = memoryStatus.ullTotalPhys >= memoryStatus.ullAvailPhys
                                 ? memoryStatus.ullTotalPhys - memoryStatus.ullAvailPhys
                                 : 0;
    info.totalPageFileBytes = memoryStatus.ullTotalPageFile;
    info.availablePageFileBytes = memoryStatus.ullAvailPageFile;
    info.memoryLoadPercent = memoryStatus.dwMemoryLoad;
    return info;
}

bool SockaddrToString(const SOCKADDR* address, std::string& output) {
    if (!address) return false;
    std::array<char, INET6_ADDRSTRLEN> buffer = {};
    const void* binaryAddress = nullptr;
    int family = address->sa_family;
    if (family == AF_INET) {
        binaryAddress = &reinterpret_cast<const SOCKADDR_IN*>(address)->sin_addr;
    } else if (family == AF_INET6) {
        binaryAddress = &reinterpret_cast<const SOCKADDR_IN6*>(address)->sin6_addr;
    } else {
        return false;
    }
    if (!InetNtopA(family, const_cast<void*>(binaryAddress), buffer.data(),
                   static_cast<DWORD>(buffer.size()))) {
        return false;
    }
    output = buffer.data();
    return true;
}

std::optional<std::vector<NetworkAdapterInfo>> CollectNetworkInfo(
    std::vector<std::string>& errors) {
    constexpr ULONG maxBufferSize = 16 * 1024 * 1024;
    const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_INCLUDE_PREFIX;
    ULONG bufferSize = 0;
    DWORD status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &bufferSize);
    if (status == ERROR_NO_DATA) return std::vector<NetworkAdapterInfo>{};
    if (status != ERROR_BUFFER_OVERFLOW || bufferSize == 0 || bufferSize > maxBufferSize) {
        AddError(errors, HostmapFormatUtils::Win32Error("Network adapter size query", status));
        return std::nullopt;
    }

    std::vector<BYTE> buffer;
    PIP_ADAPTER_ADDRESSES addresses = nullptr;
    bool collected = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (bufferSize > maxBufferSize) {
            AddError(errors, "Network adapter data exceeds the 16 MiB safety limit");
            return std::nullopt;
        }
        buffer.resize(bufferSize);
        addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addresses, &bufferSize);
        if (status == NO_ERROR) {
            collected = true;
            break;
        }
        if (status != ERROR_BUFFER_OVERFLOW) break;
    }
    if (!collected) {
        AddError(errors, HostmapFormatUtils::Win32Error("Network adapter query", status));
        return std::nullopt;
    }

    std::vector<NetworkAdapterInfo> adapters;
    for (PIP_ADAPTER_ADDRESSES current = addresses; current; current = current->Next) {
        NetworkAdapterInfo adapter;
        adapter.name = current->AdapterName ? current->AdapterName : "Unknown";
        switch (current->OperStatus) {
            case IfOperStatusUp: adapter.status = "UP"; break;
            case IfOperStatusDown: adapter.status = "DOWN"; break;
            case IfOperStatusTesting: adapter.status = "TESTING"; break;
            case IfOperStatusDormant: adapter.status = "DORMANT"; break;
            case IfOperStatusNotPresent: adapter.status = "NOT PRESENT"; break;
            case IfOperStatusLowerLayerDown: adapter.status = "LOWER LAYER DOWN"; break;
            default: adapter.status = "UNKNOWN"; break;
        }

        const std::wstring description = current->FriendlyName ? current->FriendlyName : L"";
        if (!HostmapFormatUtils::WideToUtf8(description, adapter.description)) {
            AddError(errors, "Network adapter description contains invalid UTF-16");
            adapter.description = "Unknown";
        }

        if (current->PhysicalAddressLength > sizeof(current->PhysicalAddress)) {
            AddError(errors, "Network adapter returned an invalid physical-address length");
            adapter.macAddress = "Unknown";
        } else if (current->PhysicalAddressLength > 0) {
            static constexpr char hex[] = "0123456789ABCDEF";
            for (ULONG i = 0; i < current->PhysicalAddressLength; ++i) {
                if (i) adapter.macAddress += ':';
                adapter.macAddress += hex[current->PhysicalAddress[i] >> 4];
                adapter.macAddress += hex[current->PhysicalAddress[i] & 0x0f];
            }
        } else {
            adapter.macAddress = "N/A";
        }

        for (PIP_ADAPTER_UNICAST_ADDRESS unicast = current->FirstUnicastAddress;
             unicast; unicast = unicast->Next) {
            std::string address;
            if (SockaddrToString(unicast->Address.lpSockaddr, address)) {
                if (unicast->Address.lpSockaddr->sa_family == AF_INET) {
                    adapter.ipv4Addresses.push_back(std::move(address));
                } else {
                    adapter.ipv6Addresses.push_back(std::move(address));
                }
            } else if (unicast->Address.lpSockaddr &&
                       (unicast->Address.lpSockaddr->sa_family == AF_INET ||
                        unicast->Address.lpSockaddr->sa_family == AF_INET6)) {
                AddError(errors, "Could not format a network interface address");
            }
        }
        for (PIP_ADAPTER_GATEWAY_ADDRESS_LH gateway = current->FirstGatewayAddress;
             gateway; gateway = gateway->Next) {
            std::string address;
            if (SockaddrToString(gateway->Address.lpSockaddr, address)) {
                adapter.gateways.push_back(std::move(address));
            } else if (gateway->Address.lpSockaddr &&
                       (gateway->Address.lpSockaddr->sa_family == AF_INET ||
                        gateway->Address.lpSockaddr->sa_family == AF_INET6)) {
                AddError(errors, "Could not format a network gateway");
            }
        }
        for (PIP_ADAPTER_DNS_SERVER_ADDRESS_XP dns = current->FirstDnsServerAddress;
             dns; dns = dns->Next) {
            std::string address;
            if (SockaddrToString(dns->Address.lpSockaddr, address)) {
                adapter.dnsServers.push_back(std::move(address));
            } else if (dns->Address.lpSockaddr &&
                       (dns->Address.lpSockaddr->sa_family == AF_INET ||
                        dns->Address.lpSockaddr->sa_family == AF_INET6)) {
                AddError(errors, "Could not format a DNS server address");
            }
        }
        adapters.push_back(std::move(adapter));
    }
    return adapters;
}

}

HostmapSnapshot HostmapCollector::Collect(const HostmapOptions& options) {
    HostmapSnapshot snapshot;
    if (options.showSystem) snapshot.system = CollectSystemInfo(snapshot.errors);
    if (options.showCpu) snapshot.cpu = CollectCpuInfo(snapshot.errors);
    if (options.showMemory) snapshot.memory = CollectMemoryInfo(snapshot.errors);
    if (options.showNetwork) snapshot.networkAdapters = CollectNetworkInfo(snapshot.errors);
    return snapshot;
}
