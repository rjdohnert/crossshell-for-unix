#include "kgdb_engine.hpp"
#include "kgdb_transport.hpp"
#include "kgdb_dump.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <psapi.h>
#include <tlhelp32.h>

// --- Authentic Windows BugCheck Dictionary ---
struct BugCheckInfo {
    uint32_t code;
    const char* name;
    const char* description;
    const char* param1;
    const char* param2;
    const char* param3;
    const char* param4;
};

static const BugCheckInfo BUGCHECK_TABLE[] = {
    { 0x0A, "IRQL_NOT_LESS_OR_EQUAL", "An attempt was made to access a pageable or invalid address at an elevated IRQL.",
      "Memory referenced", "IRQL at time of fault", "0=Read, 1=Write, 8=Execute", "Address that referenced memory" },
    { 0x1E, "KMODE_EXCEPTION_NOT_HANDLED", "A kernel-mode program generated an exception which the error handler did not catch.",
      "Exception code", "Address where exception occurred", "Parameter 0 of exception", "Parameter 1 of exception" },
    { 0x3B, "SYSTEM_SERVICE_EXCEPTION", "An exception occurred while executing a system service routine.",
      "Exception code that caused fault", "Address of instruction that caused fault", "Context record address", "Reserved" },
    { 0x50, "PAGE_FAULT_IN_NONPAGED_AREA", "Invalid system memory was referenced. Memory cannot be paged in.",
      "Memory address referenced", "0=Read, 1=Write, 8=Execute", "Address that referenced memory", "Reserved / Fault type" },
    { 0x7E, "SYSTEM_THREAD_EXCEPTION_NOT_HANDLED", "A system thread generated an exception that was not handled by an exception handler.",
      "Exception code", "Address where exception occurred", "Exception record address", "Context record address" },
    { 0xD1, "DRIVER_IRQL_NOT_LESS_OR_EQUAL", "A driver attempted to access pageable memory at an improper IRQL.",
      "Memory referenced", "IRQL at time of fault", "0=Read, 1=Write, 8=Execute", "Address that referenced memory" },
    { 0x124, "WHEA_UNCORRECTABLE_ERROR", "A fatal hardware error has occurred via the Windows Hardware Error Architecture (WHEA).",
      "Error source type", "WHEA_ERROR_RECORD address", "Error record high bits", "Error record low bits" },
    { 0x133, "DPC_WATCHDOG_VIOLATION", "The DPC watchdog detected a prolonged run time at an elevated IRQL.",
      "Type of violation", "DPC watchdog tick count", "Cumulative tick count", "Reserved" },
    { 0x139, "KERNEL_SECURITY_CHECK_FAILURE", "A kernel component discovered corruption of a critical data structure.",
      "Type of corruption code", "Trap frame address", "Exception record address", "Reserved" },
    { 0x7F, "UNEXPECTED_KERNEL_MODE_TRAP", "A trap occurred in kernel mode that the kernel is not allowed to have or that is always fatal.",
      "Trap code", "Reserved", "Reserved", "Reserved" }
};

static const BugCheckInfo* LookupBugCheck(uint32_t code) {
    for (const auto& item : BUGCHECK_TABLE) {
        if (item.code == code) return &item;
    }
    return nullptr;
}

