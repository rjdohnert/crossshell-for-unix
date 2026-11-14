#include "win_acl.hpp"

#include <aclapi.h>
#include <sddl.h>

#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <sstream>
#include <vector>

namespace Getfacl {
namespace {

class Handle {
public:
    explicit Handle(HANDLE value) : value_(value) {}
    ~Handle() {
        if (value_ != INVALID_HANDLE_VALUE) {
            CloseHandle(value_);
        }
    }

    HANDLE get() const {
        return value_;
    }

private:
    HANDLE value_;
};

struct LocalFreeDeleter {
    void operator()(void* value) const {
        if (value != nullptr) {
            LocalFree(value);
        }
    }
};

using LocalBuffer = std::unique_ptr<void, LocalFreeDeleter>;

std::wstring SidToString(PSID sid) {
    if (sid == nullptr || !IsValidSid(sid)) {
        return {};
    }
    LPWSTR text = nullptr;
    if (!ConvertSidToStringSidW(sid, &text) || text == nullptr) {
        return {};
    }
    LocalBuffer buffer(text);
    return text;
}

std::wstring ResolveSid(PSID sid, bool numeric, SID_NAME_USE& type) {
    type = SidTypeUnknown;
    if (sid == nullptr || !IsValidSid(sid)) {
        return L"<none>";
    }
    const std::wstring sidText = SidToString(sid);
    if (sidText.empty()) {
        return L"<invalid-sid>";
    }

    DWORD nameLength = 0;
    DWORD domainLength = 0;
    LookupAccountSidW(nullptr, sid, nullptr, &nameLength, nullptr,
                      &domainLength, &type);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || nameLength == 0) {
        return sidText;
    }

    std::vector<wchar_t> name(nameLength);
    std::vector<wchar_t> domain(domainLength);
    if (!LookupAccountSidW(nullptr, sid, name.data(), &nameLength,
                           domain.empty() ? nullptr : domain.data(),
                           &domainLength, &type)) {
        type = SidTypeUnknown;
        return sidText;
    }
    if (numeric) {
        return sidText;
    }

