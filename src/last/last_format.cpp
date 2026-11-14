#include "last_format.hpp"

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <unordered_set>
#include <utility>
#include <vector>

std::string WStrToStr(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), result.data(), size, nullptr, nullptr) != size) return {};
    return result;
}

namespace {
std::wstring decodeXmlEntities(std::wstring text) {
    const std::pair<const wchar_t*, wchar_t> entities[] = {
        {L"&amp;", L'&'}, {L"&lt;", L'<'}, {L"&gt;", L'>'},
        {L"&quot;", L'"'}, {L"&apos;", L'\''}
    };
    for (const auto& entity : entities) {
        size_t pos = 0;
        while ((pos = text.find(entity.first, pos)) != std::wstring::npos) {
            text.replace(pos, std::wcslen(entity.first), 1, entity.second);
            ++pos;
        }
    }
    return text;
}

bool readDigits(const std::wstring& text, size_t& pos, size_t count, unsigned& value) {
    if (pos + count > text.size()) return false;
    value = 0;
    for (size_t i = 0; i < count; ++i) {
        const wchar_t ch = text[pos++];
        if (ch < L'0' || ch > L'9') return false;
        value = value * 10 + static_cast<unsigned>(ch - L'0');
    }
    return true;
}
}

std::wstring ExtractXmlTag(const std::wstring& xml, const std::wstring& tag) {
    const std::wstring open = L"<" + tag + L">";
    const size_t startTag = xml.find(open);
    if (startTag == std::wstring::npos) return {};
    const size_t start = startTag + open.size();
    const size_t end = xml.find(L"</" + tag + L">", start);
    if (end == std::wstring::npos) return {};
    return decodeXmlEntities(xml.substr(start, end - start));
}

std::wstring ExtractXmlAttr(const std::wstring& xml, const std::wstring& tag, const std::wstring& attr) {
    const size_t tagPos = xml.find(L"<" + tag);
    if (tagPos == std::wstring::npos) return {};
    const size_t tagEnd = xml.find(L'>', tagPos);
    if (tagEnd == std::wstring::npos) return {};
    const std::wstring element = xml.substr(tagPos, tagEnd - tagPos);
    for (wchar_t quote : {L'\'', L'"'}) {
        const std::wstring key = attr + L"=" + quote;
        const size_t attrPos = element.find(key);
        if (attrPos == std::wstring::npos) continue;
        const size_t start = attrPos + key.size();
        const size_t end = element.find(quote, start);
        if (end != std::wstring::npos) return decodeXmlEntities(element.substr(start, end - start));
    }
    return {};
}

std::wstring ExtractXmlData(const std::wstring& xml, const std::wstring& name) {
    const std::wstring keySingle = L"Name='" + name + L"'";
    const std::wstring keyDouble = L"Name=\"" + name + L"\"";
    size_t pos = xml.find(keySingle);
    if (pos == std::wstring::npos) pos = xml.find(keyDouble);
    if (pos == std::wstring::npos) return {};
    const size_t startTag = xml.find(L'>', pos);
    if (startTag == std::wstring::npos) return {};
    const size_t start = startTag + 1;
    const size_t end = xml.find(L"</Data>", start);
    if (end == std::wstring::npos) return {};
    return decodeXmlEntities(xml.substr(start, end - start));
}