// Authentically query PE OptionalHeader.SizeOfImage from disk file to avoid hardcoded module sizes
static uint32_t QueryPeImageSize(const std::string& path) {
    if (path.empty()) return 0;
    std::string filePath = path;
    if (filePath.rfind("\\SystemRoot\\", 0) == 0) {
        char winDir[MAX_PATH] = {0};
        GetWindowsDirectoryA(winDir, MAX_PATH);
        filePath = std::string(winDir) + "\\" + filePath.substr(12);
    } else if (filePath.rfind("\\??\\", 0) == 0) {
        filePath = filePath.substr(4);
    }
    HANDLE hFile = CreateFileA(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        char winDir[MAX_PATH] = {0};
        GetWindowsDirectoryA(winDir, MAX_PATH);
        std::string alt = std::string(winDir) + "\\System32\\drivers\\" + filePath;
        hFile = CreateFileA(alt.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            alt = std::string(winDir) + "\\System32\\" + filePath;
            hFile = CreateFileA(alt.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (hFile == INVALID_HANDLE_VALUE) return 0;
        }
    }
    IMAGE_DOS_HEADER dosHdr{};
    DWORD read = 0;
    uint32_t sizeOfImage = 0;
    if (ReadFile(hFile, &dosHdr, sizeof(dosHdr), &read, NULL) && read == sizeof(dosHdr) && dosHdr.e_magic == IMAGE_DOS_SIGNATURE) {
        if (SetFilePointer(hFile, dosHdr.e_lfanew, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER) {
            IMAGE_NT_HEADERS64 ntHdr{};
            if (ReadFile(hFile, &ntHdr, sizeof(ntHdr), &read, NULL) && read == sizeof(ntHdr) && ntHdr.Signature == IMAGE_NT_SIGNATURE) {
                sizeOfImage = ntHdr.OptionalHeader.SizeOfImage;
            }
        }
    }
    CloseHandle(hFile);
    return sizeOfImage;
}

// --- KGDB Core Engine ---
class KgdbEngine::Impl {
private:
    std::unique_ptr<IKgdbTransport> transport;
    bool dumpLoaded = false;
    DUMP_HEADER64 dumpHeader{};
    CpuContext64 registers{};
    std::vector<KernelModule> loadedModules;
    std::string activeTargetType = "None";
    CONTEXT localContext{};
    bool localContextCaptured = false;
    bool minidumpLoaded = false;
    bool bsdCoreLoaded = false;
    BsdVmcoreInfo bsdCoreInfo{};
    uint32_t minidumpExceptionCode = 0;
    uint64_t minidumpExceptionAddress = 0;

public:
    Impl() {
        EnableDebugPrivilege();
    }

    bool IsTargetActive() const {
        return activeTargetType != "None";
    }

    std::string GetActiveTarget() const {
        return activeTargetType;
    }

    void ResetTargetState() {
        if (transport) {
            transport->Close();
            transport.reset();
        }
        dumpLoaded = false;
        dumpHeader = {};
        registers = {};
        loadedModules.clear();
        activeTargetType = "None";
        localContext = {};
        localContextCaptured = false;
        minidumpLoaded = false;
        bsdCoreLoaded = false;
        bsdCoreInfo = {};
        minidumpExceptionCode = 0;
        minidumpExceptionAddress = 0;
    }

    bool AttachLocal() {
        ResetTargetState();
        std::cout << CYAN << "[*] Inspecting Local Windows Execution Context..." << RESET << "\n";
        if (!EnableDebugPrivilege()) {
            std::cout << YELLOW << "[!] Warning: SeDebugPrivilege could not be acquired (non-elevated process).\n"
                      << "    Elevate terminal as Administrator to unmask Ring-0 kernel drivers." << RESET << "\n";
        }

        // 1. Enumerate authentic kernel modules using NtQuerySystemInformation
        bool enumSuccess = false;
        HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
        if (hNtdll) {
            auto pfnNtQSI = reinterpret_cast<pfnNtQuerySystemInformation>(
                GetProcAddress(hNtdll, "NtQuerySystemInformation"));
            if (pfnNtQSI) {
                ULONG bufSize = 256 * 1024;
                std::vector<uint8_t> buffer(bufSize);
                ULONG retLen = 0;
                for (int attempt = 0; attempt < 5; ++attempt) {
                    NTSTATUS status = pfnNtQSI(11 /* SystemModuleInformation */, buffer.data(), bufSize, &retLen);
                    if (status == 0 /* STATUS_SUCCESS */) {
                        auto pMods = reinterpret_cast<PRTL_PROCESS_MODULES>(buffer.data());
                        loadedModules.clear();
                        for (ULONG i = 0; i < pMods->NumberOfModules; ++i) {
                            const auto& m = pMods->Modules[i];
                            uint64_t base = reinterpret_cast<uint64_t>(m.ImageBase);
                            // CRITICAL: Reject zeroed base addresses caused by kernel ASLR mitigations
                            if (base == 0) continue;

                            KernelModule mod;
                            const char* namePtr = reinterpret_cast<const char*>(m.FullPathName + m.OffsetToFileName);
                            mod.name = (namePtr && *namePtr) ? namePtr : "driver";
                            mod.path = reinterpret_cast<const char*>(m.FullPathName);
                            mod.baseAddress = base;
                            mod.size = m.ImageSize ? m.ImageSize : 0x10000;
                            loadedModules.push_back(mod);
                        }
                        if (!loadedModules.empty()) enumSuccess = true;
                        break;
                    } else if (status == (NTSTATUS)0xC0000004 /* STATUS_INFO_LENGTH_MISMATCH */) {
                        bufSize = (retLen > bufSize) ? retLen + 8192 : bufSize * 2;
                        buffer.resize(bufSize);
                    } else {
                        break;
                    }
                }
            }
        }

        // 2. Fallback to EnumDeviceDrivers if NtQSI was restricted
        if (!enumSuccess) {
            DWORD cbNeeded = 0;
            if (EnumDeviceDrivers(nullptr, 0, &cbNeeded) && cbNeeded > 0) {
                DWORD count = cbNeeded / sizeof(LPVOID);
                std::vector<LPVOID> drivers(count);
                if (EnumDeviceDrivers(drivers.data(), cbNeeded, &cbNeeded)) {
                    loadedModules.clear();
                    for (size_t i = 0; i < drivers.size(); ++i) {
                        uint64_t base = reinterpret_cast<uint64_t>(drivers[i]);
                        // CRITICAL: Reject NULL pointers returned on modern Windows without elevation
                        if (base == 0) continue;

                        char szDriver[256] = {0};
                        if (GetDeviceDriverBaseNameA(drivers[i], szDriver, sizeof(szDriver))) {
                            KernelModule mod;
                            mod.name = szDriver;
                            mod.baseAddress = base;
                            char szPath[MAX_PATH] = {0};
                            if (GetDeviceDriverFileNameA(drivers[i], szPath, sizeof(szPath))) {
                                mod.path = szPath;
                            } else {
                                mod.path = szDriver;
                            }
                            // Query authentic PE header on disk for exact runtime image size
                            uint32_t peSize = QueryPeImageSize(mod.path);
                            mod.size = peSize ? peSize : 0;
                            loadedModules.push_back(mod);
                        }
                    }
                    if (!loadedModules.empty()) enumSuccess = true;
                }
            }
        }

        bool isUserModeProbe = false;
        // 3. Fallback to Process Module Snapshot if Ring-0 kernel addresses are protected (non-elevated)
        if (!enumSuccess || loadedModules.empty()) {
            isUserModeProbe = true;
            std::cout << YELLOW << "[!] Note: Kernel ASLR address masking active (non-elevated session)." << RESET << "\n";
            std::cout << YELLOW << "    To inspect unmasked Ring-0 kernel driver addresses, run kgdb as Administrator." << RESET << "\n";
            std::cout << CYAN << "[*] Inspecting active process module space (self-probe)..." << RESET << "\n";

            HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
            if (hSnap != INVALID_HANDLE_VALUE) {
                MODULEENTRY32W me{};
                me.dwSize = sizeof(me);
                if (Module32FirstW(hSnap, &me)) {
                    do {
                        uint64_t base = reinterpret_cast<uint64_t>(me.modBaseAddr);
                        if (base == 0) continue;

                        KernelModule mod;
                        char nameA[MAX_PATH] = {0};
                        char pathA[MAX_PATH] = {0};
                        WideCharToMultiByte(CP_UTF8, 0, me.szModule, -1, nameA, MAX_PATH, NULL, NULL);
                        WideCharToMultiByte(CP_UTF8, 0, me.szExePath, -1, pathA, MAX_PATH, NULL, NULL);
                        mod.name = nameA;
                        mod.path = pathA;
                        mod.baseAddress = base;
                        mod.size = me.modBaseSize ? me.modBaseSize : QueryPeImageSize(mod.path);
                        loadedModules.push_back(mod);
                    } while (Module32NextW(hSnap, &me));
                }
                CloseHandle(hSnap);
            }
        }

        // 4. Capture authentic CPU context registers from running process
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_FULL;
        RtlCaptureContext(&ctx);
        registers.rax = ctx.Rax;
        registers.rbx = ctx.Rbx;
        registers.rcx = ctx.Rcx;
        registers.rdx = ctx.Rdx;
        registers.rsi = ctx.Rsi;
        registers.rdi = ctx.Rdi;
        registers.rbp = ctx.Rbp;
        registers.rsp = ctx.Rsp;
        registers.r8  = ctx.R8;
        registers.r9  = ctx.R9;
        registers.r10 = ctx.R10;
        registers.r11 = ctx.R11;
        registers.r12 = ctx.R12;
        registers.r13 = ctx.R13;
        registers.r14 = ctx.R14;
        registers.r15 = ctx.R15;
        registers.rip = ctx.Rip;
        registers.rflags = ctx.EFlags;
        registers.cs = ctx.SegCs;
        registers.ss = ctx.SegSs;
        registers.ds = ctx.SegDs;
        registers.es = ctx.SegEs;
        registers.fs = ctx.SegFs;
        registers.gs = ctx.SegGs;
        registers.valid = true;
        localContext = ctx;
        localContextCaptured = true;

        if (isUserModeProbe) {
            activeTargetType = "Local Self-Probe (User Mode)";
            std::cout << GREEN << "[+] Successfully captured local process execution context (self-probe)!" << RESET << "\n";
            std::cout << GREEN << "[+] Enumerated " << loadedModules.size() 
                      << " active process modules with verified non-zero base addresses." << RESET << "\n";
        } else {
            activeTargetType = "Local Windows Kernel Module Inventory (User-Mode Registers)";
            std::cout << GREEN << "[+] Captured current-process registers; this is not live kernel CPU state." << RESET << "\n";
            std::cout << GREEN << "[+] Enumerated " << loadedModules.size() 
                      << " active kernel drivers and base addresses." << RESET << "\n";
        }
        return true;
    }

    void QueryRemoteModules() {
        if (!transport || !transport->IsConnected()) return;
        loadedModules.clear();
        std::string packet;
        std::string reply;
        if (transport->Send(GdbRspProtocol::FormatPacket("qOffsets")) &&
            transport->Receive(packet) && GdbRspProtocol::ExtractPayload(packet, reply)) {
            const auto readHexField = [&reply](const std::string& field, uint64_t& value) {
                const size_t start = reply.find(field);
                if (start == std::string::npos) return false;
                const size_t begin = start + field.size();
                const size_t end = reply.find(';', begin);
                const std::string text = reply.substr(begin, end == std::string::npos ? end : end - begin);
                if (text.empty()) return false;
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, 16);
                return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
            };
            uint64_t textBase = 0;
            if (readHexField("Text=", textBase) && textBase != 0) {
                KernelModule module;
                module.name = "kernel_text";
                module.baseAddress = textBase;
                uint64_t dataBase = 0;
                if (readHexField("Data=", dataBase) && dataBase > textBase &&
                    dataBase - textBase <= UINT32_MAX) {
                    module.size = static_cast<uint32_t>(dataBase - textBase);
                }
                loadedModules.push_back(std::move(module));
            }
        }

        std::string libraries;
        if (!ReadQXferObject(*transport, "libraries", "", libraries)) return;
        const auto attribute = [](const std::string& block, const std::string& name) {
            for (char quote : {'"', '\''}) {
                const std::string key = name + "=" + quote;
                const size_t start = block.find(key);
                if (start == std::string::npos) continue;
                const size_t valueStart = start + key.size();
                const size_t valueEnd = block.find(quote, valueStart);
                if (valueEnd != std::string::npos) return block.substr(valueStart, valueEnd - valueStart);
            }
            return std::string{};
        };
        size_t pos = 0;
        while ((pos = libraries.find("<library", pos)) != std::string::npos) {
            const size_t tagEnd = libraries.find('>', pos);
            if (tagEnd == std::string::npos) break;
            const std::string tag = libraries.substr(pos, tagEnd - pos + 1);
            const std::string name = attribute(tag, "name");
            std::string addressText = attribute(tag, "address");
            if (addressText.empty()) addressText = attribute(tag, "l_addr");
            std::string sizeText = attribute(tag, "size");
            uint64_t address = 0;
            uint64_t size = 0;
            const auto parseHex = [](const std::string& text, uint64_t& value) {
                if (text.empty()) return false;
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, 16);
                return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
            };
            if (!name.empty() && parseHex(addressText, address) && address != 0) {
                KernelModule module;
                module.name = name;
                module.baseAddress = address;
                if (parseHex(sizeText, size) && size <= UINT32_MAX)
                    module.size = static_cast<uint32_t>(size);
                loadedModules.push_back(std::move(module));
            }
            pos = tagEnd + 1;
        }
    }

    bool QueryRemoteGdbState() {
        if (!transport || !transport->IsConnected()) return false;

        if (!transport->NegotiateNoAckMode() && transport->IsConnected()) {
            std::cerr << YELLOW << "[!] Target did not enable RSP no-ack mode; retaining acknowledgements."
                      << RESET << "\n";
        }

        std::string packet;
        std::string reply;
        if (!transport->Send(GdbRspProtocol::FormatPacket("?")) ||
            !transport->Receive(packet) || !GdbRspProtocol::ExtractPayload(packet, reply)) {
            std::cerr << RED << "[-] Failed to query the target stop reason." << RESET << "\n";
            return false;
        }

        if (!transport->Send(GdbRspProtocol::FormatPacket("g")) ||
            !transport->Receive(packet) || !GdbRspProtocol::ParseGRegisters(packet, registers)) {
            std::cerr << YELLOW << "[!] Target register query failed or returned an unsupported register layout."
                      << RESET << "\n";
            registers = {};
            QueryRemoteModules();
            return false;
        }

        QueryRemoteModules();
        return true;
    }

    bool AttachRemoteWin(const std::string& target) {
        ResetTargetState();
        std::string host;
        int port = 50000;
        if (!ParseHostPort(target, host, port, 50000)) {
            std::cerr << RED << "[-] Invalid remote target format: " << target << RESET << "\n";
            return false;
        }

        std::cout << CYAN << "[*] Connecting to Remote Windows Kernel KDNET/GDB at " << host << ":" << port << "..." << RESET << "\n";
        transport = std::make_unique<TcpTransport>(host, port);
        if (transport->Open()) {
            activeTargetType = "Remote Windows Kernel (" + target + ")";
            if (!QueryRemoteGdbState()) {
                transport.reset();
                activeTargetType = "None";
                return false;
            }
            std::cout << GREEN << "[+] Connected to Remote Windows Kernel Target!" << RESET << "\n";
            return true;
        } else {
            std::cerr << RED << "[-] Connection failed: Target " << host << ":" << port 
                      << " is unreachable. Ensure KDNET/GDB stub is running." << RESET << "\n";
            activeTargetType = "None";
            return false;
        }
    }

    bool AttachAzure(const std::string& target) {
        ResetTargetState();
        std::string host;
        int port = 1234;
        if (!ParseHostPort(target, host, port, 1234)) {
            std::cerr << RED << "[-] Invalid Azure endpoint: " << target << RESET << "\n";
            return false;
        }

        std::cout << CYAN << "[*] Connecting to Azure Cloud VM Kernel Debugger (" << host << ":" << port << ")..." << RESET << "\n";
        transport = std::make_unique<TcpTransport>(host, port);
        if (transport->Open()) {
            activeTargetType = "Azure Cloud VM (" + target + ")";
            if (!QueryRemoteGdbState()) {
                transport.reset();
                activeTargetType = "None";
                return false;
            }
            std::cout << GREEN << "[+] Connected to Azure VM Kernel GDB Stub!" << RESET << "\n";
            return true;
        } else {
            std::cerr << RED << "[-] Connection failed: Azure endpoint " << host << ":" << port 
                      << " is unreachable or GDB stub is inactive." << RESET << "\n";
            activeTargetType = "None";
            return false;
        }
    }

    bool AttachBsd(const std::string& target) {
        ResetTargetState();
        const bool drivePath = target.size() >= 3 &&
            std::isalpha(static_cast<unsigned char>(target[0])) && target[1] == ':' &&
            (target[2] == '\\' || target[2] == '/');
        if (target.find(':') != std::string::npos && !drivePath) {
            std::string host;
            int port = 0;
            if (!ParseHostPort(target, host, port, 0)) {
                std::cerr << RED << "[-] Invalid BSD target: " << target << RESET << "\n";
                return false;
            }

            std::cout << CYAN << "[*] Connecting to FreeBSD Kernel GDB Stub at " << host << ":" << port << "..." << RESET << "\n";
            transport = std::make_unique<TcpTransport>(host, port);
            if (transport->Open()) {
                activeTargetType = "FreeBSD Kernel Target (" + host + ":" + std::to_string(port) + ")";
                if (!QueryRemoteGdbState()) {
                    transport.reset();
                    activeTargetType = "None";
                    return false;
                }
                std::cout << GREEN << "[+] Connected to FreeBSD Kernel Stub!" << RESET << "\n";
                return true;
            } else {
                std::cerr << RED << "[-] Connection failed: FreeBSD stub at " << host << ":" << port << " is offline." << RESET << "\n";
                activeTargetType = "None";
                return false;
            }
        } else {
            return LoadBsdVmcore(target);
        }
    }

    bool LoadBsdVmcore(const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            std::cerr << RED << "[-] Could not open BSD vmcore: " << path << RESET << "\n";
            return false;
        }
        BsdVmcoreInfo info{};
        std::string error;
        if (!ParseBsdVmcore(file, info, error)) {
            std::cerr << RED << "[-] Invalid or unsupported BSD vmcore: " << error << RESET << "\n";
            return false;
        }
        dumpLoaded = false;
        minidumpLoaded = false;
        bsdCoreLoaded = true;
        bsdCoreInfo = info;
        registers = {};
        loadedModules.clear();
        activeTargetType = "BSD ELF Core (" + path + ")";
        std::cout << GREEN << "[+] Parsed BSD ELF64 core metadata (" << info.architecture << "): "
                  << info.loadSegmentCount << " load segments, " << info.noteSegmentCount
                  << " note segments, " << info.noteRecordCount << " notes." << RESET << "\n";
        std::cout << YELLOW << "[!] Register, module, and memory inspection are not yet implemented for vmcore files."
                  << RESET << "\n";
        return true;
    }

    bool AttachWsl(const std::string& distro = "") {
        ResetTargetState();
        std::string distroName = distro.empty() ? "default" : distro;
        std::cout << CYAN << "[*] Connecting to WSL2 Kernel GDB Stub (" << distroName << ")..." << RESET << "\n";
        
        transport = std::make_unique<TcpTransport>("127.0.0.1", 1234);
        if (transport->Open()) {
            activeTargetType = "WSL2 Linux Kernel (" + distroName + ")";
            if (!QueryRemoteGdbState()) {
                transport.reset();
                activeTargetType = "None";
                return false;
            }
            std::cout << GREEN << "[+] Connected to WSL2 Linux Kernel GDB Stub on 127.0.0.1:1234!" << RESET << "\n";
            return true;
        } else {
            std::cerr << RED << "[-] Connection failed: WSL2 GDB stub is offline on 127.0.0.1:1234.\n"
                      << "    Start kernel debugging inside WSL2 with: 'kgdboc' or QEMU -s." << RESET << "\n";
            activeTargetType = "None";
            return false;
        }
    }

    bool AttachHyperV(const std::string& pipeName) {
        ResetTargetState();
        std::cout << CYAN << "[*] Connecting to Hyper-V VM Named Pipe: \\\\.\\pipe\\" << pipeName << "..." << RESET << "\n";
        transport = std::make_unique<HyperVPipeTransport>(pipeName);
        if (transport->Open()) {
            activeTargetType = "Hyper-V VM Pipe (" + pipeName + ")";
            if (!QueryRemoteGdbState()) {
                transport.reset();
                activeTargetType = "None";
                return false;
            }
            std::cout << GREEN << "[+] Connected to Hyper-V VM Serial Transport!" << RESET << "\n";
            return true;
        } else {
            std::cerr << RED << "[-] Failed to open Hyper-V pipe '\\\\.\\pipe\\" << pipeName 
                      << "'. Verify the VM COM port named pipe configuration." << RESET << "\n";
            activeTargetType = "None";
            return false;
        }
    }

    bool AttachRemoteTcp(const std::string& host, int port) {
        ResetTargetState();
        if (port < 1 || port > 65535) {
            std::cerr << RED << "[-] Invalid TCP target port: " << port << RESET << "\n";
            return false;
        }

        std::cout << CYAN << "[*] Connecting to Remote TCP GDB Stub at " << host << ":" << port << "..." << RESET << "\n";
        transport = std::make_unique<TcpTransport>(host, port);
        if (transport->Open()) {
            activeTargetType = "Remote GDB Target (" + host + ":" + std::to_string(port) + ")";
            if (!QueryRemoteGdbState()) {
                transport.reset();
                activeTargetType = "None";
                return false;
            }
            std::cout << GREEN << "[+] Connected to Remote GDB Stub!" << RESET << "\n";
            return true;
        } else {
            std::cerr << RED << "[-] Connection failed: Could not connect to " << host << ":" << port << "." << RESET << "\n";
            activeTargetType = "None";
            return false;
        }
    }

    bool LoadDumpFile(const std::string& path) {
        ResetTargetState();
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << RED << "[-] Error opening crash dump file: " << path << RESET << "\n";
            return false;
        }

        file.seekg(0, std::ios::end);
        const std::streamoff fileLength = file.tellg();
        if (fileLength < 0) {
            std::cerr << RED << "[-] Could not determine dump file size: " << path << RESET << "\n";
            return false;
        }
        const auto rangeIsValid = [fileLength](uint64_t offset, uint64_t length) {
            return offset <= static_cast<uint64_t>(fileLength) &&
                length <= static_cast<uint64_t>(fileLength) - offset;
        };
        dumpLoaded = false;
        minidumpLoaded = false;
        bsdCoreLoaded = false;
        minidumpExceptionCode = 0;
        minidumpExceptionAddress = 0;
        dumpHeader = {};
        registers = {};
        uint32_t magic = 0;
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char*>(&magic), sizeof(magic));
        if (file.gcount() != sizeof(magic)) {
            std::cerr << RED << "[-] Dump file too small: " << path << RESET << "\n";
            return false;
        }

        loadedModules.clear();

        // Check for Windows Minidump format ('MDMP')
        if (magic == 0x504d444d /* 'MDMP' */) {
            file.seekg(0, std::ios::beg);
            MINIDUMP_HEADER_LITE mdHeader{};
            file.read(reinterpret_cast<char*>(&mdHeader), sizeof(mdHeader));
            if (file.gcount() == sizeof(mdHeader) && mdHeader.NumberOfStreams > 0 &&
                mdHeader.NumberOfStreams <= 1024 &&
                rangeIsValid(mdHeader.StreamDirectoryRva,
                    static_cast<uint64_t>(mdHeader.NumberOfStreams) * sizeof(MINIDUMP_DIRECTORY_LITE))) {
                std::vector<MINIDUMP_DIRECTORY_LITE> dirs(mdHeader.NumberOfStreams);
                file.seekg(mdHeader.StreamDirectoryRva, std::ios::beg);
                file.read(reinterpret_cast<char*>(dirs.data()), mdHeader.NumberOfStreams * sizeof(MINIDUMP_DIRECTORY_LITE));
                if (file.gcount() != static_cast<std::streamsize>(dirs.size() * sizeof(MINIDUMP_DIRECTORY_LITE))) {
                    std::cerr << RED << "[-] Invalid minidump stream directory: " << path << RESET << "\n";
                    return false;
                }

                // Query minidump system architecture before assuming local CONTEXT layout
                uint16_t dumpArch = UINT16_MAX;
                for (const auto& dir : dirs) {
                    if (dir.StreamType == 10 /* SystemInfoStream */) {
                        if (!rangeIsValid(dir.Location.Rva, sizeof(MINIDUMP_SYSTEM_INFO_LITE))) continue;
                        file.seekg(dir.Location.Rva, std::ios::beg);
                        MINIDUMP_SYSTEM_INFO_LITE sysInfo{};
                        file.read(reinterpret_cast<char*>(&sysInfo), sizeof(sysInfo));
                        if (file.gcount() >= 2) {
                            dumpArch = sysInfo.ProcessorArchitecture;
                        }
                    }
                }

                for (const auto& dir : dirs) {
                    if (dir.StreamType == 6 /* ExceptionStream */) {
                        if (!rangeIsValid(dir.Location.Rva, sizeof(MINIDUMP_EXCEPTION_STREAM_LITE))) continue;
                        file.seekg(dir.Location.Rva, std::ios::beg);
                        MINIDUMP_EXCEPTION_STREAM_LITE exc{};
                        file.read(reinterpret_cast<char*>(&exc), sizeof(exc));
                        if (file.gcount() != sizeof(exc)) continue;
                        minidumpExceptionCode = exc.ExceptionCode;
                        minidumpExceptionAddress = exc.ExceptionAddress;

                        // Only parse x64 CONTEXT if the dump architecture is confirmed x86_64
                        if (dumpArch == 9 /* PROCESSOR_ARCHITECTURE_AMD64 */ &&
                            exc.ThreadContext.DataSize >= sizeof(CONTEXT) &&
                            rangeIsValid(exc.ThreadContext.Rva, sizeof(CONTEXT))) {
                            file.seekg(exc.ThreadContext.Rva, std::ios::beg);
                            CONTEXT ctx{};
                            file.read(reinterpret_cast<char*>(&ctx), sizeof(ctx));
                            if (file.gcount() == sizeof(ctx)) {
                                registers.rax = ctx.Rax;
                                registers.rbx = ctx.Rbx;
                                registers.rcx = ctx.Rcx;
                                registers.rdx = ctx.Rdx;
                                registers.rsi = ctx.Rsi;
                                registers.rdi = ctx.Rdi;
                                registers.rbp = ctx.Rbp;
                                registers.rsp = ctx.Rsp;
                                registers.r8  = ctx.R8;
                                registers.r9  = ctx.R9;
                                registers.r10 = ctx.R10;
                                registers.r11 = ctx.R11;
                                registers.r12 = ctx.R12;
                                registers.r13 = ctx.R13;
                                registers.r14 = ctx.R14;
                                registers.r15 = ctx.R15;
                                registers.rip = ctx.Rip;
                                registers.rflags = ctx.EFlags;
                                registers.cs = ctx.SegCs;
                                registers.ss = ctx.SegSs;
                                registers.ds = ctx.SegDs;
                                registers.es = ctx.SegEs;
                                registers.fs = ctx.SegFs;
                                registers.gs = ctx.SegGs;
                                registers.valid = true;
                            }
                        } else {
                            registers = {};
                            registers.valid = false;
                            if (dumpArch != 9) {
                                std::cout << YELLOW << "[!] Note: Minidump architecture is not x86_64 (arch=" 
                                          << dumpArch << "); raw thread context parsing skipped." << RESET << "\n";
                            }
                        }
                    } else if (dir.StreamType == 4 /* ModuleListStream */) {
                        if (!rangeIsValid(dir.Location.Rva, sizeof(uint32_t))) continue;
                        file.seekg(dir.Location.Rva, std::ios::beg);
                        uint32_t numMods = 0;
                        file.read(reinterpret_cast<char*>(&numMods), sizeof(numMods));
                        if (file.gcount() != sizeof(numMods) || numMods > 100000 ||
                            !rangeIsValid(static_cast<uint64_t>(dir.Location.Rva) + sizeof(numMods),
                                static_cast<uint64_t>(numMods) * sizeof(MINIDUMP_MODULE_LITE))) {
                            std::cerr << YELLOW << "[!] Skipping invalid minidump module list." << RESET << "\n";
                            continue;
                        }
                        for (uint32_t m = 0; m < numMods; ++m) {
                            MINIDUMP_MODULE_LITE minMod{};
                            file.read(reinterpret_cast<char*>(&minMod), sizeof(minMod));
                            if (file.gcount() != sizeof(minMod)) break;
                            if (minMod.BaseOfImage != 0) {
                                std::streampos curPos = file.tellg();
                                std::string modName = "driver.sys";
                                std::string fullPath = "";
                                if (minMod.ModuleNameRva != 0) {
                                    uint32_t strLen = 0;
                                    if (rangeIsValid(minMod.ModuleNameRva, sizeof(strLen))) {
                                        file.seekg(minMod.ModuleNameRva, std::ios::beg);
                                        file.read(reinterpret_cast<char*>(&strLen), sizeof(strLen));
                                    }
                                    if (strLen > 0 && strLen < 2048 &&
                                        strLen % sizeof(wchar_t) == 0 &&
                                        rangeIsValid(static_cast<uint64_t>(minMod.ModuleNameRva) + sizeof(strLen), strLen)) {
                                        std::vector<wchar_t> wbuf((strLen / sizeof(wchar_t)) + 1, 0);
                                        file.read(reinterpret_cast<char*>(wbuf.data()), strLen);
                                        char nbuf[MAX_PATH] = {0};
                                        WideCharToMultiByte(CP_UTF8, 0, wbuf.data(), -1, nbuf, MAX_PATH, NULL, NULL);
                                        fullPath = nbuf;
                                        modName = fullPath;
                                        size_t lastSlash = modName.find_last_of("\\/");
                                        if (lastSlash != std::string::npos) {
                                            modName = modName.substr(lastSlash + 1);
                                        }
                                    }
                                    file.seekg(curPos, std::ios::beg);
                                }
                                KernelModule mod;
                                mod.name = modName;
                                mod.path = fullPath;
                                mod.baseAddress = minMod.BaseOfImage;
                                mod.size = minMod.SizeOfImage ? minMod.SizeOfImage : 0x10000;
                                loadedModules.push_back(mod);
                            }
                        }
                    }
                }
                dumpLoaded = true;
                minidumpLoaded = true;
                activeTargetType = "Windows Minidump (" + path + ")";
                std::cout << GREEN << "[+] Successfully loaded Windows crash minidump: " << path << RESET << "\n";
                std::cout << GREEN << "[+] Parsed " << loadedModules.size() 
                          << " module entries with verified non-zero base addresses." << RESET << "\n";
                return true;
            }
        }

        // Check for Windows 64-bit Full / Kernel Dump header ('PAGE' / 'DU64')
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char*>(&dumpHeader), sizeof(dumpHeader));
        if (file.gcount() < static_cast<std::streamsize>(sizeof(dumpHeader))) {
            std::cerr << RED << "[-] Dump file too small or invalid header: " << path << RESET << "\n";
            return false;
        }

        if (dumpHeader.Signature != 0x45474150 /* PAGE */ || dumpHeader.ValidDump != 0x34365544 /* DU64 */) {
            std::cerr << RED << "[-] File is not a supported Windows 64-bit dump (expected PAGE/DU64): "
                      << path << RESET << "\n";
            return false;
        }

        dumpLoaded = true;
        activeTargetType = "Windows Kernel Dump (" + path + ")";

        // Raw CPU register context is not in DUMP_HEADER64; leave registers invalid
        registers = {};
        registers.valid = false;

        std::cout << GREEN << "[+] Successfully loaded Windows crash dump: " << path << RESET << "\n";
        std::cout << "    BugCheck Code: 0x" << std::hex << dumpHeader.BugCheckCode << " (" 
                  << std::dec << dumpHeader.NumberProcessors << " Processors, Type: 0x" << std::hex << dumpHeader.MachineImageType << ")\n";
        std::cout << YELLOW << "[!] This dump-header reader does not parse the full dump's module list or memory map." << RESET << "\n";
        return true;
    }

    bool PrintRegisters() {
        if (!registers.valid) {
            std::cout << YELLOW << "[!] No active CPU register context parsed for target [" << activeTargetType << "]." << RESET << "\n";
            if (bsdCoreLoaded)
                std::cout << "    This vmcore parser currently reads ELF metadata only.\n";
            if (dumpLoaded) {
                if (minidumpLoaded) {
                    std::cout << "    No x64 thread context was available in the minidump exception stream.\n";
                } else {
                    std::cout << "    The full dump header contains BugCheck parameters, not thread register state.\n"
                              << "    Use 'analyze' to inspect the BugCheck code and parameters.\n";
                }
            }
            return false;
        }

        std::cout << BOLD << "CPU Context Registers (x86_64): [" << activeTargetType << "]" << RESET << "\n";
        
        // Explicitly set right alignment and hex formatting to avoid sticky stream format bugs
        std::cout << std::right << std::hex << std::setfill('0');
        std::cout << "  RAX: " << std::setw(16) << registers.rax << "  RBX: " << std::setw(16) << registers.rbx 
                  << "  RCX: " << std::setw(16) << registers.rcx << "\n"
                  << "  RDX: " << std::setw(16) << registers.rdx << "  RSI: " << std::setw(16) << registers.rsi 
                  << "  RDI: " << std::setw(16) << registers.rdi << "\n"
                  << "  R8 : " << std::setw(16) << registers.r8  << "  R9 : " << std::setw(16) << registers.r9  
                  << "  R10: " << std::setw(16) << registers.r10 << "\n"
                  << "  RBP: " << std::setw(16) << registers.rbp << "  RSP: " << std::setw(16) << registers.rsp 
                  << "  RIP: " << std::setw(16) << registers.rip << "\n"
                  << "  RFLAGS: " << std::setw(8) << registers.rflags;
        if (registers.rflags & 0x0200) std::cout << " [ IF ]";
        if (registers.rflags & 0x0001) std::cout << " [ CF ]";
        if (registers.rflags & 0x0040) std::cout << " [ ZF ]";
        std::cout << "\n";
        std::cout << std::dec << std::setfill(' ');
        return static_cast<bool>(std::cout);
    }

    bool ReadMemoryDirect(uint64_t addr, void* outBuf, size_t bytes) {
        if (!outBuf || bytes == 0) return false;

        // If connected to authentic GDB RSP stub over TCP or Pipe:
        if (transport && transport->IsConnected()) {
            std::ostringstream ss_cmd;
            ss_cmd << "m" << std::hex << addr << "," << std::hex << bytes;
            std::string pkt = GdbRspProtocol::FormatPacket(ss_cmd.str());
            if (transport->Send(pkt)) {
                std::string reply;
                if (transport->Receive(reply)) {
                    std::string payload;
                    if (GdbRspProtocol::ExtractPayload(reply, payload) && !payload.empty() &&
                        payload[0] != 'E' && bytes <= payload.size() / 2 && payload.size() >= bytes * 2) {
                        auto* bytePtr = static_cast<uint8_t*>(outBuf);
                        for (size_t idx = 0; idx < bytes; ++idx) {
                            const std::string byteHex = payload.substr(idx * 2, 2);
                            if (byteHex.size() != 2 || !std::isxdigit(static_cast<unsigned char>(byteHex[0])) ||
                                !std::isxdigit(static_cast<unsigned char>(byteHex[1]))) return false;
                            bytePtr[idx] = static_cast<uint8_t>(std::stoul(byteHex, nullptr, 16));
                        }
                        return true;
                    }
                }
            }
            return false;
        }

        // Safe probe of local memory
        if (activeTargetType.find("Local") != std::string::npos) {
            SIZE_T bytesRead = 0;
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), outBuf, bytes, &bytesRead) && bytesRead == bytes) {
                return true;
            }
        }

        return false;
    }

    bool PrintBacktrace() {
        std::cout << BOLD << "Kernel Stack Call Trace (Backtrace):" << RESET << "\n";
        if (bsdCoreLoaded) {
            std::cout << "  [Stack-context parsing is not available for this BSD vmcore.]\n";
            return false;
        }

        // Authentically resolve RIP and return addresses against loaded driver base addresses
        auto resolveSymbol = [this](uint64_t addr) -> std::string {
            if (addr == 0) return "";
            for (const auto& mod : loadedModules) {
                // CRITICAL: Reject zero-base addresses - prevents false symbol matches
                if (mod.baseAddress == 0) continue;
                uint64_t sz = mod.size ? mod.size : 0x1000;
                if (addr >= mod.baseAddress && addr < mod.baseAddress + sz) {
                    uint64_t offset = addr - mod.baseAddress;
                    std::ostringstream ss;
                    ss << mod.name << " + 0x" << std::hex << offset;
                    return ss.str();
                }
            }
            return "";
        };

        if (!registers.valid) {
            if (dumpLoaded) {
                if (minidumpLoaded) {
                    if (minidumpExceptionAddress != 0) {
                        std::cout << "  [Minidump exception address: 0x" << std::hex
                                  << minidumpExceptionAddress << ", code 0x" << minidumpExceptionCode << "]\n";
                    }
                    std::cout << "  (Full stack backtrace unavailable: thread context was not parsed from dump)\n";
                    return false;
                }
                uint64_t faultAddr = dumpHeader.BugCheckParameter4 ? dumpHeader.BugCheckParameter4 : dumpHeader.BugCheckParameter1;
                if (faultAddr != 0) {
                    std::string sym = resolveSymbol(faultAddr);
                    std::cout << "  [Fault address from BugCheck parameter: 0x" << std::hex << faultAddr;
                    if (!sym.empty()) std::cout << " (" << CYAN << sym << RESET << ")";
                    std::cout << "]\n";
                    std::cout << "  (Full stack backtrace unavailable: raw thread context was not parsed from dump)\n";
                    return false;
                }
            }
            std::cout << "  [No call stack frames available for inactive target]\n";
            return false;
        }

        std::string frame0 = resolveSymbol(registers.rip);
        if (!frame0.empty()) {
            std::cout << "  #0  0x" << std::hex << registers.rip << " in " << CYAN << frame0 << RESET << "\n";
        } else {
            std::cout << "  #0  0x" << std::hex << registers.rip << " in " << CYAN << "instruction_pointer" << RESET << "\n";
        }

#ifdef _WIN64
        // For local user-mode execution context: perform authentic SEH unwind table stack walking
        if (localContextCaptured) {
            CONTEXT unwindCtx = localContext;
            DWORD64 imageBase = 0;
            int frameIdx = 1;
            const int kMaxFrames = 16;
            bool truncated = false;
            while (frameIdx < kMaxFrames) {
                PRUNTIME_FUNCTION pFunc = RtlLookupFunctionEntry(unwindCtx.Rip, &imageBase, NULL);
                if (!pFunc) break;
                PVOID handlerData = NULL;
                DWORD64 establisherFrame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, unwindCtx.Rip, pFunc, &unwindCtx, &handlerData, &establisherFrame, NULL);
                if (unwindCtx.Rip == 0) break;
                std::string sym = resolveSymbol(unwindCtx.Rip);
                if (!sym.empty()) {
                    std::cout << "  #" << frameIdx++ << "  0x" << std::hex << unwindCtx.Rip << " in " << CYAN << sym << RESET << "\n";
                } else {
                    break;
                }
            }
            // If we hit the frame cap and the stack still has a valid return context, note truncation
            if (frameIdx >= kMaxFrames && unwindCtx.Rip != 0) truncated = true;
            if (truncated) {
                std::cout << GRAY << "  ... (stack truncated at " << kMaxFrames << " frames)" << RESET << "\n";
            }
            return true;
        }