    std::wstring result;
    if (domainLength != 0 && !domain.empty() && domain.front() != L'\0') {
        result.assign(domain.data());
        result.push_back(L'\\');
    }
    result.append(name.data());
    return result;
}

PrincipalKind GetPrincipalKind(SID_NAME_USE type) {
    switch (type) {
        case SidTypeGroup:
        case SidTypeAlias:
        case SidTypeWellKnownGroup:
            return PrincipalKind::Group;
        case SidTypeUser:
        case SidTypeComputer:
            return PrincipalKind::User;
        default:
            return PrincipalKind::Other;
    }
}

std::wstring AceTypeName(BYTE type) {
    switch (type) {
        case ACCESS_ALLOWED_ACE_TYPE: return L"ACCESS_ALLOWED";
        case ACCESS_DENIED_ACE_TYPE: return L"ACCESS_DENIED";
        case SYSTEM_AUDIT_ACE_TYPE: return L"SYSTEM_AUDIT";
        case SYSTEM_ALARM_ACE_TYPE: return L"SYSTEM_ALARM";
        case ACCESS_ALLOWED_COMPOUND_ACE_TYPE: return L"ACCESS_ALLOWED_COMPOUND";
        case ACCESS_ALLOWED_OBJECT_ACE_TYPE: return L"ACCESS_ALLOWED_OBJECT";
        case ACCESS_DENIED_OBJECT_ACE_TYPE: return L"ACCESS_DENIED_OBJECT";
        case SYSTEM_AUDIT_OBJECT_ACE_TYPE: return L"SYSTEM_AUDIT_OBJECT";
        case SYSTEM_ALARM_OBJECT_ACE_TYPE: return L"SYSTEM_ALARM_OBJECT";
        case ACCESS_ALLOWED_CALLBACK_ACE_TYPE: return L"ACCESS_ALLOWED_CALLBACK";
        case ACCESS_DENIED_CALLBACK_ACE_TYPE: return L"ACCESS_DENIED_CALLBACK";
        case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE: return L"ACCESS_ALLOWED_CALLBACK_OBJECT";
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE: return L"ACCESS_DENIED_CALLBACK_OBJECT";
        case SYSTEM_AUDIT_CALLBACK_ACE_TYPE: return L"SYSTEM_AUDIT_CALLBACK";
        case SYSTEM_ALARM_CALLBACK_ACE_TYPE: return L"SYSTEM_ALARM_CALLBACK";
        case SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE: return L"SYSTEM_AUDIT_CALLBACK_OBJECT";
        case SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE: return L"SYSTEM_ALARM_CALLBACK_OBJECT";
        case SYSTEM_MANDATORY_LABEL_ACE_TYPE: return L"SYSTEM_MANDATORY_LABEL";
        case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE: return L"SYSTEM_RESOURCE_ATTRIBUTE";
        case SYSTEM_SCOPED_POLICY_ID_ACE_TYPE: return L"SYSTEM_SCOPED_POLICY_ID";
        case SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE: return L"SYSTEM_PROCESS_TRUST_LABEL";
        case SYSTEM_ACCESS_FILTER_ACE_TYPE: return L"SYSTEM_ACCESS_FILTER";
        default: return L"UNKNOWN_ACE";
    }
}

AceKind GetAceKind(BYTE type) {
    switch (type) {
        case ACCESS_ALLOWED_ACE_TYPE:
        case ACCESS_ALLOWED_COMPOUND_ACE_TYPE:
        case ACCESS_ALLOWED_OBJECT_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE:
            return AceKind::Allow;
        case ACCESS_DENIED_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
            return AceKind::Deny;
        case SYSTEM_AUDIT_ACE_TYPE:
        case SYSTEM_AUDIT_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE:
            return AceKind::Audit;
        case SYSTEM_ALARM_ACE_TYPE:
        case SYSTEM_ALARM_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE:
            return AceKind::Alarm;
        default:
            return AceKind::Other;
    }
}

bool IsObjectAce(BYTE type) {
    return type == ACCESS_ALLOWED_OBJECT_ACE_TYPE ||
           type == ACCESS_DENIED_OBJECT_ACE_TYPE ||
           type == SYSTEM_AUDIT_OBJECT_ACE_TYPE ||
           type == SYSTEM_ALARM_OBJECT_ACE_TYPE ||
           type == ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE ||
           type == ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE ||
           type == SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE ||
           type == SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE;
}

bool HasSid(BYTE type) {
    switch (type) {
        case ACCESS_ALLOWED_ACE_TYPE:
        case ACCESS_DENIED_ACE_TYPE:
        case SYSTEM_AUDIT_ACE_TYPE:
        case SYSTEM_ALARM_ACE_TYPE:
        case ACCESS_ALLOWED_COMPOUND_ACE_TYPE:
        case ACCESS_ALLOWED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_OBJECT_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_MANDATORY_LABEL_ACE_TYPE:
        case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE:
        case SYSTEM_SCOPED_POLICY_ID_ACE_TYPE:
        case SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE:
        case SYSTEM_ACCESS_FILTER_ACE_TYPE:
            return true;
        default:
            return false;
    }
}

size_t SidOffset(const BYTE* ace, BYTE type, DWORD aceSize) {
    if (type == ACCESS_ALLOWED_COMPOUND_ACE_TYPE) {
        return 12;
    }
    if (!IsObjectAce(type)) {
        return 8;
    }
    if (aceSize < 12) {
        return 0;
    }

    DWORD objectFlags = 0;
    std::memcpy(&objectFlags, ace + 8, sizeof(objectFlags));
    size_t offset = 12;
    if ((objectFlags & ACE_OBJECT_TYPE_PRESENT) != 0) {
        offset += sizeof(GUID);
    }
    if ((objectFlags & ACE_INHERITED_OBJECT_TYPE_PRESENT) != 0) {
        offset += sizeof(GUID);
    }
    return offset;
}

std::wstring MaskToRwx(DWORD accessMask) {
    GENERIC_MAPPING mapping{
        FILE_GENERIC_READ,
        FILE_GENERIC_WRITE,
        FILE_GENERIC_EXECUTE,
        FILE_ALL_ACCESS};
    MapGenericMask(&accessMask, &mapping);

    std::wstring result = L"---";
    if ((accessMask & FILE_READ_DATA) != 0) {
        result[0] = L'r';
    }
    if ((accessMask & (FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0) {
        result[1] = L'w';
    }
    if ((accessMask & FILE_EXECUTE) != 0) {
        result[2] = L'x';
    }
    return result;
}

std::wstring RawAce(const BYTE* ace, DWORD size) {
    static constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring result;
    result.reserve(static_cast<size_t>(size) * 2);
    for (DWORD i = 0; i < size; ++i) {
        result.push_back(hex[ace[i] >> 4]);
        result.push_back(hex[ace[i] & 0x0f]);
    }
    return result;
}

bool CreateWorldSid(std::array<BYTE, SECURITY_MAX_SID_SIZE>& storage,
                    PSID& sid) {
    DWORD size = static_cast<DWORD>(storage.size());
    sid = storage.data();
    return CreateWellKnownSid(WinWorldSid, nullptr, sid, &size) != FALSE;
}

bool IsBaseAce(const Ace& ace, PSID trustee, PSID owner, PSID group,
               PSID world) {
    DWORD mappedMask = ace.accessMask;
    GENERIC_MAPPING mapping{
        FILE_GENERIC_READ,
        FILE_GENERIC_WRITE,
        FILE_GENERIC_EXECUTE,
        FILE_ALL_ACCESS};
    MapGenericMask(&mappedMask, &mapping);
    const DWORD rwxRights = FILE_GENERIC_READ | FILE_GENERIC_WRITE |
                            FILE_GENERIC_EXECUTE;
    return ace.typeName == L"ACCESS_ALLOWED" && ace.aceFlags == 0 &&
           (mappedMask & ~rwxRights) == 0 && trustee != nullptr &&
           ((owner != nullptr && EqualSid(trustee, owner)) ||
            (group != nullptr && EqualSid(trustee, group)) ||
            (world != nullptr && EqualSid(trustee, world)));
}

}  // namespace

bool ToUtf8(std::wstring_view value, std::string& result) {
    result.clear();
    if (value.empty()) {
        return true;
    }
    if (value.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const int size = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return false;
    }
    result.resize(static_cast<size_t>(size));
    return WideCharToMultiByte(
               CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
               static_cast<int>(value.size()), result.data(), size, nullptr,
               nullptr) == size;
}

bool ToWide(std::string_view value, std::wstring& result) {
    result.clear();
    if (value.empty()) {
        return true;
    }
    if (value.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const int size = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0) {
        return false;
    }
    result.resize(static_cast<size_t>(size));
    return MultiByteToWideChar(
               CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
               static_cast<int>(value.size()), result.data(), size) == size;
}

std::string FormatWindowsError(DWORD error) {
    std::vector<wchar_t> message(2048);
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
        error, 0, message.data(), static_cast<DWORD>(message.size()), nullptr);
    if (length == 0) {
        return "Windows error " + std::to_string(error);
    }

    std::wstring text(message.data(), length);
    while (!text.empty() &&
           (text.back() == L'\r' || text.back() == L'\n' ||
            text.back() == L' ')) {
        text.pop_back();
    }
    std::string utf8;
    if (!ToUtf8(text, utf8)) {
        return "Windows error " + std::to_string(error);
    }
    return utf8 + " (" + std::to_string(error) + ")";
}

bool InspectAcl(const fs::path& path, bool numericIds, bool followSymlinks,
                FileAclInfo& info, std::string& error) {
    info = {};
    info.path = path;

    const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS |
                        (followSymlinks ? 0 : FILE_FLAG_OPEN_REPARSE_POINT);
    Handle file(CreateFileW(path.c_str(), READ_CONTROL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE |
                                FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, flags, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE) {
        error = FormatWindowsError(GetLastError());
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (!GetFileInformationByHandleEx(file.get(), FileAttributeTagInfo,
                                      &attributes, sizeof(attributes))) {
        error = FormatWindowsError(GetLastError());
        return false;
    }
    info.isDirectory =
        (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

    PSID owner = nullptr;
    PSID group = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR rawDescriptor = nullptr;
    const DWORD status = GetSecurityInfo(
        file.get(), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
            DACL_SECURITY_INFORMATION,
        &owner, &group, &dacl, nullptr, &rawDescriptor);
    LocalBuffer descriptor(rawDescriptor);
    if (status != ERROR_SUCCESS || rawDescriptor == nullptr) {
        error = FormatWindowsError(status);
        return false;
    }

    SID_NAME_USE ownerType = SidTypeUnknown;
    SID_NAME_USE groupType = SidTypeUnknown;
    info.ownerName = ResolveSid(owner, numericIds, ownerType);
    info.groupName = ResolveSid(group, numericIds, groupType);
    info.ownerSid = SidToString(owner);
    info.groupSid = SidToString(group);

    BOOL daclPresent = FALSE;
    BOOL daclDefaulted = FALSE;
    if (!GetSecurityDescriptorDacl(rawDescriptor, &daclPresent, &dacl,
                                   &daclDefaulted)) {
        error = FormatWindowsError(GetLastError());
        return false;
    }
    info.daclPresent = daclPresent != FALSE;
    info.daclNull = info.daclPresent && dacl == nullptr;

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(rawDescriptor, &control, &revision)) {
        error = FormatWindowsError(GetLastError());
        return false;
    }
    info.daclProtected = (control & SE_DACL_PROTECTED) != 0;

    if (!info.daclPresent || info.daclNull) {
        info.hasExtendedAcl = true;
        return true;
    }

    ACL_SIZE_INFORMATION aclInfo{};
    if (!GetAclInformation(dacl, &aclInfo, sizeof(aclInfo),
                           AclSizeInformation)) {
        error = FormatWindowsError(GetLastError());
        return false;
    }
    if (aclInfo.AceCount == 0) {
        info.hasExtendedAcl = true;
    }

    std::array<BYTE, SECURITY_MAX_SID_SIZE> worldStorage{};
    PSID worldSid = nullptr;
    if (!CreateWorldSid(worldStorage, worldSid)) {
        error = FormatWindowsError(GetLastError());
        return false;
    }

    for (DWORD i = 0; i < aclInfo.AceCount; ++i) {
        LPVOID rawAce = nullptr;
        if (!GetAce(dacl, i, &rawAce)) {
            error = FormatWindowsError(GetLastError());
            return false;
        }

        const auto* header = static_cast<const ACE_HEADER*>(rawAce);
        const auto* bytes = static_cast<const BYTE*>(rawAce);
        if (header->AceSize < sizeof(ACE_HEADER) ||
            header->AceSize > aclInfo.AclBytesInUse) {
            error = "Windows returned a malformed access-control entry";
            return false;
        }

        Ace ace;
        ace.typeName = AceTypeName(header->AceType);
        ace.kind = GetAceKind(header->AceType);
        ace.aceFlags = header->AceFlags;
        ace.isInherited = (header->AceFlags & INHERITED_ACE) != 0;
        ace.isInheritable =
            (header->AceFlags &
             (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) != 0;
        ace.rawData = RawAce(bytes, header->AceSize);

        if (header->AceSize >= 8) {
            std::memcpy(&ace.accessMask, bytes + 4, sizeof(ace.accessMask));
            ace.rwx = MaskToRwx(ace.accessMask);
        }

        PSID trustee = nullptr;
        if (HasSid(header->AceType)) {
            const size_t offset =
                SidOffset(bytes, header->AceType, header->AceSize);
            if (offset >= 8 && offset + 8 <= header->AceSize) {
                PSID candidate = const_cast<BYTE*>(bytes + offset);
                if (IsValidSid(candidate)) {
                    const DWORD sidLength = GetLengthSid(candidate);
                    if (sidLength <= header->AceSize - offset) {
                        trustee = candidate;
                        ace.hasTrustee = true;
                        SID_NAME_USE trusteeType = SidTypeUnknown;
                        ace.trusteeName =
                            ResolveSid(trustee, numericIds, trusteeType);
                        ace.trusteeSid = SidToString(trustee);
                        ace.principalKind = GetPrincipalKind(trusteeType);
                    }
                }
            }
        }

        if (!IsBaseAce(ace, trustee, owner, group, worldSid)) {
            info.hasExtendedAcl = true;
        }
        info.entries.push_back(std::move(ace));
    }
    return true;
}

}  // namespace Getfacl
