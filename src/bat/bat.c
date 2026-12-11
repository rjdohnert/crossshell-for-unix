/**
 * bat (CrossShell for UNIX)
 * Copyright (C) 2026, PC/OpenSystems LLC
 * Licensed under the BSD 3-Clause License.
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <io.h>
#include <fcntl.h>

#define BAT_VERSION "1.1.0"
#define BAT_PROGRAM "bat"
#define MAX_LINE_LENGTH (1024 * 1024)

#define ANSI_RESET "\x1b[0m"
#define ANSI_BOLD "\x1b[1m"
#define ANSI_GRAY "\x1b[90m"
#define ANSI_CYAN "\x1b[36m"
#define ANSI_GREEN "\x1b[32m"
#define ANSI_MAGENTA "\x1b[35m"
#define ANSI_YELLOW "\x1b[33m"
#define ANSI_WHITE "\x1b[97m"
#define ANSI_RED "\x1b[31m"

typedef enum {
    STYLE_FULL,
    STYLE_PLAIN,
    STYLE_NUMBERS,
    STYLE_HEADER,
    STYLE_GRID
} BatStyle;

typedef struct {
    bool show_line_numbers;
    bool show_header;
    bool show_grid;
    bool colorize;
    bool explicit_numbers;
    bool explicit_header;
    bool explicit_grid;
    bool force_binary;
    bool show_all;
    bool output_failed;
    int tab_width;
    unsigned long start_line;
    unsigned long end_line;
    char language[32];
    char **files;
    size_t file_count;
    size_t file_capacity;
} BatConfig;

typedef struct {
    HANDLE output;
    DWORD original_mode;
    UINT original_codepage;
    bool mode_saved;
    bool is_tty;
    int width;
} BatConsole;

typedef struct {
    const BatConfig *config;
    BatConsole *console;
    bool in_block_comment;
    char language[32];
} BatPrinter;

static void print_error(const char *message) {
    fprintf(stderr, "%s error: %s\n", BAT_PROGRAM, message);
}

static bool write_stdout(const char *data, size_t length) {
    return length == 0 || fwrite(data, 1, length, stdout) == length;
}

static bool print_stdout(const char *text) {
    return fputs(text, stdout) != EOF;
}

static bool put_stdout(char value) {
    return fputc((unsigned char)value, stdout) != EOF;
}

static void print_help(void) {
    printf(
        "%s %s\n"
        "A syntax-highlighting file viewer and cat alternative for Windows.\n\n"
        "USAGE:\n"
        "  bat [OPTIONS] [FILE]...\n\n"
        "OPTIONS:\n"
        "  -A, --show-all            show tabs, spaces, and line endings\n"
        "  -f, --force               display binary files\n"
        "  -n, --number              show line numbers\n"
        "  -p, --plain               plain pass-through presentation\n"
        "  -r, --line-range N:M      print lines N through M (20:, :50)\n"
        "  -l, --language LANG       force syntax language\n"
        "      --style STYLE         full, plain, numbers, header, or grid\n"
        "      --tabs WIDTH          tab width; 0 leaves tabs unchanged\n"
        "      --force-color         retain color when redirected\n"
        "      --no-color            disable syntax color\n"
        "      --no-header           hide file header\n"
        "      --no-grid             hide grid decorations\n"
        "  -h, --help                display this help\n"
        "  -V, --version             display version information\n"
        "      --                    end option processing\n\n"
        "LANGUAGES:\n"
        "  c, cpp, python, javascript, json, html, xml, batch,\n"
        "  powershell, shell, rust, go, java, sql, css, text\n",
        BAT_PROGRAM,
        BAT_VERSION
    );
}

static bool config_add_file(BatConfig *config, const char *path) {
    if (config->file_count == config->file_capacity) {
        if (config->file_capacity > SIZE_MAX / 2 / sizeof(*config->files)) {
            return false;
        }
        size_t capacity = config->file_capacity * 2;
        char **files = realloc(
            config->files,
            capacity * sizeof(*config->files)
        );
        if (!files) return false;
        config->files = files;
        config->file_capacity = capacity;
    }
    config->files[config->file_count++] = _strdup(path);
    return config->files[config->file_count - 1] != NULL;
}

static bool parse_unsigned(
    const char *text,
    unsigned long minimum,
    unsigned long maximum,
    unsigned long *value
) {
    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (errno != 0 || !*text || !end || *end ||
        parsed < minimum || parsed > maximum) {
        return false;
    }
    *value = parsed;
    return true;
}

static bool parse_unsigned_range(
    const char *text,
    size_t length,
    unsigned long minimum,
    unsigned long maximum,
    unsigned long *value
);

static bool parse_line_range(
    const char *text,
    unsigned long *start,
    unsigned long *end
) {
    *start = 1;
    *end = ULONG_MAX;
    const char *colon = strchr(text, ':');
    if (!colon) {
        unsigned long value;
        if (!parse_unsigned(text, 1, ULONG_MAX, &value)) return false;
        *start = *end = value;
        return true;
    }
    if (colon != text &&
        !parse_unsigned_range(text, (size_t)(colon - text), 1, ULONG_MAX, start)) {
        return false;
    }
    if (colon[1] &&
        !parse_unsigned(colon + 1, 1, ULONG_MAX, end)) {
        return false;
    }
    return *start <= *end;
}

static bool parse_unsigned_range(
    const char *text,
    size_t length,
    unsigned long minimum,
    unsigned long maximum,
    unsigned long *value
) {
    char buffer[64];
    if (length == 0 || length >= sizeof(buffer)) return false;
    memcpy(buffer, text, length);
    buffer[length] = '\0';
    return parse_unsigned(buffer, minimum, maximum, value);
}

static bool language_is_supported(const char *language) {
    static const char *SUPPORTED[] = {
        "c", "cpp", "python", "py", "javascript", "js", "json",
        "html", "xml", "batch", "bat", "powershell", "ps1", "shell",
        "sh", "rust", "rs", "go", "java", "sql", "css", "text", "txt",
        NULL
    };
    for (size_t i = 0; SUPPORTED[i]; i++) {
        if (_stricmp(language, SUPPORTED[i]) == 0) return true;
    }
    return false;
}

static void normalize_language(char language[32]) {
    if (_stricmp(language, "py") == 0) strcpy_s(language, 32, "python");
    else if (_stricmp(language, "js") == 0) strcpy_s(language, 32, "javascript");
    else if (_stricmp(language, "bat") == 0) strcpy_s(language, 32, "batch");
    else if (_stricmp(language, "ps1") == 0) strcpy_s(language, 32, "powershell");
    else if (_stricmp(language, "sh") == 0) strcpy_s(language, 32, "shell");
    else if (_stricmp(language, "rs") == 0) strcpy_s(language, 32, "rust");
    else if (_stricmp(language, "txt") == 0) strcpy_s(language, 32, "text");
}

static void detect_language(const char *filename, char language[32]) {
    const char *extension = strrchr(filename, '.');
    if (!extension) {
        strcpy_s(language, 32, "text");
        return;
    }
    extension++;
    strcpy_s(language, 32, extension);
    normalize_language(language);
    if (!language_is_supported(language)) strcpy_s(language, 32, "text");
}

static bool apply_style(BatConfig *config, const char *style) {
    if (_stricmp(style, "full") == 0) {
        config->show_line_numbers = true;
        config->show_header = true;
        config->show_grid = true;
    } else if (_stricmp(style, "plain") == 0) {
        config->show_line_numbers = false;
        config->show_header = false;
        config->show_grid = false;
        config->colorize = false;
    } else if (_stricmp(style, "numbers") == 0) {
        config->show_line_numbers = true;
        config->show_header = false;
        config->show_grid = false;
    } else if (_stricmp(style, "header") == 0) {
        config->show_line_numbers = false;
        config->show_header = true;
        config->show_grid = false;
    } else if (_stricmp(style, "grid") == 0) {
        config->show_line_numbers = true;
        config->show_header = false;
        config->show_grid = true;
    } else {
        return false;
    }
    return true;
}

static bool parse_arguments(
    BatConfig *config,
    BatConsole *console,
    int argc,
    char **argv,
    bool *info_only
) {
    bool stop_options = false;
    bool force_color = false;
    *info_only = false;

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        if (!stop_options && strcmp(argument, "--") == 0) {
            stop_options = true;
            continue;
        }
        if (stop_options || argument[0] != '-' || argument[1] == '\0') {
            if (!config_add_file(config, argument)) {
                print_error("memory allocation failure while adding a file");
                return false;
            }
            continue;
        }
        if (strcmp(argument, "-h") == 0 || strcmp(argument, "--help") == 0) {
            print_help();
            *info_only = true;
            return true;
        }
        if (strcmp(argument, "-V") == 0 || strcmp(argument, "--version") == 0) {
            printf("%s %s (Windows)\n", BAT_PROGRAM, BAT_VERSION);
            *info_only = true;
            return true;
        }
        if (strcmp(argument, "-A") == 0 || strcmp(argument, "--show-all") == 0) {
            config->show_all = true;
        } else if (strcmp(argument, "-f") == 0 || strcmp(argument, "--force") == 0) {
            config->force_binary = true;
        } else if (strcmp(argument, "-n") == 0 || strcmp(argument, "--number") == 0) {
            config->show_line_numbers = true;
            config->explicit_numbers = true;
        } else if (strcmp(argument, "-p") == 0 || strcmp(argument, "--plain") == 0) {
            apply_style(config, "plain");
        } else if (strcmp(argument, "--force-color") == 0) {
            force_color = true;
        } else if (strcmp(argument, "--no-color") == 0) {
            config->colorize = false;
        } else if (strcmp(argument, "--no-header") == 0) {
            config->show_header = false;
            config->explicit_header = true;
        } else if (strcmp(argument, "--no-grid") == 0) {
            config->show_grid = false;
            config->explicit_grid = true;
        } else if (strcmp(argument, "-l") == 0 || strcmp(argument, "--language") == 0) {
            if (i + 1 >= argc || !language_is_supported(argv[i + 1])) {
                print_error("invalid or missing language");
                return false;
            }
            strcpy_s(config->language, sizeof(config->language), argv[++i]);
            normalize_language(config->language);
        } else if (strcmp(argument, "--tabs") == 0) {
            unsigned long value;
            if (i + 1 >= argc ||
                !parse_unsigned(argv[i + 1], 0, 64, &value)) {
                print_error("--tabs requires a number from 0 through 64");
                return false;
            }
            config->tab_width = (int)value;
            i++;
        } else if (strcmp(argument, "-r") == 0 || strcmp(argument, "--line-range") == 0) {
            if (i + 1 >= argc ||
                !parse_line_range(
                    argv[i + 1],
                    &config->start_line,
                    &config->end_line
                )) {
                print_error("invalid line range; expected N, N:M, N:, or :M");
                return false;
            }
            i++;
        } else if (strcmp(argument, "--style") == 0) {
            if (i + 1 >= argc || !apply_style(config, argv[++i])) {
                print_error("--style must be full, plain, numbers, header, or grid");
                return false;
            }
        } else {
            fprintf(stderr, "%s error: unknown option '%s'\n", BAT_PROGRAM, argument);
            return false;
        }
    }

    if (!console->is_tty) {
        if (!force_color) config->colorize = false;
        if (!config->explicit_header) config->show_header = false;
        if (!config->explicit_grid) config->show_grid = false;
        if (!config->explicit_numbers) config->show_line_numbers = false;
    }
    if (config->file_count == 0) {
        if (console->is_tty && _isatty(_fileno(stdin))) {
            print_help();
            *info_only = true;
            return true;
        }
        if (!config_add_file(config, "-")) {
            print_error("memory allocation failure while adding stdin");
            return false;
        }
    }
    return true;
}

static void console_initialize(BatConsole *console) {
    console->output = GetStdHandle(STD_OUTPUT_HANDLE);
    console->is_tty = _isatty(_fileno(stdout)) != 0;
    console->original_codepage = GetConsoleOutputCP();
    console->width = 80;
    if (!console->is_tty) return;

    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(console->output, &info)) {
        console->width = info.srWindow.Right - info.srWindow.Left + 1;
    }
    if (GetConsoleMode(console->output, &console->original_mode)) {
        console->mode_saved = true;
        SetConsoleMode(
            console->output,
            console->original_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING
        );
    }
    SetConsoleOutputCP(CP_UTF8);
}

static void console_destroy(BatConsole *console) {
    if (!console->is_tty) return;
    fputs(ANSI_RESET, stdout);
    if (console->mode_saved) {
        SetConsoleMode(console->output, console->original_mode);
    }
    SetConsoleOutputCP(console->original_codepage);
}

static const char **keyword_list(const char *language) {
    static const char *C_WORDS[] = {
        "auto","bool","break","case","char","class","const","continue","default",
        "do","double","else","enum","extern","false","float","for","goto","if",
        "inline","int","long","namespace","nullptr","register","return","short",
        "signed","sizeof","static","struct","switch","template","true","typedef",
        "typename","union","unsigned","using","virtual","void","volatile","while",
        NULL
    };
    static const char *PY_WORDS[] = {
        "and","as","assert","async","await","break","class","continue","def","del",
        "elif","else","except","False","finally","for","from","global","if",
        "import","in","is","lambda","None","not","or","pass","raise","return",
        "True","try","while","with","yield",NULL
    };
    static const char *JS_WORDS[] = {
        "async","await","break","case","catch","class","const","continue",
        "debugger","default","delete","do","else","export","extends","false",
        "finally","for","function","if","import","in","instanceof","let","new",
        "null","return","super","switch","this","throw","true","try","typeof",
        "var","void","while","with","yield",NULL
    };
    static const char *BATCH_WORDS[] = {
        "call","cd","chdir","cls","copy","del","dir","echo","else","endlocal",
        "exit","for","goto","if","md","move","pause","popd","pushd","rd","rem",
        "set","setlocal","shift","start","type",NULL
    };
    static const char *SHELL_WORDS[] = {
        "case","do","done","elif","else","esac","export","fi","for","function",
        "if","in","local","readonly","return","then","until","while",NULL
    };
    static const char *POWERSHELL_WORDS[] = {
        "begin","break","catch","class","continue","do","dynamicparam","else",
        "elseif","end","exit","filter","finally","for","foreach","from",
        "function","if","in","param","process","return","switch","throw",
        "trap","try","until","using","while",NULL
    };
    static const char *SQL_WORDS[] = {
        "alter","and","as","begin","by","case","create","delete","drop","else",
        "end","from","group","having","insert","into","is","join","like","limit",
        "not","null","or","order","select","set","table","then","union","update",
        "values","view","where","with",NULL
    };
    static const char *RUST_WORDS[] = {
        "as","async","await","break","const","continue","crate","dyn","else",
        "enum","extern","false","fn","for","if","impl","in","let","loop","match",
        "mod","move","mut","pub","ref","return","self","static","struct","super",
        "trait","true","type","unsafe","use","where","while",NULL
    };
    static const char *GO_WORDS[] = {
        "break","case","chan","const","continue","default","defer","else",
        "fallthrough","for","func","go","goto","if","import","interface","map",
        "package","range","return","select","struct","switch","type","var",NULL
    };
    static const char *JAVA_WORDS[] = {
        "abstract","boolean","break","byte","case","catch","char","class",
        "continue","default","do","double","else","enum","extends","false",
        "final","finally","float","for","if","implements","import","instanceof",
        "int","interface","long","new","null","package","private","protected",
        "public","return","short","static","super","switch","this","throw",
        "throws","true","try","void","volatile","while",NULL
    };

    if (_stricmp(language, "c") == 0 || _stricmp(language, "cpp") == 0) return C_WORDS;
    if (_stricmp(language, "python") == 0) return PY_WORDS;
    if (_stricmp(language, "javascript") == 0) return JS_WORDS;
    if (_stricmp(language, "batch") == 0) return BATCH_WORDS;
    if (_stricmp(language, "shell") == 0) return SHELL_WORDS;
    if (_stricmp(language, "powershell") == 0) return POWERSHELL_WORDS;
    if (_stricmp(language, "sql") == 0) return SQL_WORDS;
    if (_stricmp(language, "rust") == 0) return RUST_WORDS;
    if (_stricmp(language, "go") == 0) return GO_WORDS;
    if (_stricmp(language, "java") == 0) return JAVA_WORDS;
    return NULL;
}

static bool is_keyword(const char *word, const char **words) {
    for (; words && *words; words++) {
        if (strcmp(word, *words) == 0) return true;
    }
    return false;
}

static bool write_char(BatPrinter *printer, char ch) {
    BatConfig *config = (BatConfig *)printer->config;
    if (!config->output_failed) {
        if (!put_stdout(ch)) config->output_failed = true;
    }
    return !config->output_failed;
}

static bool write_bytes_display(
    BatPrinter *printer,
    const char *data,
    size_t length
) {
    BatConfig *config = (BatConfig *)printer->config;
    if (!config->output_failed && !write_stdout(data, length)) {
        config->output_failed = true;
    }
    return !config->output_failed;
}

static bool highlight_line(BatPrinter *printer, const char *line, size_t length) {
    const BatConfig *config = printer->config;
    const char **words = keyword_list(printer->language);
    bool c_style = _stricmp(printer->language, "c") == 0 ||
                   _stricmp(printer->language, "cpp") == 0 ||
                   _stricmp(printer->language, "javascript") == 0 ||
                   _stricmp(printer->language, "java") == 0 ||
                   _stricmp(printer->language, "rust") == 0 ||
                   _stricmp(printer->language, "go") == 0;
    bool hash_comments =
        _stricmp(printer->language, "python") == 0 ||
        _stricmp(printer->language, "shell") == 0 ||
        _stricmp(printer->language, "powershell") == 0;
    bool semicolon_comments = _stricmp(printer->language, "sql") == 0;
    int column = 0;

    for (size_t i = 0; i < length;) {
        unsigned char ch = (unsigned char)line[i];
        if (ch == '\t') {
            int spaces = config->tab_width
                ? config->tab_width - (column % config->tab_width)
                : 1;
            if (config->show_all) {
                if (!write_bytes_display(printer, "→", 3)) return false;
                column++;
            } else {
                const char value = config->tab_width ? ' ' : '\t';
                for (int n = 0; n < spaces; n++) {
                    if (!write_char(printer, value)) return false;
                }
                column += spaces;
            }
            i++;
            continue;
        }
        if (ch == '\n') {
            if (config->show_all && !write_bytes_display(printer, "↵", 3)) return false;
            if (!write_char(printer, '\n')) return false;
            i++;
            column = 0;
            continue;
        }
        if (config->show_all && ch == ' ') {
            if (!write_bytes_display(printer, "•", 3)) return false;
            column++;
            i++;
            continue;
        }
        if (ch < 32 || ch == 127) {
            if (config->show_all) {
                char visible[8];
                int count = snprintf(
                    visible,
                    sizeof(visible),
                    ch == 127 ? "^?" : "^%c",
                    ch == 127 ? '?' : (char)(ch + 64)
                );
                if (!write_bytes_display(printer, visible, (size_t)count)) return false;
                column += count;
                i++;
                continue;
            }
        }
        if (config->colorize && printer->in_block_comment && c_style) {
            if (!print_stdout(ANSI_GRAY)) return false;
            while (i < length && line[i] != '\n') {
                if (line[i] == '*' && i + 1 < length && line[i + 1] == '/') {
                    if (!write_char(printer, line[i++]) ||
                        !write_char(printer, line[i++])) return false;
                    printer->in_block_comment = false;
                    print_stdout(ANSI_RESET);
                    break;
                }
                if (!write_char(printer, line[i++])) return false;
            }
            continue;
        }
        if (config->colorize &&
            (((c_style && i + 1 < length && line[i] == '/' && line[i + 1] == '/')) ||
             (hash_comments && line[i] == '#') ||
             (semicolon_comments && line[i] == '-' && i + 1 < length && line[i + 1] == '-'))) {
            if (!print_stdout(ANSI_GRAY)) return false;
            while (i < length && line[i] != '\n') {
                if (!write_char(printer, line[i++])) return false;
            }
            if (!print_stdout(ANSI_RESET)) return false;
            continue;
        }
        if (config->colorize && c_style &&
            i + 1 < length && line[i] == '/' && line[i + 1] == '*') {
            printer->in_block_comment = true;
            if (!print_stdout(ANSI_GRAY) ||
                !write_char(printer, line[i++]) ||
                !write_char(printer, line[i++])) {
                return false;
            }
            continue;
        }
        if (config->colorize &&
            (line[i] == '"' || (c_style && line[i] == '\''))) {
            char quote = line[i];
            if (!print_stdout(ANSI_GREEN) || !write_char(printer, line[i++])) return false;
            while (i < length && line[i] != '\n') {
                if (!write_char(printer, line[i])) return false;
                if (line[i] == '\\' && i + 1 < length) {
                    if (!write_char(printer, line[++i])) return false;
                } else if (line[i] == quote) {
                    i++;
                    break;
                }
                i++;
            }
            if (!print_stdout(ANSI_RESET)) return false;
            continue;
        }
        if (isalpha(ch) || ch == '_') {
            size_t begin = i;
            while (i < length &&
                   (isalnum((unsigned char)line[i]) || line[i] == '_')) {
                i++;
            }
            char *token = malloc(i - begin + 1);
            if (!token) {
                print_error("memory allocation failure while highlighting");
                return false;
            }
            memcpy(token, line + begin, i - begin);
            token[i - begin] = '\0';
            if (config->colorize && is_keyword(token, words)) {
                bool success =
                    print_stdout(ANSI_CYAN ANSI_BOLD) &&
                    write_bytes_display(printer, token, i - begin) &&
                    print_stdout(ANSI_RESET);
                free(token);
                if (!success) return false;
            } else {
                bool success = write_bytes_display(printer, token, i - begin);
                free(token);
                if (!success) return false;
            }
            column += (int)(i - begin);
            continue;
        }
        if (!write_char(printer, line[i++])) return false;
        column++;
    }
    return true;
}

static bool is_binary(const unsigned char *data, size_t length) {
    for (size_t i = 0; i < length; i++) {
        if (data[i] == 0) return true;
    }
    return false;
}

static bool print_header(BatPrinter *printer, const char *path) {
    if (!printer->config->show_header) return true;
    return print_stdout("------- File: ") &&
           print_stdout(path) &&
           print_stdout(" -------\n");
}

static bool print_footer(BatPrinter *printer) {
    if (!printer->config->show_grid) return true;
    int width = printer->console->width;
    if (width < 8) width = 8;
    for (int i = 0; i < width; i++) {
        if (!put_stdout('-')) return false;
    }
    return put_stdout('\n');
}

static bool print_gutter(BatPrinter *printer, unsigned long line) {
    if (!printer->config->show_line_numbers) return true;
    char gutter[48];
    int length = snprintf(
        gutter,
        sizeof(gutter),
        "%6lu %s ",
        line,
        printer->config->show_grid ? "|" : " "
    );
    return length > 0 &&
           (size_t)length < sizeof(gutter) &&
           write_bytes_display(printer, gutter, (size_t)length);
}

static bool process_file(BatPrinter *printer, const char *path) {
    FILE *file = NULL;
    bool stdin_file = strcmp(path, "-") == 0;
    if (stdin_file) {
        file = stdin;
        path = "STDIN";
        if (_setmode(_fileno(stdin), _O_BINARY) == -1) return false;
    } else {
        int error = fopen_s(&file, path, "rb");
        if (error != 0) {
            char message[256];
            strerror_s(message, sizeof(message), error);
            fprintf(stderr, "%s error: %s: %s\n", BAT_PROGRAM, path, message);
            return false;
        }
    }

    unsigned char probe[1024];
    size_t probe_length = fread(probe, 1, sizeof(probe), file);
    bool binary = is_binary(probe, probe_length);
    if (binary && !printer->config->force_binary) {
        fprintf(stderr, "%s: binary file not shown: %s\n", BAT_PROGRAM, path);
        if (!stdin_file) fclose(file);
        return false;
    }
    if (!stdin_file) rewind(file);

    printer->in_block_comment = false;
    if (printer->config->language[0]) {
        strcpy_s(
            printer->language,
            sizeof(printer->language),
            printer->config->language
        );
    } else {
        detect_language(path, printer->language);
    }
    if (!print_header(printer, path)) {
        if (!stdin_file) fclose(file);
        return false;
    }

    char *line = malloc(MAX_LINE_LENGTH + 1);
    if (!line) {
        if (!stdin_file) fclose(file);
        print_error("memory allocation failure for line buffer");
        return false;
    }

    bool success = true;
    unsigned long line_number = 1;
    size_t line_length = 0;
    size_t probe_offset = stdin_file ? 0 : probe_length;
    while (success) {
        int value;
        if (stdin_file && probe_offset < probe_length) {
            value = probe[probe_offset++];
        } else {
            value = fgetc(file);
            if (value == EOF) {
                if (ferror(file)) success = false;
                break;
            }
        }
        if (line_length >= MAX_LINE_LENGTH) {
            fprintf(stderr, "%s error: line exceeds 1 MiB\n", BAT_PROGRAM);
            success = false;
            break;
        }
        line[line_length++] = (char)value;
        if (value != '\n') continue;
        if (line_number >= printer->config->start_line &&
            line_number <= printer->config->end_line) {
            if (!print_gutter(printer, line_number) ||
                !highlight_line(printer, line, line_length)) {
                success = false;
                break;
            }
        }
        line_length = 0;
        line_number++;
        if (line_number > printer->config->end_line) break;
    }
    if (success && line_length > 0 &&
        line_number <= printer->config->end_line) {
        if (!print_gutter(printer, line_number) ||
            !highlight_line(printer, line, line_length) ||
            !write_char(printer, '\n')) {
            success = false;
        }
    }

    if (!stdin_file && fclose(file) != 0) success = false;
    free(line);
    if (success && !print_footer(printer)) success = false;
    return success && !printer->config->output_failed;
}

static int run(BatConfig *config) {
    BatConsole console = {0};
    console_initialize(&console);
    BatPrinter printer = {
        .config = config,
        .console = &console
    };
    bool success = true;
    for (size_t i = 0; i < config->file_count; i++) {
        if (!process_file(&printer, config->files[i])) success = false;
        if (config->output_failed) break;
    }
    if (fflush(stdout) == EOF) success = false;
    if (!success) fprintf(stderr, "%s error: one or more files failed\n", BAT_PROGRAM);
    console_destroy(&console);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}

static bool initialize_config(BatConfig *config) {
    memset(config, 0, sizeof(*config));
    config->show_line_numbers = true;
    config->show_header = true;
    config->show_grid = true;
    config->colorize = true;
    config->tab_width = 4;
    config->start_line = 1;
    config->end_line = ULONG_MAX;
    config->file_capacity = 16;
    config->files = calloc(config->file_capacity, sizeof(*config->files));
    return config->files != NULL;
}

static void destroy_config(BatConfig *config) {
    for (size_t i = 0; i < config->file_count; i++) free(config->files[i]);
    free(config->files);
}

int main(int argc, char **argv) {
    BatConfig config;
    if (!initialize_config(&config)) {
        print_error("memory allocation failure");
        return EXIT_FAILURE;
    }
    BatConsole console = {0};
    console_initialize(&console);
    bool info_only = false;
    bool parsed = parse_arguments(&config, &console, argc, argv, &info_only);
    console_destroy(&console);
    if (!parsed) {
        destroy_config(&config);
        return EXIT_FAILURE;
    }
    if (info_only) {
        destroy_config(&config);
        return EXIT_SUCCESS;
    }
    int result = run(&config);
    destroy_config(&config);
    return result;
}
