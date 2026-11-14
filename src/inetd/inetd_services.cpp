#include "inetd_services.hpp"

#include "inetd_logger.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <ctime>
#include <functional>
#include <system_error>
#include <thread>

namespace {

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = nullptr) : handle_(handle) {}
    ~ScopedHandle() { Close(); }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    HANDLE* Receive() {
        Close();
        return &handle_;
    }
    HANDLE Get() const { return handle_; }
    HANDLE Release() {
        HANDLE handle = handle_;
        handle_ = nullptr;
        return handle;
    }
    void Close() {
        if (handle_ && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = nullptr;
        }
    }
private:
    HANDLE handle_ = nullptr;
};

class AttributeList {
public:
    ~AttributeList() {
        if (initialized_) DeleteProcThreadAttributeList(list_);
    }
    bool Initialize(std::vector<BYTE>& storage) {
        SIZE_T size = 0;
        SetLastError(ERROR_SUCCESS);
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return false;
        storage.resize(size);
        list_ = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        initialized_ = InitializeProcThreadAttributeList(list_, 1, 0, &size) != FALSE;
        return initialized_;
    }
    LPPROC_THREAD_ATTRIBUTE_LIST Get() const { return list_; }
private:
    LPPROC_THREAD_ATTRIBUTE_LIST list_ = nullptr;
    bool initialized_ = false;
};

bool SendAll(SOCKET socket, const char* data, size_t length) {
    size_t sent = 0;
    while (sent < length) {
        const int amount = send(socket, data + sent, static_cast<int>(std::min(length - sent, static_cast<size_t>(INT_MAX))), 0);
        if (amount == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEINTR) continue;
            return false;
        }
        if (amount == 0) return false;
        sent += static_cast<size_t>(amount);
    }
    return true;
}

bool Utf8ToWide(const std::string& input, std::wstring& output) {
    if (input.empty()) {
        output.clear();
        return true;
    }
    if (input.size() > static_cast<size_t>(INT_MAX)) return false;
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                                         static_cast<int>(input.size()), nullptr, 0);
    if (!size) return false;
    output.resize(static_cast<size_t>(size));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                               static_cast<int>(input.size()), output.data(), size) != 0;
}

std::wstring QuoteArgument(const std::wstring& argument) {
    if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) return argument;
    std::wstring quoted = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : argument) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        if (ch == L'"') {
            quoted.append(slashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
        } else {
            quoted.append(slashes, L'\\');
            quoted.push_back(ch);
        }
        slashes = 0;
    }
    quoted.append(slashes * 2, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

void PumpSocketToChild(SOCKET socket, HANDLE childInput, std::atomic<bool>& stop) {
    ScopedHandle input(childInput);
    char buffer[8192];
    while (!stop.load()) {
        const int received = recv(socket, buffer, sizeof(buffer), 0);
        if (received == 0) break;
        if (received == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEINTR) continue;
            stop.store(true);
            break;
        }
        int offset = 0;
        while (offset < received && !stop.load()) {
            DWORD written = 0;
            if (!WriteFile(input.Get(), buffer + offset, static_cast<DWORD>(received - offset), &written, nullptr) ||
                written == 0) {
                stop.store(true);
                shutdown(socket, SD_BOTH);
                break;
            }
            offset += static_cast<int>(written);
        }
    }
}

void PumpChildToSocket(HANDLE childOutput, SOCKET socket, std::atomic<bool>& stop) {
    ScopedHandle output(childOutput);
    char buffer[8192];
    for (;;) {
        DWORD received = 0;
        if (!ReadFile(output.Get(), buffer, sizeof(buffer), &received, nullptr) || received == 0) break;
        if (!SendAll(socket, buffer, received)) {
            stop.store(true);
            shutdown(socket, SD_BOTH);
            break;
        }
    }
    shutdown(socket, SD_SEND);
}

}

void InetdServices::HandleTcp(SOCKET client, const InetdService& service) {
    if (service.handler == "echo") {
        char buffer[8192];
        for (;;) {
            const int received = recv(client, buffer, sizeof(buffer), 0);
            if (received == 0) break;
            if (received == SOCKET_ERROR) {
                if (WSAGetLastError() == WSAEINTR) continue;
                InetdLogger::Instance().Log(InetdLogLevel::Warning, "TCP echo receive failed: " +
                                            std::to_string(WSAGetLastError()));
                break;
            }
            if (!SendAll(client, buffer, static_cast<size_t>(received))) break;
        }
    } else if (service.handler == "daytime") {
        const std::time_t now = std::time(nullptr);
        char timeText[64]{};
        if (ctime_s(timeText, sizeof(timeText), &now) == 0) {
            SendAll(client, timeText, std::char_traits<char>::length(timeText));
        }
    } else if (service.handler == "discard") {
        char buffer[8192];
        while (recv(client, buffer, sizeof(buffer), 0) > 0) {}
    }
}

void InetdServices::HandleUdp(SOCKET listener, const std::string& serviceName) {
    char buffer[2048];
    sockaddr_storage clientAddress{};
    int addressLength = sizeof(clientAddress);
    const int received = recvfrom(listener, buffer, sizeof(buffer), 0,
                                  reinterpret_cast<sockaddr*>(&clientAddress), &addressLength);
    if (received == SOCKET_ERROR) {
        InetdLogger::Instance().Log(InetdLogLevel::Warning, "UDP receive failed: " +
                                    std::to_string(WSAGetLastError()));
        return;
    }
    if (serviceName == "echo") {
        if (sendto(listener, buffer, received, 0, reinterpret_cast<sockaddr*>(&clientAddress),
                   addressLength) == SOCKET_ERROR) {
            InetdLogger::Instance().Log(InetdLogLevel::Warning, "UDP echo send failed: " +
                                        std::to_string(WSAGetLastError()));
        }
    } else if (serviceName == "daytime") {
        const std::time_t now = std::time(nullptr);
        char timeText[64]{};
        if (ctime_s(timeText, sizeof(timeText), &now) == 0 &&
            sendto(listener, timeText, static_cast<int>(std::char_traits<char>::length(timeText)), 0,
                   reinterpret_cast<sockaddr*>(&clientAddress), addressLength) == SOCKET_ERROR) {
            InetdLogger::Instance().Log(InetdLogLevel::Warning, "UDP daytime send failed: " +
                                        std::to_string(WSAGetLastError()));
        }
    }
}

