#include "cbasic_common.hpp"
#include <iostream>
#include <unordered_map>

void printVersion() {
    std::cout << "CrossBASIC Interpreter & Virtual Machine v4.4\n";
    std::cout << "Copyright (C) 2026, Roberto J. Dohnert\n";
    std::cout << "Inspired by Microsoft BASIC by Bill Gates and Paul Allen\n\n";
}

void printHelp() {
    std::cout << R"HELP(cbasic(1)               CrossShell for UNIX Reference Manual                cbasic(1)

    NAME
        cbasic - Run Microsoft BASIC-compatible programs and statements.

    SYNOPSIS
        cbasic [[run] FILE [ARGS...] [--dump] [--trace]]
        cbasic -e | --eval "CODE" [ARGS...]
        cbasic edit [FILE]
        cbasic --demo [NAME]
        cbasic --bundle FILE [-o APP[.exe]]
        cbasic [--help [KEYWORD] | --version]

    DESCRIPTION
        Compiles BASIC source into bytecode and executes it in the CrossBASIC
        virtual machine. With no file, cbasic starts an interactive environment
        for entering, editing, saving, loading, and running BASIC programs.
        Features ANSI syntax-highlighted LIST output, single-step REPL debugging,
        an integrated full-screen TUI text editor, embedded micro-database SQL
        operations, native HTTP web client requests, ZIP archive management,
        multi-line here-doc strings ("""..."""), and standalone zero-dependency
        binary bundling via --bundle.

    OPTIONS
        -e, --eval "CODE"
            Execute inline BASIC code in-memory without creating a temporary file.

        edit [FILE]
            Open FILE (or a new scratch file) in the full-screen terminal TUI editor.

        --demo [NAME]
            Run or list built-in interactive demos: clock, api, db, game.

        --bundle FILE [-o APP]
            Bundle source script FILE into a standalone self-contained executable.

        --dump
            Print bytecode disassembly, symbol table, and static data before executing.

        --trace
            Print each source line as it begins executing (execution trace).

        -h, --help [KEYWORD]
            Display this reference manual, or targeted usage help for KEYWORD.

        -v, --version
            Display version and copyright information.

    REPL COMMANDS
        RUN                     Compile and execute program in memory.
        STOP / CONT             Breakpoint execution control; resume via CONT.
        STEP                    Execute next line and pause (single-step debugger).
        VARS                    Display all active variables and values.
        EDIT [line]             Open full-screen TUI editor, or pre-fill a single line.
        DEMO [name]             Load and run a built-in interactive demo (clock, api, db, game).
        LIST [start][-end]      Syntax-highlighted display of program memory.
        DELETE start[-end]      Delete a line or range of lines.
        FILES / DIR             List files in sandbox directory.
        NEW                     Clear memory.
        RENUM                   Renumber program lines and jumps.
        AUTO [start][,step]     Automatic line numbering entry.
        SAVE / LOAD file        Save or load BASIC program.
        HELP [keyword]          Display manual or keyword help. Tab auto-completes.

    LANGUAGE FEATURES
        Control Flow:
            DO [WHILE|UNTIL cond] ... LOOP [WHILE|UNTIL cond], EXIT DO
            WHILE cond ... WEND
            FOR var = start TO end [STEP step] ... NEXT var, EXIT FOR
            IF cond THEN ... [ELSE ...]
            SUB name(params) ... END SUB, CALL name(args), EXIT SUB
            FUNCTION name(params) ... END FUNCTION, EXIT FUNCTION
            GOTO / GOSUB to line numbers or alphanumeric Labels:

        Embedded Database & File Compression:
            h = DB_OPEN(file$)            Open or create an embedded micro-database
            r = DB_EXEC(h, sql$)          Execute DDL/DML (CREATE TABLE, INSERT, DELETE)
            json$ = DB_QUERY$(h, sql$)    Execute SELECT and return JSON array of rows
            r = DB_CLOSE(h)               Save database tables to disk and close
            ZIP_PACK arch$, src$          Compress file or directory into a zip archive
            ZIP_UNPACK arch$, dst$        Extract zip archive into destination directory

        Modern Networking & Structured Data:
            HTTP_GET$(url$)               Perform HTTP/HTTPS GET request
            HTTP_POST$(url$, body$)       Perform HTTP/HTTPS POST request
            JSON_GET$(json$, key$)        Extract value from JSON object
            DICT_SET d$, k$, v$           Set key-value pair in dictionary string
            DICT_SET$(d$, k$, v$)         Return updated dictionary string
            DICT_GET$(d$, k$)             Retrieve value for key from dictionary
            DICT_HAS(d$, k$)              Check if key exists (-1 = True, 0 = False)
            DICT_KEYS$(d$)                Return comma-separated list of keys
            """ ... """                   Multi-line raw string literals (here-docs)

        Screen & Text Graphics (ANSI):
            CLS                           Clear screen and reset cursor home
            LOCATE row, col               Position terminal cursor (1-based)
            COLOR fg [, bg]               Set text colors (0-15 standard palette)

        String & Math Helpers:
            COMMAND$                      Command-line arguments string
            TRIM$, LTRIM$, RTRIM$         Whitespace trimming
            REPLACE$(s$, find$, repl$)    Substring replacement
            HEX$(n), OCT$(n)              Hexadecimal and Octal string formatting
            FIX(n), CINT(n), SQR(n)       Math truncation, rounding, square root
            LOF(ch), EOF(ch)              File channel length and EOF test

        File & Console I/O:
            WRITE [#ch,] ...              Quoted comma-separated output
            LINE INPUT [#ch,] var$        Whole-line text input
            OPEN, CLOSE, KILL             Channel-based sandboxed file management

    CrossShell for UNIX                                                       cbasic(1)
)HELP";
}

void printKeywordHelp(const std::string& keyword) {
    std::string kw = keyword;
    for (char& c : kw) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    static const std::unordered_map<std::string, std::pair<std::string, std::string>> helpMap = {
        {"PRINT", {"PRINT [expr][,|; ...]", "Prints values to standard output. Use ',' for zone tabs and ';' for compact printing."}},
        {"INPUT", {"INPUT [\"prompt\";] var1[, var2...]", "Prompts user and reads comma-separated values from standard input."}},
        {"LINE INPUT", {"LINE INPUT [\"prompt\";] var$", "Reads an entire line of text from console into a string variable."}},
        {"LET", {"[LET] var = expr", "Assigns an expression value to a variable (LET keyword is optional)."}},
        {"IF", {"IF cond THEN stmt [ELSE stmt]", "Executes conditional statement branches based on truth value of cond."}},
        {"FOR", {"FOR var = start TO end [STEP step] ... NEXT [var]", "Iterates a loop variable over a numeric range."}},
        {"NEXT", {"NEXT [var]", "Terminates a FOR loop block and advances to the next step value."}},
        {"WHILE", {"WHILE cond ... WEND", "Executes loop body repeatedly while cond evaluates to true (-1)."}},
        {"WEND", {"WEND", "Terminates a WHILE loop block."}},
        {"DO", {"DO [WHILE|UNTIL cond] ... LOOP [WHILE|UNTIL cond]", "Structured pre-test or post-test loop block. Supports EXIT DO."}},
        {"LOOP", {"LOOP [WHILE|UNTIL cond]", "Terminates a DO loop block, optionally testing continuation condition."}},
        {"SUB", {"SUB name(params) ... END SUB", "Defines a multi-line structured procedure callable via CALL name(args)."}},
        {"FUNCTION", {"FUNCTION name(params) ... END FUNCTION", "Defines a multi-line value-returning function (assign name = result)."}},
        {"CALL", {"CALL name(args...)", "Invokes a user-defined SUB procedure with argument expressions."}},
        {"GOTO", {"GOTO target", "Unconditionally transfers control to line number or alphanumeric label."}},
        {"GOSUB", {"GOSUB target ... RETURN", "Pushes return address and jumps to subroutine line or label."}},
        {"RETURN", {"RETURN", "Returns control from subroutine to the statement following GOSUB."}},
        {"STOP", {"STOP", "Halts execution and returns control to REPL breakpoint for debugging."}},
        {"CONT", {"CONT", "REPL command: Resumes program execution from a STOP breakpoint."}},
        {"STEP", {"STEP", "REPL command: Executes the next single program line and breaks again."}},
        {"VARS", {"VARS", "REPL command: Dumps all active runtime variables and their current values."}},
        {"EDIT", {"EDIT [line]", "REPL command: With no args, launches full-screen TUI editor. With line number, edits that line."}},
        {"DEMO", {"DEMO [clock|api|db|game]", "REPL command: Loads and executes built-in interactive demo applications."}},
        {"LIST", {"LIST [start][-end]", "REPL command: Syntax-highlighted display of program lines in memory."}},
        {"DELETE", {"DELETE start[-end]", "REPL command: Deletes a line or range of lines from program memory."}},
        {"FILES", {"FILES [pattern]", "REPL command: Lists files and sizes in the sandboxed project directory."}},
        {"DIR", {"DIR [pattern]", "REPL command: Alias for FILES."}},
        {"RUN", {"RUN [line]", "REPL command: Compiles and executes program stored in memory."}},
        {"NEW", {"NEW", "REPL command: Clears all program lines and variables from memory."}},
        {"OPEN", {"OPEN file FOR mode AS #ch [LEN = recLen]", "Opens a sandboxed file for INPUT, OUTPUT, APPEND, or RANDOM access."}},
        {"CLOSE", {"CLOSE [#ch1, #ch2...]", "Flushes and closes specified open file channels (or all channels)."}},
        {"WRITE", {"WRITE [#ch,] expr1[, expr2...]", "Outputs comma-delimited quoted values to console or open file channel."}},
        {"KILL", {"KILL filespec$", "Deletes a file safely within the sandboxed project directory."}},
        {"SWAP", {"SWAP var1, var2", "Exchanges the contents of two variables or strings in place."}},
        {"SLEEP", {"SLEEP [seconds]", "Pauses program execution for specified duration without busy-waiting."}},
        {"RANDOMIZE", {"RANDOMIZE [seed]", "Reseeds the Mersenne Twister pseudo-random number generator."}},
        {"TRON", {"TRON / TROFF", "Toggles real-time execution line tracing [line] during program execution."}},
        {"TROFF", {"TROFF", "Disables real-time execution line tracing."}},
        {"CLS", {"CLS", "Clears the terminal screen and resets cursor position to (1, 1)."}},
        {"LOCATE", {"LOCATE row, col", "Positions the terminal cursor to 1-based row and column coordinates."}},
        {"COLOR", {"COLOR fg [, bg]", "Sets text foreground (0-15) and optional background (0-15) color."}},
        {"DB_OPEN", {"h = DB_OPEN(filename$)", "Opens or creates an embedded micro-database file and returns an integer handle."}},
        {"DB_EXEC", {"r = DB_EXEC(h, sql$)", "Executes DDL/DML statements (CREATE TABLE, INSERT INTO, DELETE FROM) on database h."}},
        {"DB_QUERY$", {"rows$ = DB_QUERY$(h, sql$)", "Executes SELECT query on database h and returns JSON array of rows."}},
        {"DB_CLOSE", {"r = DB_CLOSE(h)", "Saves database tables to disk and closes database handle h."}},
        {"ZIP_PACK", {"ZIP_PACK archive$, source$", "Compresses source file or directory into a standard .zip archive."}},
        {"ZIP_UNPACK", {"ZIP_UNPACK archive$, destDir$", "Extracts a .zip archive into the specified destination directory."}},
        {"HTTP_GET$", {"HTTP_GET$(url$)", "Performs an HTTP/HTTPS GET request and returns the response body."}},
        {"HTTP_POST$", {"HTTP_POST$(url$, post_data$)", "Performs an HTTP/HTTPS POST request and returns the response body."}},
        {"JSON_GET$", {"JSON_GET$(json$, key$)", "Extracts the string, numeric, or object value for key$ from JSON string."}},
        {"DICT_SET", {"DICT_SET dict$, key$, val$", "Updates or adds key$ with val$ inside the dictionary string variable dict$."}},
        {"DICT_SET$", {"DICT_SET$(dict$, key$, val$)", "Returns a new dictionary string with key$ set to val$."}},
        {"DICT_GET$", {"DICT_GET$(dict$, key$)", "Retrieves the value associated with key$ from dictionary string dict$."}},
        {"DICT_HAS", {"DICT_HAS(dict$, key$)", "Returns -1 (True) if key$ exists in dictionary string dict$, else 0 (False)."}},
        {"DICT_KEYS$", {"DICT_KEYS$(dict$)", "Returns a comma-separated list of all keys in dictionary string dict$."}},
        {"BUNDLE", {"cbasic --bundle script.bas -o app.exe", "CLI option: Bundles script into a standalone self-contained executable."}},
        {"COMMAND$", {"COMMAND$", "Returns raw trailing command-line arguments passed after script filename."}},
        {"TRIM$", {"TRIM$(s$)", "Removes leading and trailing whitespace from string s$."}},
        {"LTRIM$", {"LTRIM$(s$)", "Removes leading whitespace from string s$."}},
        {"RTRIM$", {"RTRIM$(s$)", "Removes trailing whitespace from string s$."}},
        {"REPLACE$", {"REPLACE$(s$, find$, repl$)", "Replaces all occurrences of find$ with repl$ in source string s$."}},
        {"HEX$", {"HEX$(n)", "Returns string of uppercase hexadecimal representation of integer n."}},
        {"OCT$", {"OCT$(n)", "Returns string of octal representation of integer n."}},
        {"FIX", {"FIX(n)", "Truncates fractional part towards zero."}},
        {"CINT", {"CINT(n)", "Rounds floating-point value n to nearest integer."}},
        {"SQR", {"SQR(n)", "Computes square root of non-negative number n."}},
        {"ABS", {"ABS(n)", "Computes absolute value of number n."}},
        {"INT", {"INT(n)", "Computes greatest integer less than or equal to n (floor)."}},
        {"LEN", {"LEN(s$)", "Returns the length of string s$ in characters."}},
        {"MID$", {"MID$(s$, start[, len])", "Extracts substring from s$ starting at 1-based index start."}},
        {"LEFT$", {"LEFT$(s$, n)", "Extracts first n characters from left of string s$."}},
        {"RIGHT$", {"RIGHT$(s$, n)", "Extracts last n characters from right of string s$."}},
        {"INSTR", {"INSTR([start,] s$, search$)", "Returns 1-based index of search$ in s$, or 0 if not found."}},
        {"UCASE$", {"UCASE$(s$)", "Converts string s$ to uppercase."}},
        {"LCASE$", {"LCASE$(s$)", "Converts string s$ to lowercase."}},
        {"CHR$", {"CHR$(code)", "Returns single-character string for ASCII/Unicode code."}},
        {"ASC", {"ASC(s$)", "Returns ASCII code of the first character in string s$."}},
        {"VAL", {"VAL(s$)", "Parses numeric value from string s$."}},
        {"STR$", {"STR$(n)", "Converts numeric value n to string representation."}},
        {"LOF", {"LOF(ch)", "Returns the length of open file channel ch in bytes."}},
        {"EOF", {"EOF(ch)", "Returns -1 (True) if at end of file channel ch, else 0 (False)."}}
    };

    auto it = helpMap.find(kw);
    if (it != helpMap.end()) {
        std::cout << "\n  Usage: " << it->second.first << "\n";
        std::cout << "  " << it->second.second << "\n\n";
    } else {
        std::cout << "No detailed help topic for '" << kw << "'. Type 'HELP' for reference manual.\n";
    }
}
