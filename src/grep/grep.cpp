#include "grep.hpp"

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
    std::vector<std::string> storage;
    std::vector<char*> arguments;
    storage.reserve(static_cast<size_t>(argc));
    arguments.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        const int required = WideCharToMultiByte(
            CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1,
            nullptr, 0, nullptr, nullptr);
        std::string value(required > 1 ? static_cast<size_t>(required - 1) : 0, '\0');
        if (required > 0) {
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1,
                                value.data(),
                                static_cast<int>(value.size()) + 1,
                                nullptr, nullptr);
        }
        storage.push_back(std::move(value));
        arguments.push_back(storage.back().data());
    }
    GrepApplication app;
    return app.Run(argc, arguments.data());
}
#else
int main(int argc, char* argv[]) {
    GrepApplication app;
    return app.Run(argc, argv);
}
#endif
