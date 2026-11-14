#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <lm.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace getent {

bool to_wide(std::string_view input, std::wstring& output, std::string& error);
bool to_utf8(std::wstring_view input, std::string& output, std::string& error);
std::string format_win_error(DWORD code);
std::string format_netapi_error(NET_API_STATUS code);
std::string escape_field(std::string_view input);
std::string escape_token(std::string_view input);
std::string lower_ascii(std::string_view input);
bool equal_insensitive(std::string_view left, std::string_view right);
bool equal_insensitive_unicode(std::string_view left, std::string_view right);
bool parse_dword(std::string_view input, DWORD& value);
std::vector<std::string> split_words(std::string_view input);
std::string trim(std::string_view input);
bool get_system_etc_path(std::wstring_view filename, std::filesystem::path& path, std::string& error);
bool read_lines(const std::filesystem::path& path, std::vector<std::string>& lines, std::string& error, bool missing_ok = false);
bool read_system_file(std::wstring_view filename, std::vector<std::string>& lines, std::string& error, bool missing_ok = false);
bool get_local_computer_name(std::wstring& name, std::string& error);
bool get_account_rid(std::wstring_view name, bool alias, DWORD& rid, std::string& error);

struct NetApiBufferDeleter {
    void operator()(void* buffer) const noexcept {
        if (buffer != nullptr) {
            NetApiBufferFree(buffer);
        }
    }
};

template <typename T>
using NetApiPtr = std::unique_ptr<T, NetApiBufferDeleter>;

}
