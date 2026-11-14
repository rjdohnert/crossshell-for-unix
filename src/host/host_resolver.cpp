#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "host_resolver.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "dnsapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

class ScopedDnsRecordList {
public:
    ScopedDnsRecordList() : m_record(nullptr) {}
    ~ScopedDnsRecordList() {
        if (m_record) DnsRecordListFree(m_record, DnsFreeRecordList);
    }

    ScopedDnsRecordList(const ScopedDnsRecordList&) = delete;
    ScopedDnsRecordList& operator=(const ScopedDnsRecordList&) = delete;

    PDNS_RECORD* ReceiveHandle() { return &m_record; }
    PDNS_RECORD Get() const { return m_record; }

private:
    PDNS_RECORD m_record;
};

struct QueryType {
    std::wstring name;
    WORD code;
};

bool IsAddress(const std::wstring& value, int family) {
    IN_ADDR address4 = {};
    IN6_ADDR address6 = {};
    return family == AF_INET
               ? InetPtonW(AF_INET, value.c_str(), &address4) == 1
               : InetPtonW(AF_INET6, value.c_str(), &address6) == 1;
}

bool IsIpAddress(const std::wstring& value) {
    return IsAddress(value, AF_INET) || IsAddress(value, AF_INET6);
}

std::wstring ToPtrName(const std::wstring& input) {
    IN_ADDR address4 = {};
    if (InetPtonW(AF_INET, input.c_str(), &address4) == 1) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&address4.S_un.S_addr);
        return std::to_wstring(bytes[3]) + L"." + std::to_wstring(bytes[2]) + L"." +
               std::to_wstring(bytes[1]) + L"." + std::to_wstring(bytes[0]) + L".in-addr.arpa";
    }

    IN6_ADDR address6 = {};
    if (InetPtonW(AF_INET6, input.c_str(), &address6) == 1) {
        static constexpr wchar_t hex[] = L"0123456789abcdef";
        std::wstring result;
        result.reserve(72);
        for (int i = 15; i >= 0; --i) {
            const unsigned char byte = address6.u.Byte[i];
            result.push_back(hex[byte & 0x0f]);
            result.push_back(L'.');
            result.push_back(hex[(byte >> 4) & 0x0f]);
            result.push_back(L'.');
        }
        result += L"ip6.arpa";
        return result;
    }
    return input;
}

std::wstring FormatDnsStatus(DNS_STATUS status) {
    wchar_t* message = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(status), 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    if (length && message) {
        std::wstring result(message, length);
        LocalFree(message);
        while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n' || result.back() == L' ')) {
            result.pop_back();
        }
        return result;
    }
    if (message) LocalFree(message);
    return L"DNS error " + std::to_wstring(static_cast<unsigned long>(status));
}

bool GetRecordValue(const DNS_RECORDW& record, std::wstring& type, std::wstring& value) {
    switch (record.wType) {
        case DNS_TYPE_A: {
            type = L"A";
            IN_ADDR address = {};
            address.S_un.S_addr = record.Data.A.IpAddress;
            wchar_t buffer[INET_ADDRSTRLEN] = {};
            if (!InetNtopW(AF_INET, &address, buffer, INET_ADDRSTRLEN)) return false;
            value = buffer;
            return true;
        }
        case DNS_TYPE_AAAA: {
            type = L"AAAA";
            IN6_ADDR address = {};
            memcpy(&address, record.Data.AAAA.Ip6Address.IP6Byte, sizeof(address));
            wchar_t buffer[INET6_ADDRSTRLEN] = {};
            if (!InetNtopW(AF_INET6, &address, buffer, INET6_ADDRSTRLEN)) return false;
            value = buffer;
            return true;
        }
        case DNS_TYPE_CNAME:
            type = L"CNAME";
            value = record.Data.CNAME.pNameHost ? record.Data.CNAME.pNameHost : L"";
            return true;
        case DNS_TYPE_MX:
            type = L"MX";
            value = std::to_wstring(record.Data.MX.wPreference) + L" " +
                    (record.Data.MX.pNameExchange ? record.Data.MX.pNameExchange : L"");
            return true;
        case DNS_TYPE_NS:
            type = L"NS";
            value = record.Data.NS.pNameHost ? record.Data.NS.pNameHost : L"";
            return true;
        case DNS_TYPE_PTR:
            type = L"PTR";
            value = record.Data.PTR.pNameHost ? record.Data.PTR.pNameHost : L"";
            return true;
        case DNS_TYPE_TEXT:
            type = L"TXT";
            for (DWORD i = 0; i < record.Data.TXT.dwStringCount; ++i) {
                if (record.Data.TXT.pStringArray[i]) value += record.Data.TXT.pStringArray[i];
            }
            return true;
        default:
            return false;
    }
}

