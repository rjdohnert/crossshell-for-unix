/**
 * CrossShell cc - native Clang/GCC compiler driver for Windows
 * Copyright 2026 PC/OpenSystems LLC.
 * Licensed under the BSD 3-Clause License.
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>

#pragma comment(lib, "advapi32.lib")

#define CC_VERSION L"1.3.0"
#define CC_MAX_PATH 32768
#define CC_RESPONSE_THRESHOLD 8000
#define CC_INITIAL_CAPACITY 4096

typedef enum {
    COMPILER_AUTO,
    COMPILER_CLANG,
    COMPILER_GCC
} CompilerPreference;

typedef struct {
    CompilerPreference preference;
    bool verbose;
    bool show_path;
    bool dry_run;
    bool info_only;
    wchar_t *compiler_path;
    wchar_t **arguments;
    size_t argument_count;
    size_t argument_capacity;
} CcConfig;

static void print_help(void) {
    wprintf(
        L"Usage: cc [wrapper-options] [compiler-options] files...\n\n"
        L"Wrapper options:\n"
        L"  --cc-compiler=auto|clang|gcc\n"
        L"  --cc-use-path=PATH\n"
        L"  --cc-show-path\n"
        L"  --cc-dry-run\n"
        L"  --cc-verbose\n"
        L"  --cc-help, -help\n"
        L"  --cc-version\n\n"
        L"All other arguments are forwarded to the selected compiler.\n"
    );
}

static void print_version(void) {
    wprintf(L"cc wrapper version %s\n", CC_VERSION);
    wprintf(L"Target Platform: Windows (Native Win32 Subsystem)\n");
}

static bool append_wchar(
    wchar_t **buffer,
    size_t *length,
    size_t *capacity,
    const wchar_t *value
) {
    size_t value_length = wcslen(value);
    if (*length > SIZE_MAX - value_length - 1) return false;
    size_t required = *length + value_length + 1;
    if (required > *capacity) {
        size_t new_capacity = *capacity ? *capacity : CC_INITIAL_CAPACITY;
        while (new_capacity < required) {
            if (new_capacity > SIZE_MAX / 2) return false;
            new_capacity *= 2;
        }
        wchar_t *new_buffer = realloc(
            *buffer,
            new_capacity * sizeof(wchar_t)
        );
        if (!new_buffer) return false;
        *buffer = new_buffer;
        *capacity = new_capacity;
    }
    memcpy(
        *buffer + *length,
        value,
        (value_length + 1) * sizeof(wchar_t)
    );
    *length += value_length;
    return true;
}

static bool append_character(
    wchar_t **buffer,
    size_t *length,
    size_t *capacity,
    wchar_t character
) {
    wchar_t value[2] = { character, L'\0' };
    return append_wchar(buffer, length, capacity, value);
}

static bool append_windows_argument(
    wchar_t **buffer,
    size_t *length,
    size_t *capacity,
    const wchar_t *argument
) {
    if (*length > 0 &&
        !append_character(buffer, length, capacity, L' ')) {
        return false;
    }

    bool quoted =
        !*argument ||
        wcschr(argument, L' ') != NULL ||
        wcschr(argument, L'\t') != NULL ||
        wcschr(argument, L'"') != NULL;
    if (quoted &&
        !append_character(buffer, length, capacity, L'"')) {
        return false;
    }

    for (const wchar_t *cursor = argument; ; ) {
        size_t backslashes = 0;
        while (*cursor == L'\\') {
            backslashes++;
            cursor++;
        }

        if (*cursor == L'\0') {
            size_t output = quoted ? backslashes * 2 : backslashes;
            for (size_t i = 0; i < output; i++) {
                if (!append_character(buffer, length, capacity, L'\\')) {
                    return false;
                }
            }
            break;
        }
        if (*cursor == L'"') {
            for (size_t i = 0; i < backslashes * 2 + 1; i++) {
                if (!append_character(buffer, length, capacity, L'\\')) {
                    return false;
                }
            }
            if (!append_character(buffer, length, capacity, L'"')) {
                return false;
            }
        } else {
            for (size_t i = 0; i < backslashes; i++) {
                if (!append_character(buffer, length, capacity, L'\\')) {
                    return false;
                }
            }
            if (!append_character(buffer, length, capacity, *cursor)) {
                return false;
            }
        }
        cursor++;
    }

    return !quoted ||
        append_character(buffer, length, capacity, L'"');
}

static bool build_command_line(
    const wchar_t *executable,
    wchar_t **arguments,
    size_t argument_count,
    wchar_t **command_line
) {
    wchar_t *buffer = NULL;
    size_t length = 0;
    size_t capacity = 0;
    if (!append_windows_argument(
            &buffer,
            &length,
            &capacity,
            executable
        )) {
        free(buffer);
        return false;
    }
    for (size_t i = 0; i < argument_count; i++) {
        if (!append_windows_argument(
                &buffer,
                &length,
                &capacity,
                arguments[i]
            )) {
            free(buffer);
            return false;
        }
    }
    *command_line = buffer;
    return true;
}

static wchar_t *environment_value(const wchar_t *name) {
    DWORD required = GetEnvironmentVariableW(name, NULL, 0);
    if (!required) return NULL;
    wchar_t *value = calloc(required, sizeof(wchar_t));
    if (!value) return NULL;
    if (!GetEnvironmentVariableW(name, value, required)) {
        free(value);
        return NULL;
    }
    return value;
}

static bool file_exists(const wchar_t *path) {
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES &&
        !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static bool format_path(
    wchar_t *buffer,
    size_t capacity,
    const wchar_t *root,
    const wchar_t *suffix
) {
    return swprintf_s(
        buffer,
        capacity,
        L"%s\\%s",
        root,
        suffix
    ) >= 0;
}

static wchar_t *search_path(const wchar_t *name) {
    wchar_t *path = malloc(CC_MAX_PATH * sizeof(wchar_t));
    if (!path) return NULL;
    DWORD result = SearchPathW(
        NULL,
        name,
        L".exe",
        CC_MAX_PATH,
        path,
        NULL
    );
    if (!result || result >= CC_MAX_PATH) {
        free(path);
        return NULL;
    }
    return path;
}

static wchar_t *probe_environment_base(
    const wchar_t *variable,
    const wchar_t *suffix
) {
    wchar_t *root = environment_value(variable);
    if (!root) return NULL;
    wchar_t path[CC_MAX_PATH];
    bool valid = format_path(path, _countof(path), root, suffix);
    free(root);
    return valid && file_exists(path) ? _wcsdup(path) : NULL;
}

static wchar_t *probe_registry(HKEY root, const wchar_t *subkey) {
    HKEY key = NULL;
    LRESULT result = RegOpenKeyExW(
        root,
        subkey,
        0,
        KEY_READ | KEY_WOW64_64KEY,
        &key
    );
    if (result != ERROR_SUCCESS) return NULL;

    DWORD required = 0;
    result = RegQueryValueExW(
        key,
        L"",
        NULL,
        NULL,
        NULL,
        &required
    );
    wchar_t *value = result == ERROR_SUCCESS && required > sizeof(wchar_t)
        ? calloc(required / sizeof(wchar_t) + 1, sizeof(wchar_t))
        : NULL;
    if (value) {
        result = RegQueryValueExW(
            key,
            L"",
            NULL,
            NULL,
            (LPBYTE)value,
            &required
        );
        if (result != ERROR_SUCCESS) {
            free(value);
            value = NULL;
        }
    }
    RegCloseKey(key);
    return value;
}

static wchar_t *locate_clang(void) {
    wchar_t *path = search_path(L"clang");
    if (path) return path;

    static const wchar_t *ENVIRONMENTS[] = {
        L"LLVM_HOME", L"CLANG_HOME", L"LLVM_PATH", NULL
    };
    for (size_t i = 0; ENVIRONMENTS[i]; i++) {
        path = probe_environment_base(ENVIRONMENTS[i], L"bin\\clang.exe");
        if (path) return path;
    }

    static const struct {
        HKEY root;
        const wchar_t *key;
    } REGISTRY_KEYS[] = {
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\LLVM\\LLVM" },
        { HKEY_CURRENT_USER, L"SOFTWARE\\LLVM\\LLVM" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\LLVM\\LLVM" }
    };
    for (size_t i = 0; i < ARRAYSIZE(REGISTRY_KEYS); i++) {
        wchar_t *root = probe_registry(
            REGISTRY_KEYS[i].root,
            REGISTRY_KEYS[i].key
        );
        if (root) {
            wchar_t candidate[CC_MAX_PATH];
            bool valid = format_path(
                candidate,
                _countof(candidate),
                root,
                L"bin\\clang.exe"
            );
            free(root);
            if (valid && file_exists(candidate)) return _wcsdup(candidate);
        }
    }

    const wchar_t *program_files = environment_value(L"ProgramFiles");
    const wchar_t *program_files_x86 = environment_value(L"ProgramFiles(x86)");
    const wchar_t *profile = environment_value(L"USERPROFILE");
    wchar_t candidates[9][CC_MAX_PATH] = {{0}};
    if (program_files) {
        format_path(candidates[0], CC_MAX_PATH, program_files, L"LLVM\\bin\\clang.exe");
        format_path(
            candidates[1],
            CC_MAX_PATH,
            program_files,
            L"Microsoft Visual Studio\\2022\\Community\\VC\\Tools\\Llvm\\bin\\clang.exe"
        );
        format_path(
            candidates[2],
            CC_MAX_PATH,
            program_files,
            L"Microsoft Visual Studio\\2022\\Professional\\VC\\Tools\\Llvm\\bin\\clang.exe"
        );
        format_path(
            candidates[3],
            CC_MAX_PATH,
            program_files,
            L"Microsoft Visual Studio\\2022\\Enterprise\\VC\\Tools\\Llvm\\bin\\clang.exe"
        );
        format_path(
            candidates[4],
            CC_MAX_PATH,
            program_files,
            L"Microsoft Visual Studio\\2022\\BuildTools\\VC\\Tools\\Llvm\\bin\\clang.exe"
        );
    }
    if (program_files_x86) {
        format_path(
            candidates[5],
            CC_MAX_PATH,
            program_files_x86,
            L"LLVM\\bin\\clang.exe"
        );
    }
    if (profile) {
        format_path(
            candidates[6],
            CC_MAX_PATH,
            profile,
            L"scoop\\apps\\llvm\\current\\bin\\clang.exe"
        );
    }
    wcscpy_s(
        candidates[7],
        CC_MAX_PATH,
        L"C:\\msys64\\clang64\\bin\\clang.exe"
    );
    wcscpy_s(
        candidates[8],
        CC_MAX_PATH,
        L"C:\\ProgramData\\chocolatey\\bin\\clang.exe"
    );
    free((void *)program_files);
    free((void *)program_files_x86);
    free((void *)profile);
    for (size_t i = 0; i < ARRAYSIZE(candidates); i++) {
        if (*candidates[i] && file_exists(candidates[i])) {
            return _wcsdup(candidates[i]);
        }
    }
    return NULL;
}

static wchar_t *locate_gcc(void) {
    wchar_t *path = search_path(L"gcc");
    if (path) return path;

    static const wchar_t *ENVIRONMENTS[] = {
        L"MINGW_HOME", L"GCC_HOME", L"MSYS2_HOME", NULL
    };
    for (size_t i = 0; ENVIRONMENTS[i]; i++) {
        path = probe_environment_base(ENVIRONMENTS[i], L"bin\\gcc.exe");
        if (path) return path;
    }

    static const wchar_t *STATIC_PATHS[] = {
        L"C:\\msys64\\ucrt64\\bin\\gcc.exe",
        L"C:\\msys64\\mingw64\\bin\\gcc.exe",
        L"C:\\msys64\\usr\\bin\\gcc.exe",
        L"C:\\winlibs\\bin\\gcc.exe",
        L"C:\\mingw64\\bin\\gcc.exe",
        L"C:\\MinGW\\bin\\gcc.exe",
        L"C:\\TDM-GCC-64\\bin\\gcc.exe",
        L"C:\\ProgramData\\chocolatey\\bin\\gcc.exe",
        NULL
    };
    for (size_t i = 0; STATIC_PATHS[i]; i++) {
        if (file_exists(STATIC_PATHS[i])) return _wcsdup(STATIC_PATHS[i]);
    }

    wchar_t *profile = environment_value(L"USERPROFILE");
    if (profile) {
        wchar_t candidate[CC_MAX_PATH];
        if (format_path(
                candidate,
                _countof(candidate),
                profile,
                L"scoop\\apps\\gcc\\current\\bin\\gcc.exe"
            ) &&
            file_exists(candidate)) {
            free(profile);
            return _wcsdup(candidate);
        }
        if (format_path(
                candidate,
                _countof(candidate),
                profile,
                L"scoop\\apps\\mingw\\current\\bin\\gcc.exe"
            ) &&
            file_exists(candidate)) {
            free(profile);
            return _wcsdup(candidate);
        }
        free(profile);
    }
    return NULL;
}

static bool add_argument(CcConfig *config, const wchar_t *argument) {
    if (config->argument_count == config->argument_capacity) {
        if (config->argument_capacity > SIZE_MAX / 2 / sizeof(wchar_t *)) {
            return false;
        }
        size_t capacity = config->argument_capacity * 2;
        wchar_t **arguments = realloc(
            config->arguments,
            capacity * sizeof(*arguments)
        );
        if (!arguments) return false;
        config->arguments = arguments;
        config->argument_capacity = capacity;
    }
    wchar_t *copy = _wcsdup(argument);
    if (!copy) return false;
    config->arguments[config->argument_count++] = copy;
    return true;
}

static void destroy_config(CcConfig *config) {
    free(config->compiler_path);
    for (size_t i = 0; i < config->argument_count; i++) {
        free(config->arguments[i]);
    }
    free(config->arguments);
}

static bool initialize_config(CcConfig *config) {
    memset(config, 0, sizeof(*config));
    config->argument_capacity = 32;
    config->arguments = calloc(
        config->argument_capacity,
        sizeof(*config->arguments)
    );
    return config->arguments != NULL;
}

static bool parse_arguments(
    CcConfig *config,
    int argc,
    wchar_t **argv
) {
    for (int i = 1; i < argc; i++) {
        const wchar_t *argument = argv[i];
        if (wcscmp(argument, L"--cc-help") == 0 ||
            wcscmp(argument, L"-help") == 0) {
            print_help();
            config->info_only = true;
            return true;
        }
        if (wcscmp(argument, L"--cc-version") == 0) {
            print_version();
            config->info_only = true;
            return true;
        }
        if (wcscmp(argument, L"--cc-show-path") == 0) {
            config->show_path = true;
        } else if (wcscmp(argument, L"--cc-dry-run") == 0) {
            config->dry_run = true;
        } else if (wcscmp(argument, L"--cc-verbose") == 0) {
            config->verbose = true;
        } else if (wcsncmp(argument, L"--cc-compiler=", 14) == 0) {
            const wchar_t *value = argument + 14;
            if (_wcsicmp(value, L"clang") == 0) config->preference = COMPILER_CLANG;
            else if (_wcsicmp(value, L"gcc") == 0) config->preference = COMPILER_GCC;
            else if (_wcsicmp(value, L"auto") == 0) config->preference = COMPILER_AUTO;
            else {
                fwprintf(stderr, L"cc: unknown compiler backend '%s'\n", value);
                return false;
            }
        } else if (wcsncmp(argument, L"--cc-use-path=", 14) == 0) {
            wchar_t *path = _wcsdup(argument + 14);
            if (!path || !*path) {
                free(path);
                fwprintf(stderr, L"cc: --cc-use-path requires a nonempty path\n");
                return false;
            }
            free(config->compiler_path);
            config->compiler_path = path;
        } else if (!add_argument(config, argument)) {
            fwprintf(stderr, L"cc: memory allocation failure\n");
            return false;
        }
    }
    return true;
}

static wchar_t *resolve_compiler(const CcConfig *config) {
    wchar_t *path = config->compiler_path
        ? _wcsdup(config->compiler_path)
        : NULL;
    if (!path) {
        if (config->preference == COMPILER_CLANG) path = locate_clang();
        else if (config->preference == COMPILER_GCC) path = locate_gcc();
        else {
            path = locate_clang();
            if (!path) path = locate_gcc();
        }
    }
    if (!path || !file_exists(path)) {
        free(path);
        return NULL;
    }
    return path;
}

static bool response_file_supported(
    const wchar_t *compiler,
    const wchar_t **extension
) {
    const wchar_t *name = wcsrchr(compiler, L'\\');
    name = name ? name + 1 : compiler;
    if (_wcsicmp(name, L"clang.exe") == 0 ||
        _wcsicmp(name, L"gcc.exe") == 0 ||
        _wcsicmp(name, L"clang-cl.exe") == 0) {
        *extension = L"rsp";
        return true;
    }
    return false;
}

static bool write_response_argument(
    HANDLE file,
    const wchar_t *argument
) {
    size_t argument_length = wcslen(argument);
    if (argument_length > (SIZE_MAX - 1) / 2) return false;
    wchar_t *escaped = malloc((argument_length * 2 + 1) * sizeof(wchar_t));
    if (!escaped) return false;
    size_t output = 0;
    for (const wchar_t *cursor = argument; ; ) {
        size_t backslashes = 0;
        while (*cursor == L'\\') {
            backslashes++;
            cursor++;
        }
        if (*cursor == L'\0') {
            for (size_t i = 0; i < backslashes * 2; i++) {
                escaped[output++] = L'\\';
            }
            break;
        }
        if (*cursor == L'"') {
            for (size_t i = 0; i < backslashes * 2 + 1; i++) {
                escaped[output++] = L'\\';
            }
            escaped[output++] = L'"';
        } else {
            for (size_t i = 0; i < backslashes; i++) {
                escaped[output++] = L'\\';
            }
            escaped[output++] = *cursor;
        }
        cursor++;
    }
    escaped[output] = L'\0';

    int length = WideCharToMultiByte(
        CP_UTF8,
        0,
        escaped,
        (int)output + 1,
        NULL,
        0,
        NULL,
        NULL
    );
    if (length <= 1) {
        free(escaped);
        return length == 1;
    }
    char *utf8 = malloc((size_t)length);
    if (!utf8) {
        free(escaped);
        return false;
    }
    bool success =
        WideCharToMultiByte(
            CP_UTF8,
            0,
            escaped,
            (int)output + 1,
            utf8,
            length,
            NULL,
            NULL
        ) == length;
    DWORD written = 0;
    if (success) {
        success =
            WriteFile(file, utf8, (DWORD)length - 1, &written, NULL) &&
            written == (DWORD)length - 1;
    }
    free(utf8);
    free(escaped);
    return success;
}

static bool create_response_file(
    const wchar_t *compiler,
    wchar_t **arguments,
    size_t argument_count,
    wchar_t *path,
    size_t path_capacity
) {
    (void)path_capacity;
    const wchar_t *extension = NULL;
    if (!response_file_supported(compiler, &extension)) return false;

    wchar_t temp[CC_MAX_PATH];
    if (!GetTempPathW(_countof(temp), temp) ||
        !GetTempFileNameW(temp, L"cc", 0, path)) {
        return false;
    }
    (void)extension;
    HANDLE file = CreateFileW(
        path,
        GENERIC_WRITE,
        0,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_TEMPORARY,
        NULL
    );
    if (file == INVALID_HANDLE_VALUE ||
        !SetEndOfFile(file)) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        DeleteFileW(path);
        return false;
    }

    bool success = true;
    for (size_t i = 0; success && i < argument_count; i++) {
        const char open_quote[] = "\"";
        const char newline[] = "\"\n";
        DWORD written = 0;
        success =
            WriteFile(file, open_quote, 1, &written, NULL) &&
            written == 1 &&
            write_response_argument(file, arguments[i]) &&
            WriteFile(file, newline, 2, &written, NULL) &&
            written == 2;
    }
    CloseHandle(file);
    if (!success) {
        DeleteFileW(path);
        return false;
    }
    return true;
}

static int run_compiler(
    const wchar_t *compiler,
    wchar_t **arguments,
    size_t argument_count,
    bool verbose
) {
    wchar_t *command_line = NULL;
    if (!build_command_line(
            compiler,
            arguments,
            argument_count,
            &command_line
        )) {
        fwprintf(stderr, L"cc: failed to build command line\n");
        return 1;
    }

    wchar_t response_path[CC_MAX_PATH] = {0};
    bool using_response = false;
    if (wcslen(command_line) > CC_RESPONSE_THRESHOLD) {
        free(command_line);
        command_line = NULL;
        if (!create_response_file(
                compiler,
                arguments,
                argument_count,
                response_path,
                _countof(response_path)
            )) {
            fwprintf(
                stderr,
                L"cc: command line is too long and a response file could not be created\n"
            );
            return 1;
        }
        wchar_t response_argument[CC_MAX_PATH + 2];
        if (swprintf_s(
                response_argument,
                _countof(response_argument),
                L"@%s",
                response_path
            ) < 0) {
            DeleteFileW(response_path);
            return 1;
        }
        wchar_t *response_arguments[] = { response_argument };
        if (!build_command_line(
                compiler,
                response_arguments,
                1,
                &command_line
            )) {
            DeleteFileW(response_path);
            return 1;
        }
        using_response = true;
    }

    if (verbose) fwprintf(stdout, L"[cc:exec] %s\n", command_line);

    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    ZeroMemory(&process, sizeof(process));
    startup.cb = sizeof(startup);
    BOOL created = CreateProcessW(
        NULL,
        command_line,
        NULL,
        NULL,
        TRUE,
        0,
        NULL,
        NULL,
        &startup,
        &process
    );
    DWORD create_error = GetLastError();
    free(command_line);
    if (!created) {
        fwprintf(
            stderr,
            L"cc: failed to launch '%s' (Windows error %lu)\n",
            compiler,
            create_error
        );
        if (using_response) DeleteFileW(response_path);
        return 1;
    }

    DWORD wait = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1;
    if (wait == WAIT_OBJECT_0) {
        if (!GetExitCodeProcess(process.hProcess, &exit_code)) {
            fwprintf(
                stderr,
                L"cc: could not read compiler exit status (Windows error %lu)\n",
                GetLastError()
            );
            exit_code = 1;
        }
    } else {
        fwprintf(stderr, L"cc: failed while waiting for compiler\n");
    }
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    if (using_response) DeleteFileW(response_path);
    return (int)exit_code;
}

int wmain(int argc, wchar_t **argv) {
    CcConfig config;
    if (!initialize_config(&config)) {
        fwprintf(stderr, L"cc: memory allocation failure\n");
        return EXIT_FAILURE;
    }
    if (!parse_arguments(&config, argc, argv)) {
        destroy_config(&config);
        return EXIT_FAILURE;
    }
    if (config.info_only) {
        destroy_config(&config);
        return EXIT_SUCCESS;
    }

    wchar_t *compiler = resolve_compiler(&config);
    if (!compiler) {
        fwprintf(stderr, L"cc: unable to locate an existing Clang or GCC compiler\n");
        fwprintf(stderr, L"Try --cc-help or --cc-use-path=PATH.\n");
        destroy_config(&config);
        return EXIT_FAILURE;
    }
    if (config.show_path) {
        wprintf(L"%s\n", compiler);
        free(compiler);
        destroy_config(&config);
        return EXIT_SUCCESS;
    }
    if (config.verbose) fwprintf(stdout, L"[cc:info] resolved backend: %s\n", compiler);
    if (config.dry_run) {
        wchar_t *command_line = NULL;
        if (!build_command_line(
                compiler,
                config.arguments,
                config.argument_count,
                &command_line
            )) {
            free(compiler);
            destroy_config(&config);
            return EXIT_FAILURE;
        }
        wprintf(L"%s\n", command_line);
        free(command_line);
        free(compiler);
        destroy_config(&config);
        return EXIT_SUCCESS;
    }

    int result = run_compiler(
        compiler,
        config.arguments,
        config.argument_count,
        config.verbose
    );
    free(compiler);
    destroy_config(&config);
    return result;
}
