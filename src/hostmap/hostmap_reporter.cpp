#include "hostmap_reporter.hpp"

#include "hostmap_format.hpp"

#include <array>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <utility>
#include <vector>

namespace {

using Row = std::array<std::string, 3>;

std::string JsonEscape(const std::string& value) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() + 8);
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\b': result += "\\b"; break;
            case '\f': result += "\\f"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (ch < 0x20) {
                    result += "\\u00";
                    result.push_back(hex[(ch >> 4) & 0x0f]);
                    result.push_back(hex[ch & 0x0f]);
                } else {
                    result.push_back(static_cast<char>(ch));
                }
        }
    }
    return result;
}

std::string CsvField(const std::string& value) {
    std::string result = "\"";
    for (char ch : value) {
        if (ch == '"') result += "\"\"";
        else result.push_back(ch);
    }
    result += '"';
    return result;
}

std::string TableField(const std::string& value) {
    std::string result;
    result.reserve(value.size());
    for (char ch : value) {
        switch (ch) {
            case '\\': result += "\\\\"; break;
            case '\t': result += "\\t"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            default: result.push_back(ch);
        }
    }
    return result;
}

void AddRow(std::vector<Row>& rows, const std::string& section, const std::string& key,
            const std::string& value) {
    rows.push_back({section, key, value});
}

std::string OptionalNumber(const std::optional<uint32_t>& value) {
    return value ? std::to_string(*value) : "Unknown";
}

std::vector<Row> BuildRows(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    std::vector<Row> rows;
    if (options.showSystem && !snapshot.system) AddRow(rows, "system", "status", "Unavailable");
    if (options.showCpu && !snapshot.cpu) AddRow(rows, "processor", "status", "Unavailable");
    if (options.showMemory && !snapshot.memory) AddRow(rows, "memory", "status", "Unavailable");
    if (options.showNetwork && !snapshot.networkAdapters) {
        AddRow(rows, "network", "status", "Unavailable");
    }
    if (snapshot.system) {
        const auto& system = *snapshot.system;
        AddRow(rows, "system", "computer_name", system.computerName);
        AddRow(rows, "system", "dns_hostname", system.dnsHostname);
        AddRow(rows, "system", "dns_domain", system.dnsDomain);
        AddRow(rows, "system", "os_name", system.osName);
        AddRow(rows, "system", "os_version", system.osVersion);
        AddRow(rows, "system", "os_build", system.osBuild);
        AddRow(rows, "system", "boot_time", system.bootTime);
        AddRow(rows, "system", "uptime", system.uptime);
    }
    if (snapshot.cpu) {
        const auto& cpu = *snapshot.cpu;
        AddRow(rows, "processor", "model", cpu.processorModel);
        AddRow(rows, "processor", "architecture", cpu.architecture);
        AddRow(rows, "processor", "packages", OptionalNumber(cpu.processorPackages));
        AddRow(rows, "processor", "physical_cores", OptionalNumber(cpu.physicalCores));
        AddRow(rows, "processor", "logical_processors", std::to_string(cpu.logicalProcessors));
        AddRow(rows, "processor", "page_size_bytes", std::to_string(cpu.pageSizeBytes));
    }
    if (snapshot.memory) {
        const auto& memory = *snapshot.memory;
        AddRow(rows, "memory", "total_physical_bytes", std::to_string(memory.totalPhysicalBytes));
        AddRow(rows, "memory", "available_physical_bytes", std::to_string(memory.availablePhysicalBytes));
        AddRow(rows, "memory", "used_physical_bytes", std::to_string(memory.usedPhysicalBytes));
        AddRow(rows, "memory", "total_page_file_bytes", std::to_string(memory.totalPageFileBytes));
        AddRow(rows, "memory", "available_page_file_bytes", std::to_string(memory.availablePageFileBytes));
        AddRow(rows, "memory", "load_percentage", std::to_string(memory.memoryLoadPercent));
    }
    if (snapshot.networkAdapters) {
        const auto& adapters = *snapshot.networkAdapters;
        if (adapters.empty()) AddRow(rows, "network", "adapters", "No adapters found");
        for (size_t i = 0; i < adapters.size(); ++i) {
            const auto& adapter = adapters[i];
            const std::string section = "network.adapter[" + std::to_string(i) + "]";
            AddRow(rows, section, "name", adapter.name);
            AddRow(rows, section, "description", adapter.description);
            AddRow(rows, section, "status", adapter.status);
            AddRow(rows, section, "mac_address", adapter.macAddress);
            for (const auto& address : adapter.ipv4Addresses) AddRow(rows, section, "ipv4", address);
            for (const auto& address : adapter.ipv6Addresses) AddRow(rows, section, "ipv6", address);
            for (const auto& gateway : adapter.gateways) AddRow(rows, section, "gateway", gateway);
            for (const auto& server : adapter.dnsServers) AddRow(rows, section, "dns_server", server);
        }
    }
    return rows;
}

