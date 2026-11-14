#include "cmp_application.hpp"

#include "arg_parser.hpp"
#include "file_comparator.hpp"
#include "help_system.hpp"

#include <iostream>
#include <utility>

namespace CmpUtil {

int CmpApplication::execute(int argc, char* argv[]) {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    Options options;
    if (!ArgParser::parse(argc, argv, options)) {
        return static_cast<int>(ExitCode::Error);
    }
    if (options.show_help) {
        HelpSystem::print_help();
        return static_cast<int>(ExitCode::Identical);
    }
    if (options.show_version) {
        HelpSystem::print_version();
        return static_cast<int>(ExitCode::Identical);
    }

    return static_cast<int>(FileComparator(std::move(options)).run());
}

}
