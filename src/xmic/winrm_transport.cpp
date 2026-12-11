#include "xmic_common.hpp"

namespace {

std::wstring ExtractJsonMember(const std::wstring& json, const std::wstring& name) {
    const std::wstring needle = L"\"" + name + L"\"";
    size_t pos = json.find(needle);
    if (pos == std::wstring::npos) return L"";
    pos = json.find(L':', pos + needle.size());
    if (pos == std::wstring::npos) return L"";
    ++pos;
    while (pos < json.size() && iswspace(json[pos])) ++pos;
    if (pos >= json.size()) return L"";
    if (json[pos] == L'"') {
        const size_t end = json.find(L'"', pos + 1);
        return end == std::wstring::npos ? L"" : json.substr(pos + 1, end - pos - 1);
    }
    const size_t end = json.find_first_of(L",}", pos);
    return TrimWhitespace(json.substr(pos, (end == std::wstring::npos ? json.size() : end) - pos));
}

std::wstring CapabilityState(const std::wstring& json, const std::wstring& name) {
    const std::wstring value = ExtractJsonMember(json, name);
    if (_wcsicmp(value.c_str(), L"true") == 0) return L"Available";
    if (_wcsicmp(value.c_str(), L"false") == 0) return L"Unavailable";
    return L"Unknown";
}

}

bool ParseSshCapabilityRows(const std::wstring& json, std::vector<std::pair<std::wstring, std::wstring>>& rows, std::wstring& error) {
    rows.clear();
    const std::wstring trimmed = TrimWhitespace(json);
    if (ExtractJsonMember(trimmed, L"PowerShell").empty()) {
        error = L"SSH capability probe returned invalid JSON.";
        return false;
    }
    rows.push_back({ L"Connectivity", L"Connected" });
    rows.push_back({ L"PowerShell", CapabilityState(trimmed, L"PowerShell") });
    rows.push_back({ L"PowerShell Version", ExtractJsonMember(trimmed, L"PowerShellVersion") });
    rows.push_back({ L"CIM Command", CapabilityState(trimmed, L"Cim") });
    rows.push_back({ L"CIM Query", CapabilityState(trimmed, L"Query") });
    rows.push_back({ L"JSON Output", CapabilityState(trimmed, L"Json") });
    rows.push_back({ L"Path Set", CapabilityState(trimmed, L"PathSet") });
    rows.push_back({ L"Path Delete", CapabilityState(trimmed, L"PathDelete") });
    rows.push_back({ L"Probe Raw", trimmed.empty() ? L"N/A" : trimmed });
    error.clear();
    return true;
}

bool ProbeSshCapabilities(const WmiTargetConfig& target, std::vector<std::pair<std::wstring, std::wstring>>& rows, std::wstring& error) {
    rows.clear();

    std::wstring script;
    script += L"$ErrorActionPreference='Stop';";
    script += L"$cap = [ordered]@{};";
    script += L"$cap.PowerShell = $true;";
    script += L"$cap.PowerShellVersion = $PSVersionTable.PSVersion.ToString();";
    script += L"$cap.Cim = [bool](Get-Command Get-CimInstance -ErrorAction SilentlyContinue);";
    script += L"try { $null = Get-CimInstance -ClassName Win32_OperatingSystem -ErrorAction Stop | Select-Object -First 1; $cap.Query = $true } catch { $cap.Query = $false }";
    script += L"$cap.Json = $true;";
    script += L"$cap.PathSet = $true;";
    script += L"$cap.PathDelete = $true;";
    script += L"$cap | ConvertTo-Json -Compress";

    std::wstring output;
    int exitCode = -1;
    if (!RunSshPowerShellScriptCapture(target, script, output, exitCode) || exitCode != 0) {
        error = NormalizeSshErrorText(TrimWhitespace(output));
        if (error.empty()) {
            error = L"SSH capability probe failed.";
        }
        return false;
    }

    return ParseSshCapabilityRows(output, rows, error);
}
