#pragma once

#include <windows.h>
#include <winevt.h>

#include <string>

class ScopedEvtHandle {
public:
    explicit ScopedEvtHandle(EVT_HANDLE handle = nullptr) noexcept;
    ~ScopedEvtHandle();
    ScopedEvtHandle(const ScopedEvtHandle&) = delete;
    ScopedEvtHandle& operator=(const ScopedEvtHandle&) = delete;
    ScopedEvtHandle(ScopedEvtHandle&& other) noexcept;
    ScopedEvtHandle& operator=(ScopedEvtHandle&& other) noexcept;

    EVT_HANDLE get() const noexcept;

private:
    EVT_HANDLE handle_;
};

struct EventRecord {
    DWORD eventId{0};
    ULONGLONG timestamp{0};
    std::wstring username;
    std::wstring logonId;
    DWORD logonType{0};
    std::wstring ipOrHost;
};

struct DisplayRecord {
    std::wstring username;
    std::wstring tty;
    std::wstring host;
    ULONGLONG loginTime{0};
    ULONGLONG logoutTime{0};
    bool stillLoggedIn{false};
    bool stillRunning{false};
    bool wasShutdownTerminated{false};
};
