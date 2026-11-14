#include "command_line_parser.hpp"
#include "input_pipeline.hpp"
#include "mod_options.hpp"
#include "string_utils.hpp"
#include "usermod_app.hpp"
#include "windows_account_modifier.hpp"

namespace {

class PasswordWiper {
public:
    explicit PasswordWiper(std::optional<std::string>& password)
        : password_(password) {}

    ~PasswordWiper() {
        if (password_.has_value() && !password_->empty()) {
            SecureZeroMemory(password_->data(), password_->size());
        }
    }

private:
    std::optional<std::string>& password_;
};

bool ReadOptionValue(int& index, int argc, char* argv[],
                     std::string_view option, std::string& value,
                     std::string& error) {
    if (index + 1 >= argc || argv[index + 1] == nullptr) {
        error = "missing value for " + std::string(option);
        return false;
    }
    value = argv[++index];
    return true;
}

bool ParseGroupList(std::string_view value,
                    std::vector<std::string>& groups,
                    std::string& error) {
    groups.clear();
    if (value.empty()) {
        return true;
    }
    groups = StringUtils::Split(value, ',');
    if (std::any_of(groups.begin(), groups.end(),
                    [](const std::string& group) { return group.empty(); })) {
        error = "group lists cannot contain empty entries";
        return false;
    }
    return true;
}

}  // namespace

int Application::Run(int argc, char* argv[]) {
    if (argc < 2) {
        if (InputPipeline::IsPipeActive()) {
            return InputPipeline::ProcessBatchPipe(ModOptions{});
        }
        CommandLineParser::PrintHelp();
        return 2;
    }

    ModOptions options;
    std::string error;
    bool positionalOnly = false;
    bool usernameSpecified = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i] == nullptr ? "" : argv[i];
        if (!positionalOnly && argument == "--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-h" || argument == "--help" ||
             argument == "/?")) {
            CommandLineParser::PrintHelp();
            return 0;
        }
        if (!positionalOnly && argument == "--version") {
            CommandLineParser::PrintVersion();
            return 0;
        }
        if (!positionalOnly &&
            (argument == "-v" || argument == "--verbose")) {
            options.verbose = true;
            continue;
        }
        if (!positionalOnly && argument == "--pipe") {
            options.pipeMode = true;
            continue;
        }
        if (!positionalOnly && argument == "--stdin-password") {
            options.stdinPassword = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-a" || argument == "--append")) {
            options.appendGroups = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-m" || argument == "--move-home")) {
            options.moveHome = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-L" || argument == "--lock")) {
            options.lockAccount = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-U" || argument == "--unlock")) {
            options.lockAccount = false;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-f" ||
             argument == "--force-password-change")) {
            options.mustChangePassword = true;
            continue;
        }
        if (!positionalOnly && argument == "--never-expires") {
            options.passwordNeverExpires = true;
            continue;
        }
        if (!positionalOnly && argument == "--expires") {
            options.passwordNeverExpires = false;
            continue;
        }
        if (!positionalOnly && (argument == "-p" || argument == "--password")) {
            std::cerr << "usermod: cleartext command-line passwords are not "
                         "accepted; use --stdin-password.\n";
            return 2;
        }

        std::string value;
        if (!positionalOnly &&
            (argument == "-c" || argument == "--comment")) {
            if (!ReadOptionValue(i, argc, argv, argument, value, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.comment = std::move(value);
            continue;
        }
        if (!positionalOnly && argument == "--full-name") {
            if (!ReadOptionValue(i, argc, argv, argument, value, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.fullName = std::move(value);
            continue;
        }
        if (!positionalOnly &&
            (argument == "-d" || argument == "--home-dir")) {
            if (!ReadOptionValue(i, argc, argv, argument, value, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.homeDir = std::move(value);
            continue;
        }
        if (!positionalOnly &&
            (argument == "-g" || argument == "--gid" ||
             argument == "--group")) {
            if (!ReadOptionValue(i, argc, argv, argument, value, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.primaryGroup = std::move(value);
            continue;
        }
        if (!positionalOnly &&
            (argument == "-G" || argument == "--groups")) {
            if (!ReadOptionValue(i, argc, argv, argument, value, error) ||
                !ParseGroupList(value, options.supplementaryGroups, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.supplementaryGroupsSpecified = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == "-l" || argument == "--login")) {
            if (!ReadOptionValue(i, argc, argv, argument, value, error)) {
                std::cerr << "usermod: " << error << "\n";
                return 2;
            }
            options.newLogin = std::move(value);
            continue;
        }

        if (!positionalOnly && !argument.empty() && argument[0] == '-') {
            std::cerr << "usermod: unrecognized option '" << argument
                      << "'\nTry 'usermod --help' for more information.\n";
            return 2;
        }
        if (usernameSpecified) {
            std::cerr << "usermod: only one login name may be specified.\n";
            return 2;
        }
        options.username = argument;
        usernameSpecified = true;
    }

    if (options.pipeMode && usernameSpecified) {
        std::cerr << "usermod: --pipe cannot be combined with a login name.\n";
        return 2;
    }
    if (options.stdinPassword && options.pipeMode) {
        std::cerr << "usermod: --stdin-password cannot be combined with "
                     "--pipe; use a pass= field in each record.\n";
        return 2;
    }
    if (options.moveHome && !options.homeDir.has_value() &&
        !options.pipeMode) {
        std::cerr << "usermod: --move-home requires --home-dir.\n";
        return 2;
    }
    if (options.appendGroups && !options.supplementaryGroupsSpecified &&
        !options.pipeMode) {
        std::cerr << "usermod: --append requires --groups.\n";
        return 2;
    }
    if (options.pipeMode ||
        (!usernameSpecified && InputPipeline::IsPipeActive())) {
        return InputPipeline::ProcessBatchPipe(options);
    }
    if (!usernameSpecified || options.username.empty()) {
        std::cerr << "usermod: a local login name is required.\n";
        return 2;
    }

    PasswordWiper passwordWiper(options.password);
    if (options.stdinPassword) {
        std::string& password = options.password.emplace();
        if (!InputPipeline::ReadPassword(password, error)) {
            std::cerr << "usermod: " << error << "\n";
            return 2;
        }
    }
    if (options.mustChangePassword.value_or(false) &&
        options.passwordNeverExpires.value_or(false)) {
        std::cerr << "usermod: --force-password-change conflicts with "
                     "--never-expires.\n";
        return 2;
    }

    if (options.verbose) {
        std::cout << "Target User: " << options.username << "\n";
        if (options.newLogin.has_value()) {
            std::cout << "New Login: " << options.newLogin.value() << "\n";
        }
        if (options.homeDir.has_value()) {
            std::cout << "New Home Dir: " << options.homeDir.value() << "\n";
        }
        if (options.lockAccount.has_value()) {
            std::cout << "Account Lock: "
                      << (options.lockAccount.value() ? "Enabled" : "Disabled")
                      << "\n";
        }
    }

    if (!WindowsAccountModifier::ModifyAccount(options, error)) {
        std::cerr << "usermod: " << error << "\n";
        return 1;
    }

    if (options.verbose) {
        std::cout << "usermod: account '" << options.username
                  << "' modified successfully.\n";
    }
    return 0;
}