ULONGLONG ISO8601ToTimestamp(const std::wstring& text) {
    size_t pos = 0;
    unsigned year, month, day, hour, minute, second;
    if (!readDigits(text, pos, 4, year) || pos >= text.size() || text[pos++] != L'-' ||
        !readDigits(text, pos, 2, month) || pos >= text.size() || text[pos++] != L'-' ||
        !readDigits(text, pos, 2, day) || pos >= text.size() || text[pos++] != L'T' ||
        !readDigits(text, pos, 2, hour) || pos >= text.size() || text[pos++] != L':' ||
        !readDigits(text, pos, 2, minute) || pos >= text.size() || text[pos++] != L':' ||
        !readDigits(text, pos, 2, second)) return 0;

    if (pos < text.size() && text[pos] == L'.') {
        ++pos;
        const size_t fractionStart = pos;
        while (pos < text.size() && text[pos] >= L'0' && text[pos] <= L'9') ++pos;
        if (pos == fractionStart) return 0;
    }

    int offsetMinutes = 0;
    if (pos < text.size() && (text[pos] == L'+' || text[pos] == L'-')) {
        const bool positiveOffset = text[pos++] == L'+';
        unsigned offsetHour, offsetMinute;
        if (!readDigits(text, pos, 2, offsetHour) || pos >= text.size() || text[pos++] != L':' ||
            !readDigits(text, pos, 2, offsetMinute) || offsetHour > 23 || offsetMinute > 59) return 0;
        offsetMinutes = static_cast<int>(offsetHour * 60 + offsetMinute);
        if (!positiveOffset) offsetMinutes = -offsetMinutes;
    } else if (pos < text.size() && text[pos] == L'Z') {
        ++pos;
    }
    if (pos != text.size() || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 59) return 0;

    SYSTEMTIME time{};
    time.wYear = static_cast<WORD>(year);
    time.wMonth = static_cast<WORD>(month);
    time.wDay = static_cast<WORD>(day);
    time.wHour = static_cast<WORD>(hour);
    time.wMinute = static_cast<WORD>(minute);
    time.wSecond = static_cast<WORD>(second);
    FILETIME fileTime{};
    if (!SystemTimeToFileTime(&time, &fileTime)) return 0;
    ULONGLONG ticks = (static_cast<ULONGLONG>(fileTime.dwHighDateTime) << 32) | fileTime.dwLowDateTime;
    const LONGLONG adjustment = static_cast<LONGLONG>(offsetMinutes) * 60 * 10000000;
    if ((adjustment > 0 && ticks < static_cast<ULONGLONG>(adjustment)) ||
        (adjustment < 0 && ticks > UINT64_MAX - static_cast<ULONGLONG>(-adjustment))) return 0;
    return static_cast<ULONGLONG>(static_cast<LONGLONG>(ticks) - adjustment);
}

std::string FormatTime(ULONGLONG timestamp) {
    FILETIME fileTime{static_cast<DWORD>(timestamp), static_cast<DWORD>(timestamp >> 32)};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&fileTime, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};

    static const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s %s %2d %02d:%02d",
        days[local.wDayOfWeek % 7], months[(local.wMonth - 1) % 12],
        local.wDay, local.wHour, local.wMinute);
    return buffer;
}

std::string FormatDuration(ULONGLONG start, ULONGLONG end) {
    if (end <= start) return "(00:00)";
    const ULONGLONG seconds = (end - start) / 10000000ULL;
    const ULONGLONG days = seconds / 86400;
    const ULONGLONG hours = (seconds % 86400) / 3600;
    const ULONGLONG minutes = (seconds % 3600) / 60;
    char buffer[32];
    if (days) std::snprintf(buffer, sizeof(buffer), "(%llud+%02llu:%02llu)", days, hours, minutes);
    else std::snprintf(buffer, sizeof(buffer), "(%02llu:%02llu)", hours, minutes);
    return buffer;
}

std::wstring LogonTypeToTTY(DWORD type) {
    switch (type) {
    case 2: return L"console";
    case 3: return L"network";
    case 7: return L"unlock";
    case 8: return L"netclear";
    case 10: return L"pts/rdp";
    case 11: return L"cached";
    default: return L"session";
    }
}

bool IsSystemNoiseUser(const std::wstring& user) {
    if (user.empty() || user.back() == L'$') return true;
    static const std::unordered_set<std::wstring> noise = {
        L"SYSTEM", L"LOCAL SERVICE", L"NETWORK SERVICE", L"ANONYMOUS LOGON"
    };
    if (noise.count(user) || user.rfind(L"DWM-", 0) == 0 || user.rfind(L"UMFD-", 0) == 0) return true;
    return false;
}
