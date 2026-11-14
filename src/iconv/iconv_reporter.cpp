#include "iconv_reporter.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {

std::string Base64(const std::string& input) {
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    output.reserve(((input.size() + 2) / 3) * 4);
    for (size_t i = 0; i < input.size(); i += 3) {
        const unsigned int a = static_cast<unsigned char>(input[i]);
        const unsigned int b = i + 1 < input.size() ? static_cast<unsigned char>(input[i + 1]) : 0;
        const unsigned int c = i + 2 < input.size() ? static_cast<unsigned char>(input[i + 2]) : 0;
        const unsigned int value = (a << 16) | (b << 8) | c;
        output.push_back(alphabet[(value >> 18) & 0x3F]);
        output.push_back(alphabet[(value >> 12) & 0x3F]);
        output.push_back(i + 1 < input.size() ? alphabet[(value >> 6) & 0x3F] : '=');
        output.push_back(i + 2 < input.size() ? alphabet[value & 0x3F] : '=');
    }
    return output;
}

std::string JsonEscape(const std::string& input) {
    std::ostringstream output;
    for (unsigned char ch : input) {
        switch (ch) {
        case '"': output << "\\\""; break;
        case '\\': output << "\\\\"; break;
        case '\b': output << "\\b"; break;
        case '\f': output << "\\f"; break;
        case '\n': output << "\\n"; break;
        case '\r': output << "\\r"; break;
        case '\t': output << "\\t"; break;
        default:
            if (ch < 0x20) {
                static constexpr char hex[] = "0123456789abcdef";
                output << "\\u00" << hex[ch >> 4] << hex[ch & 0x0F];
            } else {
                output << static_cast<char>(ch);
            }
        }
    }
    return output.str();
}

std::string CsvEscape(const std::string& input) {
    std::string output = "\"";
    for (char ch : input) {
        if (ch == '"') output.push_back('"');
        output.push_back(ch);
    }
    output.push_back('"');
    return output;
}

bool WritePipe(const std::string& command, const std::string& data, std::string& error) {
    FILE* pipe = _popen(command.c_str(), "wb");
    if (!pipe) {
        error = "unable to start output pipe";
        return false;
    }
    size_t written = 0;
    while (written < data.size()) {
        const size_t amount = std::fwrite(data.data() + written, 1, data.size() - written, pipe);
        if (amount == 0) break;
        written += amount;
    }
    const int closeStatus = _pclose(pipe);
    if (written != data.size()) {
        error = "failed while writing to output pipe";
        return false;
    }
    if (closeStatus != 0) {
        error = "output pipe exited with status " + std::to_string(closeStatus);
        return false;
    }
    return true;
}

}

std::string IconvReporter::Format(const std::string& data, const std::string& encoding, IconvFormat format) {
    if (format == IconvFormat::Plain) return data;
    const std::string encoded = Base64(data);
    if (format == IconvFormat::Json) {
        return "{\"encoding\":\"" + JsonEscape(encoding) + "\",\"data_base64\":\"" + encoded + "\"}\n";
    }
    if (format == IconvFormat::Csv) {
        return "encoding,data_base64\r\n" + CsvEscape(encoding) + "," + CsvEscape(encoded) + "\r\n";
    }
    return "encoding       data_base64\n" + encoding + " " + encoded + "\n";
}

bool IconvReporter::Write(const std::string& data, const IconvOptions& options, std::string& error) {
    const std::string formatted = Format(data, options.toCode, options.format);
    if (!options.pipeCommand.empty()) return WritePipe(options.pipeCommand, formatted, error);
    if (!options.outputFile.empty()) {
        std::ofstream output(options.outputFile, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "cannot open output file: " + options.outputFile;
            return false;
        }
        output.write(formatted.data(), static_cast<std::streamsize>(formatted.size()));
        output.close();
        if (!output) {
            error = "failed writing output file: " + options.outputFile;
            return false;
        }
        return true;
    }
    std::cout.write(formatted.data(), static_cast<std::streamsize>(formatted.size()));
    if (!std::cout) {
        error = "failed writing standard output";
        return false;
    }
    return true;
}
