#include "..\wslmgr_common.hpp"

#include <cstdlib>
#include <iostream>

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << "\n";
    ++failures;
}

void TestDistroParsing() {
    const std::string output =
        "  NAME               STATE           VERSION\r\n"
        "* Ubuntu             Running         2\r\n"
        "  Custom Linux Name  Stopped         2\r\n"
        "  Preview            Installing      1\r\n";
    const auto distros = WSL::ParseDistros(output);
    Expect(distros.size() == 3, "distribution parser row count");
    Expect(distros[0].isDefault && distros[0].name == "Ubuntu", "default distribution");
    Expect(distros[1].name == "Custom Linux Name", "distribution names containing spaces");
    Expect(distros[1].state == "Stopped" && distros[1].version == "2", "distribution state/version");
}

void TestDistroParsingRejectsHeadersAndDiagnostics() {
    const auto distros = WSL::ParseDistros(
        "NAME STATE VERSION\n"
        "WSL is not installed\n"
        "\n"
        "Debian Running 2\n"
    );
    Expect(distros.size() == 1, "distribution parser rejects non-row output");
    Expect(distros[0].name == "Debian", "distribution parser survives localized diagnostics");
}

void TestLocalizedDistroParsing() {
    const auto distros = WSL::ParseDistros(
        "NOM                ETAT            VERSION\n"
        "* Ubuntu           En cours         2\n"
        "  Édition de test  Arrêté           1\n"
    );
    Expect(distros.size() == 2, "localized distribution rows");
    Expect(distros[0].state == "En cours" && distros[0].name == "Ubuntu",
        "localized state with spaces");
    Expect(distros[1].name == "Édition de test" && distros[1].state == "Arrêté",
        "localized distro name recognition");
}

void TestOnlineParsing() {
    const auto catalog = WSL::ParseOnline(
        "The following is a list of valid distributions that can be installed.\n"
        "NAME                FRIENDLY NAME\n"
        "Ubuntu-24.04        Ubuntu 24.04 LTS\n"
        "* Debian             Debian GNU/Linux\n"
        "  OracleLinux_9      Oracle Linux 9.0\n"
    );
    Expect(catalog.size() == 3, "online catalog row count");
    Expect(catalog[0].id == "Ubuntu-24.04", "online identifier");
    Expect(catalog[1].id == "Debian" && catalog[1].friendlyName == "Debian GNU/Linux", "star-prefixed online row");
    Expect(catalog[2].friendlyName == "Oracle Linux 9.0", "friendly names containing spaces");
}

void TestLocalizedOnlineParsing() {
    const auto catalog = WSL::ParseOnline(
        "NOM                       NOM CONVIVIAL\n"
        "Ubuntu-24.04              Ubuntu 24.04 LTS\n"
        "openSUSE-Tumbleweed        openSUSE Tumbleweed\n"
    );
    Expect(catalog.size() == 2, "localized online catalog rows");
    Expect(catalog[1].id == "openSUSE-Tumbleweed", "localized online identifier");
    Expect(catalog[1].friendlyName == "openSUSE Tumbleweed", "localized friendly name");
}

void TestProcessParsing() {
    const auto processes = WSL::ParseProcesses(
        "PID COMM ARGS\r\n"
        "  1 systemd /sbin/init\r\n"
        "42 bash bash -lc \"echo hello world\"\r\n"
        "7 worker \r\n"
    );
    Expect(processes.size() == 3, "process parser row count");
    Expect(processes[0].pid == 1 && processes[0].name == "systemd", "process PID/name");
    Expect(processes[1].command == "bash -lc \"echo hello world\"", "process command preservation");
    Expect(processes[2].command == "worker", "empty process command fallback");
}

void TestContainerParsing() {
    std::string error;
    const auto containers = WSL::ParseContainers(
        "  2f19b2ae81b9  \r\n"
        "\r\n"
        "example-container\r\n",
        error
    );
    Expect(error.empty() && containers.size() == 2, "container row parsing");
    Expect(containers[0].id == "2f19b2ae81b9", "container ID trimming");

    const auto rejected = WSL::ParseContainers("valid\ninvalid|identifier\n", error);
    Expect(rejected.empty() && !error.empty(), "invalid container ID rejection");
}

void TestValidation() {
    Expect(Sys::QuoteArg(L"plain") == L"plain", "simple argument quoting");
    Expect(Sys::QuoteArg(L"C:\\Program Files\\WSL") == L"\"C:\\Program Files\\WSL\"", "spaced argument quoting");
    Expect(Sys::IsValidDistroName(L"My Linux"), "distro names containing spaces");
    Expect(!Sys::IsValidDistroName(L".."), "parent directory distro rejection");
    Expect(!Sys::IsValidDistroName(L"bad|name"), "invalid distro metacharacter rejection");
    Expect(!Sys::IsValidFilesystemPath(L"\\\\server\\share"), "UNC path rejection");
}

}

int main() {
    TestDistroParsing();
    TestDistroParsingRejectsHeadersAndDiagnostics();
    TestLocalizedDistroParsing();
    TestOnlineParsing();
    TestLocalizedOnlineParsing();
    TestProcessParsing();
    TestContainerParsing();
    TestValidation();
    if (failures != 0) {
        std::cerr << failures << " wslmgr test(s) failed.\n";
        return EXIT_FAILURE;
    }
    std::cout << "[PASS] wslmgr tests\n";
    return EXIT_SUCCESS;
}
