#include "option_parser.hpp"
#include "xorriso_config.hpp"

namespace {
bool RequireMode(XorrisoConfig& cfg, EngineMode mode) {
    if (cfg.mode != EngineMode::Help && cfg.mode != mode) {
        std::cerr << "[-] Error: command modes cannot be combined.\n";
        return false;
    }
    cfg.mode = mode;
    return true;
}

bool RequireValue(int argc, char* argv[], int& index, const char* option) {
    if (index + 1 >= argc || argv[index + 1][0] == '\0') {
        std::cerr << "[-] Error: option " << option << " requires a value.\n";
        return false;
    }
    ++index;
    return true;
}
}

void OptionParser::PrintHeader() {
    std::cout << "xorriso 5.3.0 - Windows ISO-9660 utility\n";
    std::cout << "Copyright (C) 2026. Roberto J. Dohnert. All rights reserved.\n";
}

void OptionParser::PrintHelp() {
    PrintHeader();
    std::cout << R"(
Usage:
  xorriso -as mkisofs -o <output.iso> [-V <label>] [-iso-level 1|2] <source_dir>
  xorriso -extract <input.iso> <target_dir>
  xorriso -indev <input.iso> -toc

Options:
  -as mkisofs       Create an ISO-9660 image.
  -o <path>         Set the output image path.
  -V <label>        Set the ISO volume identifier.
  -iso-level 1|2    Restrict or allow Level 2 filenames (default: 2).
  -v                Print each file written.
  -extract          Extract an ISO-9660 Level 1/2 filesystem.
  -osirrox          Compatibility spelling for extraction mode.
  -indev <path>     Select an image for inspection.
  -toc              Print the primary volume descriptor.
  -help, --help, /? Show this help.

Generated images include Joliet and Rock Ridge alternate names. UDF,
multi-session, and El Torito images are not implemented.
)";
}

bool OptionParser::Parse(int argc, char* argv[], XorrisoConfig& cfg, bool& exitEarly) const {
    exitEarly = false;
    if (argc < 2) {
        PrintHelp();
        exitEarly = true;
        return true;
    }

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-help" || arg == "/?" || arg == "--help") {
            PrintHelp();
            exitEarly = true;
            return true;
        }
        if (arg == "-v") {
            cfg.verbose = true;
        } else if (arg == "-as") {
            if (!RequireValue(argc, argv, i, "-as")) return false;
            if (std::string(argv[i]) != "mkisofs") {
                std::cerr << "[-] Error: only '-as mkisofs' is supported.\n";
                return false;
            }
            if (!RequireMode(cfg, EngineMode::Mkisofs)) return false;
        } else if (arg == "-o") {
            if (!RequireValue(argc, argv, i, "-o")) return false;
            if (!cfg.isoPath.empty()) {
                std::cerr << "[-] Error: output path was specified more than once.\n";
                return false;
            }
            cfg.isoPath = fs::path(argv[i]).wstring();
        } else if (arg == "-V") {
            if (!RequireValue(argc, argv, i, "-V")) return false;
            cfg.volumeID = argv[i];
        } else if (arg == "-iso-level") {
            if (!RequireValue(argc, argv, i, "-iso-level")) return false;
            const std::string value = argv[i];
            if (value != "1" && value != "2") {
                std::cerr << "[-] Error: ISO level must be 1 or 2.\n";
                return false;
            }
            cfg.isoLevel = value[0] - '0';
        } else if (arg == "-osirrox") {
            if (!RequireMode(cfg, EngineMode::Extract)) return false;
        } else if (arg == "-extract") {
            if (!RequireMode(cfg, EngineMode::Extract)) return false;
            if (i + 2 >= argc) {
                std::cerr << "[-] Error: -extract requires <input.iso> and <target_dir>.\n";
                return false;
            }
            cfg.isoPath = fs::path(argv[++i]).wstring();
            cfg.extractDir = fs::path(argv[++i]).wstring();
        } else if (arg == "-indev") {
            if (!RequireMode(cfg, EngineMode::Inspect)) return false;
            if (!RequireValue(argc, argv, i, "-indev")) return false;
            cfg.isoPath = fs::path(argv[i]).wstring();
        } else if (arg == "-toc") {
            if (!RequireMode(cfg, EngineMode::Inspect)) return false;
        } else if (!arg.empty() && arg[0] != '-') {
            if (!cfg.sourceDir.empty()) {
                std::cerr << "[-] Error: unexpected argument: " << arg << "\n";
                return false;
            }
            cfg.sourceDir = fs::path(arg).wstring();
        } else {
            std::cerr << "[-] Error: unsupported option: " << arg << "\n";
            return false;
        }
    }
    return true;
}
