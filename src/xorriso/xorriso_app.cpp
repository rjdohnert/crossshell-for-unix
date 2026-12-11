#include "iso_builder.hpp"
#include "iso_extractor.hpp"
#include "iso_inspector.hpp"
#include "option_parser.hpp"
#include "xorriso_app.hpp"
#include "xorriso_config.hpp"

int XorrisoApplication::Run(int argc, char* argv[]) {
    XorrisoConfig cfg;
    bool exitEarly = false;
    if (!m_parser.Parse(argc, argv, cfg, exitEarly)) return 1;
    if (exitEarly) return 0;

    bool result = false;
    const auto startTime = std::chrono::steady_clock::now();
    switch (cfg.mode) {
        case EngineMode::Mkisofs:
            if (cfg.isoPath.empty() || cfg.sourceDir.empty() || !cfg.extractDir.empty()) {
                std::cerr << "[-] Error: creation requires -o <out.iso> and one source directory.\n";
                return 1;
            }
            result = IsoBuilder::Build(cfg);
            break;
        case EngineMode::Extract:
            if (cfg.isoPath.empty() || cfg.extractDir.empty() || !cfg.sourceDir.empty()) {
                std::cerr << "[-] Error: extraction requires -extract <in.iso> <out_dir>.\n";
                return 1;
            }
            result = IsoExtractor::Extract(cfg);
            break;
        case EngineMode::Inspect:
            if (cfg.isoPath.empty() || !cfg.sourceDir.empty() || !cfg.extractDir.empty()) {
                std::cerr << "[-] Error: inspection requires -indev <image.iso> -toc.\n";
                return 1;
            }
            result = IsoInspector::Inspect(cfg);
            break;
        case EngineMode::Help:
        default:
            std::cerr << "[-] Error: no operation was specified.\n";
            OptionParser::PrintHelp();
            return 1;
    }

    const auto duration = std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(
        std::chrono::steady_clock::now() - startTime);
    if (!result) {
        std::cerr << "[-] Operation failed.\n";
        return 1;
    }
    std::cout << "[+] Operation completed successfully in " << duration.count() << " ms.\n";
    return 0;
}
