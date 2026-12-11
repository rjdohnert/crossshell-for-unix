/**
 * ============================================================================
 * Cat (CrossShell for UNIX)
 * Copyright (C) 2026, PCX/OpenSystems LLC
 * Licensed under the BSD 3-Clause License.
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <io.h>
#include <fcntl.h>

#define CAT_VERSION "1.1.0"
#define CAT_PROGRAM_NAME "cat"
#define CAT_READ_BUFFER_SIZE 65536
#define CAT_JSON_LINE_LIMIT (1024 * 1024)

typedef struct {
    bool number_nonblank;
    bool show_ends;
    bool number_all;
    bool squeeze_blank;
    bool suppress_errors;
    bool show_tabs;
    bool show_nonprinting;
    bool unbuffered;
    bool json;
    bool info_only;
    char **files;
    size_t file_count;
    size_t file_capacity;
} CatOptions;

static void print_help(void) {
    printf(
        "Usage: %s [OPTION]... [FILE]...\n"
        "Concatenate FILE(s) to standard output.\n\n"
        "With no FILE, or when FILE is -, read standard input.\n\n"
        "  -A, --show-all           equivalent to -vET\n"
        "  -b, --number-nonblank    number nonempty output lines, overrides -n\n"
        "  -e                       equivalent to -vE\n"
        "  -E, --show-ends          display $ at end of each line\n"
        "  -n, --number             number all output lines\n"
        "  -r                       suppress repeated empty output lines\n"
        "  -s                       suppress file-open error messages\n"
        "  -t                       equivalent to -vT\n"
        "  -T, --show-tabs          display TAB characters as ^I\n"
        "  -u                       disable output buffering\n"
        "  -v, --show-nonprinting   use ^ and M- notation, except LF and TAB\n"
        "      --json               emit one JSON object per input line\n"
        "      --help               display this help and exit\n"
        "      --version            output version information and exit\n"
        "      --                   end option processing\n\n"
        "Examples:\n"
        "  %s f - g  Output f's contents, then standard input, then g's contents.\n"
        "  %s        Copy standard input to standard output.\n",
        CAT_PROGRAM_NAME,
        CAT_PROGRAM_NAME,
        CAT_PROGRAM_NAME
    );
}

static void print_version(void) {
    printf("%s %s\n", CAT_PROGRAM_NAME, CAT_VERSION);
    printf("License: BSD 3-Clause. Copyright (C) 2026 PCX/OpenSystems LLC.\n");
}

static bool report_error(const char *file, int error_code) {
    char message[256];
    strerror_s(message, sizeof(message), error_code);
    fprintf(stderr, "%s: %s: %s\n", CAT_PROGRAM_NAME, file, message);
    return false;
}

static bool duplicate_file(CatOptions *options, const char *filename) {
    if (options->file_count == options->file_capacity) {
        if (options->file_capacity > SIZE_MAX / 2 / sizeof(*options->files)) {
            fprintf(stderr, "%s: too many input files\n", CAT_PROGRAM_NAME);
            return false;
        }
        size_t new_capacity = options->file_capacity * 2;
        char **new_files = realloc(
            options->files,
            new_capacity * sizeof(*options->files)
        );
        if (!new_files) {
            fprintf(stderr, "%s: memory allocation failure\n", CAT_PROGRAM_NAME);
            return false;
        }
        options->files = new_files;
        options->file_capacity = new_capacity;
    }

    char *copy = _strdup(filename);
    if (!copy) {
        fprintf(stderr, "%s: memory allocation failure\n", CAT_PROGRAM_NAME);
        return false;
    }
    options->files[options->file_count++] = copy;
    return true;
}

static void free_options(CatOptions *options) {
    for (size_t i = 0; i < options->file_count; i++) {
        free(options->files[i]);
    }
    free(options->files);
}

static bool initialize_options(CatOptions *options) {
    memset(options, 0, sizeof(*options));
    options->file_capacity = 16;
    options->files = calloc(options->file_capacity, sizeof(*options->files));
    if (!options->files) {
        fprintf(stderr, "%s: memory allocation failure\n", CAT_PROGRAM_NAME);
        return false;
    }
    return true;
}

static bool parse_options(CatOptions *options, int argc, char **argv) {
    bool end_of_options = false;

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        if (end_of_options || argument[0] != '-' || argument[1] == '\0') {
            if (!duplicate_file(options, argument)) return false;
            continue;
        }
        if (strcmp(argument, "--") == 0) {
            end_of_options = true;
            continue;
        }
        if (strcmp(argument, "--help") == 0) {
            print_help();
            options->info_only = true;
            return true;
        }
        if (strcmp(argument, "--version") == 0) {
            print_version();
            options->info_only = true;
            return true;
        }
        if (strcmp(argument, "--show-all") == 0) {
            options->show_nonprinting = true;
            options->show_ends = true;
            options->show_tabs = true;
            continue;
        }
        if (strcmp(argument, "--number-nonblank") == 0) {
            options->number_nonblank = true;
            continue;
        }
        if (strcmp(argument, "--show-ends") == 0) {
            options->show_ends = true;
            continue;
        }
        if (strcmp(argument, "--number") == 0) {
            options->number_all = true;
            continue;
        }
        if (strcmp(argument, "--squeeze-blank") == 0) {
            options->squeeze_blank = true;
            continue;
        }
        if (strcmp(argument, "--show-tabs") == 0) {
            options->show_tabs = true;
            continue;
        }
        if (strcmp(argument, "--show-nonprinting") == 0) {
            options->show_nonprinting = true;
            continue;
        }
        if (strcmp(argument, "--json") == 0) {
            options->json = true;
            continue;
        }

        for (const char *flag = argument + 1; *flag; flag++) {
            switch (*flag) {
            case 'A':
                options->show_nonprinting = true;
                options->show_ends = true;
                options->show_tabs = true;
                break;
            case 'b':
                options->number_nonblank = true;
                break;
            case 'e':
                options->show_nonprinting = true;
                options->show_ends = true;
                break;
            case 'E':
                options->show_ends = true;
                break;
            case 'n':
                options->number_all = true;
                break;
            case 'r':
                options->squeeze_blank = true;
                break;
            case 's':
                options->suppress_errors = true;
                break;
            case 't':
                options->show_nonprinting = true;
                options->show_tabs = true;
                break;
            case 'T':
                options->show_tabs = true;
                break;
            case 'u':
                options->unbuffered = true;
                break;
            case 'v':
                options->show_nonprinting = true;
                break;
            default:
                fprintf(
                    stderr,
                    "%s: invalid option -- '%c'\n",
                    CAT_PROGRAM_NAME,
                    *flag
                );
                fprintf(
                    stderr,
                    "Try '%s --help' for more information.\n",
                    CAT_PROGRAM_NAME
                );
                return false;
            }
        }
    }

    if (options->number_nonblank) options->number_all = false;
    if (options->file_count == 0 && !duplicate_file(options, "-")) return false;
    return true;
}

typedef struct {
    const CatOptions *options;
    unsigned long long line_number;
    bool at_line_start;
    unsigned int consecutive_empty_lines;
    bool output_failed;
    unsigned char *json_line;
    size_t json_length;
    size_t json_capacity;
} CatEngine;

static bool write_bytes(const void *buffer, size_t size) {
    return size == 0 || fwrite(buffer, 1, size, stdout) == size;
}

static bool emit_text(const char *text) {
    return fputs(text, stdout) != EOF;
}

static void emit_char(CatEngine *engine, unsigned char ch) {
    if (engine->output_failed) return;
    const CatOptions *options = engine->options;
    if (ch == '\t') {
        engine->output_failed = !(options->show_tabs
            ? emit_text("^I")
            : fputc('\t', stdout) != EOF);
        return;
    }
    if (ch == '\n') {
        if (options->show_ends &&
            fputc('$', stdout) == EOF) {
            engine->output_failed = true;
            return;
        }
        engine->output_failed = fputc('\n', stdout) == EOF;
        return;
    }
    if (options->show_nonprinting) {
        if (ch >= 128) {
            if (!emit_text("M-")) {
                engine->output_failed = true;
                return;
            }
            ch -= 128;
        }
        if (ch < 32) {
            engine->output_failed =
                fputc('^', stdout) == EOF ||
                fputc(ch + 64, stdout) == EOF;
            return;
        }
        if (ch == 127) {
            engine->output_failed = !emit_text("^?");
            return;
        }
    }
    engine->output_failed = fputc(ch, stdout) == EOF;
}

static void emit_json_line(
    CatEngine *engine,
    const unsigned char *line,
    size_t length
) {
    if (engine->output_failed) return;
    char prefix[64];
    int prefix_length = snprintf(
        prefix,
        sizeof(prefix),
        "{\"line\":%llu,\"content\":\"",
        engine->line_number++
    );
    if (prefix_length < 0 ||
        (size_t)prefix_length >= sizeof(prefix) ||
        !write_bytes(prefix, (size_t)prefix_length)) {
        engine->output_failed = true;
        return;
    }

    for (size_t i = 0; i < length; i++) {
        unsigned char ch = line[i];
        const char *escape = NULL;
        if (ch == '"') escape = "\\\"";
        else if (ch == '\\') escape = "\\\\";
        else if (ch == '\b') escape = "\\b";
        else if (ch == '\f') escape = "\\f";
        else if (ch == '\r') escape = "\\r";
        else if (ch == '\t') escape = "\\t";
        else if (ch < 32 || ch >= 127) {
            char encoded[7];
            int encoded_length = snprintf(
                encoded,
                sizeof(encoded),
                "\\u%04X",
                ch
            );
            if (encoded_length != 6 ||
                !write_bytes(encoded, 6)) {
                engine->output_failed = true;
                return;
            }
            continue;
        }

        if (escape) {
            if (!emit_text(escape)) {
                engine->output_failed = true;
                return;
            }
        } else if (fputc(ch, stdout) == EOF) {
            engine->output_failed = true;
            return;
        }
    }
    engine->output_failed = !emit_text("\"}\n");
}

static bool process_json_stream(CatEngine *engine, FILE *input) {
    unsigned char buffer[CAT_READ_BUFFER_SIZE];
    size_t bytes_read;

    while ((bytes_read = fread(buffer, 1, sizeof(buffer), input)) > 0) {
        for (size_t i = 0; i < bytes_read; i++) {
            unsigned char ch = buffer[i];
            if (ch == '\n') {
                emit_json_line(engine, engine->json_line, engine->json_length);
                engine->json_length = 0;
                if (engine->output_failed) {
                    return false;
                }
            } else if (engine->json_length < CAT_JSON_LINE_LIMIT) {
                if (engine->json_length == engine->json_capacity) {
                    size_t new_capacity = engine->json_capacity
                        ? engine->json_capacity * 2
                        : 1024;
                    if (new_capacity > CAT_JSON_LINE_LIMIT) {
                        new_capacity = CAT_JSON_LINE_LIMIT;
                    }
                    unsigned char *new_line = realloc(
                        engine->json_line,
                        new_capacity
                    );
                    if (!new_line) {
                        fprintf(stderr, "%s: memory allocation failure\n", CAT_PROGRAM_NAME);
                        return false;
                    }
                    engine->json_line = new_line;
                    engine->json_capacity = new_capacity;
                }
                engine->json_line[engine->json_length++] = ch;
            } else {
                fprintf(stderr, "%s: JSON input line is too long\n", CAT_PROGRAM_NAME);
                return false;
            }
        }
    }

    if (ferror(input)) {
        return false;
    }
    return !engine->output_failed;
}

static bool process_transformed_stream(CatEngine *engine, FILE *input) {
    const CatOptions *options = engine->options;
    unsigned char buffer[CAT_READ_BUFFER_SIZE];
    size_t bytes_read;

    while ((bytes_read = fread(buffer, 1, sizeof(buffer), input)) > 0) {
        for (size_t i = 0; i < bytes_read; i++) {
            unsigned char ch = buffer[i];
            if (engine->at_line_start) {
                if (ch == '\n') {
                    engine->consecutive_empty_lines++;
                    if (options->squeeze_blank &&
                        engine->consecutive_empty_lines > 1) {
                        continue;
                    }
                    if (options->number_all) {
                        char number[48];
                        int length = snprintf(
                            number,
                            sizeof(number),
                            "%6llu\t",
                            engine->line_number++
                        );
                        if (length < 0 ||
                            (size_t)length >= sizeof(number) ||
                            !write_bytes(number, (size_t)length)) {
                            engine->output_failed = true;
                            return false;
                        }
                    }
                } else {
                    engine->consecutive_empty_lines = 0;
                    if (options->number_all || options->number_nonblank) {
                        char number[48];
                        int length = snprintf(
                            number,
                            sizeof(number),
                            "%6llu\t",
                            engine->line_number++
                        );
                        if (length < 0 ||
                            (size_t)length >= sizeof(number) ||
                            !write_bytes(number, (size_t)length)) {
                            engine->output_failed = true;
                            return false;
                        }
                    }
                }
                engine->at_line_start = false;
            }

            emit_char(engine, ch);
            if (engine->output_failed) return false;
            if (ch == '\n') engine->at_line_start = true;
        }
    }
    return !ferror(input);
}

static bool process_file(CatEngine *engine, const char *filename) {
    FILE *input = NULL;
    bool is_stdin = strcmp(filename, "-") == 0;
    if (is_stdin) {
        input = stdin;
        if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
            if (engine->options->suppress_errors) return false;
            return report_error(filename, errno);
        }
    } else {
        int error = fopen_s(&input, filename, "rb");
        if (error != 0) {
            if (engine->options->suppress_errors) return false;
            return report_error(filename, error);
        }
    }

    bool success;
    const bool passthrough =
        !engine->options->number_all &&
        !engine->options->number_nonblank &&
        !engine->options->squeeze_blank &&
        !engine->options->show_ends &&
        !engine->options->show_tabs &&
        !engine->options->show_nonprinting &&
        !engine->options->json;

    if (engine->options->json) {
        success = process_json_stream(engine, input);
    } else if (passthrough) {
        unsigned char buffer[CAT_READ_BUFFER_SIZE];
        size_t bytes_read;
        success = true;
        while ((bytes_read = fread(buffer, 1, sizeof(buffer), input)) > 0) {
            if (!write_bytes(buffer, bytes_read)) {
                success = false;
                engine->output_failed = true;
                break;
            }
        }
        if (ferror(input)) success = false;
    } else {
        success = process_transformed_stream(engine, input);
    }

    bool read_failed = ferror(input);
    int read_error = errno;
    if (!is_stdin && fclose(input) != 0) success = false;
    if (!success && !engine->output_failed && read_failed) {
        if (!engine->options->suppress_errors) report_error(filename, read_error);
    }
    return success;
}

static int run(const CatOptions *options) {
    CatEngine engine = {
        .options = options,
        .line_number = 1,
        .at_line_start = true
    };
    bool all_succeeded = true;

    if (_setmode(_fileno(stdout), _O_BINARY) == -1) {
        fprintf(stderr, "%s: cannot set binary output mode\n", CAT_PROGRAM_NAME);
        return EXIT_FAILURE;
    }
    if (options->unbuffered && setvbuf(stdout, NULL, _IONBF, 0) != 0) {
        fprintf(stderr, "%s: cannot disable output buffering\n", CAT_PROGRAM_NAME);
        return EXIT_FAILURE;
    }

    for (size_t i = 0; i < options->file_count; i++) {
        if (!process_file(&engine, options->files[i])) {
            all_succeeded = false;
        }
        if (engine.output_failed) break;
    }
    if (options->json && engine.json_length > 0 && all_succeeded) {
        emit_json_line(&engine, engine.json_line, engine.json_length);
    }
    if (fflush(stdout) == EOF) {
        all_succeeded = false;
        engine.output_failed = true;
    }
    if (engine.output_failed) {
        fprintf(stderr, "%s: error writing output\n", CAT_PROGRAM_NAME);
    }
    free(engine.json_line);
    return all_succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv) {
    CatOptions options;
    if (!initialize_options(&options)) return EXIT_FAILURE;

    bool parsed = parse_options(&options, argc, argv);
    if (!parsed) {
        free_options(&options);
        return EXIT_FAILURE;
    }

    if (options.info_only) {
        free_options(&options);
        return EXIT_SUCCESS;
    }

    int result = run(&options);
    free_options(&options);
    return result;
}
