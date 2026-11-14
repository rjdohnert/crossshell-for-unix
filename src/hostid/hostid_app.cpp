#include "hostid_app.hpp"

#include "hostid_identity.hpp"
#include "hostid_options.hpp"
#include "hostid_reporter.hpp"

#include <iostream>

int HostidApplication::Run(int argc, char* argv[]) const {
    HostidOptions options;
    std::string error;
    if (!HostidOptionsParser::Parse(argc, argv, options, error)) {
        std::cerr << error << '\n';
        HostidOptionsParser::PrintUsage();
        return 1;
    }
    if (options.showHelp) {
        HostidOptionsParser::PrintUsage();
        return 0;
    }
    if (options.showVersion) {
        HostidOptionsParser::PrintVersion();
        return 0;
    }

    HostIdentity identity;
    std::wstring identityError;
    if (!HostidIdentityProvider::Compute(identity, identityError)) {
        std::wcerr << identityError << L'\n';
        return 1;
    }
    if (!HostidReporter::Emit(options, identity.value, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    return 0;
}
