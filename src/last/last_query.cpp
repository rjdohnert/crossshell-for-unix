#include "last_query.hpp"

#include "last_format.hpp"

#include <algorithm>
#include <cwctype>
#include <iostream>
#include <vector>

bool QueryChannel(const std::wstring& channelOrFile, const wchar_t* xpathQuery,
    bool isFile, std::vector<EventRecord>& records) {
    DWORD flags = (isFile ? EvtQueryFilePath : EvtQueryChannelPath) | EvtQueryReverseDirection;
    ScopedEvtHandle query(EvtQuery(nullptr, channelOrFile.c_str(), xpathQuery, flags));
    if (!query.get()) {
        const DWORD error = GetLastError();
        std::wcerr << L"last: cannot query " << (isFile ? L"event file " : L"event log ")
                   << channelOrFile << L" (Windows error " << error << L")\n";
        return false;
    }

    std::vector<wchar_t> buffer(8192);
    bool success = true;
    for (;;) {
        EVT_HANDLE eventHandles[64]{};
        DWORD returned = 0;
        if (!EvtNext(query.get(), 64, eventHandles, INFINITE, 0, &returned)) {
            const DWORD error = GetLastError();
            if (error != ERROR_NO_MORE_ITEMS) {
                std::wcerr << L"last: failed while reading " << channelOrFile
                           << L" (Windows error " << error << L")\n";
                success = false;
            }
            break;
        }
        if (returned == 0) break;

        for (DWORD i = 0; i < returned; ++i) {
            ScopedEvtHandle event(eventHandles[i]);
            DWORD bufferUsed = 0;
            DWORD propertyCount = 0;
            if (!EvtRender(nullptr, event.get(), EvtRenderEventXml,
                static_cast<DWORD>(buffer.size() * sizeof(wchar_t)), buffer.data(),
                &bufferUsed, &propertyCount)) {
                if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
                    std::wcerr << L"last: failed to render an event from " << channelOrFile << L"\n";
                    success = false;
                    continue;
                }
                buffer.resize(bufferUsed / sizeof(wchar_t) + 1);
                if (!EvtRender(nullptr, event.get(), EvtRenderEventXml,
                    static_cast<DWORD>(buffer.size() * sizeof(wchar_t)), buffer.data(),
                    &bufferUsed, &propertyCount)) {
                    std::wcerr << L"last: failed to render an event from " << channelOrFile << L"\n";
                    success = false;
                    continue;
                }
            }

            const std::wstring xml(buffer.data());
            const std::wstring idText = ExtractXmlTag(xml, L"EventID");
            wchar_t* end = nullptr;
            const unsigned long eventId = std::wcstoul(idText.c_str(), &end, 10);
            const std::wstring timeText = ExtractXmlAttr(xml, L"TimeCreated", L"SystemTime");
            EventRecord record;
            if (idText.empty() || end == idText.c_str() || *end != L'\0' ||
                eventId > MAXDWORD || (record.timestamp = ISO8601ToTimestamp(timeText)) == 0) {
                std::wcerr << L"last: skipped an event with invalid ID or timestamp in " << channelOrFile << L"\n";
                continue;
            }
            record.eventId = static_cast<DWORD>(eventId);
            record.username = ExtractXmlData(xml, L"TargetUserName");
            if (record.username.empty()) record.username = ExtractXmlData(xml, L"SubjectUserName");
            record.logonId = ExtractXmlData(xml, L"TargetLogonId");
            if (record.logonId.empty()) record.logonId = ExtractXmlData(xml, L"SubjectLogonId");
            std::transform(record.logonId.begin(), record.logonId.end(), record.logonId.begin(), towlower);

            const std::wstring logonType = ExtractXmlData(xml, L"LogonType");
            if (!logonType.empty()) record.logonType = static_cast<DWORD>(std::wcstoul(logonType.c_str(), nullptr, 10));
            const std::wstring ip = ExtractXmlData(xml, L"IpAddress");
            const std::wstring workstation = ExtractXmlData(xml, L"WorkstationName");
            if (!ip.empty() && ip != L"-" && ip != L"::1") record.ipOrHost = ip;
            else if (!workstation.empty() && workstation != L"-") record.ipOrHost = workstation;
            else record.ipOrHost = L"127.0.0.1";
            records.push_back(std::move(record));
        }
    }
    return success;
}
