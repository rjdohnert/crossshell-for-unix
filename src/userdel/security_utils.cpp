#include "security_utils.hpp"

#include <limits>

namespace {

std::wstring FormatSystemError(DWORD error) {
    LPWSTR message = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring result;
    if (length != 0 && message != nullptr) {
        std::wstring_view text(message, length);
        const size_t first = text.find_first_not_of(L" \t\r\n");
        if (first != std::wstring_view::npos) {
            const size_t last = text.find_last_not_of(L" \t\r\n");
            result.assign(text.substr(first, last - first + 1));
        }
    }
    if (message != nullptr) {
        LocalFree(message);
    }
    if (result.empty()) {
        result = L"Windows error " + std::to_wstring(error);
    }
    return result;
}

bool SameName(std::wstring_view left, std::wstring_view right) {
    return left.size() <= static_cast<size_t>(std::numeric_limits<int>::max()) &&
           right.size() <= static_cast<size_t>(std::numeric_limits<int>::max()) &&
           CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                right.data(), static_cast<int>(right.size()),
                                TRUE) == CSTR_EQUAL;
}

}  // namespace

bool SecurityUtils::GetLocalComputerName(std::wstring& computerName,
                                        std::wstring& error) {
    std::vector<wchar_t> buffer(MAX_COMPUTERNAME_LENGTH + 1);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetComputerNameW(buffer.data(), &length)) {
        error = L"Unable to determine the local computer name: " +
                FormatSystemError(GetLastError());
        return false;
    }
    computerName.assign(buffer.data(), length);
    return true;
}

bool SecurityUtils::GetUserSidString(const std::wstring& username,
                                     std::wstring& sidString,
                                     std::wstring& error) {
    std::wstring computerName;
    if (!GetLocalComputerName(computerName, error)) {
        return false;
    }
    const std::wstring qualifiedName = computerName + L"\\" + username;

    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE sidType{};
    SetLastError(ERROR_SUCCESS);
    const BOOL querySucceeded =
        LookupAccountNameW(nullptr, qualifiedName.c_str(), nullptr, &sidSize,
                           nullptr, &domainSize, &sidType);
    const DWORD queryError = GetLastError();
    if (querySucceeded || queryError != ERROR_INSUFFICIENT_BUFFER ||
        sidSize == 0 || domainSize == 0) {
        error = L"Unable to resolve the local account: " +
                FormatSystemError(querySucceeded ? ERROR_INVALID_DATA
                                                : queryError);
        return false;
    }

    std::vector<BYTE> sid(sidSize);
    std::vector<wchar_t> domain(domainSize);
    if (!LookupAccountNameW(
            nullptr, qualifiedName.c_str(), sid.data(), &sidSize,
            domain.empty() ? nullptr : domain.data(), &domainSize, &sidType)) {
        error = L"Unable to resolve the local account: " +
                FormatSystemError(GetLastError());
        return false;
    }

    const std::wstring resolvedDomain(domain.data());
    if (!SameName(resolvedDomain, computerName)) {
        error = L"Resolved account is not in the local account database.";
        return false;
    }

    LPWSTR sidText = nullptr;
    if (!ConvertSidToStringSidW(sid.data(), &sidText)) {
        error = L"Unable to format the local account SID: " +
                FormatSystemError(GetLastError());
        return false;
    }
    sidString.assign(sidText);
    LocalFree(sidText);
    return true;
}

bool SecurityUtils::IsCurrentUser(const std::wstring& sidString,
                                  std::wstring& error) {
    error.clear();
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        error = L"Unable to inspect the current account token: " +
                FormatSystemError(GetLastError());
        return false;
    }

    DWORD required = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &required);
    const DWORD queryError = GetLastError();
    if (queryError != ERROR_INSUFFICIENT_BUFFER || required == 0) {
        CloseHandle(token);
        error = L"Unable to inspect the current account token: " +
                FormatSystemError(queryError);
        return false;
    }

    std::vector<BYTE> buffer(required);
    if (!GetTokenInformation(token, TokenUser, buffer.data(), required,
                             &required)) {
        const DWORD tokenError = GetLastError();
        CloseHandle(token);
        error = L"Unable to inspect the current account token: " +
                FormatSystemError(tokenError);
        return false;
    }
    CloseHandle(token);

    LPWSTR currentSid = nullptr;
    const auto* tokenUser = reinterpret_cast<const TOKEN_USER*>(buffer.data());
    if (!ConvertSidToStringSidW(tokenUser->User.Sid, &currentSid)) {
        error = L"Unable to format the current account SID: " +
                FormatSystemError(GetLastError());
        return false;
    }
    const bool isCurrent = SameName(currentSid, sidString);
    LocalFree(currentSid);
    return isCurrent;
}