void AppendJsonString(std::ostringstream& output, const std::string& value) {
    output << '"' << JsonEscape(value) << '"';
}

void AppendJsonStringArray(std::ostringstream& output, const std::vector<std::string>& values) {
    output << '[';
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) output << ',';
        AppendJsonString(output, values[i]);
    }
    output << ']';
}

std::string RenderJson(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    std::ostringstream output;
    output << '{';
    bool hasSection = false;
    const auto section = [&output, &hasSection](const char* name) {
        if (hasSection) output << ',';
        output << "\n  \"" << name << "\": ";
        hasSection = true;
    };

    if (options.showSystem) {
        section("system");
        if (!snapshot.system) {
            output << "null";
        } else {
            const auto& system = *snapshot.system;
            output << "{\n    \"netbios_name\": "; AppendJsonString(output, system.computerName);
            output << ",\n    \"dns_hostname\": "; AppendJsonString(output, system.dnsHostname);
            output << ",\n    \"dns_domain\": "; AppendJsonString(output, system.dnsDomain);
            output << ",\n    \"os_name\": "; AppendJsonString(output, system.osName);
            output << ",\n    \"os_version\": "; AppendJsonString(output, system.osVersion);
            output << ",\n    \"os_build\": "; AppendJsonString(output, system.osBuild);
            output << ",\n    \"uptime\": "; AppendJsonString(output, system.uptime);
            output << ",\n    \"boot_time\": "; AppendJsonString(output, system.bootTime);
            output << "\n  }";
        }
    }
    if (options.showCpu) {
        section("processor");
        if (!snapshot.cpu) {
            output << "null";
        } else {
            const auto& cpu = *snapshot.cpu;
            output << "{\n    \"model\": "; AppendJsonString(output, cpu.processorModel);
            output << ",\n    \"architecture\": "; AppendJsonString(output, cpu.architecture);
            output << ",\n    \"processor_packages\": ";
            if (cpu.processorPackages) output << *cpu.processorPackages; else output << "null";
            output << ",\n    \"physical_cores\": ";
            if (cpu.physicalCores) output << *cpu.physicalCores; else output << "null";
            output << ",\n    \"logical_processors\": " << cpu.logicalProcessors
                   << ",\n    \"page_size_bytes\": " << cpu.pageSizeBytes << "\n  }";
        }
    }
    if (options.showMemory) {
        section("memory");
        if (!snapshot.memory) {
            output << "null";
        } else {
            const auto& memory = *snapshot.memory;
            output << "{\n    \"total_physical_bytes\": " << memory.totalPhysicalBytes
                   << ",\n    \"available_physical_bytes\": " << memory.availablePhysicalBytes
                   << ",\n    \"used_physical_bytes\": " << memory.usedPhysicalBytes
                   << ",\n    \"total_page_file_bytes\": " << memory.totalPageFileBytes
                   << ",\n    \"available_page_file_bytes\": " << memory.availablePageFileBytes
                   << ",\n    \"load_percentage\": " << memory.memoryLoadPercent << "\n  }";
        }
    }
    if (options.showNetwork) {
        section("network");
        if (!snapshot.networkAdapters) {
            output << "null";
        } else {
            output << "{\n    \"adapters\": [";
            const auto& adapters = *snapshot.networkAdapters;
            for (size_t i = 0; i < adapters.size(); ++i) {
                const auto& adapter = adapters[i];
                if (i) output << ',';
                output << "\n      {\n        \"name\": "; AppendJsonString(output, adapter.name);
                output << ",\n        \"description\": "; AppendJsonString(output, adapter.description);
                output << ",\n        \"status\": "; AppendJsonString(output, adapter.status);
                output << ",\n        \"mac_address\": "; AppendJsonString(output, adapter.macAddress);
                output << ",\n        \"ipv4\": "; AppendJsonStringArray(output, adapter.ipv4Addresses);
                output << ",\n        \"ipv6\": "; AppendJsonStringArray(output, adapter.ipv6Addresses);
                output << ",\n        \"gateways\": "; AppendJsonStringArray(output, adapter.gateways);
                output << ",\n        \"dns_servers\": "; AppendJsonStringArray(output, adapter.dnsServers);
                output << "\n      }";
            }
            if (!adapters.empty()) output << '\n' << "    ";
            output << "]\n  }";
        }
    }
    if (hasSection) output << '\n';
    output << "}\n";
    return output.str();
}

