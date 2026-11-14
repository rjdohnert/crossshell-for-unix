#include "inetd_config.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <utility>

namespace {

bool TokenizeLine(const std::string& line, std::vector<std::string>& tokens, std::string& error) {
    std::string current;
    bool quoted = false;
    bool tokenStarted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '\\' && quoted && i + 1 < line.size() &&
            (line[i + 1] == '\\' || line[i + 1] == '"')) {
            current.push_back(line[++i]);
            tokenStarted = true;
        } else if (ch == '"') {
            quoted = !quoted;
            tokenStarted = true;
        } else if (ch == '#' && !quoted) {
            break;
        } else if (std::isspace(static_cast<unsigned char>(ch)) && !quoted) {
            if (tokenStarted) {
                tokens.push_back(std::move(current));
                current.clear();
                tokenStarted = false;
            }
        } else {
            current.push_back(ch);
            tokenStarted = true;
        }
    }
    if (quoted) {
        error = "unterminated quoted field";
        return false;
    }
    if (tokenStarted) tokens.push_back(std::move(current));
    return true;
}

bool IsBuiltin(const std::string& name) {
    return name == "echo" || name == "daytime" || name == "discard";
}

}

bool InetdConfigParser::Parse(const std::string& path, std::vector<InetdService>& services,
                              std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open configuration file: " + path;
        return false;
    }

    std::string line;
    size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        std::vector<std::string> fields;
        std::string lineError;
        if (!TokenizeLine(line, fields, lineError)) {
            error = path + ":" + std::to_string(lineNumber) + ": " + lineError;
            return false;
        }
        if (fields.empty()) continue;
        if (fields.size() < 6) {
            error = path + ":" + std::to_string(lineNumber) + ": expected at least 6 fields";
            return false;
        }

        InetdService service;
        service.name = fields[0];
        service.socketType = fields[1];
        service.protocol = fields[2];
        service.waitMode = fields[3];
        service.user = fields[4];
        service.program = fields[5];
        service.arguments.assign(fields.begin() + 6, fields.end());

        if (service.name.empty() || service.program.empty() || service.user.empty()) {
            error = path + ":" + std::to_string(lineNumber) + ": service name, user, and program cannot be empty";
            return false;
        }
        if ((service.socketType != "stream" && service.socketType != "dgram") ||
            (service.protocol != "tcp" && service.protocol != "udp") ||
            (service.waitMode != "wait" && service.waitMode != "nowait")) {
            error = path + ":" + std::to_string(lineNumber) + ": invalid socket type, protocol, or wait mode";
            return false;
        }
        if ((service.socketType == "stream") != (service.protocol == "tcp")) {
            error = path + ":" + std::to_string(lineNumber) + ": stream services require tcp and dgram requires udp";
            return false;
        }
        if (service.program == "internal") {
            if (IsBuiltin(service.name)) {
                service.handler = service.name;
            } else if (service.arguments.size() == 1 && IsBuiltin(service.arguments[0])) {
                service.handler = service.arguments[0];
                service.arguments.clear();
            } else {
                error = path + ":" + std::to_string(lineNumber) +
                        ": internal services must use echo, daytime, or discard as the service name or sole argument";
                return false;
            }
            if (!service.arguments.empty()) {
                error = path + ":" + std::to_string(lineNumber) + ": built-in services do not accept arguments";
                return false;
            }
        } else if (service.protocol == "udp") {
            error = path + ":" + std::to_string(lineNumber) +
                    ": external UDP services are unsupported; use a built-in or TCP service";
            return false;
        }
        if (service.socketType == "dgram" && service.waitMode == "nowait") {
            service.waitMode = "wait";
        }
        services.push_back(std::move(service));
    }
    if (input.bad()) {
        error = "failed while reading configuration file: " + path;
        return false;
    }
    if (services.empty()) {
        error = "configuration contains no services: " + path;
        return false;
    }
    return true;
}
