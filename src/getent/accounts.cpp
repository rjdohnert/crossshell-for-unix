#include "accounts.hpp"

#include "util.hpp"

#include <lm.h>

#include <functional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace getent {
namespace {

bool make_passwd_record(const USER_INFO_3& user, std::string& record, std::string& error) {
    if (user.usri3_name == nullptr) {
        error = "Windows returned a user record without a name";
        return false;
    }

    std::string name;
    std::string gecos;
    std::string home;
    if (!to_utf8(user.usri3_name, name, error) ||
        (user.usri3_full_name != nullptr && !to_utf8(user.usri3_full_name, gecos, error)) ||
        (user.usri3_home_dir != nullptr && !to_utf8(user.usri3_home_dir, home, error))) {
        return false;
    }

    record = escape_field(name) + ":*:" + std::to_string(user.usri3_user_id) + ":" +
             std::to_string(user.usri3_primary_group_id) + ":" + escape_field(gecos) + ":" +
             escape_field(home) + ":\n";
    return true;
}

bool write_record(std::ostream& out, const std::string& record, std::string& error) {
    out << record;
    if (!out) {
        error = "failed to write database record";
        return false;
    }
    return true;
}

bool enumerate_users(const std::function<bool(const USER_INFO_3&)>& visit, std::string& error) {
    DWORD resume_handle = 0;
    do {
        LPUSER_INFO_3 buffer = nullptr;
        DWORD entries_read = 0;
        DWORD total_entries = 0;
        const NET_API_STATUS status = NetUserEnum(
            nullptr,
            3,
            FILTER_NORMAL_ACCOUNT,
            reinterpret_cast<LPBYTE*>(&buffer),
            MAX_PREFERRED_LENGTH,
            &entries_read,
            &total_entries,
            &resume_handle);
        NetApiPtr<USER_INFO_3> safe_buffer(buffer);

        if (status != NERR_Success && status != ERROR_MORE_DATA) {
            error = "cannot enumerate local users: " + format_netapi_error(status);
            return false;
        }
        if (entries_read != 0 && safe_buffer == nullptr) {
            error = "Windows returned an empty user buffer for non-empty results";
            return false;
        }
        for (DWORD index = 0; index < entries_read; ++index) {
            if (!visit(safe_buffer.get()[index])) {
                return false;
            }
        }
        if (status == NERR_Success) {
            return true;
        }
    } while (true);
}

bool make_group_record(const wchar_t* group_name, std::string& record, DWORD& gid, std::string& error) {
    if (group_name == nullptr) {
        error = "Windows returned a group record without a name";
        return false;
    }

    std::string name;
    if (!to_utf8(group_name, name, error)) {
        return false;
    }
    if (!get_account_rid(group_name, true, gid, error)) {
        return false;
    }

    std::vector<std::string> members;
    DWORD_PTR resume_handle = 0;
    do {
        LPLOCALGROUP_MEMBERS_INFO_3 buffer = nullptr;
        DWORD entries_read = 0;
        DWORD total_entries = 0;
        const NET_API_STATUS status = NetLocalGroupGetMembers(
            nullptr,
            group_name,
            3,
            reinterpret_cast<LPBYTE*>(&buffer),
            MAX_PREFERRED_LENGTH,
            &entries_read,
            &total_entries,
            &resume_handle);
        NetApiPtr<LOCALGROUP_MEMBERS_INFO_3> safe_buffer(buffer);
        if (status != NERR_Success && status != ERROR_MORE_DATA) {
            error = "cannot enumerate members of group " + escape_field(name) + ": " +
                    format_netapi_error(status);
            return false;
        }
        if (entries_read != 0 && safe_buffer == nullptr) {
            error = "Windows returned an empty member buffer for non-empty results";
            return false;
        }
        for (DWORD index = 0; index < entries_read; ++index) {
            const wchar_t* member = safe_buffer.get()[index].lgrmi3_domainandname;
            if (member == nullptr) {
                error = "Windows returned a group member without a name";
                return false;
            }
            std::string member_name;
            if (!to_utf8(member, member_name, error)) {
                return false;
            }
            members.push_back(std::move(member_name));
        }
        if (status == NERR_Success) {
            break;
        }
    } while (true);

    record = escape_field(name) + ":*:" + std::to_string(gid) + ":";
    for (std::size_t index = 0; index < members.size(); ++index) {
        if (index != 0) {
            record.push_back(',');
        }
        record += escape_field(members[index]);
    }
    record.push_back('\n');
    return true;
}

bool enumerate_groups(const std::function<bool(const wchar_t*)>& visit, std::string& error) {
    DWORD_PTR resume_handle = 0;
    do {
        LPLOCALGROUP_INFO_1 buffer = nullptr;
        DWORD entries_read = 0;
        DWORD total_entries = 0;
        const NET_API_STATUS status = NetLocalGroupEnum(
            nullptr,
            1,
            reinterpret_cast<LPBYTE*>(&buffer),
            MAX_PREFERRED_LENGTH,
            &entries_read,
            &total_entries,
            &resume_handle);
        NetApiPtr<LOCALGROUP_INFO_1> safe_buffer(buffer);

        if (status != NERR_Success && status != ERROR_MORE_DATA) {
            error = "cannot enumerate local groups: " + format_netapi_error(status);
            return false;
        }
        if (entries_read != 0 && safe_buffer == nullptr) {
            error = "Windows returned an empty group buffer for non-empty results";
            return false;
        }
        for (DWORD index = 0; index < entries_read; ++index) {
            if (!visit(safe_buffer.get()[index].lgrpi1_name)) {
                return false;
            }
        }
        if (status == NERR_Success) {
            return true;
        }
    } while (true);
}

}