std::string RenderCsv(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    std::ostringstream output;
    output << "section,key,value\r\n";
    for (const auto& row : BuildRows(options, snapshot)) {
        output << CsvField(row[0]) << ',' << CsvField(row[1]) << ',' << CsvField(row[2]) << "\r\n";
    }
    return output.str();
}

std::string RenderTable(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    std::ostringstream output;
    output << "SECTION\tKEY\tVALUE\n";
    for (const auto& row : BuildRows(options, snapshot)) {
        output << TableField(row[0]) << '\t' << TableField(row[1]) << '\t'
               << TableField(row[2]) << '\n';
    }
    return output.str();
}

std::string RenderText(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    std::ostringstream output;
    std::string currentSection;
    for (const auto& row : BuildRows(options, snapshot)) {
        if (row[0] != currentSection) {
            if (!currentSection.empty()) output << '\n';
            currentSection = row[0];
            output << '[' << currentSection << "]\n";
        }
        std::string key = row[1];
        std::string value = row[2];
        if (row[0] == "memory" && row[1] == "total_physical_bytes") {
            key = "Physical RAM total";
            value = HostmapFormatUtils::Bytes(std::stoull(value));
        } else if (row[0] == "memory" && row[1] == "available_physical_bytes") {
            key = "Physical RAM available";
            value = HostmapFormatUtils::Bytes(std::stoull(value));
        } else if (row[0] == "memory" && row[1] == "used_physical_bytes") {
            key = "Physical RAM used";
            value = HostmapFormatUtils::Bytes(std::stoull(value));
        } else if (row[0] == "memory" && row[1] == "total_page_file_bytes") {
            key = "Page-file total";
            value = HostmapFormatUtils::Bytes(std::stoull(value));
        } else if (row[0] == "memory" && row[1] == "available_page_file_bytes") {
            key = "Page-file available";
            value = HostmapFormatUtils::Bytes(std::stoull(value));
        }
        output << "  " << key << ": " << value << '\n';
    }
    return output.str();
}

bool WritePipe(const std::string& command, const std::string& text, std::string& error) {
    FILE* pipe = _popen(command.c_str(), "w");
    if (!pipe) {
        error = "hostmap: failed to open pipe command";
        return false;
    }

    bool success = true;
    size_t offset = 0;
    while (offset < text.size()) {
        const size_t written = std::fwrite(text.data() + offset, 1, text.size() - offset, pipe);
        if (written == 0) {
            error = "hostmap: failed writing to pipe command";
            success = false;
            break;
        }
        offset += written;
    }
    if (success && std::fflush(pipe) != 0) {
        error = "hostmap: failed flushing pipe command";
        success = false;
    }
    const int status = _pclose(pipe);
    if (status == -1) {
        if (success) error = "hostmap: failed to close pipe command";
        success = false;
    } else if (status != 0) {
        if (success) error = "hostmap: pipe command failed with exit status " + std::to_string(status);
        success = false;
    }
    return success;
}

std::string RenderOutput(const HostmapOptions& options, const HostmapSnapshot& snapshot) {
    switch (options.format) {
        case HostmapFormat::Json: return RenderJson(options, snapshot);
        case HostmapFormat::Csv: return RenderCsv(options, snapshot);
        case HostmapFormat::Table: return RenderTable(options, snapshot);
        case HostmapFormat::Text: return RenderText(options, snapshot);
    }
    return {};
}

}

bool HostmapReporter::Render(const HostmapOptions& options, const HostmapSnapshot& snapshot,
                             std::string& error) {
    const std::string output = RenderOutput(options, snapshot);
    if (!options.pipeCommand.empty()) return WritePipe(options.pipeCommand, output, error);
    std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
    std::cout.flush();
    if (!std::cout) {
        error = "hostmap: failed writing to standard output";
        return false;
    }
    return true;
}
