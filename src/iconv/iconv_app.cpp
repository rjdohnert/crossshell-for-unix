#include "iconv_app.hpp"

#include "iconv_codec.hpp"
#include "iconv_options.hpp"
#include "iconv_reporter.hpp"

#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <io.h>

int IconvApp::Run(int argc, char* argv[]) {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1) {
        std::cerr << "iconv: failed to configure binary standard streams\n";
        return 1;
    }
    IconvOptions options;
    std::string error;
    if (!IconvOptionsParser::Parse(argc, argv, options, error)) {
        std::cerr << error << '\n';
        return 2;
    }
    if (options.showHelp) {
        IconvOptionsParser::PrintHelp();
        return 0;
    }
    if (options.showVersion) {
        IconvOptionsParser::PrintVersion();
        return 0;
    }
    if (options.listEncodings) {
        IconvCodec::PrintEncodings();
        return 0;
    }

    IconvEncoding fromEncoding;
    IconvEncoding toEncoding;
    if (!IconvCodec::ParseEncoding(options.fromCode, fromEncoding, error)) {
        std::cerr << "iconv: " << error << '\n';
        return 2;
    }
    if (!IconvCodec::ParseEncoding(options.toCode, toEncoding, error)) {
        std::cerr << "iconv: " << error << '\n';
        return 2;
    }
    options.toCode = toEncoding.name;

    std::string result;
    int status = 0;
    for (const std::string& fileName : options.inputFiles) {
        std::string input;
        if (fileName == "-") {
            input.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
            if (std::cin.bad()) {
                if (!options.silent) std::cerr << "iconv: failed reading standard input\n";
                status = 1;
                continue;
            }
        } else {
            std::ifstream inputFile(fileName, std::ios::binary);
            if (!inputFile) {
                if (!options.silent) std::cerr << "iconv: cannot open input file: " << fileName << '\n';
                status = 1;
                continue;
            }
            input.assign(std::istreambuf_iterator<char>(inputFile), std::istreambuf_iterator<char>());
            if (inputFile.bad()) {
                if (!options.silent) std::cerr << "iconv: failed reading input file: " << fileName << '\n';
                status = 1;
                continue;
            }
        }

        std::wstring wide;
        std::string converted;
        if (!IconvCodec::Decode(input, fromEncoding, options.discardInvalid, wide, error) ||
            !IconvCodec::Encode(wide, toEncoding, options.discardInvalid, converted, error)) {
            if (!options.silent) std::cerr << "iconv: " << fileName << ": " << error << '\n';
            status = 1;
            continue;
        }
        result.append(converted);
    }

    std::string writeError;
    if (!IconvReporter::Write(result, options, writeError)) {
        if (!options.silent) std::cerr << "iconv: " << writeError << '\n';
        return 1;
    }
    return status;
}