std::vector<QueryType> GetQueryTypes(const HostOptions& options) {
    if (!options.queryTypes.empty()) {
        std::vector<QueryType> result;
        for (const std::wstring& type : options.queryTypes) {
            WORD code = DNS_TYPE_A;
            if (type == L"AAAA") code = DNS_TYPE_AAAA;
            else if (type == L"CNAME") code = DNS_TYPE_CNAME;
            else if (type == L"MX") code = DNS_TYPE_MX;
            else if (type == L"NS") code = DNS_TYPE_NS;
            else if (type == L"PTR") code = DNS_TYPE_PTR;
            else if (type == L"TXT") code = DNS_TYPE_TEXT;
            result.push_back({type, code});
        }
        return result;
    }

    if (options.queryAll) {
        if (IsIpAddress(options.target)) return {{L"PTR", DNS_TYPE_PTR}};
        return {{L"A", DNS_TYPE_A}, {L"AAAA", DNS_TYPE_AAAA}, {L"CNAME", DNS_TYPE_CNAME},
                {L"MX", DNS_TYPE_MX}, {L"NS", DNS_TYPE_NS}, {L"TXT", DNS_TYPE_TEXT}};
    }
    if (IsIpAddress(options.target)) return {{L"PTR", DNS_TYPE_PTR}};
    return {{L"A", DNS_TYPE_A}, {L"AAAA", DNS_TYPE_AAAA}};
}

}

bool HostResolver::Resolve(const HostOptions& options, std::vector<ResolvedRecord>& records,
                           std::wstring& error) const {
    IP4_ARRAY serverAddresses = {};
    PIP4_ARRAY serverList = nullptr;
    if (!options.server.empty()) {
        if (InetPtonW(AF_INET, options.server.c_str(), &serverAddresses.AddrArray[0]) != 1) {
            error = L"host: DNS server must be an IPv4 address: " + options.server;
            return false;
        }
        serverAddresses.AddrCount = 1;
        serverList = &serverAddresses;
    }

    std::vector<std::wstring> failures;
    for (const QueryType& queryType : GetQueryTypes(options)) {
        const std::wstring query = queryType.code == DNS_TYPE_PTR ? ToPtrName(options.target) : options.target;
        ScopedDnsRecordList recordList;
        const DNS_STATUS status = DnsQuery_W(query.c_str(), queryType.code, DNS_QUERY_STANDARD,
                                             serverList, recordList.ReceiveHandle(), nullptr);
        if (status != ERROR_SUCCESS) {
            failures.push_back(queryType.name + L": " + FormatDnsStatus(status));
            continue;
        }

        for (PDNS_RECORD record = recordList.Get(); record; record = record->pNext) {
            std::wstring recordType;
            std::wstring value;
            if (GetRecordValue(*record, recordType, value)) {
                records.push_back({options.target, std::move(recordType), std::move(value)});
            }
        }
    }

    if (!records.empty()) return true;
    error = L"host: " + options.target + L": ";
    if (!failures.empty()) {
        error += failures.front();
        if (failures.size() > 1) error += L" (and " + std::to_wstring(failures.size() - 1) + L" other query failure(s))";
    } else {
        error += L"no records found";
    }
    return false;
}
