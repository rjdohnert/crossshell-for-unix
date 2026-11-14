#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "app.hpp"

#include <windows.h>
#include <shellapi.h>

#include <iostream>

int main() {
    int argument_count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argument_count);
    if (arguments == nullptr) {
        std::cerr << "getent: cannot read the Unicode command line\n";
        return 3;
    }

    const int result = getent::run(argument_count, arguments);
    LocalFree(arguments);
    return result;
}
