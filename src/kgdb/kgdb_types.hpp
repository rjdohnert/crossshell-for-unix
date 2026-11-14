#pragma once

#include <winsock2.h>
#include <windows.h>

#include <cstdint>
#include <string>

extern std::string RESET;
extern std::string BOLD;
extern std::string GREEN;
extern std::string CYAN;
extern std::string YELLOW;
extern std::string RED;
extern std::string MAGENTA;
extern std::string GRAY;

void DisableColor();
bool ParsePortNumber(const std::string& text, int& port);
bool ParseHostPort(const std::string& input, std::string& host, int& port, int defaultPort);
bool EnableDebugPrivilege();
void EnableVTMode();

class WsaContext {
public:
    WsaContext();
    ~WsaContext();
    WsaContext(const WsaContext&) = delete;
    WsaContext& operator=(const WsaContext&) = delete;
    bool IsReady() const;

private:
    WSADATA wsaData_{};
    bool initialized_{false};
};

#pragma pack(push, 1)
struct DUMP_HEADER64 {
    uint32_t Signature{};
    uint32_t ValidDump{};
    uint32_t MajorVersion{};
    uint32_t MinorVersion{};
    uint64_t DirectoryTableBase{};
    uint64_t PfnDataBase{};
    uint64_t PsLoadedModuleList{};
    uint64_t PsActiveProcessHead{};
    uint32_t MachineImageType{};
    uint32_t NumberProcessors{};
    uint32_t BugCheckCode{};
    uint64_t BugCheckParameter1{};
    uint64_t BugCheckParameter2{};
    uint64_t BugCheckParameter3{};
    uint64_t BugCheckParameter4{};
    char VersionUser[32]{};
    uint64_t KdDebuggerDataBlock{};
};
struct MINIDUMP_LOCATION_DESCRIPTOR_LITE { uint32_t DataSize{}; uint32_t Rva{}; };
struct MINIDUMP_HEADER_LITE {
    uint32_t Signature{}; uint32_t Version{}; uint32_t NumberOfStreams{};
    uint32_t StreamDirectoryRva{}; uint32_t CheckSum{}; uint32_t TimeDateStamp{}; uint64_t Flags{};
};
struct MINIDUMP_DIRECTORY_LITE { uint32_t StreamType{}; MINIDUMP_LOCATION_DESCRIPTOR_LITE Location{}; };
struct MINIDUMP_MODULE_LITE {
    uint64_t BaseOfImage{}; uint32_t SizeOfImage{}; uint32_t CheckSum{}; uint32_t TimeDateStamp{};
    uint32_t ModuleNameRva{}; uint8_t VersionInfo[52]{};
    MINIDUMP_LOCATION_DESCRIPTOR_LITE CvRecord{}; MINIDUMP_LOCATION_DESCRIPTOR_LITE MiscRecord{};
    uint64_t Reserved0{}; uint64_t Reserved1{};
};
struct MINIDUMP_EXCEPTION_STREAM_LITE {
    uint32_t ThreadId{}; uint32_t Alignment{}; uint32_t ExceptionCode{}; uint32_t ExceptionFlags{};
    uint64_t ExceptionRecord{}; uint64_t ExceptionAddress{}; uint32_t NumberParameters{};
    uint32_t UnusedAlignment{}; uint64_t ExceptionInformation[15]{};
    MINIDUMP_LOCATION_DESCRIPTOR_LITE ThreadContext{};
};
struct MINIDUMP_SYSTEM_INFO_LITE {
    uint16_t ProcessorArchitecture{}; uint16_t ProcessorLevel{}; uint16_t ProcessorRevision{};
    uint8_t NumberOfProcessors{}; uint8_t ProductType{}; uint32_t MajorVersion{};
    uint32_t MinorVersion{}; uint32_t BuildNumber{}; uint32_t PlatformId{};
    uint32_t CsdVersionRva{}; uint16_t SuiteMask{}; uint16_t Reserved2{}; uint8_t CpuInformation[24]{};
};
#pragma pack(pop)

struct CpuContext64 {
    uint64_t rax{}, rbx{}, rcx{}, rdx{}, rsi{}, rdi{}, rbp{}, rsp{};
    uint64_t r8{}, r9{}, r10{}, r11{}, r12{}, r13{}, r14{}, r15{};
    uint64_t rip{}, rflags{};
    uint16_t cs{}, ss{}, ds{}, es{}, fs{}, gs{};
    bool valid{false};
};

struct KernelModule {
    std::string name;
    uint64_t baseAddress{};
    uint32_t size{};
    std::string path;
};

using NTSTATUS = LONG;
typedef struct _RTL_PROCESS_MODULE_INFORMATION {
    HANDLE Section; PVOID MappedBase; PVOID ImageBase; ULONG ImageSize; ULONG Flags;
    USHORT LoadOrderIndex; USHORT InitOrderIndex; USHORT LoadCount; USHORT OffsetToFileName;
    UCHAR FullPathName[256];
} RTL_PROCESS_MODULE_INFORMATION, *PRTL_PROCESS_MODULE_INFORMATION;
typedef struct _RTL_PROCESS_MODULES {
    ULONG NumberOfModules;
    RTL_PROCESS_MODULE_INFORMATION Modules[1];
} RTL_PROCESS_MODULES, *PRTL_PROCESS_MODULES;
typedef NTSTATUS(NTAPI* pfnNtQuerySystemInformation)(
    ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength, PULONG ReturnLength);