#endif

        // Authentic stack frame walk using frame pointer (RBP) chain
        int frameNum = 1;
        uint64_t curRbp = registers.rbp;
        uint64_t curRsp = registers.rsp;
        const int kMaxRbpFrames = 8;
        bool rbpTruncated = false;

        for (int i = 0; i < kMaxRbpFrames && curRbp != 0 && curRbp >= curRsp; ++i) {
            uint64_t retAddr = 0;
            uint64_t nextRbp = 0;
            if (ReadMemoryDirect(curRbp + 8, &retAddr, sizeof(retAddr)) && retAddr != 0) {
                std::string frameSym = resolveSymbol(retAddr);
                // Only print valid executable code addresses mapped in loaded modules (avoids raw stack pointer noise)
                if (!frameSym.empty()) {
                    std::cout << "  #" << frameNum++ << "  0x" << std::hex << retAddr << " in " 
                              << CYAN << frameSym << RESET << "\n";
                }
                if (ReadMemoryDirect(curRbp, &nextRbp, sizeof(nextRbp)) && nextRbp > curRbp) {
                    curRbp = nextRbp;
                    if (frameNum > kMaxRbpFrames) rbpTruncated = true;
                } else {
                    break;
                }
            } else {
                break;
            }
        }
        if (rbpTruncated) {
            std::cout << GRAY << "  ... (stack truncated at " << kMaxRbpFrames << " frames)" << RESET << "\n";
        }

        // Fallback: If stack memory was inaccessible or frameless, resolve RBP if set
        if (frameNum == 1 && registers.rbp != 0 && registers.rbp != registers.rip) {
            std::string frame1 = resolveSymbol(registers.rbp);
            if (!frame1.empty()) {
                std::cout << "  #1  0x" << std::hex << registers.rbp << " in " << CYAN << frame1 << RESET << "\n";
            }
        }
        return static_cast<bool>(std::cout);
    }

    bool PrintModules() {
        std::cout << BOLD << "Loaded Kernel Modules / Drivers (kldstat / lsmod):" << RESET << "\n";
        if (bsdCoreLoaded) {
            std::cout << "  [ELF core has " << bsdCoreInfo.loadSegmentCount
                      << " load segments; module-list parsing is not available.]\n";
            return false;
        }
        if (loadedModules.empty()) {
            std::cout << "  [No kernel modules enumerated. Attach to local or remote target first.]\n";
            return false;
        }

        std::cout << std::left << std::setw(8) << "  Index" << std::setw(22) << "Base Address" << std::setw(14) << "Size" << "Module Name\n";
        std::cout << "  ---------------------------------------------------------------------------------\n";
        size_t displayIndex = 0;
        for (size_t i = 0; i < loadedModules.size(); ++i) {
            // CRITICAL: Never display masked or invalid zero-base addresses
            if (loadedModules[i].baseAddress == 0) continue;

            std::cout << "  " << std::left << std::setw(6) << displayIndex++
                      << "0x" << std::hex << std::setw(18) << loadedModules[i].baseAddress;
            if (loadedModules[i].size > 0) {
                std::cout << "0x" << std::hex << std::setw(12) << loadedModules[i].size;
            } else {
                std::cout << std::left << std::setw(14) << "Unknown";
            }
            std::cout << CYAN << loadedModules[i].name << RESET;
            if (!loadedModules[i].path.empty() && loadedModules[i].path != loadedModules[i].name) {
                std::cout << GRAY << " (" << loadedModules[i].path << ")" << RESET;
            }
            std::cout << "\n";
        }
        std::cout << std::dec << std::setfill(' ');
        return static_cast<bool>(std::cout);
    }

    bool AnalyzeBugCheck() {
        std::cout << BOLD << RED << "[BSOD / KERNEL PANIC DIAGNOSTICS]" << RESET << "\n";
        if (bsdCoreLoaded) {
            std::cout << "  BSD ELF core: " << bsdCoreInfo.architecture << ", "
                      << bsdCoreInfo.programHeaderCount << " program headers, "
                      << bsdCoreInfo.noteRecordCount << " note records.\n";
            std::cout << "  BugCheck analysis is Windows-specific and is not applicable.\n";
            return true;
        }
        if (dumpLoaded) {
            if (minidumpLoaded) {
                std::cout << "  Minidump Exception Code: 0x" << std::hex << minidumpExceptionCode << "\n"
                          << "  Exception Address     : 0x" << minidumpExceptionAddress << std::dec << "\n"
                          << "  This exception record is not a Windows BugCheck record.\n";
                return true;
            }
            uint32_t code = dumpHeader.BugCheckCode;
            const BugCheckInfo* info = LookupBugCheck(code);
            std::cout << "  BugCheck Code: " << YELLOW << "0x" << std::hex << code << RESET;
            if (info) std::cout << " (" << BOLD << info->name << RESET << ")\n";
            else std::cout << "\n";

            if (info && info->description) {
                std::cout << "  Description  : " << info->description << "\n";
            }

            std::cout << "  Parameter 1  : 0x" << std::hex << dumpHeader.BugCheckParameter1;
            if (info && info->param1) std::cout << " (" << info->param1 << ")";
            std::cout << "\n";

            std::cout << "  Parameter 2  : 0x" << std::hex << dumpHeader.BugCheckParameter2;
            if (info && info->param2) std::cout << " (" << info->param2 << ")";
            std::cout << "\n";

            std::cout << "  Parameter 3  : 0x" << std::hex << dumpHeader.BugCheckParameter3;
            if (info && info->param3) std::cout << " (" << info->param3 << ")";
            std::cout << "\n";

            std::cout << "  Parameter 4  : 0x" << std::hex << dumpHeader.BugCheckParameter4;
            if (info && info->param4) std::cout << " (" << info->param4 << ")";
            std::cout << "\n";
            std::cout << std::dec;
        } else if (localContextCaptured) {
            std::cout << "  Target Status: Current-process user-mode registers are available; no kernel BugCheck state was captured.\n";
        } else {
            std::cout << "  Target Status: " << YELLOW << "No crash dump loaded. Use '--dump <file>' to analyze a crash dump." << RESET << "\n";
            return false;
        }
        return static_cast<bool>(std::cout);
    }

    bool HexDumpMemory(uint64_t addr, size_t bytes) {
        std::cout << BOLD << "Examine Memory at 0x" << std::hex << addr << " (" << std::dec << bytes << " bytes):" << RESET << "\n";
        
        std::vector<uint8_t> memory_bytes(bytes, 0);
        if (!ReadMemoryDirect(addr, memory_bytes.data(), bytes)) {
            std::cout << RED << "[-] Memory read failed at 0x" << std::hex << addr 
                      << ": Address unmapped, page fault, or kernel memory access restricted without kernel debugger." 
                      << RESET << "\n";
            return false;
        }

        for (size_t i = 0; i < bytes; i += 16) {
            std::cout << "  " << std::right << std::hex << std::setw(16) << std::setfill('0') << (addr + i) << ":  ";
            for (size_t j = 0; j < 16; ++j) {
                if (i + j < bytes) {
                    uint8_t byteVal = memory_bytes[i + j];
                    std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(byteVal) << " ";
                } else { std::cout << "   "; }
            }
            std::cout << " ";
            for (size_t j = 0; j < 16; ++j) {
                if (i + j < bytes) {
                    char c = static_cast<char>(memory_bytes[i + j]);
                    std::cout << (isprint(static_cast<unsigned char>(c)) ? c : '.');
                }
            }
            std::cout << "\n";
        }
        std::cout << std::dec << std::setfill(' ');
        return static_cast<bool>(std::cout);
    }

    bool StepOrContinue(const std::string& action) {
        if (transport && transport->IsConnected()) {
            std::string pkt = GdbRspProtocol::FormatPacket(action);
            if (!transport->Send(pkt)) {
                std::cerr << RED << "[-] Failed to send command to remote target." << RESET << "\n";
                return false;
            }
            std::string reply;
            if (transport->Receive(reply)) {
                std::cout << GREEN << "[+] Target resumed (" << action << "). Response: " << reply << RESET << "\n";
                return QueryRemoteGdbState();
            } else {
                std::cerr << RED << "[-] Failed to receive response from remote target." << RESET << "\n";
                return false;
            }
        } else {
            std::cout << RED << "[-] Target is not currently executing in a remote GDB session." << RESET << "\n";
            return false;
        }
    }
};