std::string_view PasswdDatabase::name() const {
    return "passwd";
}

bool PasswdDatabase::enumerate(std::ostream& out, std::string& error) const {
    return enumerate_users([&](const USER_INFO_3& user) {
        std::string record;
        if (!make_passwd_record(user, record, error)) {
            return false;
        }
        return write_record(out, record, error);
    }, error);
}

LookupResult PasswdDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::wstring wide_key;
    if (!to_wide(key, wide_key, error)) {
        return LookupResult::error;
    }
    LPUSER_INFO_3 buffer = nullptr;
    const NET_API_STATUS status = NetUserGetInfo(nullptr, wide_key.c_str(), 3, reinterpret_cast<LPBYTE*>(&buffer));
    NetApiPtr<USER_INFO_3> safe_buffer(buffer);
    if (status == NERR_Success) {
        if (safe_buffer == nullptr) {
            error = "Windows returned an empty user record";
            return LookupResult::error;
        }
        std::string record;
        if (!make_passwd_record(*safe_buffer, record, error) || !write_record(out, record, error)) {
            return LookupResult::error;
        }
        return LookupResult::found;
    }
    if (status != NERR_UserNotFound) {
        error = "cannot look up local user: " + format_netapi_error(status);
        return LookupResult::error;
    }

    DWORD target_uid = 0;
    if (!parse_dword(key, target_uid)) {
        return LookupResult::not_found;
    }

    bool found = false;
    std::string matched_record;
    const bool success = enumerate_users([&](const USER_INFO_3& user) {
        if (found) {
            return true;
        }
        if (user.usri3_name == nullptr) {
            error = "Windows returned a user record without a name";
            return false;
        }
        const DWORD uid = user.usri3_user_id;
        if (uid == target_uid) {
            if (!make_passwd_record(user, matched_record, error)) {
                return false;
            }
            found = true;
        }
        return true;
    }, error);
    if (!success) {
        return LookupResult::error;
    }
    if (!found) {
        return LookupResult::not_found;
    }
    if (!write_record(out, matched_record, error)) {
        return LookupResult::error;
    }
    return LookupResult::found;
}

std::string_view GroupDatabase::name() const {
    return "group";
}

bool GroupDatabase::enumerate(std::ostream& out, std::string& error) const {
    return enumerate_groups([&](const wchar_t* name) {
        std::string record;
        DWORD gid = 0;
        if (!make_group_record(name, record, gid, error)) {
            return false;
        }
        return write_record(out, record, error);
    }, error);
}

LookupResult GroupDatabase::lookup(std::string_view key, std::ostream& out, std::string& error) const {
    std::wstring wide_key;
    if (!to_wide(key, wide_key, error)) {
        return LookupResult::error;
    }
    LPLOCALGROUP_INFO_1 buffer = nullptr;
    const NET_API_STATUS status = NetLocalGroupGetInfo(nullptr, wide_key.c_str(), 1, reinterpret_cast<LPBYTE*>(&buffer));
    NetApiPtr<LOCALGROUP_INFO_1> safe_buffer(buffer);
    if (status == NERR_Success) {
        if (safe_buffer == nullptr) {
            error = "Windows returned an empty group record";
            return LookupResult::error;
        }
        std::string record;
        DWORD gid = 0;
        if (!make_group_record(safe_buffer->lgrpi1_name, record, gid, error) ||
            !write_record(out, record, error)) {
            return LookupResult::error;
        }
        return LookupResult::found;
    }
    if (status != NERR_GroupNotFound) {
        error = "cannot look up local group: " + format_netapi_error(status);
        return LookupResult::error;
    }

    DWORD target_gid = 0;
    if (!parse_dword(key, target_gid)) {
        return LookupResult::not_found;
    }

    bool found = false;
    std::string matched_record;
    const bool success = enumerate_groups([&](const wchar_t* name) {
        if (found) {
            return true;
        }
        DWORD gid = 0;
        if (!get_account_rid(name, true, gid, error)) {
            return false;
        }
        if (gid == target_gid) {
            DWORD record_gid = 0;
            if (!make_group_record(name, matched_record, record_gid, error)) {
                return false;
            }
            found = true;
        }
        return true;
    }, error);
    if (!success) {
        return LookupResult::error;
    }
    if (!found) {
        return LookupResult::not_found;
    }
    if (!write_record(out, matched_record, error)) {
        return LookupResult::error;
    }
    return LookupResult::found;
}

}
