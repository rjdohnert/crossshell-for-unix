#include "command_line_escaping.h"

static bool AppendCharacter(wchar_t* buffer, size_t bufferSize, size_t* length, wchar_t ch) {
    if (*length >= bufferSize - 1) {
        return false;
    }
    buffer[(*length)++] = ch;
    buffer[*length] = L'\0';
    return true;
}

static bool AppendBackslashes(wchar_t* buffer, size_t bufferSize, size_t* length, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (!AppendCharacter(buffer, bufferSize, length, L'\\')) {
            return false;
        }
    }
    return true;
}

bool AppendEscapedArgument(wchar_t* buffer, size_t bufferSize, const wchar_t* arg) {
    if (!buffer || bufferSize == 0 || !arg) {
        return false;
    }

    size_t originalLength = 0;
    while (originalLength < bufferSize && buffer[originalLength] != L'\0') {
        ++originalLength;
    }
    if (originalLength == bufferSize) {
        return false;
    }

    size_t length = originalLength;
    bool needsQuotes = (*arg == L'\0') || (wcschr(arg, L' ') != NULL) ||
                       (wcschr(arg, L'\t') != NULL) || (wcschr(arg, L'"') != NULL);
    bool success = true;

    if (length > 0) {
        success = AppendCharacter(buffer, bufferSize, &length, L' ');
    }
    if (success && needsQuotes) {
        success = AppendCharacter(buffer, bufferSize, &length, L'"');
    }

    for (const wchar_t* p = arg; success && *p != L'\0';) {
        size_t backslashes = 0;
        while (*p == L'\\') {
            ++backslashes;
            ++p;
        }

        if (*p == L'\0') {
            success = AppendBackslashes(buffer, bufferSize, &length, backslashes);
            if (success && needsQuotes) {
                success = AppendBackslashes(buffer, bufferSize, &length, backslashes);
            }
            break;
        }

        if (needsQuotes && *p == L'"') {
            success = AppendBackslashes(buffer, bufferSize, &length, backslashes);
            if (success) {
                success = AppendBackslashes(buffer, bufferSize, &length, backslashes);
            }
            if (success) {
                success = AppendCharacter(buffer, bufferSize, &length, L'\\');
            }
            if (success) {
                success = AppendCharacter(buffer, bufferSize, &length, *p++);
            }
        } else {
            success = AppendBackslashes(buffer, bufferSize, &length, backslashes);
            if (success) {
                success = AppendCharacter(buffer, bufferSize, &length, *p++);
            }
        }
    }

    if (success && needsQuotes) {
        success = AppendCharacter(buffer, bufferSize, &length, L'"');
    }

    if (!success) {
        buffer[originalLength] = L'\0';
    }
    return success;
}
