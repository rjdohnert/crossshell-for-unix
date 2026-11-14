#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include "netdb.hpp"

#include "util.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace getent {
namespace {

using Words = std::vector<std::string>;

Words table_words(std::string_view line) {
    const std::size_t comment = line.find('#');
    if (comment != std::string_view::npos) {
        line = line.substr(0, comment);
    }
    return split_words(line);
}

std::string format_words(const Words& words) {
    std::string output;
    for (std::size_t index = 0; index < words.size(); ++index) {
        if (index != 0) {
            output.push_back(' ');
        }
        output += escape_token(words[index]);
    }
    return output;
}

bool write_line(std::ostream& out, const std::string& line, std::string& error) {
    out << line << '\n';
    if (!out) {
        error = "failed to write database record";
        return false;
    }
    return true;
}

bool read_hosts(Words& entries, std::string& error) {
    std::vector<std::string> lines;
    if (!read_system_file(L"hosts", lines, error, true)) {
        return false;
    }
    entries.clear();
    for (const auto& line : lines) {
        Words words = table_words(line);
        if (words.size() >= 2) {
            entries.push_back(format_words(words));
        }
    }
    return true;
}

bool name_matches(std::string_view key, const Words& words) {
    return std::any_of(words.begin(), words.end(), [&](const std::string& word) {
        return equal_insensitive_unicode(key, word);
    });
}

class WinsockScope {
public:
    bool start(std::string& error) {
        WSADATA data{};
        const int status = WSAStartup(MAKEWORD(2, 2), &data);
        if (status != 0) {
            error = "Winsock initialization failed: " + format_win_error(static_cast<DWORD>(status));
            return false;
        }
        started_ = true;
        return true;
    }

    ~WinsockScope() {
        if (started_) {
            WSACleanup();
        }
    }

