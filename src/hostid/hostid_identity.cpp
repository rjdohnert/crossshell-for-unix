#include "hostid_identity.hpp"

#include <windows.h>

#include <array>
#include <limits>
#include <string>

namespace {

constexpr size_t kMaxMachineGuidCharacters = 38;

class RegistryKey {
public:
    RegistryKey() : m_key(nullptr) {}
    ~RegistryKey() {
        if (m_key) RegCloseKey(m_key);
    }

    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;

    HKEY* ReceiveHandle() { return &m_key; }
    HKEY Get() const { return m_key; }

private:
    HKEY m_key;
};

bool NormalizeMachineGuid(const std::wstring& input, std::wstring& value) {
    size_t start = 0;
    size_t length = input.size();
    if (length == kMaxMachineGuidCharacters && input.front() == L'{' && input.back() == L'}') {
        start = 1;
        length -= 2;
    }
    if (length != 36) return false;

    value.clear();
    value.reserve(36);
    for (size_t i = 0; i < length; ++i) {
        wchar_t ch = input[start + i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (ch != L'-') return false;
        } else {
            if (ch >= L'A' && ch <= L'F') ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
            if (!((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f'))) return false;
        }
        value.push_back(ch);
    }
    return true;
}

class NativeHostidIdentitySource final : public HostidIdentitySource {
public:
    bool ReadMachineGuid(std::wstring& value) const override {
        RegistryKey key;
        LONG status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                                    KEY_QUERY_VALUE | KEY_WOW64_64KEY, key.ReceiveHandle());
        if (status != ERROR_SUCCESS) {
            status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                                   KEY_QUERY_VALUE, key.ReceiveHandle());
        }
        if (status != ERROR_SUCCESS) return false;

        DWORD type = 0;
        DWORD byteCount = 0;
        status = RegQueryValueExW(key.Get(), L"MachineGuid", nullptr, &type, nullptr, &byteCount);
        if (status != ERROR_SUCCESS || type != REG_SZ || byteCount < sizeof(wchar_t) ||
            byteCount % sizeof(wchar_t) != 0 ||
            byteCount > (kMaxMachineGuidCharacters + 1) * sizeof(wchar_t)) {
            return false;
        }

        std::array<wchar_t, kMaxMachineGuidCharacters + 2> buffer = {};
        status = RegQueryValueExW(key.Get(), L"MachineGuid", nullptr, &type,
                                  reinterpret_cast<LPBYTE>(buffer.data()), &byteCount);
        if (status != ERROR_SUCCESS || type != REG_SZ) return false;
        buffer.back() = L'\0';
        value.assign(buffer.data());
        return !value.empty();
    }

    bool ReadComputerName(std::wstring& value) const override {
        wchar_t buffer[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD characterCount = MAX_COMPUTERNAME_LENGTH + 1;
        if (!GetComputerNameW(buffer, &characterCount) || characterCount == 0) return false;
        value.assign(buffer, characterCount);
        return !value.empty();
    }
};

}

bool HostidIdentityProvider::HashIdentity(const std::wstring& value, unsigned int& hash,
                                          std::wstring& error) {
    if (value.empty() || value.size() > 4096 ||
        value.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) {
        error = L"hostid: identity is empty or too large";
        return false;
    }

    const int normalizedLength = LCMapStringEx(
        LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, value.data(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr, 0);
    if (normalizedLength == 0) {
        error = L"hostid: failed to normalize identity case";
        return false;
    }
    std::wstring normalized(static_cast<size_t>(normalizedLength), L'\0');
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, value.data(),
                      static_cast<int>(value.size()), normalized.data(), normalizedLength,
                      nullptr, nullptr, 0) != normalizedLength) {
        error = L"hostid: failed to normalize identity case";
        return false;
    }

    const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, normalized.data(),
                                             static_cast<int>(normalized.size()), nullptr, 0,
                                             nullptr, nullptr);
    if (required == 0) {
        error = L"hostid: failed to encode identity as UTF-8";
        return false;
    }

    std::string utf8(static_cast<size_t>(required), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, normalized.data(),
                            static_cast<int>(normalized.size()), utf8.data(), required,
                            nullptr, nullptr) != required) {
        error = L"hostid: failed to encode identity as UTF-8";
        return false;
    }

    hash = 2166136261u;
    for (unsigned char byte : utf8) {
        hash ^= byte;
        hash *= 16777619u;
    }
    return true;
}

bool HostidIdentityProvider::Compute(HostIdentity& identity, std::wstring& error) {
    const NativeHostidIdentitySource source;
    return Compute(source, identity, error);
}

bool HostidIdentityProvider::Compute(const HostidIdentitySource& source, HostIdentity& identity,
                                     std::wstring& error) {
    error.clear();
    std::wstring machineGuid;
    std::wstring normalizedGuid;
    if (source.ReadMachineGuid(machineGuid) && NormalizeMachineGuid(machineGuid, normalizedGuid)) {
        if (HashIdentity(normalizedGuid, identity.value, error)) {
            identity.source = L"MachineGuid";
            return true;
        }
        return false;
    }

    std::wstring computerName;
    if (!source.ReadComputerName(computerName) || computerName.empty()) {
        error = L"hostid: could not read the Windows MachineGuid or computer name";
        return false;
    }
    if (!HashIdentity(computerName, identity.value, error)) return false;
    identity.source = L"computer name";
    return true;
}
