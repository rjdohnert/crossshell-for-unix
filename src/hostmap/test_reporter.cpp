#include "hostmap_reporter.hpp"

#include <iostream>
#include <sstream>

namespace {

bool Render(const HostmapOptions& options, const HostmapSnapshot& snapshot,
            std::string& output) {
    std::ostringstream capture;
    std::streambuf* previous = std::cout.rdbuf(capture.rdbuf());
    std::string error;
    const bool success = HostmapReporter::Render(options, snapshot, error);
    std::cout.rdbuf(previous);
    output = capture.str();
    return success && error.empty();
}

bool Contains(const std::string& output, const std::string& expected) {
    return output.find(expected) != std::string::npos;
}

}

int main() {
    HostmapSnapshot snapshot;
    HostSystemInfo system;
    system.computerName = "Name, \"quoted\"\nline";
    snapshot.system = system;

    HostCpuInfo cpu;
    cpu.processorModel = "Model \"quoted\"\nline";
    cpu.architecture = "Test Architecture";
    cpu.logicalProcessors = 4;
    cpu.pageSizeBytes = 4096;
    snapshot.cpu = cpu;
    snapshot.memory = std::nullopt;

    HostmapOptions options;
    options.showCpu = true;
    options.showMemory = true;
    options.format = HostmapFormat::Json;
    std::string output;
    if (!Render(options, snapshot, output) ||
        !Contains(output, "\"processor\"") ||
        !Contains(output, "\"memory\": null") ||
        Contains(output, "\"system\"") ||
        !Contains(output, "Model \\\"quoted\\\"\\nline")) {
        std::cerr << "Selected-section JSON escaping test failed.\n";
        return 1;
    }

    options = {};
    options.showSystem = true;
    options.format = HostmapFormat::Csv;
    if (!Render(options, snapshot, output) ||
        !Contains(output, "\"system\",\"computer_name\",\"Name, \"\"quoted\"\"\nline\"")) {
        std::cerr << "CSV quoting test failed.\n";
        return 1;
    }

    options.format = HostmapFormat::Table;
    if (!Render(options, snapshot, output) ||
        !Contains(output, "Name, \"quoted\"\\nline")) {
        std::cerr << "Table control-character escaping test failed.\n";
        return 1;
    }

    NetworkAdapterInfo adapter;
    adapter.name = "adapter-1";
    adapter.ipv6Addresses = {"2001:db8::1"};
    adapter.gateways = {"2001:db8::ff"};
    adapter.dnsServers = {"2001:db8::53"};
    snapshot.networkAdapters = std::vector<NetworkAdapterInfo>{adapter};
    options = {};
    options.showNetwork = true;
    options.format = HostmapFormat::Json;
    if (!Render(options, snapshot, output) ||
        !Contains(output, "\"ipv6\": [\"2001:db8::1\"]") ||
        !Contains(output, "\"gateways\": [\"2001:db8::ff\"]") ||
        !Contains(output, "\"dns_servers\": [\"2001:db8::53\"]")) {
        std::cerr << "Network JSON fields test failed.\n";
        return 1;
    }

    std::cout << "Hostmap reporter tests passed.\n";
    return 0;
}