void InetdServices::LaunchTcp(SOCKET client, const InetdService& service) {
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    ScopedHandle childInputRead;
    ScopedHandle parentInputWrite;
    ScopedHandle parentOutputRead;
    ScopedHandle childOutputWrite;
    if (!CreatePipe(childInputRead.Receive(), parentInputWrite.Receive(), &security, 0) ||
        !CreatePipe(parentOutputRead.Receive(), childOutputWrite.Receive(), &security, 0)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "pipe creation failed for '" + service.name +
                                    "' (Windows error " + std::to_string(GetLastError()) + ")");
        return;
    }
    if (!SetHandleInformation(parentInputWrite.Get(), HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(parentOutputRead.Get(), HANDLE_FLAG_INHERIT, 0)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "pipe inheritance setup failed for '" + service.name +
                                    "' (Windows error " + std::to_string(GetLastError()) + ")");
        return;
    }

    std::vector<BYTE> attributeStorage;
    AttributeList attributes;
    if (!attributes.Initialize(attributeStorage)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "process attribute initialization failed (Windows error " +
                                    std::to_string(GetLastError()) + ")");
        return;
    }
    HANDLE inheritedHandles[] = { childInputRead.Get(), childOutputWrite.Get() };
    if (!UpdateProcThreadAttribute(attributes.Get(), 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   inheritedHandles, sizeof(inheritedHandles), nullptr, nullptr)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "process handle-list setup failed (Windows error " +
                                    std::to_string(GetLastError()) + ")");
        return;
    }

    std::wstring program;
    if (!Utf8ToWide(service.program, program)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "service executable path is not valid UTF-8: " +
                                    service.program);
        return;
    }
    std::wstring commandLine = QuoteArgument(program);
    for (const std::string& argument : service.arguments) {
        std::wstring wideArgument;
        if (!Utf8ToWide(argument, wideArgument)) {
            InetdLogger::Instance().Log(InetdLogLevel::Error, "service argument is not valid UTF-8");
            return;
        }
        commandLine.push_back(L' ');
        commandLine += QuoteArgument(wideArgument);
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childInputRead.Get();
    startup.StartupInfo.hStdOutput = childOutputWrite.Get();
    startup.StartupInfo.hStdError = childOutputWrite.Get();
    startup.lpAttributeList = attributes.Get();
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "failed to launch '" + service.program +
                                    "' (Windows error " + std::to_string(GetLastError()) + ")");
        return;
    }
    ScopedHandle processHandle(process.hProcess);
    ScopedHandle threadHandle(process.hThread);
    childInputRead.Close();
    childOutputWrite.Close();

    std::atomic<bool> stop{false};
    std::thread inputPump;
    std::thread outputPump;
    HANDLE inputHandle = parentInputWrite.Release();
    HANDLE outputHandle = parentOutputRead.Release();
    try {
        inputPump = std::thread(PumpSocketToChild, client, inputHandle, std::ref(stop));
        outputPump = std::thread(PumpChildToSocket, outputHandle, client, std::ref(stop));
    } catch (const std::system_error& exception) {
        stop.store(true);
        shutdown(client, SD_BOTH);
        TerminateProcess(processHandle.Get(), ERROR_CANCELLED);
        if (inputPump.joinable()) {
            CancelSynchronousIo(inputPump.native_handle());
            inputPump.join();
        } else if (inputHandle) {
            CloseHandle(inputHandle);
        }
        if (outputPump.joinable()) {
            CancelSynchronousIo(outputPump.native_handle());
            outputPump.join();
        } else if (outputHandle) {
            CloseHandle(outputHandle);
        }
        InetdLogger::Instance().Log(InetdLogLevel::Error, "failed to start service I/O workers: " +
                                    std::string(exception.what()));
        return;
    }

    auto shutdownDeadline = std::chrono::steady_clock::time_point::max();
    DWORD waitStatus = WAIT_TIMEOUT;
    for (;;) {
        waitStatus = WaitForSingleObject(processHandle.Get(), 250);
        if (waitStatus == WAIT_OBJECT_0 || waitStatus == WAIT_FAILED) break;
        if (stop.load()) {
            if (shutdownDeadline == std::chrono::steady_clock::time_point::max()) {
                shutdownDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            } else if (std::chrono::steady_clock::now() >= shutdownDeadline) {
                TerminateProcess(processHandle.Get(), ERROR_CANCELLED);
                waitStatus = WaitForSingleObject(processHandle.Get(), 5000);
                break;
            }
        }
    }
    stop.store(true);
    shutdown(client, SD_BOTH);
    CancelSynchronousIo(inputPump.native_handle());
    CancelSynchronousIo(outputPump.native_handle());
    if (inputPump.joinable()) inputPump.join();
    if (outputPump.joinable()) outputPump.join();
    if (waitStatus != WAIT_OBJECT_0) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "waiting for service '" + service.name +
                                    "' failed (Windows error " + std::to_string(GetLastError()) + ")");
    }
}
