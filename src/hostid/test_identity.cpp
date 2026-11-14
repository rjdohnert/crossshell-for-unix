#include "hostid_identity.hpp"

#include <iostream>

namespace {

class FakeIdentitySource : public HostidIdentitySource {
public:
    std::wstring machineGuid;
    std::wstring computerName;
    bool hasMachineGuid = true;
    bool hasComputerName = true;

    bool ReadMachineGuid(std::wstring& value) const override {
        value = machineGuid;
        return hasMachineGuid;
    }

    bool ReadComputerName(std::wstring& value) const override {
        value = computerName;
        return hasComputerName;
    }
};

bool Check(bool condition, const wchar_t* message, const std::wstring& error) {
    if (condition) return true;
    std::wcerr << message << L": " << error << L"\n";
    return false;
}

}

int main() {
    unsigned int lowerHash = 0;
    unsigned int upperHash = 0;
    std::wstring error;
    if (!HostidIdentityProvider::HashIdentity(L"abc", lowerHash, error) ||
        !HostidIdentityProvider::HashIdentity(L"ABC", upperHash, error) ||
        lowerHash != 0x1a47e90bu || upperHash != lowerHash) {
        std::wcerr << L"Stable identity hash test failed: " << error << L"\n";
        return 1;
    }

    unsigned int upperUnicodeHash = 0;
    unsigned int lowerUnicodeHash = 0;
    if (!HostidIdentityProvider::HashIdentity(L"\u00c4BC", upperUnicodeHash, error) ||
        !HostidIdentityProvider::HashIdentity(L"\u00e4bc", lowerUnicodeHash, error) ||
        !Check(upperUnicodeHash == lowerUnicodeHash, L"Unicode case normalization", error)) {
        return 1;
    }

    FakeIdentitySource source;
    source.machineGuid = L"01234567-89AB-CDEF-0123-456789ABCDEF";
    source.computerName = L"\u00c4BC";
    HostIdentity identity;
    if (!HostidIdentityProvider::Compute(source, identity, error) ||
        !Check(identity.source == L"MachineGuid", L"MachineGuid source selection", error)) {
        return 1;
    }

    unsigned int expectedGuidHash = 0;
    if (!HostidIdentityProvider::HashIdentity(L"01234567-89ab-cdef-0123-456789abcdef",
                                              expectedGuidHash, error) ||
        !Check(identity.value == expectedGuidHash, L"MachineGuid normalization", error)) {
        return 1;
    }

    source.machineGuid = L"not-a-guid";
    if (!HostidIdentityProvider::Compute(source, identity, error) ||
        !Check(identity.source == L"computer name", L"Malformed MachineGuid fallback", error)) {
        return 1;
    }
    unsigned int expectedFallbackHash = 0;
    if (!HostidIdentityProvider::HashIdentity(L"\u00e4bc", expectedFallbackHash, error) ||
        !Check(identity.value == expectedFallbackHash, L"Computer-name fallback hash", error)) {
        return 1;
    }

    source.machineGuid = L"{01234567-89AB-CDEF-0123-456789ABCDEF}";
    if (!HostidIdentityProvider::Compute(source, identity, error) ||
        !Check(identity.source == L"MachineGuid" && identity.value == expectedGuidHash,
               L"Braced MachineGuid normalization", error)) {
        return 1;
    }

    source.machineGuid = std::wstring(5000, L'x');
    if (!HostidIdentityProvider::Compute(source, identity, error) ||
        !Check(identity.source == L"computer name", L"Oversized MachineGuid fallback", error)) {
        return 1;
    }

    source.hasMachineGuid = false;
    source.hasComputerName = false;
    if (!Check(!HostidIdentityProvider::Compute(source, identity, error) && !error.empty(),
               L"Identity source failure", error)) {
        return 1;
    }

    if (!Check(!HostidIdentityProvider::HashIdentity(std::wstring(5000, L'x'), lowerHash, error),
               L"Hash input size limit", error)) {
        return 1;
    }

    std::cout << "Identity normalization and fallback tests passed.\n";
    return 0;
}
