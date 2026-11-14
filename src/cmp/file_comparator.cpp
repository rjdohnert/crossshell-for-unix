#include "file_comparator.hpp"

#include "byte_stream.hpp"
#include "formatter.hpp"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <utility>

namespace CmpUtil {

FileComparator::FileComparator(Options options) : options_(std::move(options)) {}

ExitCode FileComparator::run() {
    if (options_.file1 == "-" && options_.file2 == "-") {
        std::cerr << "cmp: standard input cannot be used for both operands\n";
        return ExitCode::Error;
    }

    ChunkedStream stream1(options_.file1);
    ChunkedStream stream2(options_.file2);
    if (!stream1.open()) {
        std::cerr << "cmp: " << options_.file1
                  << ": cannot open input: access denied or file not found\n";
        return ExitCode::Error;
    }
    if (!stream2.open()) {
        std::cerr << "cmp: " << options_.file2
                  << ": cannot open input: access denied or file not found\n";
        return ExitCode::Error;
    }

    stream1.skip(options_.skip1);
    stream2.skip(options_.skip2);
    if (stream1.has_error() || stream2.has_error()) {
        std::cerr << "cmp: read error while skipping input\n";
        return ExitCode::Error;
    }

    uint64_t byteCount = 0;
    uint64_t lineCount = 1;
    bool filesDiffer = false;

    while (byteCount < options_.limit_bytes) {
        uint8_t byte1 = 0;
        uint8_t byte2 = 0;
        const bool read1 = stream1.read_byte(byte1);
        const bool read2 = stream2.read_byte(byte2);

        if (stream1.has_error() || stream2.has_error()) {
            const std::string& failedFile = stream1.has_error()
                ? options_.file1 : options_.file2;
            std::cerr << "cmp: read error on " << failedFile << "\n";
            return ExitCode::Error;
        }

        if (!read1 || !read2) {
            if (read1 != read2) {
                filesDiffer = true;
                if (!options_.silent) {
                    const std::string& shortFile = !read1 ? options_.file1 : options_.file2;
                    std::cerr << "cmp: EOF on " << shortFile;
                    if (byteCount > 0) {
                        std::cerr << " after byte " << byteCount
                                  << ", line " << lineCount;
                    } else {
                        std::cerr << " which is empty";
                    }
                    std::cerr << "\n";
                }
            }
            break;
        }

        ++byteCount;
        if (byte1 != byte2) {
            filesDiffer = true;
            if (options_.silent) return ExitCode::Differ;

            if (options_.verbose_all) {
                std::cout << std::dec << std::setw(6) << byteCount << " "
                          << std::oct << std::setw(3) << static_cast<int>(byte1) << " "
                          << std::oct << std::setw(3) << static_cast<int>(byte2) << "\n";
            } else {
                std::cout << options_.file1 << " " << options_.file2
                          << " differ: byte " << std::dec << byteCount
                          << ", line " << lineCount;
                if (options_.print_bytes) {
                    std::cout << " is " << std::oct << static_cast<int>(byte1)
                              << " " << Formatter::byte_representation(byte1)
                              << " " << std::oct << static_cast<int>(byte2)
                              << " " << Formatter::byte_representation(byte2);
                }
                std::cout << "\n";
                return std::cout ? ExitCode::Differ : ExitCode::Error;
            }
        }

        if (byte1 == '\n') ++lineCount;
    }

    if (!std::cout) return ExitCode::Error;
    return filesDiffer ? ExitCode::Differ : ExitCode::Identical;
}

}
