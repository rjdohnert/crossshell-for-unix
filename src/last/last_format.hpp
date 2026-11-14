#pragma once

#include <windows.h>

#include <string>

std::string WStrToStr(const std::wstring& text);
std::wstring ExtractXmlTag(const std::wstring& xml, const std::wstring& tag);
std::wstring ExtractXmlAttr(const std::wstring& xml, const std::wstring& tag, const std::wstring& attr);
std::wstring ExtractXmlData(const std::wstring& xml, const std::wstring& name);
ULONGLONG ISO8601ToTimestamp(const std::wstring& text);
std::string FormatTime(ULONGLONG timestamp);
std::string FormatDuration(ULONGLONG start, ULONGLONG end);
std::wstring LogonTypeToTTY(DWORD type);
bool IsSystemNoiseUser(const std::wstring& user);