    WinsockScope() = default;
    WinsockScope(const WinsockScope&) = delete;
    WinsockScope& operator=(const WinsockScope&) = delete;

private:
    bool started_ = false;
};

LookupResult resolve_host(std::string_view key, std::ostream& out, std::string& error) {
    std::wstring wide_key;
    if (!to_wide(key, wide_key, error)) {
        return LookupResult::error;
    }
    WinsockScope winsock;
    if (!winsock.start(error)) {
        return LookupResult::error;
    }

    ADDRINFOW hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_CANONNAME;
    PADDRINFOW results = nullptr;
    const int status = GetAddrInfoW(wide_key.c_str(), nullptr, &hints, &results);
    if (status != 0) {
        if (status == EAI_NONAME || status == WSAHOST_NOT_FOUND || status == WSANO_DATA) {
            return LookupResult::not_found;
        }
        error = "host lookup failed: " + format_win_error(static_cast<DWORD>(status));
        return LookupResult::error;
    }
    std::unique_ptr<ADDRINFOW, decltype(&FreeAddrInfoW)> safe_results(results, FreeAddrInfoW);

    std::string query_name;
    if (!to_utf8(wide_key, query_name, error)) {
        return LookupResult::error;
    }
    std::set<std::string> emitted;
    bool found = false;
    for (const ADDRINFOW* current = results; current != nullptr; current = current->ai_next) {
        if (current->ai_addr == nullptr) {
            continue;
        }
        wchar_t address[INET6_ADDRSTRLEN]{};
        const void* binary_address = nullptr;
        if (current->ai_family == AF_INET && current->ai_addrlen >= sizeof(sockaddr_in)) {
            binary_address = &reinterpret_cast<const sockaddr_in*>(current->ai_addr)->sin_addr;
        } else if (current->ai_family == AF_INET6 && current->ai_addrlen >= sizeof(sockaddr_in6)) {
            binary_address = &reinterpret_cast<const sockaddr_in6*>(current->ai_addr)->sin6_addr;
        } else {
            continue;
        }
        if (InetNtopW(current->ai_family, const_cast<void*>(binary_address), address, static_cast<DWORD>(std::size(address))) == nullptr) {
            error = "cannot format resolved host address: " + format_win_error(WSAGetLastError());
            return LookupResult::error;
        }
        std::string address_utf8;
        if (!to_utf8(address, address_utf8, error)) {
            return LookupResult::error;
        }
        const std::string record = address_utf8 + " " + escape_token(query_name);
        if (emitted.insert(record).second) {
            if (!write_line(out, record, error)) {
                return LookupResult::error;
            }
            found = true;
        }
    }
    return found ? LookupResult::found : LookupResult::not_found;
}

bool read_table(std::wstring_view filename, std::vector<Words>& rows, std::string& error) {
    std::vector<std::string> lines;
    if (!read_system_file(filename, lines, error)) {
        return false;
    }
    rows.clear();
    for (const auto& line : lines) {
        Words words = table_words(line);
        if (words.size() >= 2) {
            rows.push_back(std::move(words));
        }
    }
    return true;
}

bool matches_row(std::string_view key, const Words& row) {
    return std::any_of(row.begin(), row.end(), [&](const std::string& token) {
        return equal_insensitive_unicode(key, token);
    });
}

bool service_port_matches(std::string_view key, std::string_view port_protocol) {
    if (equal_insensitive(key, port_protocol)) {
        return true;
    }
    const std::size_t slash = port_protocol.find('/');
    return slash != std::string_view::npos &&
           key.size() == slash &&
           equal_insensitive(key, port_protocol.substr(0, slash));
}

struct NetworkRecord {
    Words words;
};

std::string replace_whitespace(std::string input) {
    for (char& character : input) {
        if (std::isspace(static_cast<unsigned char>(character))) {
            character = '_';
        }
    }
    return input;
}

bool format_network_address(const SOCKADDR* address, BYTE prefix, std::string& result, std::string& error) {
    if (address == nullptr) {
        return false;
    }
    wchar_t text[INET6_ADDRSTRLEN]{};
    int family = address->sa_family;
    if (family == AF_INET) {
        if (prefix > 32) {
            error = "Windows returned an invalid IPv4 prefix length";
            return false;
        }
        const auto* source = reinterpret_cast<const sockaddr_in*>(address);
        const std::uint32_t host = ntohl(source->sin_addr.s_addr);
        const std::uint32_t mask = prefix == 0 ? 0 : (0xffffffffu << (32 - prefix));
        in_addr network{};
        network.s_addr = htonl(host & mask);
        if (InetNtopW(AF_INET, &network, text, static_cast<DWORD>(std::size(text))) == nullptr) {
            error = "cannot format IPv4 network address: " + format_win_error(WSAGetLastError());
            return false;
        }
    } else if (family == AF_INET6) {
        if (prefix > 128) {
            error = "Windows returned an invalid IPv6 prefix length";
            return false;
        }
        const auto* source = reinterpret_cast<const sockaddr_in6*>(address);
        in6_addr network = source->sin6_addr;
        unsigned int bits = prefix;
        for (auto& byte : network.u.Byte) {
            if (bits >= 8) {
                bits -= 8;
                continue;
            }
            if (bits == 0) {
                byte = 0;
            } else {
                byte &= static_cast<UCHAR>(0xffu << (8 - bits));
                bits = 0;
            }
        }
        if (InetNtopW(AF_INET6, &network, text, static_cast<DWORD>(std::size(text))) == nullptr) {
            error = "cannot format IPv6 network address: " + format_win_error(WSAGetLastError());
            return false;
        }
    } else {
        return false;
    }

    std::string utf8;
    if (!to_utf8(text, utf8, error)) {
        return false;
    }
    result = std::move(utf8) + "/" + std::to_string(prefix);
    return true;
}

bool append_adapter_networks(std::vector<NetworkRecord>& records, std::string& error) {
    WinsockScope winsock;
    if (!winsock.start(error)) {
        return false;
    }

    ULONG buffer_size = 15000;
    std::vector<BYTE> buffer(buffer_size);
    ULONG status = ERROR_BUFFER_OVERFLOW;
    for (unsigned int attempt = 0; attempt < 8 && status == ERROR_BUFFER_OVERFLOW; ++attempt) {
        auto* addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        status = GetAdaptersAddresses(
            AF_UNSPEC,
            GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
            nullptr,
            addresses,
            &buffer_size);
        if (status == ERROR_BUFFER_OVERFLOW) {
            if (buffer_size <= buffer.size() || buffer_size > 64 * 1024 * 1024) {
                error = "adapter list exceeds the supported size limit";
                return false;
            }
            buffer.resize(buffer_size);
        }
    }
    if (status == ERROR_NO_DATA) {
        return true;
    }
    if (status != NO_ERROR) {
        error = "cannot enumerate network adapters: " + format_win_error(status);
        return false;
    }

    std::set<std::string> seen;
    auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    for (auto* current = adapter; current != nullptr; current = current->Next) {
        std::string name;
        if (current->FriendlyName != nullptr) {
            if (!to_utf8(current->FriendlyName, name, error)) {
                return false;
            }
        }
        if (name.empty()) {
            name = "if" + std::to_string(current->IfIndex);
        }
        name = replace_whitespace(std::move(name));
        Words aliases;
        if (current->AdapterName != nullptr && current->AdapterName[0] != '\0') {
            aliases.emplace_back(current->AdapterName);
        }

        for (auto* unicast = current->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
            if (unicast->Address.lpSockaddr == nullptr) {
                continue;
            }
            std::string network;
            if (!format_network_address(unicast->Address.lpSockaddr, unicast->OnLinkPrefixLength, network, error)) {
                if (!error.empty()) {
                    return false;
                }
                continue;
            }
            const std::string unique = lower_ascii(name + "|" + network);
            if (!seen.insert(unique).second) {
                continue;
            }
            Words words{name, network};
            words.insert(words.end(), aliases.begin(), aliases.end());
            records.push_back({std::move(words)});
        }
    }
    return true;
}

bool load_networks(std::vector<NetworkRecord>& records, std::string& error) {
    records.clear();
    std::vector<std::string> lines;
    if (!read_system_file(L"networks", lines, error, true)) {
        return false;
    }
    for (const auto& line : lines) {
        Words words = table_words(line);
        if (words.size() >= 2) {
            records.push_back({std::move(words)});
        }
    }
    return append_adapter_networks(records, error);
}

bool network_matches(std::string_view key, const NetworkRecord& record) {
    if (matches_row(key, record.words)) {
        return true;
    }
    if (record.words.size() < 2) {
        return false;
    }
    const std::string_view address = record.words[1];
    if (equal_insensitive_unicode(key, address)) {
        return true;
    }
    const std::size_t slash = address.find('/');
    return slash != std::string_view::npos && equal_insensitive_unicode(key, address.substr(0, slash));
}

}