KgdbEngine::KgdbEngine() : impl_(std::make_unique<Impl>()) {}
KgdbEngine::~KgdbEngine() = default;

bool KgdbEngine::IsTargetActive() const { return impl_->IsTargetActive(); }
std::string KgdbEngine::GetActiveTarget() const { return impl_->GetActiveTarget(); }
bool KgdbEngine::AttachLocal() { return impl_->AttachLocal(); }
bool KgdbEngine::AttachRemoteWin(const std::string& target) { return impl_->AttachRemoteWin(target); }
bool KgdbEngine::AttachAzure(const std::string& target) { return impl_->AttachAzure(target); }
bool KgdbEngine::AttachBsd(const std::string& target) { return impl_->AttachBsd(target); }
bool KgdbEngine::AttachWsl(const std::string& distro) { return impl_->AttachWsl(distro); }
bool KgdbEngine::AttachHyperV(const std::string& pipeName) { return impl_->AttachHyperV(pipeName); }
bool KgdbEngine::AttachRemoteTcp(const std::string& host, int port) { return impl_->AttachRemoteTcp(host, port); }
bool KgdbEngine::LoadDumpFile(const std::string& path) { return impl_->LoadDumpFile(path); }
bool KgdbEngine::PrintRegisters() { return impl_->PrintRegisters(); }
bool KgdbEngine::PrintBacktrace() { return impl_->PrintBacktrace(); }
bool KgdbEngine::PrintModules() { return impl_->PrintModules(); }
bool KgdbEngine::AnalyzeBugCheck() { return impl_->AnalyzeBugCheck(); }
bool KgdbEngine::HexDumpMemory(uint64_t address, size_t bytes) { return impl_->HexDumpMemory(address, bytes); }
bool KgdbEngine::StepOrContinue(const std::string& action) { return impl_->StepOrContinue(action); }
