#define main machinfo_program_main
#include "machinfo.c"
#undef main

int main(void) {
    wchar_t csv[64];
    EscapeCsvString(L"quoted \"value\"", csv, 64);
    if (wcscmp(csv, L"quoted \"\"value\"\"") != 0) {
        fwprintf(stderr, L"CSV quote escaping failed: %ls\n", csv);
        return 1;
    }

    wchar_t json[64];
    EscapeJsonString(L"line\n\"quoted\"", json, 64);
    if (wcscmp(json, L"line\\n\\\"quoted\\\"") != 0) {
        fwprintf(stderr, L"JSON escaping failed: %ls\n", json);
        return 1;
    }

    return 0;
}
