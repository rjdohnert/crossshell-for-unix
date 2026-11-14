#pragma once

#include <string>
#include <vector>

enum class IconvFormat {
    Plain,
    Json,
    Csv,
    Table
};

enum class EncodingKind {
    WindowsCodePage,
    Utf8,
    Utf16,
    Utf16LE,
    Utf16BE,
    Utf32,
    Utf32LE,
    Utf32BE
};

struct IconvEncoding {
    EncodingKind kind = EncodingKind::Utf8;
    unsigned int codePage = 65001;
    std::string name = "UTF-8";
    bool withBom = false;
    bool ignoreInvalid = false;
    bool transliterate = false;
};

struct IconvOptions {
    std::string fromCode = "UTF-8";
    std::string toCode = "UTF-8";
    std::string outputFile;
    std::vector<std::string> inputFiles;
    std::string pipeCommand;
    IconvFormat format = IconvFormat::Plain;
    bool discardInvalid = false;
    bool silent = false;
    bool listEncodings = false;
    bool showHelp = false;
    bool showVersion = false;
};
