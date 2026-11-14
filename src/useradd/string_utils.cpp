#include "string_utils.hpp"

#include <limits>

bool StringUtils::ToWideUtf8(std::string_view input, std::wstring& output,
                             std::wstring& error) {
    output.clear();
    if (input.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        input.find('\0') != std::string_view::npos) {
        error = L"Input contains a NUL byte or exceeds the supported length.";
        return false;
    }
    if (input.empty()) {
        return true;
    }

    const int inputLength = static_cast<int>(input.size());
    const int required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                              input.data(), inputLength,
                                              nullptr, 0);
    if (required == 0) {
        error = L"Input is not valid UTF-8.";
        return false;
    }

    output.resize(static_cast<size_t>(required));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            inputLength, output.data(), required) == 0) {
        output.clear();
        error = L"Input is not valid UTF-8.";
        return false;
    }
    return true;
}

std::wstring StringUtils::Trim(std::wstring_view text) {
    constexpr std::wstring_view whitespace = L" \t\r\n";
    const size_t first = text.find_first_not_of(whitespace);
    if (first == std::wstring_view::npos) {
        return {};
    }
    const size_t last = text.find_last_not_of(whitespace);
    return std::wstring(text.substr(first, last - first + 1));
}

bool StringUtils::ParseGroupList(std::wstring_view text,
                                 std::vector<std::wstring>& groups,
                                 std::wstring& error) {
    groups.clear();
    if (Trim(text).empty()) {
        return true;
    }

    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find(L',', start);
        const size_t length = end == std::wstring_view::npos
                                  ? text.size() - start
                                  : end - start;
        std::wstring group = Trim(text.substr(start, length));
        if (group.empty()) {
            error = L"Group lists cannot contain empty entries.";
            groups.clear();
            return false;
        }
        groups.push_back(std::move(group));
        if (end == std::wstring_view::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

bool StringUtils::ParseExpirationDate(std::wstring_view text, DWORD& expiration,
                                      std::wstring& error) {
    if (text.size() == 5 &&
        CompareStringOrdinal(text.data(), static_cast<int>(text.size()),
                             L"NEVER", 5, TRUE) == CSTR_EQUAL) {
        expiration = TIMEQ_FOREVER;
        return true;
    }

    if (text.size() != 10 || text[4] != L'-' || text[7] != L'-') {
        error = L"Expiration date must be YYYY-MM-DD or NEVER.";
        return false;
    }

    const auto parseDigits = [text](size_t start, size_t count,
                                    WORD& value) {
        unsigned int parsed = 0;
        for (size_t i = start; i < start + count; ++i) {
            if (text[i] < L'0' || text[i] > L'9') {
                return false;
            }
            parsed = parsed * 10 + static_cast<unsigned int>(text[i] - L'0');
        }
        if (parsed > std::numeric_limits<WORD>::max()) {
            return false;
        }
        value = static_cast<WORD>(parsed);
        return true;
    };

    SYSTEMTIME date{};
    if (!parseDigits(0, 4, date.wYear) ||
        !parseDigits(5, 2, date.wMonth) ||
        !parseDigits(8, 2, date.wDay)) {
        error = L"Expiration date must contain numeric year, month, and day.";
        return false;
    }
    date.wHour = 0;
    date.wMinute = 0;
    date.wSecond = 0;
    date.wMilliseconds = 0;

    FILETIME fileTime{};
    if (!SystemTimeToFileTime(&date, &fileTime)) {
        error = L"Expiration date is not a valid calendar date.";
        return false;
    }

    ULARGE_INTEGER ticks{};
    ticks.LowPart = fileTime.dwLowDateTime;
    ticks.HighPart = fileTime.dwHighDateTime;
    constexpr ULONGLONG windowsToUnixEpoch = 116444736000000000ULL;
    constexpr ULONGLONG ticksPerSecond = 10000000ULL;
    if (ticks.QuadPart < windowsToUnixEpoch) {
        error = L"Expiration dates before 1970 are not supported.";
        return false;
    }
    const ULONGLONG seconds =
        (ticks.QuadPart - windowsToUnixEpoch) / ticksPerSecond;
    if (seconds >= TIMEQ_FOREVER) {
        error = L"Expiration date is outside the supported range.";
        return false;
    }
    expiration = static_cast<DWORD>(seconds);
    return true;
}

std::wstring StringUtils::SafeText(std::wstring_view text) {
    std::wstring safe(text);
    for (wchar_t& character : safe) {
        if (character < L' ' || character == 0x7f) {
            character = L'?';
        }
    }
    return safe;
}

void StringUtils::SecureClear(std::string& value) noexcept {
    if (!value.empty()) {
        SecureZeroMemory(value.data(), value.size());
        value.clear();
    }
}

void StringUtils::SecureClear(std::wstring& value) noexcept {
    if (!value.empty()) {
        SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
        value.clear();
    }
}
