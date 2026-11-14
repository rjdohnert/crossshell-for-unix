#include "hostid_reporter.hpp"

#include <cstdio>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

std::string FormatHostId(unsigned int hostId) {
    std::ostringstream stream;
    stream << std::setw(8) << std::setfill('0') << std::hex << std::nouppercase << hostId;
    return stream.str();
}

bool WritePipe(const std::string& command, const std::string& output, std::string& error) {
    FILE* pipe = _popen(command.c_str(), "w");
    if (!pipe) {
        error = "hostid: failed to open pipe command";
        return false;
    }

    bool succeeded = true;
    size_t offset = 0;
    while (offset < output.size()) {
        const size_t written = std::fwrite(output.data() + offset, 1, output.size() - offset, pipe);
        if (written == 0) {
            error = "hostid: failed writing to pipe command";
            succeeded = false;
            break;
        }
        offset += written;
    }
    if (succeeded && std::fflush(pipe) != 0) {
        error = "hostid: failed flushing pipe command";
        succeeded = false;
    }

    const int status = _pclose(pipe);
    if (status == -1) {
        if (succeeded) error = "hostid: failed to close pipe command";
        succeeded = false;
    } else if (status != 0) {
        if (succeeded) error = "hostid: pipe command failed with exit status " + std::to_string(status);
        succeeded = false;
    }
    return succeeded;
}

}

bool HostidReporter::Emit(const HostidOptions& options, unsigned int hostId, std::string& error) {
    const std::string value = FormatHostId(hostId);
    std::string output;
    switch (options.format) {
        case HostidOutputFormat::Json:
            output = "{\"hostid\":\"" + value + "\"}\n";
            break;
        case HostidOutputFormat::Csv:
            output = "hostid\r\n" + value + "\r\n";
            break;
        case HostidOutputFormat::Table:
            output = "HOSTID\n------\n" + value + "\n";
            break;
        case HostidOutputFormat::Standard:
            output = value + "\n";
            break;
    }

    if (!options.pipeCommand.empty()) return WritePipe(options.pipeCommand, output, error);
    std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
    std::cout.flush();
    if (!std::cout) {
        error = "hostid: failed writing to standard output";
        return false;
    }
    return true;
}