std::string_view HostsDatabase::name() const {
    return "hosts";
}

bool HostsDatabase::enumerate(std::ostream& out, std::string& error) const {
    std::vector<std::string> entries;
    if (!read_hosts(entries, error)) {
        return false;
    }
    for (const auto& entry : entries) {
        if (!write_line(out, entry, error)) {
            return false;
        }
    }
    return true;
}

LookupResult HostsDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::vector<std::string> lines;
    if (!read_system_file(L"hosts", lines, error, true)) {
        return LookupResult::error;
    }
    bool found = false;
    for (const auto& line : lines) {
        const Words words = table_words(line);
        if (words.size() >= 2 && name_matches(key, words)) {
            if (!write_line(out, format_words(words), error)) {
                return LookupResult::error;
            }
            found = true;
        }
    }
    if (found) {
        return LookupResult::found;
    }
    return resolve_host(key, out, error);
}

std::string_view ServicesDatabase::name() const {
    return "services";
}

bool ServicesDatabase::enumerate(std::ostream& out, std::string& error) const {
    std::vector<Words> rows;
    if (!read_table(L"services", rows, error)) {
        return false;
    }
    for (const auto& row : rows) {
        if (!write_line(out, format_words(row), error)) {
            return false;
        }
    }
    return true;
}

LookupResult ServicesDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::vector<Words> rows;
    if (!read_table(L"services", rows, error)) {
        return LookupResult::error;
    }
    bool found = false;
    for (const auto& row : rows) {
        if (row.size() < 2) {
            continue;
        }
        if (matches_row(key, row) || service_port_matches(key, row[1])) {
            if (!write_line(out, format_words(row), error)) {
                return LookupResult::error;
            }
            found = true;
        }
    }
    return found ? LookupResult::found : LookupResult::not_found;
}

std::string_view ProtocolsDatabase::name() const {
    return "protocols";
}

bool ProtocolsDatabase::enumerate(std::ostream& out, std::string& error) const {
    std::vector<Words> rows;
    if (!read_table(L"protocol", rows, error)) {
        return false;
    }
    for (const auto& row : rows) {
        if (!write_line(out, format_words(row), error)) {
            return false;
        }
    }
    return true;
}

LookupResult ProtocolsDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::vector<Words> rows;
    if (!read_table(L"protocol", rows, error)) {
        return LookupResult::error;
    }
    bool found = false;
    for (const auto& row : rows) {
        if (matches_row(key, row)) {
            if (!write_line(out, format_words(row), error)) {
                return LookupResult::error;
            }
            found = true;
        }
    }
    return found ? LookupResult::found : LookupResult::not_found;
}

std::string_view NetworksDatabase::name() const {
    return "networks";
}

bool NetworksDatabase::enumerate(std::ostream& out, std::string& error) const {
    std::vector<NetworkRecord> records;
    if (!load_networks(records, error)) {
        return false;
    }
    for (const auto& record : records) {
        if (!write_line(out, format_words(record.words), error)) {
            return false;
        }
    }
    return true;
}

LookupResult NetworksDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::vector<NetworkRecord> records;
    if (!load_networks(records, error)) {
        return LookupResult::error;
    }
    bool found = false;
    for (const auto& record : records) {
        if (network_matches(key, record)) {
            if (!write_line(out, format_words(record.words), error)) {
                return LookupResult::error;
            }
            found = true;
        }
    }
    return found ? LookupResult::found : LookupResult::not_found;
}

}
