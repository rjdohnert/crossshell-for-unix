/*
 * BSD 3-Clause License
 *
 * Copyright (c) 2026, Roberto J Dohnert
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * Redistributions of source code must retain the above copyright notice, this
 * list of conditions and the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 * Neither the name of the project nor the names of its contributors may be
 * used to endorse or promote products derived from this software without
 * specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

/*
Standardized Section Index
----------------------------
1. Core value types, sandbox path helpers, and utility conversions
2. Lexer/parser, AST nodes, and compile-time statement handling
3. Bytecode instruction model, compiler passes, and symbol management
4. VM runtime, execution loop, control flow, and error trapping
5. Built-in functions, file I/O, arrays, and graphics/compatibility shims
6. CLI/REPL entry flow, script loading, and top-level command dispatch
*/

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <variant>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <limits>
#include <filesystem>
#include <system_error>
#include <functional>
#include <random>
#include <conio.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
#include <wininet.h>
#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "advapi32.lib")
#endif
#include <unordered_set>
#include "cbasic_common.hpp"
#include "cbasic_lexer.hpp"
#include "cbasic_array.hpp"

// Named virtual-memory regions for PEEK/POKE (replace magic addresses).
enum VirtualMemoryRegion : int {
    VMEM_LOW_START      = 0x00000000,
    VMEM_LOW_END        = 0x0FFFFFFF,
    VMEM_GRAPHICS_START = 0x10000000,
    VMEM_GRAPHICS_END   = 0x1FFFFFFF,
    VMEM_SYSTEM_START   = 0x20000000,
    VMEM_SYSTEM_END     = 0x2FFFFFFF,
    VMEM_EXTENDED_START = 0x30000001
};

// Safe ctype helpers: passing a signed char with a negative value to
// std::toupper/std::isdigit/etc. is undefined behavior. These wrappers cast to
// unsigned char first.
namespace {
    inline int safeToUpper(int c) { return std::toupper(static_cast<unsigned char>(c)); }
    inline bool safeIsDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
    // In-place uppercase of a string, UB-safe.
    inline void upperInPlace(std::string& s) {
        std::transform(s.begin(), s.end(), s.begin(), safeToUpper);
    }
}

// ============================================================================
// 1. DATA TYPES & HELPERS
// ============================================================================
// ============================================================================
// 3. BYTECODE COMPILER
// ============================================================================
enum class OpCode {
    PUSH_VAL, LOAD_VAR, STORE_VAR,
    DIM_ARRAY, LOAD_ARRAY, STORE_ARRAY,
    SET_OPTION_BASE, ERASE_ARRAY,
    FILE_OPEN, FILE_CLOSE, FILE_CLOSE_ALL, FILE_PRINT, FILE_INPUT,
    FILE_RANDOM_FIELD, FILE_RANDOM_GET, FILE_RANDOM_PUT,
    SET_ON_ERROR, RESUME_ERROR,
    CMD_CLS, CMD_LOCATE, CMD_COLOR, CMD_SCREEN, CMD_LINE, CMD_PSET, CMD_PLAY, CMD_SOUND,
    CMD_SLEEP, SWAP_VARS, RANDOMIZE_RND,
    CMD_STOP, CMD_TRON, CMD_TROFF,
    CMD_WRITE, CMD_WRITE_FILE, LINE_INPUT, LINE_INPUT_FILE,
    FN_HEX, FN_OCT, FN_FIX, FN_CINT, FN_LOF, CMD_KILL,
    ADD, SUB, MUL, DIV, INT_DIV, MODULO, POW, NEGATE,
    CMP_EQ, CMP_LT, CMP_GT, CMP_LE, CMP_GE, CMP_NE,
    LOGICAL_AND, LOGICAL_OR, LOGICAL_NOT, LOGICAL_XOR,
    PRINT_VAL, PRINT_TAB, PRINT_TAB_STOP, PRINT_NEWLINE, PRINT_USING, INPUT,
    JUMP, JUMP_IF_FALSE, ON_GOTO, ON_GOSUB, CALL, RETURN,
    FOR_INIT, FOR_NEXT, EXIT_FOR,
    READ_VAR, RESTORE_DATA, POKE_MEM,
    FN_SQRT, FN_ABS, FN_RND, FN_INT, FN_LEN, FN_POS, FN_PEEK, FN_USR, FN_INKEY, FN_ERR, FN_ERL, FN_EOF,
    FN_LEFT, FN_RIGHT, FN_MID, FN_CHR, FN_ASC, FN_VAL, FN_STR,
    FN_SIN, FN_COS, FN_TAN, FN_ATN, FN_LOG, FN_EXP, FN_SGN,
    FN_INSTR, FN_UCASE, FN_LCASE, FN_LTRIM, FN_RTRIM, FN_TRIM, FN_REPLACE, FN_JSON_GET,
    FN_HTTP_GET, FN_HTTP_POST, FN_DICT_SET, FN_DICT_GET, FN_DICT_HAS, FN_DICT_KEYS,
    FN_DB_OPEN, FN_DB_EXEC, FN_DB_QUERY, FN_DB_CLOSE,
    FN_ZIP_PACK, FN_ZIP_UNPACK,
    CMD_ZIP_PACK, CMD_ZIP_UNPACK,
    FN_STRING, FN_SPACE, FN_SPC,
    FN_TIMER, FN_DATE, FN_TIME, FN_ERRSTR,
    ENTER_PROC, REDIM_ARRAY, CMD_MID_ASSIGN,
    FN_LBOUND, FN_UBOUND, FN_FREEFILE,
    CMD_SHELL, FN_SHELL, FN_EXEC,
    FN_ENVIRON, CMD_SETENV,
    FN_REG_GET,
    FN_JSON_LEN, FN_JSON_GET_AT,
    FN_HTTP_STATUS, FN_HTTP_REQUEST,
    FN_GET_BYTES, CMD_PUT_BYTES, FN_BYTES_TO_HEX, FN_HEX_TO_BYTES, FN_GET_BYTE, FN_BYTE_LEN,
    DEF_TYPE, DEF_TYPE_FIELD, END_DEF_TYPE, INIT_UDT, INIT_UDT_ARRAY,
    LOAD_FIELD, STORE_FIELD, LOAD_ARRAY_FIELD, STORE_ARRAY_FIELD,
    FOR_EACH_INIT, FOR_EACH_NEXT,
    RAISE_ERROR,
    SHOW_HELP, SHOW_VERSION, HALT
};

static std::string g_commandArgs = "";

struct TypeFieldDef {
    std::string name;
    Value defaultValue;
};

struct UserTypeDefinition {
    std::string name;
    std::vector<TypeFieldDef> fields;
};

struct Instruction {
    OpCode op;
    Value operand;
    int targetIp = -1;
    int line = 0;
    std::vector<int> targets;
};

struct CompileTimeForLoop {
    std::string varName;
    size_t loopStartIp;
    size_t forInitIp;
    std::vector<size_t> exitJumps;
    bool isForEach = false;
};

struct CompileTimeWhileLoop {
    size_t conditionIp;
    size_t jumpIfFalseIp;
    std::vector<size_t> exitJumps;
};

struct CompileTimeSelect {
    int testVarIdx = -1;
    std::vector<size_t> endSelectJumps;
    size_t prevCaseJumpIp = 0;
    bool hasCase = false;
};

struct CompileTimeDoLoop {
    size_t loopStartIp;
    std::vector<size_t> exitJumps;
};

struct PendingOnJump {
    size_t instructionIndex;
    size_t tableIndex;
    int targetLine;
};

struct UserFunctionDefinition {
    std::string name;
    std::string paramName;
    int paramSymbolIndex = -1;
    std::vector<Token> bodyTokens;
    int definitionLine = 0;
};

class Compiler {
    std::vector<Token> tokens;
    size_t current = 0;
    int currentSourceLine = 1;
    
    std::vector<Instruction> code;
    std::vector<Value> dataValues;

    std::vector<std::string> symbolTable;
    std::unordered_map<std::string, int> symbolMap;

    std::map<int, size_t> lineNumberToIpMap;
    std::vector<std::pair<size_t, int>> pendingJumps;
    std::vector<PendingOnJump> pendingOnJumps;
    std::vector<CompileTimeForLoop> forStack;
    std::vector<CompileTimeWhileLoop> whileStack;
    std::vector<CompileTimeDoLoop> doStack;
    std::unordered_map<std::string, size_t> labelToIpMap;
    std::vector<std::pair<size_t, std::string>> pendingLabelJumps;
    std::vector<std::pair<size_t, std::string>> pendingLabelCalls;
    std::unordered_map<std::string, UserFunctionDefinition> userFunctions;
    struct UserSubroutine {
        std::string name;
        std::vector<std::string> params;
        bool isFunction = false;
    };
    std::unordered_map<std::string, UserSubroutine> userSubroutines;
    std::unordered_map<std::string, UserTypeDefinition> userTypes;
    std::vector<std::string> sourceLines;
    std::vector<std::string> compileErrors;
    std::unordered_set<std::string> currentProcedureLocals;
    bool insideProcedure = false;
    std::unordered_set<std::string> constVariables;
    std::vector<CompileTimeSelect> selectStack;
    int expressionDepth = 0;
    int powerDepth = 0;
    static constexpr int kMaxExpressionDepth = 1024;
    static constexpr int kMaxPowerDepth = 2048;

    bool isAtEnd() const { return tokens[current].type == SyntaxTokenType::END_OF_FILE; }
    Token peek(size_t offset = 0) const { 
        if (current + offset >= tokens.size()) return tokens.back();
        return tokens[current + offset]; 
    }
    Token advance() { 
        Token t = tokens[current++];
        if (t.line > 0) currentSourceLine = t.line;
        return t;
    }
    
    bool check(SyntaxTokenType type) const { return peek().type == type; }
    bool match(SyntaxTokenType type) {
        if (check(type)) { advance(); return true; }
        return false;
    }

    bool checkIdentifierLexeme(const std::string& lexeme) const {
        return check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == lexeme;
    }

    bool matchIdentifierLexeme(const std::string& lexeme) {
        if (checkIdentifierLexeme(lexeme)) {
            advance();
            return true;
        }
        return false;
    }

    int getSymbolIndex(const std::string& name) {
        if (insideProcedure) {
            currentProcedureLocals.insert(name);
        }
        if (symbolMap.count(name)) return symbolMap[name];
        int idx = static_cast<int>(symbolTable.size());
        symbolMap[name] = idx;
        symbolTable.push_back(name);
        return idx;
    }

    void emit(OpCode op, Value operand = 0.0, int targetIp = -1) {
        code.push_back({op, operand, targetIp, currentSourceLine, {}});
    }

    void emit(OpCode op, int operand, int targetIp = -1) {
        code.push_back({op, Value(static_cast<double>(operand)), targetIp, currentSourceLine, {}});
    }

    void emit(OpCode op, Value operand, int targetIp, std::vector<int> targets) {
        code.push_back({op, operand, targetIp, currentSourceLine, std::move(targets)});
    }

    void reportCompileError(const std::string& message, int line = -1, int col = -1) {
        if (line <= 0) line = currentSourceLine;
        if (col <= 0 && current < tokens.size()) col = tokens[current].column;
        if (col <= 0) col = 1;

        std::string err = "Compilation Error (line " + std::to_string(line) + ", col " + std::to_string(col) + "): " + message;
        if (line > 0 && static_cast<size_t>(line) <= sourceLines.size()) {
            std::string src = sourceLines[line - 1];
            err += "\n  " + std::to_string(line) + " | " + src + "\n";
            err += "  " + std::string(std::to_string(line).length(), ' ') + " | "
                + std::string(col > 1 ? col - 1 : 0, ' ') + "^";
        }
        compileErrors.push_back(err);
    }

    // Checked double->int conversion for compile-time values (line numbers,
    // jump targets, dimensions, addresses). Reports a compile error and returns
    // `fallback` when the value is non-finite, non-integral, or out of range.
    int checkedIntValue(double d, const char* what, int minValue, int maxValue, int fallback = 0) {
        if (!std::isfinite(d)) {
            reportCompileError(std::string(what) + " must be a finite number.");
            return fallback;
        }
        double rounded = std::round(d);
        if (std::fabs(d - rounded) > 1e-9) {
            reportCompileError(std::string(what) + " must be an integer.");
            return fallback;
        }
        if (rounded < static_cast<double>(minValue) || rounded > static_cast<double>(maxValue)) {
            reportCompileError(std::string(what) + " is out of the supported range (" +
                               std::to_string(minValue) + " to " + std::to_string(maxValue) + ").");
            return fallback;
        }
        return static_cast<int>(rounded);
    }

    // Parse a line-number jump target from a NUMBER token. Returns the line
    // number, or -1 if the token is not a valid non-negative line number.
    // Reports a compile error on malformed input instead of silently wrapping.
    int parseLineTarget() {
        if (!check(SyntaxTokenType::NUMBER)) return -1;
        double raw = asDouble(advance().value);
        return checkedIntValue(raw, "Line number", 0, std::numeric_limits<int>::max(), -1);
    }

    void emitBinaryOp(OpCode op) {
        if (code.size() >= 2 &&
            code.back().op == OpCode::PUSH_VAL &&
            code[code.size() - 2].op == OpCode::PUSH_VAL &&
            isNumber(code.back().operand) &&
            isNumber(code[code.size() - 2].operand)) {
            
            bool bothInt = isInt(code.back().operand) && isInt(code[code.size() - 2].operand);
            if (bothInt) {
                int64_t b = asInt64(code.back().operand);
                int64_t a = asInt64(code[code.size() - 2].operand);
                code.pop_back();
                code.pop_back();

                bool folded = true;
                Value res;

                switch (op) {
                    case OpCode::ADD: res = a + b; break;
                    case OpCode::SUB: res = a - b; break;
                    case OpCode::MUL: res = a * b; break;
                    case OpCode::DIV: res = (b != 0) ? (static_cast<double>(a) / static_cast<double>(b)) : 0.0; break;
                    case OpCode::INT_DIV: res = (b != 0) ? (a / b) : static_cast<int64_t>(0); break;
                    case OpCode::MODULO: res = (b != 0) ? (a % b) : static_cast<int64_t>(0); break;
                    case OpCode::POW: res = std::pow(static_cast<double>(a), static_cast<double>(b)); break;
                    default: folded = false; break;
                }

                if (folded) {
                    emit(OpCode::PUSH_VAL, res);
                    return;
                }
            } else {
                double b = asDouble(code.back().operand);
                code.pop_back();
                double a = asDouble(code.back().operand);
                code.pop_back();

                double res = 0.0;
                bool folded = true;

                switch (op) {
                    case OpCode::ADD: res = a + b; break;
                    case OpCode::SUB: res = a - b; break;
                    case OpCode::MUL: res = a * b; break;
                    case OpCode::DIV: res = (b != 0.0) ? a / b : 0.0; break;
                    case OpCode::INT_DIV: res = (b != 0.0) ? std::floor(a / b) : 0.0; break;
                    case OpCode::MODULO: res = (b != 0.0) ? std::fmod(a, b) : 0.0; break;
                    case OpCode::POW: res = std::pow(a, b); break;
                    default: folded = false; break;
                }

                if (folded) {
                    emit(OpCode::PUSH_VAL, res);
                    return;
                }
            }
        }
        emit(op);
    }

    bool enterExpressionDepth() {
        if (expressionDepth >= kMaxExpressionDepth) {
            reportCompileError("Expression nesting too deep.");
            return false;
        }
        ++expressionDepth;
        return true;
    }

    void leaveExpressionDepth() {
        if (expressionDepth > 0) --expressionDepth;
    }

    bool enterPowerDepth() {
        if (powerDepth >= kMaxPowerDepth) {
            reportCompileError("Exponent chain is too deep.");
            return false;
        }
        ++powerDepth;
        return true;
    }

    void leavePowerDepth() {
        if (powerDepth > 0) --powerDepth;
    }

    bool parseArraySubscripts(int& dims) {
        if (!match(SyntaxTokenType::LEFT_PAREN)) return false;
        dims = 0;
        do {
            parseExpression();
            dims++;
        } while (match(SyntaxTokenType::COMMA));
        if (!match(SyntaxTokenType::RIGHT_PAREN)) {
            reportCompileError("Expected ')' to close array subscripts.");
        }
        return true;
    }

    bool emitUserFunctionCall(const std::string& id) {
        auto fnIt = userFunctions.find(id);
        if (fnIt == userFunctions.end()) return false;
        if (!check(SyntaxTokenType::LEFT_PAREN)) {
            reportCompileError("Function " + id + " requires parentheses and one argument.");
            emit(OpCode::PUSH_VAL, 0.0);
            return true;
        }

        advance();
        parseExpression();
        if (!match(SyntaxTokenType::RIGHT_PAREN)) {
            reportCompileError("Function " + id + " call is missing closing ')'.");
        }

        const auto& def = fnIt->second;
        emit(OpCode::STORE_VAR, def.paramSymbolIndex);

        auto savedTokens = tokens;
        size_t savedCurrent = current;
        int savedLine = currentSourceLine;

        tokens = def.bodyTokens;
        tokens.push_back({SyntaxTokenType::END_OF_FILE, "", "", 0.0, def.definitionLine});
        current = 0;
        currentSourceLine = def.definitionLine;
        parseExpression();

        tokens = std::move(savedTokens);
        current = savedCurrent;
        currentSourceLine = savedLine;
        return true;
    }

    void parsePrimary() {
        if (match(SyntaxTokenType::HASH)) {
            parsePrimary();
            return;
        }
        if (match(SyntaxTokenType::LEFT_PAREN)) {
            parseExpression();
            match(SyntaxTokenType::RIGHT_PAREN);
        } else if (match(SyntaxTokenType::NUMBER) || match(SyntaxTokenType::STRING) || match(SyntaxTokenType::KW_TRUE) || match(SyntaxTokenType::KW_FALSE)) {
            emit(OpCode::PUSH_VAL, tokens[current - 1].value);
        } else if (check(SyntaxTokenType::IDENTIFIER)) {
            std::string id = advance().lexeme;

            if (id.rfind("FN", 0) == 0 && emitUserFunctionCall(id)) {
                return;
            }

            if (id == "ERR") {
                if (match(SyntaxTokenType::LEFT_PAREN) && !match(SyntaxTokenType::RIGHT_PAREN)) {
                    reportCompileError("ERR takes no arguments.");
                }
                emit(OpCode::FN_ERR);
            }
            else if (id == "ERL") {
                if (match(SyntaxTokenType::LEFT_PAREN) && !match(SyntaxTokenType::RIGHT_PAREN)) {
                    reportCompileError("ERL takes no arguments.");
                }
                emit(OpCode::FN_ERL);
            }
            else if (id == "INKEY$") {
                if (match(SyntaxTokenType::LEFT_PAREN)) {
                    if (!match(SyntaxTokenType::RIGHT_PAREN)) {
                        reportCompileError("INKEY$ takes no arguments.");
                    }
                }
                emit(OpCode::FN_INKEY);
            }
            else if (id == "HEX$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HEX);
            }
            else if (id == "OCT$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_OCT);
            }
            else if (id == "FIX") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_FIX);
            }
            else if (id == "CINT") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_CINT);
            }
            else if (id == "LOF") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_LOF);
            }
            else if (id == "SQRT" || id == "SQR" || id == "ABS" || id == "RND" || id == "INT" || id == "LEN" || id == "POS" || id == "PEEK" || id == "USR" || id == "EOF") {
                if (match(SyntaxTokenType::LEFT_PAREN)) {
                    if (id == "POS") {
                        if (!check(SyntaxTokenType::RIGHT_PAREN)) {
                            parseExpression();
                            reportCompileError("POS() does not take any arguments.");
                        }
                    } else if (id == "EOF") {
                        if (check(SyntaxTokenType::RIGHT_PAREN)) {
                            reportCompileError("EOF() requires a channel argument.");
                            emit(OpCode::PUSH_VAL, 0.0);
                        } else {
                            parseExpression();
                        }
                    } else {
                        if (!check(SyntaxTokenType::RIGHT_PAREN)) parseExpression();
                        else emit(OpCode::PUSH_VAL, (id == "RND") ? 1.0 : 0.0);
                    }
                    match(SyntaxTokenType::RIGHT_PAREN);
                } else {
                    if (id == "POS") {
                        // POS is allowed as POS() and POS.
                    } else if (id == "EOF") {
                        reportCompileError("EOF requires parentheses and one channel argument.");
                        emit(OpCode::PUSH_VAL, 0.0);
                    } else if (id == "RND") {
                        emit(OpCode::PUSH_VAL, 1.0);
                    } else {
                        emit(OpCode::PUSH_VAL, 0.0);
                    }
                }
                if (id == "SQRT" || id == "SQR") emit(OpCode::FN_SQRT);
                else if (id == "ABS") emit(OpCode::FN_ABS);
                else if (id == "RND") emit(OpCode::FN_RND);
                else if (id == "INT") emit(OpCode::FN_INT);
                else if (id == "LEN") emit(OpCode::FN_LEN);
                else if (id == "POS") emit(OpCode::FN_POS);
                else if (id == "PEEK") emit(OpCode::FN_PEEK);
                else if (id == "USR") emit(OpCode::FN_USR);
                else if (id == "EOF") emit(OpCode::FN_EOF);
            } 
            else if (id == "LEFT$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_LEFT);
            }
            else if (id == "RIGHT$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_RIGHT);
            }
            else if (id == "MID$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                if (match(SyntaxTokenType::COMMA)) {
                    parseExpression();
                } else {
                    emit(OpCode::PUSH_VAL, -1.0);
                }
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_MID);
            }
            else if (id == "CHR$") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_CHR);
            }
            else if (id == "ASC") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_ASC);
            }
            else if (id == "VAL") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_VAL);
            }
            else if (id == "STR$") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_STR);
            }
            // --- Extended math: single-argument functions ---
            else if (id == "SIN" || id == "COS" || id == "TAN" || id == "ATN" ||
                     id == "LOG" || id == "EXP" || id == "SGN") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                if (id == "SIN") emit(OpCode::FN_SIN);
                else if (id == "COS") emit(OpCode::FN_COS);
                else if (id == "TAN") emit(OpCode::FN_TAN);
                else if (id == "ATN") emit(OpCode::FN_ATN);
                else if (id == "LOG") emit(OpCode::FN_LOG);
                else if (id == "EXP") emit(OpCode::FN_EXP);
                else emit(OpCode::FN_SGN);
            }
            // --- Extended string functions ---
            else if (id == "INSTR") {
                // INSTR([start,] haystack, needle). Operand records arg count.
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                if (match(SyntaxTokenType::COMMA)) {
                    parseExpression();
                    if (match(SyntaxTokenType::COMMA)) {
                        // 3-arg form: start, haystack, needle. Stack order after
                        // parsing is start, haystack, needle; VM pops needle,
                        // haystack, then start. Emit with operand=3.
                        parseExpression();
                        match(SyntaxTokenType::RIGHT_PAREN);
                        emit(OpCode::FN_INSTR, 3.0);
                    } else {
                        // 2-arg form: haystack, needle.
                        match(SyntaxTokenType::RIGHT_PAREN);
                        emit(OpCode::FN_INSTR, 2.0);
                    }
                } else {
                    reportCompileError("INSTR requires at least two arguments.");
                    match(SyntaxTokenType::RIGHT_PAREN);
                }
            }
            else if (id == "UCASE$" || id == "LCASE$" || id == "LTRIM$" || id == "RTRIM$" ||
                     id == "TRIM$" || id == "SPACE$" || id == "SPC") {
                match(SyntaxTokenType::LEFT_PAREN); parseExpression(); match(SyntaxTokenType::RIGHT_PAREN);
                if (id == "UCASE$") emit(OpCode::FN_UCASE);
                else if (id == "LCASE$") emit(OpCode::FN_LCASE);
                else if (id == "LTRIM$") emit(OpCode::FN_LTRIM);
                else if (id == "RTRIM$") emit(OpCode::FN_RTRIM);
                else if (id == "TRIM$") emit(OpCode::FN_TRIM);
                else if (id == "SPACE$") emit(OpCode::FN_SPACE);
                else emit(OpCode::FN_SPC);
            }
            else if (id == "REPLACE$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_REPLACE);
            }
            else if (id == "JSON_GET$" || id == "JSON_GET") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_JSON_GET);
            }
            else if (id == "JSON_LEN") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_JSON_LEN);
            }
            else if (id == "JSON_GET_AT$" || id == "JSON_GET_AT") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_JSON_GET_AT);
            }
            else if (id == "HTTP_STATUS") {
                if (match(SyntaxTokenType::LEFT_PAREN)) match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HTTP_STATUS);
            }
            else if (id == "HTTP_REQUEST$" || id == "HTTP_REQUEST") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HTTP_REQUEST);
            }
            else if (id == "FREEFILE") {
                if (match(SyntaxTokenType::LEFT_PAREN)) match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_FREEFILE);
            }
            else if (id == "LBOUND" || id == "UBOUND") {
                match(SyntaxTokenType::LEFT_PAREN);
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError(id + " requires array identifier");
                    return;
                }
                std::string arrName = advance().lexeme;
                int varIdx = getSymbolIndex(arrName);
                int hasDim = 0;
                if (match(SyntaxTokenType::COMMA)) {
                    parseExpression();
                    hasDim = 1;
                }
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(id == "LBOUND" ? OpCode::FN_LBOUND : OpCode::FN_UBOUND, static_cast<double>(varIdx), hasDim);
            }
            else if (id == "SHELL$" || (id == "SHELL" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_SHELL);
            }
            else if (id == "EXEC$" || (id == "EXEC" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_EXEC);
            }
            else if (id == "ENVIRON$" || (id == "ENVIRON" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_ENVIRON);
            }
            else if (id == "REG_GET$" || (id == "REG_GET" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_REG_GET);
            }
            else if (id == "HTTP_GET$" || (id == "HTTP_GET" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HTTP_GET);
            }
            else if (id == "HTTP_POST$" || (id == "HTTP_POST" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HTTP_POST);
            }
            else if (id == "DICT_SET$" || (id == "DICT_SET" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DICT_SET);
            }
            else if (id == "DICT_GET$" || (id == "DICT_GET" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DICT_GET);
            }
            else if (id == "DICT_HAS" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DICT_HAS);
            }
            else if (id == "DICT_KEYS$" || (id == "DICT_KEYS" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DICT_KEYS);
            }
            else if (id == "DB_OPEN" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DB_OPEN);
            }
            else if (id == "DB_EXEC" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DB_EXEC);
            }
            else if (id == "DB_QUERY$" || (id == "DB_QUERY" && check(SyntaxTokenType::LEFT_PAREN))) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DB_QUERY);
            }
            else if (id == "DB_CLOSE" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_DB_CLOSE);
            }
            else if (id == "ZIP_PACK" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_ZIP_PACK);
            }
            else if (id == "ZIP_UNPACK" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_ZIP_UNPACK);
            }
            else if (id == "GET_BYTES" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_GET_BYTES);
            }
            else if ((id == "BYTES_TO_HEX$" || id == "BYTES_TO_HEX") && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_BYTES_TO_HEX);
            }
            else if (id == "HEX_TO_BYTES" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_HEX_TO_BYTES);
            }
            else if (id == "GET_BYTE" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_GET_BYTE);
            }
            else if (id == "BYTE_LEN" && check(SyntaxTokenType::LEFT_PAREN)) {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_BYTE_LEN);
            }
            else if (id == "STRING$") {
                match(SyntaxTokenType::LEFT_PAREN);
                parseExpression(); match(SyntaxTokenType::COMMA); parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::FN_STRING);
            }
            else if (id == "COMMAND$" || id == "COMMAND") {
                if (match(SyntaxTokenType::LEFT_PAREN)) match(SyntaxTokenType::RIGHT_PAREN);
                emit(OpCode::PUSH_VAL, g_commandArgs);
            }
            else if (userSubroutines.count(id) && userSubroutines[id].isFunction) {
                int argc = 0;
                match(SyntaxTokenType::LEFT_PAREN);
                if (!check(SyntaxTokenType::RIGHT_PAREN)) {
                    do {
                        parseExpression();
                        argc++;
                    } while (match(SyntaxTokenType::COMMA));
                }
                match(SyntaxTokenType::RIGHT_PAREN);
                pendingLabelCalls.push_back({code.size(), id});
                emit(OpCode::CALL, 0.0, -1);
            }
            // --- System / time / error functions (no arguments) ---
            else if (id == "TIMER" || id == "DATE$" || id == "TIME$" || id == "ERR$") {
                if (match(SyntaxTokenType::LEFT_PAREN)) match(SyntaxTokenType::RIGHT_PAREN);
                if (id == "TIMER") emit(OpCode::FN_TIMER);
                else if (id == "DATE$") emit(OpCode::FN_DATE);
                else if (id == "TIME$") emit(OpCode::FN_TIME);
                else emit(OpCode::FN_ERRSTR);
            }
            else {
                int dims = 0;
                if (parseArraySubscripts(dims)) {
                    if (match(SyntaxTokenType::DOT)) {
                        if (!check(SyntaxTokenType::IDENTIFIER)) {
                            reportCompileError("Expected field name after '.' in array element.");
                            return;
                        }
                        std::string fieldName = advance().lexeme;
                        std::transform(fieldName.begin(), fieldName.end(), fieldName.begin(), ::toupper);
                        emit(OpCode::LOAD_ARRAY_FIELD, static_cast<double>(getSymbolIndex(id)), dims, { getSymbolIndex(fieldName) });
                    } else {
                        emit(OpCode::LOAD_ARRAY, getSymbolIndex(id), dims);
                    }
                } else if (match(SyntaxTokenType::DOT)) {
                    if (!check(SyntaxTokenType::IDENTIFIER)) {
                        reportCompileError("Expected field name after '.'.");
                        return;
                    }
                    std::string fieldName = advance().lexeme;
                    std::transform(fieldName.begin(), fieldName.end(), fieldName.begin(), ::toupper);
                    emit(OpCode::LOAD_FIELD, static_cast<double>(getSymbolIndex(id)), getSymbolIndex(fieldName));
                } else {
                    emit(OpCode::LOAD_VAR, getSymbolIndex(id));
                }
            } 
        }
    }

    void parseUnary() {
        if (match(SyntaxTokenType::MINUS)) { parseUnary(); emit(OpCode::NEGATE); }
        else if (match(SyntaxTokenType::NOT)) { parseUnary(); emit(OpCode::LOGICAL_NOT); }
        else { parsePrimary(); }
    }

    void parsePower() {
        if (!enterPowerDepth()) {
            return;
        }
        parseUnary();
        if (match(SyntaxTokenType::CARET)) {
            // Right-associative exponentiation: A ^ B ^ C = A ^ (B ^ C)
            parsePower();
            emitBinaryOp(OpCode::POW);
        }
        leavePowerDepth();
    }

    void parseFactor() {
        parsePower();
        while (check(SyntaxTokenType::STAR) || check(SyntaxTokenType::SLASH) || check(SyntaxTokenType::BACKSLASH) || check(SyntaxTokenType::MOD)) {
            Token op = advance();
            parsePower();
            if (op.type == SyntaxTokenType::STAR) emitBinaryOp(OpCode::MUL);
            else if (op.type == SyntaxTokenType::SLASH) emitBinaryOp(OpCode::DIV);
            else if (op.type == SyntaxTokenType::BACKSLASH) emitBinaryOp(OpCode::INT_DIV);
            else if (op.type == SyntaxTokenType::MOD) emitBinaryOp(OpCode::MODULO);
        }
    }

    void parseTerm() {
        parseFactor();
        while (check(SyntaxTokenType::PLUS) || check(SyntaxTokenType::MINUS)) {
            Token op = advance();
            parseFactor();
            emitBinaryOp(op.type == SyntaxTokenType::PLUS ? OpCode::ADD : OpCode::SUB);
        }
    }

    void parseComparison() {
        parseTerm();
        if (check(SyntaxTokenType::EQUAL) || check(SyntaxTokenType::LESS) || check(SyntaxTokenType::GREATER) ||
            check(SyntaxTokenType::LESS_EQUAL) || check(SyntaxTokenType::GREATER_EQUAL) || check(SyntaxTokenType::NOT_EQUAL)) {
            Token op = advance();
            parseTerm();
            if (op.type == SyntaxTokenType::EQUAL) emit(OpCode::CMP_EQ);
            else if (op.type == SyntaxTokenType::LESS) emit(OpCode::CMP_LT);
            else if (op.type == SyntaxTokenType::GREATER) emit(OpCode::CMP_GT);
            else if (op.type == SyntaxTokenType::LESS_EQUAL) emit(OpCode::CMP_LE);
            else if (op.type == SyntaxTokenType::GREATER_EQUAL) emit(OpCode::CMP_GE);
            else if (op.type == SyntaxTokenType::NOT_EQUAL) emit(OpCode::CMP_NE);
        }
    }

    void parseLogicalAnd() {
        parseComparison();
        while (match(SyntaxTokenType::AND)) { parseComparison(); emit(OpCode::LOGICAL_AND); }
    }

    void parseLogicalXor() {
        parseLogicalAnd();
        while (match(SyntaxTokenType::XOR)) { parseLogicalAnd(); emit(OpCode::LOGICAL_XOR); }
    }

    void parseLogicalOr() {
        parseLogicalXor();
        while (match(SyntaxTokenType::OR)) { parseLogicalXor(); emit(OpCode::LOGICAL_OR); }
    }

    void parseExpression() {
        if (!enterExpressionDepth()) {
            return;
        }
        parseLogicalOr();
        leaveExpressionDepth();
    }

    void parseStatement() {
        if (check(SyntaxTokenType::NUMBER)) {
            double rawLine = asDouble(advance().value);
            int lineNum = checkedIntValue(rawLine, "Line number", 0, std::numeric_limits<int>::max(), -1);
            if (lineNum >= 0) {
                lineNumberToIpMap[lineNum] = code.size();
            }
        }

        if (check(SyntaxTokenType::NEWLINE) || check(SyntaxTokenType::COLON) || check(SyntaxTokenType::END_OF_FILE)) {
            return;
        }

        if (match(SyntaxTokenType::HELP)) emit(OpCode::SHOW_HELP);
        else if (match(SyntaxTokenType::VERSION)) emit(OpCode::SHOW_VERSION);
        else if (match(SyntaxTokenType::DEF)) {
            std::string fnName;
            if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "FN") {
                advance();
                if (check(SyntaxTokenType::IDENTIFIER)) {
                    fnName = "FN" + advance().lexeme;
                }
            } else if (check(SyntaxTokenType::IDENTIFIER)) {
                fnName = advance().lexeme;
            }

            if (fnName.empty() || fnName.rfind("FN", 0) != 0) {
                reportCompileError("DEF must define a function in the form DEF FNname(arg)=expr or DEF FN name(arg)=expr.");
                return;
            }

            if (!match(SyntaxTokenType::LEFT_PAREN) || !check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("DEF " + fnName + " requires one parameter name in parentheses.");
                return;
            }

            std::string paramName = advance().lexeme;
            if (!match(SyntaxTokenType::RIGHT_PAREN) || !match(SyntaxTokenType::EQUAL)) {
                reportCompileError("DEF " + fnName + " must be followed by '(param)=expression'.");
                return;
            }

            UserFunctionDefinition def;
            def.name = fnName;
            def.paramName = paramName;
            def.paramSymbolIndex = getSymbolIndex(paramName);
            def.definitionLine = currentSourceLine;

            while (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::END_OF_FILE)) {
                def.bodyTokens.push_back(advance());
            }

            if (def.bodyTokens.empty()) {
                reportCompileError("DEF " + fnName + " must include an expression body.");
            } else {
                userFunctions[fnName] = std::move(def);
            }
        }
        else if (match(SyntaxTokenType::OPTION)) {
            if (!match(SyntaxTokenType::BASE)) {
                reportCompileError("Only OPTION BASE is supported.");
                return;
            }
            if (!check(SyntaxTokenType::NUMBER)) {
                reportCompileError("OPTION BASE requires numeric value 0 or 1.");
                return;
            }
            int base = checkedIntValue(asDouble(advance().value), "OPTION BASE", 0, 1, -1);
            if (base != 0 && base != 1) {
                reportCompileError("OPTION BASE only supports 0 or 1.");
                return;
            }
            emit(OpCode::SET_OPTION_BASE, base);
        }
        else if (match(SyntaxTokenType::ERASE)) {
            bool foundArray = false;
            do {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("ERASE requires one or more array names.");
                    break;
                }
                foundArray = true;
                emit(OpCode::ERASE_ARRAY, getSymbolIndex(advance().lexeme));
            } while (match(SyntaxTokenType::COMMA));

            if (!foundArray) {
                reportCompileError("ERASE requires at least one array name.");
            }
        }
        else if (match(SyntaxTokenType::OPEN)) {
            parseExpression();

            int mode = 1; // default OUTPUT
            if (match(SyntaxTokenType::FOR) || matchIdentifierLexeme("FOR")) {
                if (match(SyntaxTokenType::INPUT)) {
                    mode = 0;
                } else if (check(SyntaxTokenType::IDENTIFIER)) {
                    std::string m = advance().lexeme;
                    if (m == "OUTPUT") mode = 1;
                    else if (m == "APPEND") mode = 2;
                    else if (m == "RANDOM") mode = 3;
                    else if (m == "BINARY") mode = 4;
                    else {
                        reportCompileError("OPEN mode must be INPUT, OUTPUT, APPEND, RANDOM, or BINARY.");
                        return;
                    }
                } else {
                    reportCompileError("OPEN mode must follow FOR.");
                    return;
                }
            }

            if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                // optional AS consumed
            }
            parseExpression();

            bool lenProvided = false;
            if (mode == 3) {
                if (matchIdentifierLexeme("LEN")) {
                    if (!match(SyntaxTokenType::EQUAL)) {
                        reportCompileError("OPEN FOR RANDOM LEN requires '='.");
                        return;
                    }
                    parseExpression();
                    lenProvided = true;
                } else if (match(SyntaxTokenType::COMMA) && matchIdentifierLexeme("LEN")) {
                    if (!match(SyntaxTokenType::EQUAL)) {
                        reportCompileError("OPEN FOR RANDOM LEN requires '='.");
                        return;
                    }
                    parseExpression();
                    lenProvided = true;
                }
                if (!lenProvided) {
                    emit(OpCode::PUSH_VAL, 128.0);
                }
            }

            emit(OpCode::FILE_OPEN, 0.0, mode);
        }
        else if (match(SyntaxTokenType::CLOSE)) {
            if (check(SyntaxTokenType::NEWLINE) || check(SyntaxTokenType::COLON) || check(SyntaxTokenType::ELSE) || check(SyntaxTokenType::END_OF_FILE)) {
                emit(OpCode::FILE_CLOSE_ALL);
            } else {
                do {
                    parseExpression();
                    emit(OpCode::FILE_CLOSE);
                } while (match(SyntaxTokenType::COMMA));
            }
        }
        else if (match(SyntaxTokenType::PRINT_FILE)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("PRINT# requires a channel expression followed by ','.");
                return;
            }

            auto isExpressionStart = [&]() {
                return check(SyntaxTokenType::NUMBER) || check(SyntaxTokenType::STRING) || check(SyntaxTokenType::IDENTIFIER) ||
                       check(SyntaxTokenType::LEFT_PAREN) || check(SyntaxTokenType::MINUS) || check(SyntaxTokenType::NOT);
            };

            int itemCount = 0;
            int pendingSep = 0; // 0=none, 1=';', 2=','
            std::vector<int> sepBeforeItem;
            while (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::ELSE) && !check(SyntaxTokenType::END_OF_FILE)) {
                if (!isExpressionStart()) {
                    reportCompileError("PRINT# has a separator with no following expression.");
                    break;
                }

                parseExpression();
                itemCount++;
                sepBeforeItem.push_back(pendingSep);
                pendingSep = 0;

                if (match(SyntaxTokenType::COMMA)) pendingSep = 2;
                else if (match(SyntaxTokenType::SEMICOLON)) pendingSep = 1;
                else break;
            }

            emit(OpCode::FILE_PRINT, static_cast<double>(pendingSep), itemCount);
            code.back().targets = std::move(sepBeforeItem);
        }
        else if (match(SyntaxTokenType::INPUT_FILE)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("INPUT# requires a channel expression followed by variables.");
                return;
            }

            std::vector<int> targets;
            do {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("INPUT# requires variable names after channel.");
                    return;
                }
                targets.push_back(getSymbolIndex(advance().lexeme));
            } while (match(SyntaxTokenType::COMMA));

            emit(OpCode::FILE_INPUT, 0.0, static_cast<int>(targets.size()));
            code.back().targets = std::move(targets);
        }
        else if (match(SyntaxTokenType::STOP)) {
            emit(OpCode::CMD_STOP);
        }
        else if (match(SyntaxTokenType::TRON)) {
            emit(OpCode::CMD_TRON);
        }
        else if (match(SyntaxTokenType::TROFF)) {
            emit(OpCode::CMD_TROFF);
        }
        else if (match(SyntaxTokenType::DO)) {
            size_t loopStart = code.size();
            doStack.push_back({loopStart, {}});
            if (match(SyntaxTokenType::WHILE)) {
                parseExpression();
                size_t jf = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
                doStack.back().exitJumps.push_back(jf);
            } else if (match(SyntaxTokenType::UNTIL)) {
                parseExpression();
                emit(OpCode::LOGICAL_NOT);
                size_t jf = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
                doStack.back().exitJumps.push_back(jf);
            }
        }
        else if (match(SyntaxTokenType::LOOP)) {
            if (doStack.empty()) {
                reportCompileError("LOOP without matching DO.");
                return;
            }
            auto loop = doStack.back();
            doStack.pop_back();
            if (match(SyntaxTokenType::WHILE)) {
                parseExpression();
                size_t jf = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
                emit(OpCode::JUMP, 0.0, static_cast<int>(loop.loopStartIp));
                code[jf].targetIp = static_cast<int>(code.size());
            } else if (match(SyntaxTokenType::UNTIL)) {
                parseExpression();
                emit(OpCode::LOGICAL_NOT);
                size_t jf = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
                emit(OpCode::JUMP, 0.0, static_cast<int>(loop.loopStartIp));
                code[jf].targetIp = static_cast<int>(code.size());
            } else {
                emit(OpCode::JUMP, 0.0, static_cast<int>(loop.loopStartIp));
            }
            for (size_t exitIp : loop.exitJumps) {
                code[exitIp].targetIp = static_cast<int>(code.size());
            }
        }
        else if (match(SyntaxTokenType::WRITE)) {
            int itemCount = 0;
            if (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::END_OF_FILE)) {
                do {
                    parseExpression();
                    itemCount++;
                } while (match(SyntaxTokenType::COMMA) || match(SyntaxTokenType::SEMICOLON));
            }
            emit(OpCode::CMD_WRITE, static_cast<double>(itemCount));
        }
        else if (match(SyntaxTokenType::WRITE_FILE)) {
            parseExpression(); // channel
            match(SyntaxTokenType::COMMA);
            int itemCount = 0;
            if (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::END_OF_FILE)) {
                do {
                    parseExpression();
                    itemCount++;
                } while (match(SyntaxTokenType::COMMA) || match(SyntaxTokenType::SEMICOLON));
            }
            emit(OpCode::CMD_WRITE_FILE, static_cast<double>(itemCount));
        }
        else if (match(SyntaxTokenType::LINE)) {
            if (match(SyntaxTokenType::INPUT_FILE)) {
                parseExpression(); // channel
                match(SyntaxTokenType::COMMA);
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("LINE INPUT# requires a string variable.");
                    return;
                }
                std::string varName = advance().lexeme;
                emit(OpCode::LINE_INPUT_FILE, getSymbolIndex(varName));
            } else if (match(SyntaxTokenType::INPUT)) {
                bool promptProvided = false;
                if (check(SyntaxTokenType::STRING)) {
                    emit(OpCode::PUSH_VAL, advance().value);
                    promptProvided = true;
                    if (match(SyntaxTokenType::SEMICOLON) || match(SyntaxTokenType::COMMA)) {}
                }
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("LINE INPUT requires a string variable.");
                    return;
                }
                std::string varName = advance().lexeme;
                emit(OpCode::LINE_INPUT, getSymbolIndex(varName), promptProvided ? 1 : 0);
            } else {
                // graphics LINE
                parseExpression();
                if (!match(SyntaxTokenType::MINUS)) reportCompileError("LINE requires (x1,y1)-(x2,y2).");
                parseExpression();
                int argc = 2;
                if (match(SyntaxTokenType::COMMA)) {
                    parseExpression();
                    argc = 3;
                    if (match(SyntaxTokenType::COMMA)) {
                        parseExpression();
                        argc = 4;
                    }
                }
                emit(OpCode::CMD_LINE, 0.0, argc);
            }
        }
        else if (match(SyntaxTokenType::CLS)) {
            emit(OpCode::CMD_CLS);
        }
        else if (match(SyntaxTokenType::SLEEP)) {
            if (check(SyntaxTokenType::NEWLINE) || check(SyntaxTokenType::COLON) || check(SyntaxTokenType::ELSE) || check(SyntaxTokenType::END_OF_FILE)) {
                emit(OpCode::PUSH_VAL, 1.0);
            } else {
                parseExpression();
            }
            emit(OpCode::CMD_SLEEP);
        }
        else if (match(SyntaxTokenType::SWAP)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("SWAP requires two variable names separated by a comma.");
                return;
            }
            std::string v1 = advance().lexeme;
            if (!match(SyntaxTokenType::COMMA) || !check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("SWAP requires two variable names separated by a comma.");
                return;
            }
            std::string v2 = advance().lexeme;
            emit(OpCode::SWAP_VARS, getSymbolIndex(v1), getSymbolIndex(v2));
        }
        else if (match(SyntaxTokenType::RANDOMIZE)) {
            if (check(SyntaxTokenType::NEWLINE) || check(SyntaxTokenType::COLON) || check(SyntaxTokenType::ELSE) || check(SyntaxTokenType::END_OF_FILE)) {
                emit(OpCode::PUSH_VAL, 0.0);
            } else {
                parseExpression();
            }
            emit(OpCode::RANDOMIZE_RND);
        }
        else if (match(SyntaxTokenType::DICT_SET)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("DICT_SET requires a string variable name.");
                return;
            }
            std::string varName = advance().lexeme;
            int varIdx = getSymbolIndex(varName);
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("DICT_SET requires comma after variable name.");
                return;
            }
            emit(OpCode::LOAD_VAR, varIdx);
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("DICT_SET requires key and value separated by comma.");
                return;
            }
            parseExpression();
            emit(OpCode::FN_DICT_SET);
            emit(OpCode::STORE_VAR, varIdx);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && (peek().lexeme == "ZIP_PACK" || peek().lexeme == "ZIP_PACK$") && 
                 (current + 1 < tokens.size() && tokens[current + 1].type != SyntaxTokenType::EQUAL && tokens[current + 1].type != SyntaxTokenType::LEFT_PAREN)) {
            advance();
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("ZIP_PACK requires archive and source path separated by comma.");
                return;
            }
            parseExpression();
            emit(OpCode::CMD_ZIP_PACK);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && (peek().lexeme == "ZIP_UNPACK" || peek().lexeme == "ZIP_UNPACK$") && 
                 (current + 1 < tokens.size() && tokens[current + 1].type != SyntaxTokenType::EQUAL && tokens[current + 1].type != SyntaxTokenType::LEFT_PAREN)) {
            advance();
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("ZIP_UNPACK requires archive and destination directory separated by comma.");
                return;
            }
            parseExpression();
            emit(OpCode::CMD_ZIP_UNPACK);
        }
        else if (match(SyntaxTokenType::WHILE)) {
            size_t condIp = code.size();
            parseExpression();
            size_t jumpIfFalseIp = code.size();
            emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
            whileStack.push_back({condIp, jumpIfFalseIp});
        }
        else if (match(SyntaxTokenType::WEND)) {
            if (whileStack.empty()) {
                reportCompileError("WEND without matching WHILE.");
                return;
            }
            auto loop = whileStack.back();
            whileStack.pop_back();
            emit(OpCode::JUMP, 0.0, static_cast<int>(loop.conditionIp));
            code[loop.jumpIfFalseIp].targetIp = static_cast<int>(code.size());
            for (size_t ej : loop.exitJumps) {
                code[ej].targetIp = static_cast<int>(code.size());
            }
        }
        else if (match(SyntaxTokenType::EXIT)) {
            if (match(SyntaxTokenType::FOR)) {
                if (forStack.empty()) {
                    reportCompileError("EXIT FOR outside of matching FOR loop.");
                    return;
                }
                forStack.back().exitJumps.push_back(code.size());
                emit(OpCode::EXIT_FOR, 0.0, -1);
            } else if (match(SyntaxTokenType::DO)) {
                if (doStack.empty()) {
                    reportCompileError("EXIT DO outside of matching DO loop.");
                    return;
                }
                size_t j = code.size();
                emit(OpCode::JUMP, 0.0, -1);
                doStack.back().exitJumps.push_back(j);
            } else if (match(SyntaxTokenType::WHILE)) {
                if (whileStack.empty()) {
                    reportCompileError("EXIT WHILE outside of matching WHILE loop.");
                    return;
                }
                size_t j = code.size();
                emit(OpCode::JUMP, 0.0, -1);
                whileStack.back().exitJumps.push_back(j);
            } else if (match(SyntaxTokenType::SUB)) {
                emit(OpCode::RETURN);
            } else if (match(SyntaxTokenType::FUNCTION)) {
                emit(OpCode::RETURN);
            } else {
                reportCompileError("Expected FOR, DO, WHILE, SUB, or FUNCTION after EXIT.");
                return;
            }
        }
        else if (match(SyntaxTokenType::LOCATE)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("LOCATE requires row and column separated by comma.");
            parseExpression();
            emit(OpCode::CMD_LOCATE);
        }
        else if (match(SyntaxTokenType::COLOR)) {
            parseExpression();
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
            } else {
                emit(OpCode::PUSH_VAL, -1.0);
            }
            emit(OpCode::CMD_COLOR);
        }
        else if (match(SyntaxTokenType::SCREEN)) {
            parseExpression();
            emit(OpCode::CMD_SCREEN);
        }
        else if (match(SyntaxTokenType::PSET)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("PSET requires x,y coordinates.");
            parseExpression();
            int argc = 2;
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
                argc = 3;
            }
            emit(OpCode::CMD_PSET, 0.0, argc);
        }
        else if (match(SyntaxTokenType::LINE)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("LINE requires x1,y1,x2,y2.");
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("LINE requires x1,y1,x2,y2.");
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("LINE requires x1,y1,x2,y2.");
            parseExpression();
            int argc = 4;
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
                argc = 5;
            }
            emit(OpCode::CMD_LINE, 0.0, argc);
        }
        else if (match(SyntaxTokenType::PLAY)) {
            parseExpression();
            emit(OpCode::CMD_PLAY);
        }
        else if (match(SyntaxTokenType::SOUND)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) reportCompileError("SOUND requires frequency and duration.");
            parseExpression();
            emit(OpCode::CMD_SOUND);
        }
        else if (match(SyntaxTokenType::FIELD)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("FIELD requires channel, length AS var ...");
                return;
            }

            std::vector<int> targets;
            int fieldCount = 0;
            while (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::ELSE) && !check(SyntaxTokenType::END_OF_FILE)) {
                parseExpression();
                if (!match(SyntaxTokenType::KW_AS) && !matchIdentifierLexeme("AS")) {
                    reportCompileError("FIELD entry must be '<length> AS <string-variable>'.");
                    return;
                }
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("FIELD requires variable name after AS.");
                    return;
                }
                std::string varName = advance().lexeme;
                targets.push_back(getSymbolIndex(varName));
                fieldCount++;
                if (!match(SyntaxTokenType::COMMA)) break;
            }

            emit(OpCode::FILE_RANDOM_FIELD, 0.0, fieldCount);
            code.back().targets = std::move(targets);
        }
        else if (match(SyntaxTokenType::GET)) {
            parseExpression();
            bool hasRecord = false;
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
                hasRecord = true;
            }
            emit(OpCode::FILE_RANDOM_GET, hasRecord ? 1.0 : 0.0);
        }
        else if (match(SyntaxTokenType::PUT)) {
            parseExpression();
            bool hasRecord = false;
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
                hasRecord = true;
            }
            emit(OpCode::FILE_RANDOM_PUT, hasRecord ? 1.0 : 0.0);
        }
        else if (match(SyntaxTokenType::PRINT)) {
            // PRINT USING "fmt"; expr [, expr ...]
            if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "USING") {
                advance(); // USING
                if (!check(SyntaxTokenType::STRING)) {
                    reportCompileError("PRINT USING requires a format string.");
                    return;
                }
                parseExpression(); // the format string
                int argCount = 0;
                if (match(SyntaxTokenType::SEMICOLON) || match(SyntaxTokenType::COMMA)) {
                    do {
                        parseExpression();
                        argCount++;
                    } while (match(SyntaxTokenType::COMMA) || match(SyntaxTokenType::SEMICOLON));
                }
                emit(OpCode::PRINT_USING, static_cast<double>(argCount));
                emit(OpCode::PRINT_NEWLINE);
                return;
            }
            bool trailingSeparator = false;

            auto parsePrintItem = [&]() {
                if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "TAB" && peek(1).type == SyntaxTokenType::LEFT_PAREN) {
                    advance(); // TAB
                    match(SyntaxTokenType::LEFT_PAREN);
                    parseExpression();
                    match(SyntaxTokenType::RIGHT_PAREN);
                    emit(OpCode::PRINT_TAB_STOP);
                    return true;
                }

                parseExpression();
                emit(OpCode::PRINT_VAL);
                return true;
            };

            while (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::ELSE) && !check(SyntaxTokenType::END_OF_FILE)) {
                if (match(SyntaxTokenType::COMMA)) {
                    emit(OpCode::PRINT_TAB);
                    trailingSeparator = true;
                } else if (match(SyntaxTokenType::SEMICOLON)) {
                    trailingSeparator = true;
                } else {
                    parsePrintItem();
                    trailingSeparator = false;
                }
            }
            if (!trailingSeparator) emit(OpCode::PRINT_NEWLINE);
        } 
        else if (match(SyntaxTokenType::KW_TYPE)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("TYPE requires an identifier for the type name.");
                return;
            }
            std::string typeName = advance().lexeme;
            std::string upperTypeName = typeName;
            std::transform(upperTypeName.begin(), upperTypeName.end(), upperTypeName.begin(), ::toupper);

            emit(OpCode::DEF_TYPE, upperTypeName, getSymbolIndex(upperTypeName));

            while (!isAtEnd()) {
                while (match(SyntaxTokenType::NEWLINE) || match(SyntaxTokenType::COLON));
                if (isAtEnd()) break;
                if (check(SyntaxTokenType::NUMBER)) {
                    double rawLine = asDouble(advance().value);
                    int lineNum = checkedIntValue(rawLine, "Line number", 0, std::numeric_limits<int>::max(), -1);
                    if (lineNum >= 0) lineNumberToIpMap[lineNum] = code.size();
                }
                while (match(SyntaxTokenType::NEWLINE) || match(SyntaxTokenType::COLON));
                if (isAtEnd()) break;
                if (match(SyntaxTokenType::END)) {
                    if (!match(SyntaxTokenType::KW_TYPE)) {
                        reportCompileError("Expected END TYPE to close TYPE " + typeName);
                        return;
                    }
                    break;
                }
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("Expected field name or END TYPE in TYPE " + typeName);
                    return;
                }
                std::string fieldName = advance().lexeme;
                std::string upperFieldName = fieldName;
                std::transform(upperFieldName.begin(), upperFieldName.end(), upperFieldName.begin(), ::toupper);

                std::string fieldType = "DOUBLE";
                if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                    if (check(SyntaxTokenType::IDENTIFIER)) {
                        fieldType = advance().lexeme;
                        std::transform(fieldType.begin(), fieldType.end(), fieldType.begin(), ::toupper);
                        if (match(SyntaxTokenType::STAR)) {
                            if (check(SyntaxTokenType::NUMBER)) advance();
                        }
                    }
                }

                Value defaultVal = 0.0;
                if (fieldType == "STRING" || fieldType == "STR") defaultVal = std::string("");
                else if (fieldType == "INTEGER" || fieldType == "INT" || fieldType == "LONG" || fieldType == "INT64") defaultVal = static_cast<int64_t>(0);
                else if (fieldType == "BOOLEAN" || fieldType == "BOOL") defaultVal = false;
                else if (fieldType == "BYTEBUFFER" || fieldType == "BINARY") defaultVal = ByteBuffer{};

                userTypes[upperTypeName].fields.push_back({upperFieldName, defaultVal});
                emit(OpCode::DEF_TYPE_FIELD, defaultVal, getSymbolIndex(upperFieldName));
            }
            emit(OpCode::END_DEF_TYPE, upperTypeName);
        }
        else if (match(SyntaxTokenType::DIM)) {
            do {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("DIM requires variable or array identifier.");
                    return;
                }
                std::string name = advance().lexeme;
                int dims = 0;
                bool isArray = parseArraySubscripts(dims);

                std::string typeName = "";
                if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                    if (check(SyntaxTokenType::IDENTIFIER)) {
                        typeName = advance().lexeme;
                        std::transform(typeName.begin(), typeName.end(), typeName.begin(), ::toupper);
                        if (match(SyntaxTokenType::STAR)) {
                            if (check(SyntaxTokenType::NUMBER)) advance();
                        }
                    } else {
                        reportCompileError("Expected type name after AS in DIM.");
                        return;
                    }
                }

                if (isArray) {
                    emit(OpCode::DIM_ARRAY, getSymbolIndex(name), dims);
                    if (!typeName.empty() && userTypes.count(typeName)) {
                        emit(OpCode::INIT_UDT_ARRAY, static_cast<double>(getSymbolIndex(name)), getSymbolIndex(typeName));
                    }
                } else {
                    if (!typeName.empty()) {
                        if (userTypes.count(typeName)) {
                            emit(OpCode::INIT_UDT, static_cast<double>(getSymbolIndex(name)), getSymbolIndex(typeName));
                        } else if (typeName == "INTEGER" || typeName == "INT" || typeName == "LONG" || typeName == "INT64") {
                            emit(OpCode::PUSH_VAL, static_cast<int64_t>(0));
                            emit(OpCode::STORE_VAR, getSymbolIndex(name));
                        } else if (typeName == "SINGLE" || typeName == "DOUBLE" || typeName == "FLOAT" || typeName == "NUMBER") {
                            emit(OpCode::PUSH_VAL, 0.0);
                            emit(OpCode::STORE_VAR, getSymbolIndex(name));
                        } else if (typeName == "STRING" || typeName == "STR") {
                            emit(OpCode::PUSH_VAL, std::string(""));
                            emit(OpCode::STORE_VAR, getSymbolIndex(name));
                        } else if (typeName == "BOOLEAN" || typeName == "BOOL") {
                            emit(OpCode::PUSH_VAL, false);
                            emit(OpCode::STORE_VAR, getSymbolIndex(name));
                        } else if (typeName == "BYTEBUFFER" || typeName == "BINARY") {
                            emit(OpCode::PUSH_VAL, ByteBuffer{});
                            emit(OpCode::STORE_VAR, getSymbolIndex(name));
                        }
                    }
                }
            } while (match(SyntaxTokenType::COMMA));
        }
        else if (match(SyntaxTokenType::DATA)) {
            while (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::ELSE) && !check(SyntaxTokenType::END_OF_FILE)) {
                if (match(SyntaxTokenType::NUMBER) || match(SyntaxTokenType::STRING)) {
                    dataValues.push_back(tokens[current - 1].value);
                } else if (check(SyntaxTokenType::IDENTIFIER)) {
                    dataValues.push_back(advance().rawLexeme);
                }
                match(SyntaxTokenType::COMMA);
            }
        }
        else if (match(SyntaxTokenType::READ)) {
            do {
                if (check(SyntaxTokenType::IDENTIFIER)) {
                    emit(OpCode::READ_VAR, getSymbolIndex(advance().lexeme));
                }
            } while (match(SyntaxTokenType::COMMA));
        }
        else if (match(SyntaxTokenType::RESTORE)) {
            emit(OpCode::RESTORE_DATA);
        }
        else if (match(SyntaxTokenType::POKE)) {
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("POKE requires address and value separated by a comma.");
            }
            parseExpression();
            emit(OpCode::POKE_MEM);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "ERROR") {
            advance(); // ERROR
            parseExpression();
            emit(OpCode::RAISE_ERROR);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek(1).type == SyntaxTokenType::COLON) {
            std::string labelName = advance().lexeme;
            advance(); // consume ':'
            labelToIpMap[labelName] = code.size();
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "KILL") {
            advance();
            parseExpression();
            emit(OpCode::CMD_KILL);
        }
        else if (match(SyntaxTokenType::SUB)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("SUB requires a procedure name.");
                return;
            }
            std::string subName = advance().lexeme;
            std::vector<std::string> params;
            if (match(SyntaxTokenType::LEFT_PAREN)) {
                if (!check(SyntaxTokenType::RIGHT_PAREN)) {
                    do {
                        if (check(SyntaxTokenType::IDENTIFIER)) {
                            std::string pName = advance().lexeme;
                            if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                                if (check(SyntaxTokenType::IDENTIFIER)) advance();
                            }
                            params.push_back(pName);
                        } else reportCompileError("Expected parameter name in SUB " + subName);
                    } while (match(SyntaxTokenType::COMMA));
                }
                match(SyntaxTokenType::RIGHT_PAREN);
            }
            size_t jumpOverIp = code.size();
            emit(OpCode::JUMP, 0.0, -1);
            labelToIpMap[subName] = code.size();
            userSubroutines[subName] = {subName, params, false};

            size_t enterProcIp = code.size();
            emit(OpCode::ENTER_PROC);

            insideProcedure = true;
            currentProcedureLocals.clear();
            for (const auto& p : params) currentProcedureLocals.insert(p);

            for (int i = static_cast<int>(params.size()) - 1; i >= 0; --i) {
                emit(OpCode::STORE_VAR, getSymbolIndex(params[i]));
            }
            while (!isAtEnd()) {
                while (match(SyntaxTokenType::NEWLINE) || match(SyntaxTokenType::COLON));
                if (isAtEnd()) break;
                if (check(SyntaxTokenType::NUMBER)) {
                    if (peek(1).type == SyntaxTokenType::END && peek(2).type == SyntaxTokenType::SUB) {
                        advance(); advance(); advance();
                        break;
                    }
                }
                if (check(SyntaxTokenType::END) && peek(1).type == SyntaxTokenType::SUB) {
                    advance(); advance();
                    break;
                }
                parseStatement();
            }
            emit(OpCode::RETURN);
            insideProcedure = false;
            for (const auto& l : currentProcedureLocals) {
                code[enterProcIp].targets.push_back(getSymbolIndex(l));
            }
            code[jumpOverIp].targetIp = static_cast<int>(code.size());
        }
        else if (match(SyntaxTokenType::FUNCTION)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("FUNCTION requires a function name.");
                return;
            }
            std::string funcName = advance().lexeme;
            std::vector<std::string> params;
            if (match(SyntaxTokenType::LEFT_PAREN)) {
                if (!check(SyntaxTokenType::RIGHT_PAREN)) {
                    do {
                        if (check(SyntaxTokenType::IDENTIFIER)) {
                            std::string pName = advance().lexeme;
                            if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                                if (check(SyntaxTokenType::IDENTIFIER)) advance();
                            }
                            params.push_back(pName);
                        } else reportCompileError("Expected parameter name in FUNCTION " + funcName);
                    } while (match(SyntaxTokenType::COMMA));
                }
                match(SyntaxTokenType::RIGHT_PAREN);
            }
            if (match(SyntaxTokenType::KW_AS) || matchIdentifierLexeme("AS")) {
                if (check(SyntaxTokenType::IDENTIFIER)) advance();
            }
            size_t jumpOverIp = code.size();
            emit(OpCode::JUMP, 0.0, -1);
            labelToIpMap[funcName] = code.size();
            userSubroutines[funcName] = {funcName, params, true};

            size_t enterProcIp = code.size();
            emit(OpCode::ENTER_PROC);

            insideProcedure = true;
            currentProcedureLocals.clear();
            currentProcedureLocals.insert(funcName);
            for (const auto& p : params) currentProcedureLocals.insert(p);

            for (int i = static_cast<int>(params.size()) - 1; i >= 0; --i) {
                emit(OpCode::STORE_VAR, getSymbolIndex(params[i]));
            }
            while (!isAtEnd()) {
                while (match(SyntaxTokenType::NEWLINE) || match(SyntaxTokenType::COLON));
                if (isAtEnd()) break;
                if (check(SyntaxTokenType::NUMBER)) {
                    if (peek(1).type == SyntaxTokenType::END && peek(2).type == SyntaxTokenType::FUNCTION) {
                        advance(); advance(); advance();
                        break;
                    }
                }
                if (check(SyntaxTokenType::END) && peek(1).type == SyntaxTokenType::FUNCTION) {
                    advance(); advance();
                    break;
                }
                parseStatement();
            }
            emit(OpCode::LOAD_VAR, getSymbolIndex(funcName));
            emit(OpCode::RETURN);
            insideProcedure = false;
            for (const auto& l : currentProcedureLocals) {
                code[enterProcIp].targets.push_back(getSymbolIndex(l));
            }
            code[jumpOverIp].targetIp = static_cast<int>(code.size());
        }
        else if (match(SyntaxTokenType::CALL)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("CALL requires a procedure name.");
                return;
            }
            std::string target = advance().lexeme;
            int argc = 0;
            if (match(SyntaxTokenType::LEFT_PAREN)) {
                if (!check(SyntaxTokenType::RIGHT_PAREN)) {
                    do {
                        parseExpression();
                        argc++;
                    } while (match(SyntaxTokenType::COMMA));
                }
                match(SyntaxTokenType::RIGHT_PAREN);
            }
            pendingLabelCalls.push_back({code.size(), target});
            emit(OpCode::CALL, 0.0, -1);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && userSubroutines.count(peek().lexeme) && !userSubroutines[peek().lexeme].isFunction) {
            std::string subName = advance().lexeme;
            int argc = 0;
            if (!check(SyntaxTokenType::NEWLINE) && !check(SyntaxTokenType::COLON) && !check(SyntaxTokenType::END_OF_FILE)) {
                do {
                    parseExpression();
                    argc++;
                } while (match(SyntaxTokenType::COMMA));
            }
            pendingLabelCalls.push_back({code.size(), subName});
            emit(OpCode::CALL, 0.0, -1);
        }
        else if (match(SyntaxTokenType::KW_CONST)) {
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("CONST requires an identifier.");
                return;
            }
            std::string cname = advance().lexeme;
            if (!match(SyntaxTokenType::EQUAL)) {
                reportCompileError("Expected '=' in CONST declaration.");
                return;
            }
            parseExpression();
            int varIdx = getSymbolIndex(cname);
            emit(OpCode::STORE_VAR, static_cast<double>(varIdx));
            constVariables.insert(cname);
        }
        else if (match(SyntaxTokenType::REDIM)) {
            bool preserve = match(SyntaxTokenType::PRESERVE);
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("REDIM requires an array name.");
                return;
            }
            std::string arrName = advance().lexeme;
            int varIdx = getSymbolIndex(arrName);
            if (!match(SyntaxTokenType::LEFT_PAREN)) {
                reportCompileError("Expected '(' after array name in REDIM.");
                return;
            }
            int dims = 0;
            do {
                parseExpression();
                dims++;
            } while (match(SyntaxTokenType::COMMA));
            if (!match(SyntaxTokenType::RIGHT_PAREN)) {
                reportCompileError("Expected ')' in REDIM.");
                return;
            }
            Instruction inst;
            inst.op = OpCode::REDIM_ARRAY;
            inst.operand = static_cast<double>(varIdx);
            inst.targetIp = dims;
            inst.targets.push_back(preserve ? 1 : 0);
            code.push_back(inst);
        }
        else if (match(SyntaxTokenType::SELECT)) {
            if (!match(SyntaxTokenType::CASE)) {
                reportCompileError("Expected CASE after SELECT.");
                return;
            }
            parseExpression();
            std::string selTemp = "__SELECT_TEMP_" + std::to_string(selectStack.size());
            int tempIdx = getSymbolIndex(selTemp);
            emit(OpCode::STORE_VAR, static_cast<double>(tempIdx));
            selectStack.push_back({tempIdx, {}, 0, false});
        }
        else if (match(SyntaxTokenType::CASE)) {
            if (selectStack.empty()) {
                reportCompileError("CASE without SELECT CASE.");
                return;
            }
            if (selectStack.back().hasCase) {
                selectStack.back().endSelectJumps.push_back(code.size());
                emit(OpCode::JUMP, 0.0, -1);
                if (selectStack.back().prevCaseJumpIp != 0) {
                    code[selectStack.back().prevCaseJumpIp].targetIp = static_cast<int>(code.size());
                }
            }
            selectStack.back().hasCase = true;
            if (match(SyntaxTokenType::ELSE)) {
                selectStack.back().prevCaseJumpIp = 0;
            } else {
                int tempIdx = selectStack.back().testVarIdx;
                int exprCount = 0;
                do {
                    if (checkIdentifierLexeme("IS")) {
                        advance();
                        OpCode cmpOp = OpCode::CMP_EQ;
                        if (match(SyntaxTokenType::LESS_EQUAL)) cmpOp = OpCode::CMP_LE;
                        else if (match(SyntaxTokenType::GREATER_EQUAL)) cmpOp = OpCode::CMP_GE;
                        else if (match(SyntaxTokenType::NOT_EQUAL)) cmpOp = OpCode::CMP_NE;
                        else if (match(SyntaxTokenType::LESS)) cmpOp = OpCode::CMP_LT;
                        else if (match(SyntaxTokenType::GREATER)) cmpOp = OpCode::CMP_GT;
                        else if (match(SyntaxTokenType::EQUAL)) cmpOp = OpCode::CMP_EQ;
                        emit(OpCode::LOAD_VAR, static_cast<double>(tempIdx));
                        parseExpression();
                        emit(cmpOp);
                    } else {
                        emit(OpCode::LOAD_VAR, static_cast<double>(tempIdx));
                        parseExpression();
                        if (match(SyntaxTokenType::TO)) {
                            emit(OpCode::CMP_GE);
                            emit(OpCode::LOAD_VAR, static_cast<double>(tempIdx));
                            parseExpression();
                            emit(OpCode::CMP_LE);
                            emit(OpCode::LOGICAL_AND);
                        } else {
                            emit(OpCode::CMP_EQ);
                        }
                    }
                    if (exprCount > 0) {
                        emit(OpCode::LOGICAL_OR);
                    }
                    exprCount++;
                } while (match(SyntaxTokenType::COMMA));
                selectStack.back().prevCaseJumpIp = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);
            }
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "MID$" && peek(1).type == SyntaxTokenType::LEFT_PAREN) {
            advance();
            advance();
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError("MID$ requires (var$, start [, len])");
                return;
            }
            std::string varName = advance().lexeme;
            int varIdx = getSymbolIndex(varName);
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("Expected ',' after variable in MID$");
                return;
            }
            parseExpression();
            bool hasLen = false;
            if (match(SyntaxTokenType::COMMA)) {
                parseExpression();
                hasLen = true;
            }
            if (!match(SyntaxTokenType::RIGHT_PAREN) || !match(SyntaxTokenType::EQUAL)) {
                reportCompileError("Expected ')=replacement' in MID$ statement");
                return;
            }
            parseExpression();
            emit(OpCode::CMD_MID_ASSIGN, hasLen ? 1.0 : 0.0, varIdx);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && (peek().lexeme == "SHELL" || peek().lexeme == "EXEC") && peek(1).type != SyntaxTokenType::EQUAL) {
            advance();
            if (match(SyntaxTokenType::LEFT_PAREN)) {
                parseExpression();
                match(SyntaxTokenType::RIGHT_PAREN);
            } else {
                parseExpression();
            }
            emit(OpCode::CMD_SHELL);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "SETENV") {
            advance();
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("SETENV requires name$, val$");
                return;
            }
            parseExpression();
            emit(OpCode::CMD_SETENV);
        }
        else if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "PUT_BYTES") {
            advance();
            parseExpression();
            if (!match(SyntaxTokenType::COMMA)) {
                reportCompileError("PUT_BYTES requires channel, buffer");
                return;
            }
            parseExpression();
            emit(OpCode::CMD_PUT_BYTES);
        }
        else if (match(SyntaxTokenType::LET) || check(SyntaxTokenType::IDENTIFIER)) {
            bool hadLet = false;
            if (check(SyntaxTokenType::LET)) {
                advance();
                hadLet = true;
            }
            if (!check(SyntaxTokenType::IDENTIFIER)) {
                reportCompileError(hadLet ? "LET requires a variable name." : "Expected statement after identifier.");
                return;
            }
            
            std::string varName = advance().lexeme;

            int dims = 0;
            if (parseArraySubscripts(dims)) {
                if (match(SyntaxTokenType::DOT)) {
                    if (!check(SyntaxTokenType::IDENTIFIER)) {
                        reportCompileError("Expected field name after '.' in array assignment.");
                        return;
                    }
                    std::string fieldName = advance().lexeme;
                    std::transform(fieldName.begin(), fieldName.end(), fieldName.begin(), ::toupper);
                    if (!match(SyntaxTokenType::EQUAL)) {
                        reportCompileError("Expected '=' in field assignment.");
                        return;
                    }
                    parseExpression();
                    emit(OpCode::STORE_ARRAY_FIELD, static_cast<double>(getSymbolIndex(varName)), dims, { getSymbolIndex(fieldName) });
                } else if (match(SyntaxTokenType::EQUAL)) {
                    parseExpression();
                    emit(OpCode::STORE_ARRAY, getSymbolIndex(varName), dims);
                } else {
                    reportCompileError("Expected '=' after array element reference for variable '" + varName + "'.");
                }
            } else if (match(SyntaxTokenType::DOT)) {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("Expected field name after '.' in field assignment.");
                    return;
                }
                std::string fieldName = advance().lexeme;
                std::transform(fieldName.begin(), fieldName.end(), fieldName.begin(), ::toupper);
                if (!match(SyntaxTokenType::EQUAL)) {
                    reportCompileError("Expected '=' in field assignment.");
                    return;
                }
                parseExpression();
                emit(OpCode::STORE_FIELD, static_cast<double>(getSymbolIndex(varName)), getSymbolIndex(fieldName));
            } else if (match(SyntaxTokenType::EQUAL)) {
                if (constVariables.count(varName)) {
                    reportCompileError("Cannot assign to CONST '" + varName + "'.");
                    return;
                }
                parseExpression();
                emit(OpCode::STORE_VAR, getSymbolIndex(varName));
            } else {
                reportCompileError("Expected '=', '.', or '(' after variable name '" + varName + "'.");
            }
        } 
        else if (match(SyntaxTokenType::INPUT)) {
            bool promptProvided = false;
            bool promptCommaStyle = false;

            if (check(SyntaxTokenType::STRING)) {
                emit(OpCode::PUSH_VAL, advance().value);
                promptProvided = true;
                if (match(SyntaxTokenType::SEMICOLON)) {
                    promptCommaStyle = false;
                } else if (match(SyntaxTokenType::COMMA)) {
                    promptCommaStyle = true;
                } else {
                    reportCompileError("INPUT prompt must be followed by ';' or ','.");
                    return;
                }
            }

            std::vector<int> targets;
            do {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("INPUT requires one or more variable names.");
                    return;
                }
                targets.push_back(getSymbolIndex(advance().lexeme));
            } while (match(SyntaxTokenType::COMMA));

            if (targets.empty()) {
                reportCompileError("INPUT requires at least one variable.");
                return;
            }

            int mode = promptProvided ? (promptCommaStyle ? 2 : 1) : 0;
            emit(OpCode::INPUT, static_cast<double>(mode), static_cast<int>(targets.size()));
            code.back().targets = std::move(targets);
        } 
        else if (match(SyntaxTokenType::GOTO)) {
            if (check(SyntaxTokenType::NUMBER)) {
                int targetLine = parseLineTarget();
                if (targetLine >= 0) {
                    pendingJumps.push_back({code.size(), targetLine});
                    emit(OpCode::JUMP, 0.0, -1);
                }
            } else if (check(SyntaxTokenType::IDENTIFIER)) {
                std::string targetLabel = advance().lexeme;
                pendingLabelJumps.push_back({code.size(), targetLabel});
                emit(OpCode::JUMP, 0.0, -1);
            }
        }
        else if (match(SyntaxTokenType::GOSUB)) {
            if (check(SyntaxTokenType::NUMBER)) {
                int targetLine = parseLineTarget();
                if (targetLine >= 0) {
                    pendingJumps.push_back({code.size(), targetLine});
                    emit(OpCode::CALL, 0.0, -1);
                }
            } else if (check(SyntaxTokenType::IDENTIFIER)) {
                std::string targetLabel = advance().lexeme;
                pendingLabelCalls.push_back({code.size(), targetLabel});
                emit(OpCode::CALL, 0.0, -1);
            }
        }
        else if (match(SyntaxTokenType::ON)) {
            if (check(SyntaxTokenType::IDENTIFIER) && peek().lexeme == "ERROR") {
                advance(); // ERROR
                if (!match(SyntaxTokenType::GOTO)) {
                    reportCompileError("ON ERROR requires GOTO <line-number>.");
                    return;
                }
                if (!check(SyntaxTokenType::NUMBER)) {
                    reportCompileError("ON ERROR GOTO requires a line number.");
                    return;
                }
                int targetLine = parseLineTarget();
                if (targetLine < 0) return;
                if (targetLine == 0) {
                    emit(OpCode::SET_ON_ERROR, 0.0, -1);
                } else {
                    pendingJumps.push_back({code.size(), targetLine});
                    emit(OpCode::SET_ON_ERROR, 1.0, -1);
                }
                return;
            }

            parseExpression();
            bool isGosub = false;
            if (match(SyntaxTokenType::GOTO)) isGosub = false;
            else if (match(SyntaxTokenType::GOSUB)) isGosub = true;

            std::vector<int> targetLines;
            do {
                if (check(SyntaxTokenType::NUMBER)) {
                    int tl = parseLineTarget();
                    if (tl >= 0) targetLines.push_back(tl);
                }
            } while (match(SyntaxTokenType::COMMA));

            size_t instIdx = code.size();
            emit(isGosub ? OpCode::ON_GOSUB : OpCode::ON_GOTO, static_cast<double>(targetLines.size()));
            code.back().targets.resize(targetLines.size(), -1);

            for (size_t i = 0; i < targetLines.size(); ++i) {
                pendingOnJumps.push_back({instIdx, i, targetLines[i]});
            }
        }
        else if (match(SyntaxTokenType::RESUME)) {
            if (match(SyntaxTokenType::NEXT)) {
                emit(OpCode::RESUME_ERROR, 1.0, -1);
            } else if (check(SyntaxTokenType::NUMBER)) {
                int targetLine = parseLineTarget();
                if (targetLine >= 0) {
                    pendingJumps.push_back({code.size(), targetLine});
                    emit(OpCode::RESUME_ERROR, 2.0, -1);
                }
            } else {
                emit(OpCode::RESUME_ERROR, 0.0, -1);
            }
        }
        else if (match(SyntaxTokenType::RETURN)) emit(OpCode::RETURN);
        else if (match(SyntaxTokenType::FOR)) {
            if (match(SyntaxTokenType::KW_EACH) || matchIdentifierLexeme("EACH")) {
                if (!check(SyntaxTokenType::IDENTIFIER)) {
                    reportCompileError("FOR EACH requires a variable name.");
                    return;
                }
                std::string varName = advance().lexeme;
                if (!match(SyntaxTokenType::KW_IN) && !matchIdentifierLexeme("IN")) {
                    reportCompileError("Expected IN after variable name in FOR EACH.");
                    return;
                }
                parseExpression(); // collection expression

                size_t forInitIp = code.size();
                emit(OpCode::FOR_EACH_INIT, getSymbolIndex(varName), -1);
                size_t loopStartIp = code.size();

                CompileTimeForLoop loop;
                loop.varName = varName;
                loop.loopStartIp = loopStartIp;
                loop.forInitIp = forInitIp;
                loop.isForEach = true;
                forStack.push_back(loop);
            } else if (check(SyntaxTokenType::IDENTIFIER)) {
                std::string varName = advance().lexeme;
                if (match(SyntaxTokenType::EQUAL)) {
                    parseExpression();
                    emit(OpCode::STORE_VAR, getSymbolIndex(varName));

                    if (match(SyntaxTokenType::TO)) {
                        parseExpression();
                        if (match(SyntaxTokenType::STEP)) {
                            parseExpression();
                        } else {
                            emit(OpCode::PUSH_VAL, 1.0);
                        }

                        size_t forInitIp = code.size();
                        emit(OpCode::FOR_INIT, getSymbolIndex(varName), -1);
                        size_t loopStartIp = code.size();

                        CompileTimeForLoop loop;
                        loop.varName = varName;
                        loop.loopStartIp = loopStartIp;
                        loop.forInitIp = forInitIp;
                        loop.isForEach = false;
                        forStack.push_back(loop);
                    }
                }
            }
        }
        else if (match(SyntaxTokenType::NEXT)) {
            std::string varName = "";
            if (check(SyntaxTokenType::IDENTIFIER)) varName = advance().lexeme;

            if (forStack.empty()) {
                reportCompileError("NEXT without matching FOR.");
            } else if (varName.empty()) {
                auto loop = forStack.back();
                forStack.pop_back();

                if (loop.isForEach) {
                    emit(OpCode::FOR_EACH_NEXT, getSymbolIndex(loop.varName), static_cast<int>(loop.loopStartIp));
                } else {
                    emit(OpCode::FOR_NEXT, getSymbolIndex(loop.varName), static_cast<int>(loop.loopStartIp));
                }
                code[loop.forInitIp].targetIp = static_cast<int>(code.size());
                for (size_t exitIp : loop.exitJumps) {
                    code[exitIp].targetIp = static_cast<int>(code.size());
                }
            } else {
                const auto& loop = forStack.back();
                if (loop.varName != varName) {
                    reportCompileError("NEXT " + varName + " mismatches innermost FOR " + loop.varName + ".");
                } else {
                    CompileTimeForLoop matchedLoop = loop;
                    forStack.pop_back();

                    if (matchedLoop.isForEach) {
                        emit(OpCode::FOR_EACH_NEXT, getSymbolIndex(varName), static_cast<int>(matchedLoop.loopStartIp));
                    } else {
                        emit(OpCode::FOR_NEXT, getSymbolIndex(varName), static_cast<int>(matchedLoop.loopStartIp));
                    }
                    code[matchedLoop.forInitIp].targetIp = static_cast<int>(code.size());
                    for (size_t exitIp : matchedLoop.exitJumps) {
                        code[exitIp].targetIp = static_cast<int>(code.size());
                    }
                }
            }
        }
        else if (match(SyntaxTokenType::IF)) {
            auto parseInlineBranch = [&](bool stopAtElse) {
                parseStatement();
                while (match(SyntaxTokenType::COLON)) {
                    if (check(SyntaxTokenType::NEWLINE) || check(SyntaxTokenType::END_OF_FILE) || (stopAtElse && check(SyntaxTokenType::ELSE))) break;
                    parseStatement();
                }
            };

            parseExpression();
            if (match(SyntaxTokenType::THEN)) {
                size_t jumpIfFalseIp = code.size();
                emit(OpCode::JUMP_IF_FALSE, 0.0, -1);

                bool thenIsLineNumber = false;
                if (check(SyntaxTokenType::NUMBER)) {
                    int thenTargetLine = parseLineTarget();
                    if (thenTargetLine >= 0) {
                        thenIsLineNumber = true;
                        pendingJumps.push_back({code.size(), thenTargetLine});
                        emit(OpCode::JUMP, 0.0, -1);
                    }
                } else {
                    parseInlineBranch(true);
                }

                if (match(SyntaxTokenType::ELSE)) {
                    if (thenIsLineNumber) {
                        code[jumpIfFalseIp].targetIp = static_cast<int>(code.size());

                        if (check(SyntaxTokenType::NUMBER)) {
                            int elseTargetLine = parseLineTarget();
                            if (elseTargetLine >= 0) {
                                pendingJumps.push_back({code.size(), elseTargetLine});
                                emit(OpCode::JUMP, 0.0, -1);
                            }
                        } else {
                            parseInlineBranch(false);
                        }
                    } else {
                        size_t jumpOverElseIp = code.size();
                        emit(OpCode::JUMP, 0.0, -1);

                        code[jumpIfFalseIp].targetIp = static_cast<int>(code.size());
                        if (check(SyntaxTokenType::NUMBER)) {
                            int elseTargetLine = parseLineTarget();
                            if (elseTargetLine >= 0) {
                                pendingJumps.push_back({code.size(), elseTargetLine});
                                emit(OpCode::JUMP, 0.0, -1);
                            }
                        } else {
                            parseInlineBranch(false);
                        }

                        code[jumpOverElseIp].targetIp = static_cast<int>(code.size());
                    }
                } else {
                    code[jumpIfFalseIp].targetIp = static_cast<int>(code.size());
                }
            }
        }
        else if (match(SyntaxTokenType::ELSE)) {
            // Ignore stray ELSE tokens so the parser always advances.
        }
        else if (match(SyntaxTokenType::END)) {
            if (match(SyntaxTokenType::SUB) || match(SyntaxTokenType::FUNCTION)) {
                // Ignore stray END SUB or END FUNCTION
            } else if (match(SyntaxTokenType::SELECT)) {
                if (selectStack.empty()) {
                    reportCompileError("END SELECT without SELECT CASE.");
                    return;
                }
                if (selectStack.back().prevCaseJumpIp != 0) {
                    code[selectStack.back().prevCaseJumpIp].targetIp = static_cast<int>(code.size());
                }
                for (size_t ej : selectStack.back().endSelectJumps) {
                    code[ej].targetIp = static_cast<int>(code.size());
                }
                selectStack.pop_back();
            } else {
                emit(OpCode::HALT);
            }
        }
        else {
            reportCompileError("Unexpected token '" + peek().lexeme + "'.");
            advance();
        }
    }

public:
    Compiler(std::vector<Token> tok, std::string rawSource = "") : tokens(std::move(tok)) {
        std::stringstream ss(rawSource);
        std::string l;
        while (std::getline(ss, l)) sourceLines.push_back(l);
    }

    std::tuple<std::vector<Instruction>, std::vector<Value>, std::vector<std::string>> compile() {
        for (size_t i = 0; i < tokens.size(); ++i) {
            if (tokens[i].type == SyntaxTokenType::SUB && i + 1 < tokens.size() && tokens[i+1].type == SyntaxTokenType::IDENTIFIER) {
                userSubroutines[tokens[i+1].lexeme] = {tokens[i+1].lexeme, {}, false};
            } else if (tokens[i].type == SyntaxTokenType::FUNCTION && i + 1 < tokens.size() && tokens[i+1].type == SyntaxTokenType::IDENTIFIER) {
                userSubroutines[tokens[i+1].lexeme] = {tokens[i+1].lexeme, {}, true};
            } else if (tokens[i].type == SyntaxTokenType::KW_TYPE && i + 1 < tokens.size() && tokens[i+1].type == SyntaxTokenType::IDENTIFIER) {
                std::string tName = tokens[i+1].lexeme;
                std::transform(tName.begin(), tName.end(), tName.begin(), ::toupper);
                userTypes[tName] = {tName, {}};
            }
        }
        while (!isAtEnd()) {
            while (match(SyntaxTokenType::NEWLINE) || match(SyntaxTokenType::COLON));
            if (isAtEnd()) break;
            parseStatement();
        }
        emit(OpCode::HALT);

        bool compileError = false;
        for (const auto& err : compileErrors) {
            printErrorLine(err);
            compileError = true;
        }

        if (!forStack.empty()) {
            for (const auto& loop : forStack) {
                printErrorLine("Compilation Error: FOR " + loop.varName + " is missing NEXT.");
            }
            compileError = true;
        }

        for (const auto& jump : pendingJumps) {
            size_t instructionIndex = jump.first;
            int targetLine = jump.second;
            if (lineNumberToIpMap.count(targetLine)) {
                code[instructionIndex].targetIp = static_cast<int>(lineNumberToIpMap[targetLine]);
            } else {
                printErrorLine("Compilation Error: Line number " + std::to_string(targetLine) + " not found.");
                compileError = true;
            }
        }

        for (const auto& onJump : pendingOnJumps) {
            if (lineNumberToIpMap.count(onJump.targetLine)) {
                code[onJump.instructionIndex].targets[onJump.tableIndex] = static_cast<int>(lineNumberToIpMap[onJump.targetLine]);
            } else {
                printErrorLine("Compilation Error: Line number " + std::to_string(onJump.targetLine) + " in ON statement not found.");
                compileError = true;
            }
        }

        for (const auto& plj : pendingLabelJumps) {
            if (labelToIpMap.count(plj.second)) {
                code[plj.first].targetIp = static_cast<int>(labelToIpMap[plj.second]);
            } else {
                printErrorLine("Compilation Error: Label '" + plj.second + "' not found.");
                compileError = true;
            }
        }

        for (const auto& plc : pendingLabelCalls) {
            if (labelToIpMap.count(plc.second)) {
                code[plc.first].targetIp = static_cast<int>(labelToIpMap[plc.second]);
            } else {
                printErrorLine("Compilation Error: Label '" + plc.second + "' not found.");
                compileError = true;
            }
        }

        if (compileError) {
            code.clear();
            emit(OpCode::HALT);
        }

        return {code, dataValues, symbolTable};
    }
};

void dumpBytecode(const std::vector<Instruction>& code, const std::vector<Value>& dataValues, const std::vector<std::string>& symbolTable) {
    std::cout << "--- BYTECODE DISASSEMBLY (" << code.size() << " instructions) ---\n";
    for (size_t i = 0; i < code.size(); ++i) {
        const auto& inst = code[i];
        std::cout << (i < 10 ? "00" : (i < 100 ? "0" : "")) << i << " [Line " << inst.line << "]: ";
        
        auto getSym = [&](const Value& val) -> std::string {
            int idx = static_cast<int>(asDouble(val));
            return (idx >= 0 && idx < static_cast<int>(symbolTable.size())) ? symbolTable[idx] : std::to_string(idx);
        };

        switch (inst.op) {
            case OpCode::PUSH_VAL: std::cout << "PUSH_VAL " << valueToString(inst.operand); break;
            case OpCode::LOAD_VAR: std::cout << "LOAD_VAR " << getSym(inst.operand) << " [Offset " << asDouble(inst.operand) << "]"; break;
            case OpCode::STORE_VAR: std::cout << "STORE_VAR " << getSym(inst.operand) << " [Offset " << asDouble(inst.operand) << "]"; break;
            case OpCode::DIM_ARRAY: std::cout << "DIM_ARRAY " << getSym(inst.operand) << " (" << inst.targetIp << "D)"; break;
            case OpCode::LOAD_ARRAY: std::cout << "LOAD_ARRAY " << getSym(inst.operand) << " (" << inst.targetIp << "D)"; break;
            case OpCode::STORE_ARRAY: std::cout << "STORE_ARRAY " << getSym(inst.operand) << " (" << inst.targetIp << "D)"; break;
            case OpCode::SET_OPTION_BASE: std::cout << "SET_OPTION_BASE " << asDouble(inst.operand); break;
            case OpCode::ERASE_ARRAY: std::cout << "ERASE_ARRAY " << getSym(inst.operand); break;
            case OpCode::FILE_OPEN: std::cout << "FILE_OPEN mode=" << inst.targetIp; break;
            case OpCode::FILE_CLOSE: std::cout << "FILE_CLOSE"; break;
            case OpCode::FILE_CLOSE_ALL: std::cout << "FILE_CLOSE_ALL"; break;
            case OpCode::FILE_PRINT: std::cout << "FILE_PRINT items=" << inst.targetIp << " trailingSep=" << asDouble(inst.operand); break;
            case OpCode::FILE_INPUT: std::cout << "FILE_INPUT vars=" << inst.targetIp; break;
            case OpCode::FILE_RANDOM_FIELD: std::cout << "FILE_RANDOM_FIELD fields=" << inst.targetIp; break;
            case OpCode::FILE_RANDOM_GET: std::cout << "FILE_RANDOM_GET hasRecord=" << asDouble(inst.operand); break;
            case OpCode::FILE_RANDOM_PUT: std::cout << "FILE_RANDOM_PUT hasRecord=" << asDouble(inst.operand); break;
            case OpCode::SET_ON_ERROR: std::cout << "SET_ON_ERROR enabled=" << asDouble(inst.operand) << " target=" << inst.targetIp; break;
            case OpCode::RESUME_ERROR: std::cout << "RESUME_ERROR mode=" << asDouble(inst.operand) << " target=" << inst.targetIp; break;
            case OpCode::CMD_CLS: std::cout << "CMD_CLS"; break;
            case OpCode::CMD_LOCATE: std::cout << "CMD_LOCATE"; break;
            case OpCode::CMD_COLOR: std::cout << "CMD_COLOR"; break;
            case OpCode::CMD_SCREEN: std::cout << "CMD_SCREEN"; break;
            case OpCode::CMD_LINE: std::cout << "CMD_LINE argc=" << inst.targetIp; break;
            case OpCode::CMD_PSET: std::cout << "CMD_PSET argc=" << inst.targetIp; break;
            case OpCode::CMD_PLAY: std::cout << "CMD_PLAY"; break;
            case OpCode::CMD_SOUND: std::cout << "CMD_SOUND"; break;
            case OpCode::CMD_SLEEP: std::cout << "CMD_SLEEP"; break;
            case OpCode::CMD_STOP: std::cout << "CMD_STOP"; break;
            case OpCode::CMD_TRON: std::cout << "CMD_TRON"; break;
            case OpCode::CMD_TROFF: std::cout << "CMD_TROFF"; break;
            case OpCode::CMD_WRITE: std::cout << "CMD_WRITE"; break;
            case OpCode::CMD_WRITE_FILE: std::cout << "CMD_WRITE_FILE"; break;
            case OpCode::LINE_INPUT: std::cout << "LINE_INPUT"; break;
            case OpCode::LINE_INPUT_FILE: std::cout << "LINE_INPUT_FILE"; break;
            case OpCode::FN_HEX: std::cout << "FN_HEX"; break;
            case OpCode::FN_OCT: std::cout << "FN_OCT"; break;
            case OpCode::FN_FIX: std::cout << "FN_FIX"; break;
            case OpCode::FN_CINT: std::cout << "FN_CINT"; break;
            case OpCode::FN_LOF: std::cout << "FN_LOF"; break;
            case OpCode::CMD_KILL: std::cout << "CMD_KILL"; break;
            case OpCode::SWAP_VARS: std::cout << "SWAP_VARS " << getSym(inst.operand) << " <-> " << (inst.targetIp >= 0 && inst.targetIp < static_cast<int>(symbolTable.size()) ? symbolTable[inst.targetIp] : "?"); break;
            case OpCode::RANDOMIZE_RND: std::cout << "RANDOMIZE_RND"; break;
            case OpCode::LOGICAL_XOR: std::cout << "LOGICAL_XOR"; break;
            case OpCode::EXIT_FOR: std::cout << "EXIT_FOR -> " << inst.targetIp; break;
            case OpCode::ADD: std::cout << "ADD"; break;
            case OpCode::SUB: std::cout << "SUB"; break;
            case OpCode::MUL: std::cout << "MUL"; break;
            case OpCode::DIV: std::cout << "DIV"; break;
            case OpCode::INT_DIV: std::cout << "INT_DIV"; break;
            case OpCode::MODULO: std::cout << "MODULO"; break;
            case OpCode::POW: std::cout << "POW"; break;
            case OpCode::NEGATE: std::cout << "NEGATE"; break;
            case OpCode::CMP_EQ: std::cout << "CMP_EQ"; break;
            case OpCode::CMP_LT: std::cout << "CMP_LT"; break;
            case OpCode::CMP_GT: std::cout << "CMP_GT"; break;
            case OpCode::CMP_LE: std::cout << "CMP_LE"; break;
            case OpCode::CMP_GE: std::cout << "CMP_GE"; break;
            case OpCode::CMP_NE: std::cout << "CMP_NE"; break;
            case OpCode::LOGICAL_AND: std::cout << "LOGICAL_AND"; break;
            case OpCode::LOGICAL_OR: std::cout << "LOGICAL_OR"; break;
            case OpCode::LOGICAL_NOT: std::cout << "LOGICAL_NOT"; break;
            case OpCode::PRINT_VAL: std::cout << "PRINT_VAL"; break;
            case OpCode::PRINT_TAB: std::cout << "PRINT_TAB"; break;
            case OpCode::PRINT_TAB_STOP: std::cout << "PRINT_TAB_STOP"; break;
            case OpCode::PRINT_NEWLINE: std::cout << "PRINT_NEWLINE"; break;
            case OpCode::PRINT_USING: std::cout << "PRINT_USING argc=" << asDouble(inst.operand); break;
            case OpCode::INPUT: std::cout << "INPUT vars=" << inst.targetIp << " mode=" << asDouble(inst.operand); break;
            case OpCode::JUMP: std::cout << "JUMP -> " << inst.targetIp; break;
            case OpCode::JUMP_IF_FALSE: std::cout << "JUMP_IF_FALSE -> " << inst.targetIp; break;
            case OpCode::ON_GOTO: {
                std::cout << "ON_GOTO Targets: [";
                for (size_t t = 0; t < inst.targets.size(); ++t) std::cout << inst.targets[t] << (t + 1 < inst.targets.size() ? ", " : "");
                std::cout << "]";
                break;
            }
            case OpCode::ON_GOSUB: {
                std::cout << "ON_GOSUB Targets: [";
                for (size_t t = 0; t < inst.targets.size(); ++t) std::cout << inst.targets[t] << (t + 1 < inst.targets.size() ? ", " : "");
                std::cout << "]";
                break;
            }
            case OpCode::FOR_INIT: std::cout << "FOR_INIT " << getSym(inst.operand) << " (Exit -> " << inst.targetIp << ")"; break;
            case OpCode::FOR_NEXT: std::cout << "FOR_NEXT " << getSym(inst.operand) << " (Loop -> " << inst.targetIp << ")"; break;
            case OpCode::READ_VAR: std::cout << "READ_VAR " << getSym(inst.operand); break;
            case OpCode::RESTORE_DATA: std::cout << "RESTORE_DATA"; break;
            case OpCode::POKE_MEM: std::cout << "POKE_MEM"; break;
            case OpCode::CALL: std::cout << "CALL -> " << inst.targetIp; break;
            case OpCode::RETURN: std::cout << "RETURN"; break;
            case OpCode::FN_SQRT: std::cout << "FN_SQRT"; break;
            case OpCode::FN_ABS: std::cout << "FN_ABS"; break;
            case OpCode::FN_RND: std::cout << "FN_RND"; break;
            case OpCode::FN_INT: std::cout << "FN_INT"; break;
            case OpCode::FN_LEN: std::cout << "FN_LEN"; break;
            case OpCode::FN_POS: std::cout << "FN_POS"; break;
            case OpCode::FN_PEEK: std::cout << "FN_PEEK"; break;
            case OpCode::FN_USR: std::cout << "FN_USR"; break;
            case OpCode::FN_INKEY: std::cout << "FN_INKEY"; break;
            case OpCode::FN_ERR: std::cout << "FN_ERR"; break;
            case OpCode::FN_ERL: std::cout << "FN_ERL"; break;
            case OpCode::FN_EOF: std::cout << "FN_EOF"; break;
            case OpCode::FN_LEFT: std::cout << "FN_LEFT"; break;
            case OpCode::FN_RIGHT: std::cout << "FN_RIGHT"; break;
            case OpCode::FN_MID: std::cout << "FN_MID"; break;
            case OpCode::FN_CHR: std::cout << "FN_CHR"; break;
            case OpCode::FN_ASC: std::cout << "FN_ASC"; break;
            case OpCode::FN_VAL: std::cout << "FN_VAL"; break;
            case OpCode::FN_STR: std::cout << "FN_STR"; break;
            case OpCode::FN_SIN: std::cout << "FN_SIN"; break;
            case OpCode::FN_COS: std::cout << "FN_COS"; break;
            case OpCode::FN_TAN: std::cout << "FN_TAN"; break;
            case OpCode::FN_ATN: std::cout << "FN_ATN"; break;
            case OpCode::FN_LOG: std::cout << "FN_LOG"; break;
            case OpCode::FN_EXP: std::cout << "FN_EXP"; break;
            case OpCode::FN_SGN: std::cout << "FN_SGN"; break;
            case OpCode::FN_INSTR: std::cout << "FN_INSTR argc=" << asDouble(inst.operand); break;
            case OpCode::FN_UCASE: std::cout << "FN_UCASE"; break;
            case OpCode::FN_LCASE: std::cout << "FN_LCASE"; break;
            case OpCode::FN_LTRIM: std::cout << "FN_LTRIM"; break;
            case OpCode::FN_RTRIM: std::cout << "FN_RTRIM"; break;
            case OpCode::FN_TRIM: std::cout << "FN_TRIM"; break;
            case OpCode::FN_REPLACE: std::cout << "FN_REPLACE"; break;
            case OpCode::FN_JSON_GET: std::cout << "FN_JSON_GET"; break;
            case OpCode::FN_HTTP_GET: std::cout << "FN_HTTP_GET"; break;
            case OpCode::FN_HTTP_POST: std::cout << "FN_HTTP_POST"; break;
            case OpCode::FN_DICT_SET: std::cout << "FN_DICT_SET"; break;
            case OpCode::FN_DICT_GET: std::cout << "FN_DICT_GET"; break;
            case OpCode::FN_DICT_HAS: std::cout << "FN_DICT_HAS"; break;
            case OpCode::FN_DICT_KEYS: std::cout << "FN_DICT_KEYS"; break;
            case OpCode::FN_DB_OPEN: std::cout << "FN_DB_OPEN"; break;
            case OpCode::FN_DB_EXEC: std::cout << "FN_DB_EXEC"; break;
            case OpCode::FN_DB_QUERY: std::cout << "FN_DB_QUERY"; break;
            case OpCode::FN_DB_CLOSE: std::cout << "FN_DB_CLOSE"; break;
            case OpCode::FN_ZIP_PACK: std::cout << "FN_ZIP_PACK"; break;
            case OpCode::FN_ZIP_UNPACK: std::cout << "FN_ZIP_UNPACK"; break;
            case OpCode::CMD_ZIP_PACK: std::cout << "CMD_ZIP_PACK"; break;
            case OpCode::CMD_ZIP_UNPACK: std::cout << "CMD_ZIP_UNPACK"; break;
            case OpCode::FN_STRING: std::cout << "FN_STRING"; break;
            case OpCode::FN_SPACE: std::cout << "FN_SPACE"; break;
            case OpCode::FN_SPC: std::cout << "FN_SPC"; break;
            case OpCode::FN_TIMER: std::cout << "FN_TIMER"; break;
            case OpCode::FN_DATE: std::cout << "FN_DATE"; break;
            case OpCode::FN_TIME: std::cout << "FN_TIME"; break;
            case OpCode::FN_ERRSTR: std::cout << "FN_ERRSTR"; break;
            case OpCode::RAISE_ERROR: std::cout << "RAISE_ERROR"; break;
            case OpCode::ENTER_PROC: std::cout << "ENTER_PROC locals=" << inst.targets.size(); break;
            case OpCode::REDIM_ARRAY: std::cout << "REDIM_ARRAY " << getSym(inst.operand) << " dims=" << inst.targetIp; break;
            case OpCode::CMD_MID_ASSIGN: std::cout << "CMD_MID_ASSIGN " << getSym(static_cast<double>(inst.targetIp)); break;
            case OpCode::FN_LBOUND: std::cout << "FN_LBOUND"; break;
            case OpCode::FN_UBOUND: std::cout << "FN_UBOUND"; break;
            case OpCode::FN_FREEFILE: std::cout << "FN_FREEFILE"; break;
            case OpCode::CMD_SHELL: std::cout << "CMD_SHELL"; break;
            case OpCode::FN_SHELL: std::cout << "FN_SHELL"; break;
            case OpCode::FN_EXEC: std::cout << "FN_EXEC"; break;
            case OpCode::FN_ENVIRON: std::cout << "FN_ENVIRON"; break;
            case OpCode::CMD_SETENV: std::cout << "CMD_SETENV"; break;
            case OpCode::FN_REG_GET: std::cout << "FN_REG_GET"; break;
            case OpCode::FN_JSON_LEN: std::cout << "FN_JSON_LEN"; break;
            case OpCode::FN_JSON_GET_AT: std::cout << "FN_JSON_GET_AT"; break;
            case OpCode::FN_HTTP_STATUS: std::cout << "FN_HTTP_STATUS"; break;
            case OpCode::FN_HTTP_REQUEST: std::cout << "FN_HTTP_REQUEST"; break;
            case OpCode::FN_GET_BYTES: std::cout << "FN_GET_BYTES"; break;
            case OpCode::CMD_PUT_BYTES: std::cout << "CMD_PUT_BYTES"; break;
            case OpCode::FN_BYTES_TO_HEX: std::cout << "FN_BYTES_TO_HEX"; break;
            case OpCode::FN_HEX_TO_BYTES: std::cout << "FN_HEX_TO_BYTES"; break;
            case OpCode::FN_GET_BYTE: std::cout << "FN_GET_BYTE"; break;
            case OpCode::FN_BYTE_LEN: std::cout << "FN_BYTE_LEN"; break;
            case OpCode::DEF_TYPE: std::cout << "DEF_TYPE " << valueToString(inst.operand); break;
            case OpCode::DEF_TYPE_FIELD: std::cout << "DEF_TYPE_FIELD " << getSym(inst.targetIp); break;
            case OpCode::END_DEF_TYPE: std::cout << "END_DEF_TYPE"; break;
            case OpCode::INIT_UDT: std::cout << "INIT_UDT " << getSym(inst.operand) << " AS " << getSym(inst.targetIp); break;
            case OpCode::INIT_UDT_ARRAY: std::cout << "INIT_UDT_ARRAY " << getSym(inst.operand) << " AS " << getSym(inst.targetIp); break;
            case OpCode::LOAD_FIELD: std::cout << "LOAD_FIELD " << getSym(inst.operand) << "." << getSym(inst.targetIp); break;
            case OpCode::STORE_FIELD: std::cout << "STORE_FIELD " << getSym(inst.operand) << "." << getSym(inst.targetIp); break;
            case OpCode::LOAD_ARRAY_FIELD: std::cout << "LOAD_ARRAY_FIELD " << getSym(inst.operand) << "(" << inst.targetIp << "D)." << (!inst.targets.empty() ? getSym(inst.targets[0]) : ""); break;
            case OpCode::STORE_ARRAY_FIELD: std::cout << "STORE_ARRAY_FIELD " << getSym(inst.operand) << "(" << inst.targetIp << "D)." << (!inst.targets.empty() ? getSym(inst.targets[0]) : ""); break;
            case OpCode::FOR_EACH_INIT: std::cout << "FOR_EACH_INIT " << getSym(inst.operand) << " (Exit -> " << inst.targetIp << ")"; break;
            case OpCode::FOR_EACH_NEXT: std::cout << "FOR_EACH_NEXT " << getSym(inst.operand) << " (Loop -> " << inst.targetIp << ")"; break;
            case OpCode::SHOW_HELP: std::cout << "SHOW_HELP"; break;
            case OpCode::SHOW_VERSION: std::cout << "SHOW_VERSION"; break;
            case OpCode::HALT: std::cout << "HALT"; break;
        }
        std::cout << "\n";
    }
    if (!symbolTable.empty()) {
        std::cout << "--- SYMBOL TABLE (" << symbolTable.size() << " variables) ---\n";
        for (size_t i = 0; i < symbolTable.size(); ++i) {
            std::cout << "Offset [" << i << "]: " << symbolTable[i] << "\n";
        }
    }
    if (!dataValues.empty()) {
        std::cout << "--- DATA BUFFER (" << dataValues.size() << " items) ---\n";
        for (size_t i = 0; i < dataValues.size(); ++i) {
            std::cout << "[" << i << "] " << valueToString(dataValues[i]) << "  ";
        }
        std::cout << "\n";
    }
    std::cout << "-------------------------------------\n";
}

// ============================================================================
// 4. VIRTUAL MACHINE INTERPRETER
// ============================================================================
struct VMForLoop {
    int varIdx;
    double limit;
    double step;
    int startIp;
    int endIpExclusive;
};

struct BasicFileHandle {
    std::ifstream in;
    std::ofstream out;
    std::fstream random;
    bool forInput = false;
    bool forOutput = false;
    bool forRandom = false;
    bool forBinary = false;
    int recordLen = 128;
    long long currentRecord = 1;
    struct FieldBinding {
        int varIdx = -1;
        int length = 0;
        int offset = 0;
    };
    std::vector<FieldBinding> fields;
};

struct RuntimeErrorSignal {
    std::string message;
    int line = 0;
};

struct CsvField {
    std::string text;
    bool quoted = false;
};

static std::string extractJsonKey(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t kPos = json.find(needle);
    if (kPos == std::string::npos) return "";
    size_t colon = json.find(':', kPos + needle.length());
    if (colon == std::string::npos) return "";
    size_t valStart = json.find_first_not_of(" \t\r\n", colon + 1);
    if (valStart == std::string::npos) return "";

    char first = json[valStart];
    if (first == '"') {
        std::string res;
        for (size_t i = valStart + 1; i < json.length(); ++i) {
            if (json[i] == '\\' && i + 1 < json.length()) {
                res += json[++i];
            } else if (json[i] == '"') {
                return res;
            } else {
                res += json[i];
            }
        }
        return res;
    } else if (first == '{' || first == '[') {
        char openChar = first;
        char closeChar = (openChar == '{') ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        for (size_t i = valStart; i < json.length(); ++i) {
            char ch = json[i];
            if (ch == '\\' && inStr && i + 1 < json.length()) { i++; continue; }
            if (ch == '"') inStr = !inStr;
            else if (!inStr) {
                if (ch == openChar) depth++;
                else if (ch == closeChar) {
                    depth--;
                    if (depth == 0) return json.substr(valStart, i - valStart + 1);
                }
            }
        }
        return "";
    } else {
        size_t end = json.find_first_of(",}] \t\r\n", valStart);
        if (end == std::string::npos) end = json.length();
        return json.substr(valStart, end - valStart);
    }
}

static std::string escapeJsonString(const std::string& s) {
    std::string res = "\"";
    for (char c : s) {
        if (c == '"') res += "\\\"";
        else if (c == '\\') res += "\\\\";
        else if (c == '\n') res += "\\n";
        else if (c == '\r') res += "\\r";
        else if (c == '\t') res += "\\t";
        else res += c;
    }
    res += "\"";
    return res;
}

static std::vector<std::pair<std::string, std::string>> parseJsonObject(const std::string& json) {
    std::vector<std::pair<std::string, std::string>> pairs;
    size_t i = json.find('{');
    if (i == std::string::npos) return pairs;
    i++;
    while (i < json.size()) {
        while (i < json.size() && (std::isspace(static_cast<unsigned char>(json[i])) || json[i] == ',')) i++;
        if (i >= json.size() || json[i] == '}') break;
        if (json[i] != '"') {
            i++;
            continue;
        }
        std::string key;
        i++;
        while (i < json.size()) {
            if (json[i] == '\\' && i + 1 < json.size()) { key += json[++i]; i++; }
            else if (json[i] == '"') { i++; break; }
            else { key += json[i++]; }
        }
        while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) i++;
        if (i < json.size() && json[i] == ':') i++;
        while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) i++;
        if (i >= json.size()) break;
        std::string val;
        if (json[i] == '"') {
            size_t start = i;
            i++;
            while (i < json.size()) {
                if (json[i] == '\\' && i + 1 < json.size()) i += 2;
                else if (json[i] == '"') { i++; break; }
                else i++;
            }
            val = json.substr(start, i - start);
        } else if (json[i] == '{' || json[i] == '[') {
            size_t start = i;
            char openC = json[i];
            char closeC = (openC == '{') ? '}' : ']';
            int depth = 0;
            bool inStr = false;
            while (i < json.size()) {
                char ch = json[i];
                if (ch == '\\' && inStr && i + 1 < json.size()) { i += 2; continue; }
                if (ch == '"') inStr = !inStr;
                else if (!inStr) {
                    if (ch == openC) depth++;
                    else if (ch == closeC) {
                        depth--;
                        if (depth == 0) { i++; break; }
                    }
                }
                i++;
            }
            val = json.substr(start, i - start);
        } else {
            size_t start = i;
            while (i < json.size() && json[i] != ',' && json[i] != '}' && !std::isspace(static_cast<unsigned char>(json[i]))) i++;
            val = json.substr(start, i - start);
        }
        pairs.push_back({key, val});
    }
    return pairs;
}

static std::string dictSet(const std::string& json, const std::string& key, const std::string& val) {
    auto pairs = parseJsonObject(json);
    bool found = false;
    std::string valRep = val;
    bool isRaw = (!val.empty() && ((val.front() == '"' && val.back() == '"') || 
                                   (val.front() == '{' && val.back() == '}') || 
                                   (val.front() == '[' && val.back() == ']') ||
                                   val == "true" || val == "false" || val == "null"));
    if (!isRaw) {
        valRep = escapeJsonString(val);
    }
    for (auto& p : pairs) {
        if (p.first == key) {
            p.second = valRep;
            found = true;
            break;
        }
    }
    if (!found) {
        pairs.push_back({key, valRep});
    }
    std::string out = "{";
    for (size_t idx = 0; idx < pairs.size(); ++idx) {
        if (idx > 0) out += ", ";
        out += escapeJsonString(pairs[idx].first) + ": " + pairs[idx].second;
    }
    out += "}";
    return out;
}

static std::string dictGet(const std::string& json, const std::string& key) {
    return extractJsonKey(json, key);
}

static int dictHas(const std::string& json, const std::string& key) {
    auto pairs = parseJsonObject(json);
    for (const auto& p : pairs) {
        if (p.first == key) return -1;
    }
    return 0;
}

static std::string dictKeys(const std::string& json) {
    auto pairs = parseJsonObject(json);
    std::string out;
    for (size_t i = 0; i < pairs.size(); ++i) {
        if (i > 0) out += ",";
        out += pairs[i].first;
    }
    return out;
}

static int g_lastHttpStatus = 0;

static std::string httpRequest(const std::string& method, const std::string& url, const std::string& headers, const std::string& postData) {
    g_lastHttpStatus = 0;
    URL_COMPONENTSA urlComp = {0};
    urlComp.dwStructSize = sizeof(urlComp);
    char hostName[1024] = {0};
    char urlPath[8192] = {0};
    urlComp.lpszHostName = hostName;
    urlComp.dwHostNameLength = sizeof(hostName);
    urlComp.lpszUrlPath = urlPath;
    urlComp.dwUrlPathLength = sizeof(urlPath);
    if (!InternetCrackUrlA(url.c_str(), 0, 0, &urlComp)) {
        return "";
    }
    HINTERNET hInternet = InternetOpenA("CrossBASIC/5.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) return "";

    DWORD timeoutMs = 15000;
    InternetSetOptionA(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
    InternetSetOptionA(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

    INTERNET_PORT port = urlComp.nPort ? urlComp.nPort : (urlComp.nScheme == INTERNET_SCHEME_HTTPS ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
    HINTERNET hConnect = InternetConnectA(hInternet, hostName, port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConnect) {
        InternetCloseHandle(hInternet);
        return "";
    }
    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
    if (urlComp.nScheme == INTERNET_SCHEME_HTTPS) flags |= INTERNET_FLAG_SECURE;
    std::string verb = method;
    upperInPlace(verb);
    HINTERNET hRequest = HttpOpenRequestA(hConnect, verb.c_str(), urlPath, NULL, NULL, NULL, flags, 0);
    if (!hRequest) {
        InternetCloseHandle(hConnect);
        InternetCloseHandle(hInternet);
        return "";
    }
    std::string hdrs = headers;
    if (hdrs.empty() && !postData.empty()) {
        hdrs = "Content-Type: application/json\r\n";
    }
    BOOL sent = HttpSendRequestA(hRequest, hdrs.empty() ? NULL : hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                (LPVOID)(postData.empty() ? NULL : postData.c_str()), static_cast<DWORD>(postData.size()));
    if (!sent) {
        InternetCloseHandle(hRequest);
        InternetCloseHandle(hConnect);
        InternetCloseHandle(hInternet);
        return "";
    }
    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (HttpQueryInfoA(hRequest, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusSize, NULL)) {
        g_lastHttpStatus = static_cast<int>(statusCode);
    }
    std::string result;
    char buffer[4096];
    DWORD bytesRead = 0;
    while (InternetReadFile(hRequest, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0) {
        result.append(buffer, bytesRead);
        if (result.size() > 32 * 1024 * 1024) break; // 32MB DoS protection limit
    }
    InternetCloseHandle(hRequest);
    InternetCloseHandle(hConnect);
    InternetCloseHandle(hInternet);
    return result;
}

static std::string httpGet(const std::string& url) {
    return httpRequest("GET", url, "", "");
}

static std::string httpPost(const std::string& url, const std::string& postData) {
    return httpRequest("POST", url, "Content-Type: application/json\r\n", postData);
}

static int jsonArrayLength(const std::string& json) {
    size_t start = json.find('[');
    if (start == std::string::npos) return 0;
    size_t end = json.rfind(']');
    if (end == std::string::npos || end <= start) return 0;
    std::string inner = json.substr(start + 1, end - start - 1);
    int count = 0;
    bool inQuote = false;
    int bracketDepth = 0;
    int braceDepth = 0;
    bool hasToken = false;
    for (size_t i = 0; i < inner.size(); ++i) {
        char c = inner[i];
        if (c == '"' && (i == 0 || inner[i-1] != '\\')) inQuote = !inQuote;
        else if (!inQuote) {
            if (c == '[') bracketDepth++;
            else if (c == ']') bracketDepth--;
            else if (c == '{') braceDepth++;
            else if (c == '}') braceDepth--;
            else if (c == ',' && bracketDepth == 0 && braceDepth == 0) {
                count++;
                hasToken = false;
                continue;
            }
        }
        if (!std::isspace(static_cast<unsigned char>(c))) hasToken = true;
    }
    if (hasToken) count++;
    return count;
}

static std::string jsonArrayGetAt(const std::string& json, int index) {
    if (index < 0) return "";
    size_t start = json.find('[');
    if (start == std::string::npos) return "";
    size_t end = json.rfind(']');
    if (end == std::string::npos || end <= start) return "";
    std::string inner = json.substr(start + 1, end - start - 1);
    int curIdx = 0;
    std::string current;
    bool inQuote = false;
    int bracketDepth = 0;
    int braceDepth = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        char c = inner[i];
        if (c == '"' && (i == 0 || inner[i-1] != '\\')) inQuote = !inQuote;
        else if (!inQuote) {
            if (c == '[') bracketDepth++;
            else if (c == ']') bracketDepth--;
            else if (c == '{') braceDepth++;
            else if (c == '}') braceDepth--;
            else if (c == ',' && bracketDepth == 0 && braceDepth == 0) {
                if (curIdx == index) {
                    size_t f = current.find_first_not_of(" \t\r\n");
                    size_t l = current.find_last_not_of(" \t\r\n");
                    if (f != std::string::npos) {
                        std::string res = current.substr(f, l - f + 1);
                        if (res.size() >= 2 && res.front() == '"' && res.back() == '"') return res.substr(1, res.size() - 2);
                        return res;
                    }
                    return "";
                }
                curIdx++;
                current.clear();
                continue;
            }
        }
        current += c;
    }
    if (curIdx == index) {
        size_t f = current.find_first_not_of(" \t\r\n");
        size_t l = current.find_last_not_of(" \t\r\n");
        if (f != std::string::npos) {
            std::string res = current.substr(f, l - f + 1);
            if (res.size() >= 2 && res.front() == '"' && res.back() == '"') return res.substr(1, res.size() - 2);
            return res;
        }
    }
    return "";
}

static std::string getBundleStartTag() {
    // XOR with 0xAA so literal string tag is never pooled in .rdata
    static const uint8_t enc[] = {
        0x0a ^ 0xAA, '<' ^ 0xAA, '<' ^ 0xAA, '<' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA,
        'C' ^ 0xAA, 'B' ^ 0xAA, 'A' ^ 0xAA, 'S' ^ 0xAA, 'I' ^ 0xAA, 'C' ^ 0xAA, '_' ^ 0xAA,
        'B' ^ 0xAA, 'U' ^ 0xAA, 'N' ^ 0xAA, 'D' ^ 0xAA, 'L' ^ 0xAA, 'E' ^ 0xAA, '_' ^ 0xAA,
        'S' ^ 0xAA, 'T' ^ 0xAA, 'A' ^ 0xAA, 'R' ^ 0xAA, 'T' ^ 0xAA,
        '-' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA, '>' ^ 0xAA, '>' ^ 0xAA, '>' ^ 0xAA, 0x0a ^ 0xAA
    };
    std::string res;
    res.reserve(sizeof(enc));
    for (uint8_t b : enc) res.push_back(static_cast<char>(b ^ 0xAA));
    return res;
}
static std::string getBundleEndTag() {
    static const uint8_t enc[] = {
        0x0a ^ 0xAA, '<' ^ 0xAA, '<' ^ 0xAA, '<' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA,
        'C' ^ 0xAA, 'B' ^ 0xAA, 'A' ^ 0xAA, 'S' ^ 0xAA, 'I' ^ 0xAA, 'C' ^ 0xAA, '_' ^ 0xAA,
        'B' ^ 0xAA, 'U' ^ 0xAA, 'N' ^ 0xAA, 'D' ^ 0xAA, 'L' ^ 0xAA, 'E' ^ 0xAA, '_' ^ 0xAA,
        'E' ^ 0xAA, 'N' ^ 0xAA, 'D' ^ 0xAA,
        '-' ^ 0xAA, '-' ^ 0xAA, '-' ^ 0xAA, '>' ^ 0xAA, '>' ^ 0xAA, '>' ^ 0xAA, 0x0a ^ 0xAA
    };
    std::string res;
    res.reserve(sizeof(enc));
    for (uint8_t b : enc) res.push_back(static_cast<char>(b ^ 0xAA));
    return res;
}

static std::string getSelfExecutablePath() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, buffer, MAX_PATH);
    if (len > 0) return std::string(buffer, len);
#else
    char buffer[1024];
    ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (len != -1) {
        buffer[len] = '\0';
        return std::string(buffer);
    }
#endif
    return "";
}

static std::string extractBundledScript(const std::string& exePath) {
    if (exePath.empty()) return "";
    std::ifstream in(exePath, std::ios::binary);
    if (!in.is_open()) return "";
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string startTag = getBundleStartTag();
    std::string endTag = getBundleEndTag();
    size_t startPos = content.rfind(startTag);
    if (startPos == std::string::npos) return "";
    startPos += startTag.length();
    size_t endPos = content.find(endTag, startPos);
    if (endPos == std::string::npos) return "";
    return content.substr(startPos, endPos - startPos);
}

static std::string highlightBasicLine(const std::string& line) {
    size_t firstNonSpace = line.find_first_not_of(" \t");
    if (firstNonSpace == std::string::npos) return line;

    size_t i = 0;
    std::string out;
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) { out += line[i++]; }
    if (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) {
        out += "\033[90m";
        while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) { out += line[i++]; }
        out += "\033[0m";
    }

    while (i < line.size()) {
        char c = line[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            out += c;
            i++;
            continue;
        }

        if (c == '\'' || (i + 3 <= line.size() && (line.substr(i, 3) == "REM" || line.substr(i, 3) == "rem") && 
            (i + 3 == line.size() || std::isspace(static_cast<unsigned char>(line[i + 3]))))) {
            out += "\033[90m";
            out += line.substr(i);
            out += "\033[0m";
            break;
        }

        if (c == '"') {
            out += "\033[32m\"";
            i++;
            while (i < line.size() && line[i] != '"') {
                out += line[i++];
            }
            if (i < line.size()) {
                out += line[i++];
            }
            out += "\033[0m";
            continue;
        }

        if (c == '&' && i + 1 < line.size() && (line[i+1] == 'H' || line[i+1] == 'h' || line[i+1] == 'O' || line[i+1] == 'o')) {
            out += "\033[33m";
            out += line[i++];
            out += line[i++];
            while (i < line.size() && std::isxdigit(static_cast<unsigned char>(line[i]))) out += line[i++];
            out += "\033[0m";
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < line.size() && std::isdigit(static_cast<unsigned char>(line[i + 1])))) {
            out += "\033[33m";
            while (i < line.size() && (std::isdigit(static_cast<unsigned char>(line[i])) || line[i] == '.')) {
                out += line[i++];
            }
            out += "\033[0m";
            continue;
        }

        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$' || c == '#') {
            size_t start = i;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_' || line[i] == '$' || line[i] == '#')) {
                i++;
            }
            std::string word = line.substr(start, i - start);
            std::string upperWord = word;
            for (char& ch : upperWord) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));

            static const std::unordered_set<std::string> kwSet = {
                "PRINT", "PRINT#", "WRITE", "WRITE#", "INPUT", "INPUT#", "LET", "IF", "THEN", "ELSE",
                "GOTO", "GOSUB", "RETURN", "FOR", "TO", "STEP", "NEXT", "WHILE", "WEND", "DO", "LOOP", "UNTIL",
                "EXIT", "SUB", "FUNCTION", "END", "CALL", "DIM", "DATA", "READ", "RESTORE", "DEF",
                "OPEN", "CLOSE", "CLS", "LOCATE", "COLOR", "SCREEN", "LINE", "PSET", "PLAY", "SOUND",
                "SWAP", "SLEEP", "RANDOMIZE", "STOP", "CONT", "TRON", "TROFF", "KILL", "FIELD", "GET", "PUT",
                "MOD", "AND", "OR", "XOR", "NOT", "AS", "OUTPUT", "APPEND", "RANDOM", "BINARY", "LEN",
                "HELP", "LIST", "RUN", "NEW", "SAVE", "LOAD", "DELETE", "EDIT", "STEP", "VARS",
                "DICT_SET", "DICT_GET$", "DICT_HAS", "DICT_KEYS$", "HTTP_GET$", "HTTP_POST$", "JSON_GET$",
                "DB_OPEN", "DB_EXEC", "DB_QUERY$", "DB_CLOSE", "ZIP_PACK", "ZIP_UNPACK", "DEMO",
                "COMMAND$", "TRIM$", "LTRIM$", "RTRIM$", "REPLACE$", "UCASE$", "LCASE$", "MID$", "LEFT$", "RIGHT$",
                "INSTR", "STR$", "VAL", "CHR$", "ASC", "SPACE$", "SPC", "STRING$", "HEX$", "OCT$", "FIX", "CINT",
                "LOF", "EOF", "SIN", "COS", "TAN", "ATN", "EXP", "LOG", "SQR", "ABS", "SGN", "INT", "RND", "TIMER"
            };

            if (i < line.size() && line[i] == ':') {
                out += "\033[1;35m" + word + "\033[0m:";
                i++;
            } else if (kwSet.count(upperWord)) {
                out += "\033[1;36m" + word + "\033[0m";
            } else {
                out += word;
            }
            continue;
        }

        if (c == ':') {
            out += "\033[1;37m:\033[0m";
            i++;
            continue;
        }

        out += c;
        i++;
    }
    return out;
}

// ----------------------------------------------------------------------------
// MICRO-DATABASE ENGINE
// ----------------------------------------------------------------------------
struct DbTable {
    std::string name;
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
};

struct DbInstance {
    std::string path;
    std::unordered_map<std::string, DbTable> tables;
    bool dirty = false;
};

static std::unordered_map<int, DbInstance> g_openDbs;
static int g_nextDbHandle = 1;

static std::string trimSql(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n;,");
    return str.substr(first, last - first + 1);
}

static std::vector<std::string> splitSqlTokens(const std::string& str, char delim = ',') {
    std::vector<std::string> tokens;
    std::string current;
    bool inQuote = false;
    for (size_t i = 0; i < str.size(); ++i) {
        char c = str[i];
        if (c == '\'' || c == '"') inQuote = !inQuote;
        else if (c == delim && !inQuote) {
            tokens.push_back(trimSql(current));
            current.clear();
            continue;
        }
        current += c;
    }
    if (!current.empty()) tokens.push_back(trimSql(current));
    return tokens;
}

static double dbOpen(const std::string& filename) {
    std::string sandboxedPath, err;
    if (!resolveSandboxPath(filename, sandboxedPath, err)) return 0.0;

    int handle = g_nextDbHandle++;
    DbInstance db;
    db.path = sandboxedPath;

    std::ifstream file(sandboxedPath);
    if (file.is_open()) {
        std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        auto tablePairs = parseJsonObject(json);
        for (const auto& tp : tablePairs) {
            DbTable tbl;
            tbl.name = tp.first;
            std::string colsStr = extractJsonKey(tp.second, "columns");
            if (!colsStr.empty() && colsStr.front() == '[' && colsStr.back() == ']') {
                colsStr = colsStr.substr(1, colsStr.size() - 2);
                for (const auto& c : splitSqlTokens(colsStr)) {
                    std::string col = c;
                    if (col.size() >= 2 && ((col.front() == '"' && col.back() == '"') || (col.front() == '\'' && col.back() == '\'')))
                        col = col.substr(1, col.size() - 2);
                    tbl.columns.push_back(col);
                }
            }
            std::string rowsStr = extractJsonKey(tp.second, "rows");
            if (!rowsStr.empty() && rowsStr.front() == '[' && rowsStr.back() == ']') {
                size_t p = 1;
                while (p < rowsStr.size()) {
                    size_t ob = rowsStr.find('[', p);
                    if (ob == std::string::npos) break;
                    size_t cb = rowsStr.find(']', ob);
                    if (cb == std::string::npos) break;
                    std::string rItems = rowsStr.substr(ob + 1, cb - ob - 1);
                    std::vector<std::string> rowVals;
                    for (const auto& item : splitSqlTokens(rItems)) {
                        std::string val = item;
                        if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\'')))
                            val = val.substr(1, val.size() - 2);
                        rowVals.push_back(val);
                    }
                    tbl.rows.push_back(rowVals);
                    p = cb + 1;
                }
            }
            db.tables[tbl.name] = tbl;
        }
    }
    g_openDbs[handle] = db;
    return static_cast<double>(handle);
}

static void saveDbToDisk(const DbInstance& db) {
    std::ofstream file(db.path);
    if (!file.is_open()) return;
    file << "{\n";
    size_t tIdx = 0;
    for (const auto& [name, tbl] : db.tables) {
        if (tIdx > 0) file << ",\n";
        file << "  " << escapeJsonString(name) << ": {\n";
        file << "    \"columns\": [";
        for (size_t c = 0; c < tbl.columns.size(); ++c) {
            if (c > 0) file << ", ";
            file << escapeJsonString(tbl.columns[c]);
        }
        file << "],\n    \"rows\": [\n";
        for (size_t r = 0; r < tbl.rows.size(); ++r) {
            if (r > 0) file << ",\n";
            file << "      [";
            for (size_t c = 0; c < tbl.rows[r].size(); ++c) {
                if (c > 0) file << ", ";
                file << escapeJsonString(tbl.rows[r][c]);
            }
            file << "]";
        }
        file << "\n    ]\n  }";
        tIdx++;
    }
    file << "\n}\n";
}

static double dbClose(int handle) {
    auto it = g_openDbs.find(handle);
    if (it == g_openDbs.end()) return 0.0;
    saveDbToDisk(it->second);
    g_openDbs.erase(it);
    return 1.0;
}

static double dbExec(int handle, const std::string& sql) {
    auto it = g_openDbs.find(handle);
    if (it == g_openDbs.end()) return 0.0;
    std::string s = trimSql(sql);
    std::string sUpper = s;
    for (char& c : sUpper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    if (sUpper.rfind("CREATE TABLE", 0) == 0) {
        size_t p = 12;
        while (p < sUpper.size() && std::isspace(static_cast<unsigned char>(sUpper[p]))) p++;
        if (sUpper.substr(p, 13) == "IF NOT EXISTS") p += 13;
        while (p < sUpper.size() && std::isspace(static_cast<unsigned char>(sUpper[p]))) p++;
        size_t lp = s.find('(', p);
        if (lp == std::string::npos) return 0.0;
        std::string tblName = trimSql(s.substr(p, lp - p));
        size_t rp = s.rfind(')');
        if (rp == std::string::npos) return 0.0;
        std::string colList = s.substr(lp + 1, rp - lp - 1);
        DbTable tbl;
        tbl.name = tblName;
        for (const auto& token : splitSqlTokens(colList)) {
            std::stringstream ss(token);
            std::string col;
            ss >> col;
            if (!col.empty()) tbl.columns.push_back(col);
        }
        it->second.tables[tblName] = tbl;
        it->second.dirty = true;
        saveDbToDisk(it->second);
        return 1.0;
    } else if (sUpper.rfind("INSERT INTO", 0) == 0) {
        size_t p = 11;
        while (p < sUpper.size() && std::isspace(static_cast<unsigned char>(sUpper[p]))) p++;
        size_t vp = sUpper.find("VALUES", p);
        if (vp == std::string::npos) return 0.0;
        std::string tblName = trimSql(s.substr(p, vp - p));
        size_t colp = tblName.find('(');
        if (colp != std::string::npos) tblName = trimSql(tblName.substr(0, colp));

        auto tit = it->second.tables.find(tblName);
        if (tit == it->second.tables.end()) return 0.0;

        size_t lp = s.find('(', vp);
        size_t rp = s.rfind(')');
        if (lp == std::string::npos || rp == std::string::npos) return 0.0;
        std::string valList = s.substr(lp + 1, rp - lp - 1);
        std::vector<std::string> row;
        for (const auto& token : splitSqlTokens(valList)) {
            std::string val = token;
            if (val.size() >= 2 && ((val.front() == '\'' && val.back() == '\'') || (val.front() == '"' && val.back() == '"'))) {
                val = val.substr(1, val.size() - 2);
            }
            row.push_back(val);
        }
        tit->second.rows.push_back(row);
        it->second.dirty = true;
        saveDbToDisk(it->second);
        return 1.0;
    } else if (sUpper.rfind("UPDATE", 0) == 0) {
        size_t p = 6;
        while (p < sUpper.size() && std::isspace(static_cast<unsigned char>(sUpper[p]))) p++;
        size_t sp = sUpper.find("SET", p);
        if (sp == std::string::npos) return 0.0;
        std::string tblName = trimSql(s.substr(p, sp - p));
        auto tit = it->second.tables.find(tblName);
        if (tit == it->second.tables.end()) return 0.0;

        size_t wp = sUpper.find("WHERE", sp + 3);
        std::string setClause = (wp != std::string::npos) ? trimSql(s.substr(sp + 3, wp - sp - 3)) : trimSql(s.substr(sp + 3));
        std::string whereClause = (wp != std::string::npos) ? trimSql(s.substr(wp + 5)) : "";

        std::vector<std::pair<int, std::string>> updates;
        for (const auto& assignment : splitSqlTokens(setClause)) {
            size_t eq = assignment.find('=');
            if (eq == std::string::npos) continue;
            std::string col = trimSql(assignment.substr(0, eq));
            std::string val = trimSql(assignment.substr(eq + 1));
            if (val.size() >= 2 && ((val.front() == '\'' && val.back() == '\'') || (val.front() == '"' && val.back() == '"'))) {
                val = val.substr(1, val.size() - 2);
            }
            int colIdx = -1;
            for (size_t i = 0; i < tit->second.columns.size(); ++i) {
                std::string c1 = tit->second.columns[i];
                std::string c2 = col;
                upperInPlace(c1);
                upperInPlace(c2);
                if (c1 == c2) { colIdx = static_cast<int>(i); break; }
            }
            if (colIdx >= 0) updates.push_back({colIdx, val});
        }

        double count = 0;
        for (auto& row : tit->second.rows) {
            bool matches = true;
            if (!whereClause.empty()) {
                std::string wc = whereClause;
                const char* ops[] = {"!=", "<>", "<=", ">=", "=", "<", ">"};
                std::string op = "";
                size_t opPos = std::string::npos;
                for (const char* o : ops) {
                    size_t fp = wc.find(o);
                    if (fp != std::string::npos) { op = o; opPos = fp; break; }
                }
                if (!op.empty() && opPos != std::string::npos) {
                    std::string cName = trimSql(wc.substr(0, opPos));
                    std::string tVal = trimSql(wc.substr(opPos + op.size()));
                    if (tVal.size() >= 2 && ((tVal.front() == '\'' && tVal.back() == '\'') || (tVal.front() == '"' && tVal.back() == '"'))) {
                        tVal = tVal.substr(1, tVal.size() - 2);
                    }
                    int cIdx = -1;
                    for (size_t i = 0; i < tit->second.columns.size(); ++i) {
                        std::string c1 = tit->second.columns[i];
                        std::string c2 = cName;
                        upperInPlace(c1); upperInPlace(c2);
                        if (c1 == c2) { cIdx = static_cast<int>(i); break; }
                    }
                    if (cIdx >= 0 && cIdx < static_cast<int>(row.size())) {
                        std::string aVal = row[cIdx];
                        if (op == "=") matches = (aVal == tVal);
                        else if (op == "!=" || op == "<>") matches = (aVal != tVal);
                    }
                }
            }
            if (matches) {
                for (const auto& u : updates) {
                    if (u.first < static_cast<int>(row.size())) row[u.first] = u.second;
                }
                count += 1.0;
            }
        }
        it->second.dirty = true;
        saveDbToDisk(it->second);
        return count;
    } else if (sUpper.rfind("DELETE FROM", 0) == 0) {
        size_t p = 11;
        while (p < sUpper.size() && std::isspace(static_cast<unsigned char>(sUpper[p]))) p++;
        size_t wp = sUpper.find("WHERE", p);
        std::string tblName = (wp != std::string::npos) ? trimSql(s.substr(p, wp - p)) : trimSql(s.substr(p));
        std::string whereClause = (wp != std::string::npos) ? trimSql(s.substr(wp + 5)) : "";
        auto tit = it->second.tables.find(tblName);
        if (tit == it->second.tables.end()) return 0.0;
        double count = 0;
        if (whereClause.empty()) {
            count = static_cast<double>(tit->second.rows.size());
            tit->second.rows.clear();
        } else {
            std::string wc = whereClause;
            const char* ops[] = {"!=", "<>", "<=", ">=", "=", "<", ">"};
            std::string op = "";
            size_t opPos = std::string::npos;
            for (const char* o : ops) {
                size_t fp = wc.find(o);
                if (fp != std::string::npos) { op = o; opPos = fp; break; }
            }
            if (!op.empty() && opPos != std::string::npos) {
                std::string cName = trimSql(wc.substr(0, opPos));
                std::string tVal = trimSql(wc.substr(opPos + op.size()));
                if (tVal.size() >= 2 && ((tVal.front() == '\'' && tVal.back() == '\'') || (tVal.front() == '"' && tVal.back() == '"'))) {
                    tVal = tVal.substr(1, tVal.size() - 2);
                }
                int cIdx = -1;
                for (size_t i = 0; i < tit->second.columns.size(); ++i) {
                    std::string c1 = tit->second.columns[i];
                    std::string c2 = cName;
                    upperInPlace(c1); upperInPlace(c2);
                    if (c1 == c2) { cIdx = static_cast<int>(i); break; }
                }
                if (cIdx >= 0) {
                    auto& rows = tit->second.rows;
                    auto rit = std::remove_if(rows.begin(), rows.end(), [&](const std::vector<std::string>& row) {
                        if (cIdx < static_cast<int>(row.size())) {
                            std::string aVal = row[cIdx];
                            bool match = (op == "=" ? aVal == tVal : (op == "!=" || op == "<>" ? aVal != tVal : false));
                            if (match) { count += 1.0; return true; }
                        }
                        return false;
                    });
                    rows.erase(rit, rows.end());
                }
            }
        }
        it->second.dirty = true;
        saveDbToDisk(it->second);
        return count;
    }
    return 0.0;
}

static std::string dbQuery(int handle, const std::string& sql) {
    auto it = g_openDbs.find(handle);
    if (it == g_openDbs.end()) return "[]";
    std::string s = trimSql(sql);
    std::string sUpper = s;
    for (char& c : sUpper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    if (sUpper.rfind("SELECT", 0) != 0) return "[]";
    size_t fp = sUpper.find("FROM", 6);
    if (fp == std::string::npos) return "[]";
    std::string colsStr = trimSql(s.substr(6, fp - 6));
    size_t wp = sUpper.find("WHERE", fp + 4);
    std::string tblName = (wp != std::string::npos) ? trimSql(s.substr(fp + 4, wp - fp - 4)) : trimSql(s.substr(fp + 4));
    std::string whereClause = (wp != std::string::npos) ? trimSql(s.substr(wp + 5)) : "";

    auto tit = it->second.tables.find(tblName);
    if (tit == it->second.tables.end()) return "[]";

    std::vector<std::string> reqCols;
    if (colsStr == "*") {
        reqCols = tit->second.columns;
    } else {
        for (const auto& c : splitSqlTokens(colsStr)) reqCols.push_back(c);
    }

    std::string op = "";
    size_t opPos = std::string::npos;
    std::string whereCol = "";
    std::string whereVal = "";
    int whereColIdx = -1;
    if (!whereClause.empty()) {
        const char* ops[] = {"!=", "<>", "<=", ">=", "=", "<", ">"};
        for (const char* o : ops) {
            size_t p = whereClause.find(o);
            if (p != std::string::npos) { op = o; opPos = p; break; }
        }
        if (!op.empty() && opPos != std::string::npos) {
            whereCol = trimSql(whereClause.substr(0, opPos));
            whereVal = trimSql(whereClause.substr(opPos + op.size()));
            if (whereVal.size() >= 2 && ((whereVal.front() == '\'' && whereVal.back() == '\'') || (whereVal.front() == '"' && whereVal.back() == '"'))) {
                whereVal = whereVal.substr(1, whereVal.size() - 2);
            }
            for (size_t i = 0; i < tit->second.columns.size(); ++i) {
                std::string c1 = tit->second.columns[i];
                std::string c2 = whereCol;
                upperInPlace(c1); upperInPlace(c2);
                if (c1 == c2) { whereColIdx = static_cast<int>(i); break; }
            }
        }
    }

    std::string out = "[";
    bool firstRow = true;
    for (const auto& row : tit->second.rows) {
        if (whereColIdx >= 0 && whereColIdx < static_cast<int>(row.size())) {
            std::string aVal = row[whereColIdx];
            if (op == "=" && aVal != whereVal) continue;
            if ((op == "!=" || op == "<>") && aVal == whereVal) continue;
        }
        if (!firstRow) out += ", ";
        firstRow = false;
        out += "{";
        for (size_t c = 0; c < reqCols.size(); ++c) {
            if (c > 0) out += ", ";
            std::string cName = reqCols[c];
            std::string cVal = "";
            for (size_t i = 0; i < tit->second.columns.size(); ++i) {
                if (tit->second.columns[i] == cName) {
                    if (i < row.size()) cVal = row[i];
                    break;
                }
            }
            out += escapeJsonString(cName) + ": " + escapeJsonString(cVal);
        }
        out += "}";
    }
    out += "]";
    return out;
}

// ----------------------------------------------------------------------------
// NATIVE ZIP ARCHIVING (tar-based)
// ----------------------------------------------------------------------------
static bool isSafePathForShell(const std::string& p) {
    if (p.empty()) return false;
    for (char c : p) {
        if (c == '"' || c == '&' || c == '|' || c == ';' || c == '^' ||
            c == '%' || c == '$' || c == '`' || c == '\n' || c == '\r' ||
            c == '<' || c == '>') {
            return false;
        }
    }
    return true;
}

static double zipPack(const std::string& archivePath, const std::string& sourcePath) {
    std::string sArchive, sSource, err;
    if (!resolveSandboxPath(archivePath, sArchive, err)) return -1.0;
    if (!resolveSandboxPath(sourcePath, sSource, err)) return -1.0;
    if (!isSafePathForShell(sArchive) || !isSafePathForShell(sSource)) return -1.0;

    std::string pdir = fs::path(sSource).parent_path().string();
    if (pdir.empty()) pdir = ".";
    std::string fn = fs::path(sSource).filename().string();
    if (!isSafePathForShell(pdir) || !isSafePathForShell(fn)) return -1.0;

    std::string cmd = "tar -a -cf \"" + sArchive + "\" -C \"" + pdir + "\" \"" + fn + "\"";
    int ret = std::system(cmd.c_str());
    return static_cast<double>(ret);
}

static double zipUnpack(const std::string& archivePath, const std::string& destDir) {
    std::string sArchive, sDest, err;
    if (!resolveSandboxPath(archivePath, sArchive, err)) return -1.0;
    if (!resolveSandboxPath(destDir, sDest, err)) return -1.0;
    if (!isSafePathForShell(sArchive) || !isSafePathForShell(sDest)) return -1.0;

    fs::create_directories(sDest);
    std::string cmd = "tar -xf \"" + sArchive + "\" -C \"" + sDest + "\"";
    int ret = std::system(cmd.c_str());
    return static_cast<double>(ret);
}

// ----------------------------------------------------------------------------
// BUILT-IN DEMOS GALLERY
// ----------------------------------------------------------------------------
static std::string getDemoSource(const std::string& name) {
    std::string n = name;
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (n == "clock") {
        return "10 CLS\n"
               "20 COLOR 14, 1\n"
               "30 LOCATE 3, 10: PRINT \"=== CROSSBASIC REAL-TIME CLOCK ===\"\n"
               "40 COLOR 10, 0\n"
               "50 LOCATE 5, 12: PRINT \"TIME: \"; TIME$; \"  DATE: \"; DATE$\n"
               "60 COLOR 7, 0\n"
               "70 LOCATE 7, 10: PRINT \"Press any key to stop...\"\n"
               "80 SLEEP 1\n"
               "90 IF INKEY$ = \"\" THEN GOTO 50\n"
               "100 CLS: COLOR -1: PRINT \"Clock stopped.\"\n";
    } else if (n == "api") {
        return "10 CLS\n"
               "20 COLOR 11, 0: PRINT \"=== CROSSBASIC REST API & JSON DEMO ===\"\n"
               "30 COLOR 7, 0: PRINT \"Fetching latest GitHub Zen quote...\"\n"
               "40 q$ = HTTP_GET$(\"https://api.github.com/zen\")\n"
               "50 IF q$ = \"\" THEN q$ = \"Coding with CrossBASIC is pure joy.\"\n"
               "60 COLOR 14, 0: PRINT \"Quote: \"; q$\n"
               "70 d$ = \"{}\"\n"
               "80 DICT_SET d$, \"quote\", q$\n"
               "90 DICT_SET d$, \"status\", \"success\"\n"
               "100 COLOR 10, 0: PRINT \"Dictionary Payload: \"; d$\n"
               "110 COLOR -1\n";
    } else if (n == "db") {
        return "10 CLS\n"
               "20 COLOR 14, 0: PRINT \"=== EMBEDDED MICRO-DATABASE DEMO ===\"\n"
               "30 h = DB_OPEN(\"demo_users.db\")\n"
               "40 r = DB_EXEC(h, \"CREATE TABLE users (id, name, role)\")\n"
               "50 r = DB_EXEC(h, \"INSERT INTO users VALUES (1, 'Ada Lovelace', 'Pioneer')\")\n"
               "60 r = DB_EXEC(h, \"INSERT INTO users VALUES (2, 'Alan Turing', 'Scientist')\")\n"
               "70 r = DB_EXEC(h, \"INSERT INTO users VALUES (3, 'Bill Gates', 'BASIC Author')\")\n"
               "80 q$ = DB_QUERY$(h, \"SELECT * FROM users\")\n"
               "90 COLOR 10, 0: PRINT \"Query Result (JSON):\"\n"
               "100 PRINT q$\n"
               "110 r = DB_CLOSE(h)\n"
               "120 COLOR -1\n";
    } else if (n == "game") {
        return "10 CLS: COLOR 14, 0: LOCATE 2, 10: PRINT \"=== CROSSBASIC TARGET BOUNCE ===\"\n"
               "20 x = 5: y = 5: dx = 1: dy = 1\n"
               "30 FOR i = 1 TO 30\n"
               "40   LOCATE y, x: COLOR 0, 0: PRINT \" \"\n"
               "50   x = x + dx: y = y + dy\n"
               "60   IF x <= 2 OR x >= 40 THEN dx = -dx\n"
               "70   IF y <= 3 OR y >= 15 THEN dy = -dy\n"
               "80   LOCATE y, x: COLOR 12, 0: PRINT \"*\"\n"
               "90   SLEEP 0.05\n"
               "100 NEXT i\n"
               "110 LOCATE 16, 1: COLOR -1: PRINT \"Demo complete!\"\n";
    }
    return "";
}

// ----------------------------------------------------------------------------
// FULL-SCREEN TUI EDITOR
// ----------------------------------------------------------------------------
static bool runTuiEditor(std::vector<std::string>& lines, const std::string& title, const std::string& savePath = "") {
    if (lines.empty()) lines.push_back("");
    int curRow = 0;
    int curCol = 0;
    int topRow = 0;
    bool modified = false;

    int screenRows = 24;
    int screenCols = 80;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
        screenRows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        screenCols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    }
#endif
    int textRows = screenRows > 4 ? screenRows - 2 : 20;

    auto saveToDisk = [&]() {
        if (!savePath.empty()) {
            std::ofstream ofile(savePath);
            for (const auto& l : lines) ofile << l << "\n";
            modified = false;
        }
    };

    auto refreshScreen = [&]() {
        std::string buf = "\033[H";
        buf += "\033[7m[CrossBASIC Editor - " + title + "]\033[0m\033[K\n";
        for (int i = 0; i < textRows; ++i) {
            int lineIdx = topRow + i;
            if (lineIdx < static_cast<int>(lines.size())) {
                char lnoBuf[32];
                snprintf(lnoBuf, sizeof(lnoBuf), "\033[90m%4d |\033[0m ", lineIdx + 1);
                buf += lnoBuf;
                std::string l = lines[lineIdx];
                int maxTextLen = screenCols > 8 ? screenCols - 8 : screenCols;
                if (static_cast<int>(l.size()) > maxTextLen) l = l.substr(0, maxTextLen);
                buf += highlightBasicLine(l);
            } else {
                buf += "\033[90m   ~ |\033[0m";
            }
            buf += "\033[K\n";
        }
        buf += "\033[7m Lines: " + std::to_string(lines.size()) + 
               " | Row: " + std::to_string(curRow + 1) + 
               ", Col: " + std::to_string(curCol + 1) + 
               (modified ? " [Modified]" : " [Saved]") +
               " | Ctrl+S: Save | Ctrl+Q: Exit\033[0m\033[K";
        buf += "\033[" + std::to_string(curRow - topRow + 2) + ";" + std::to_string(curCol + 8) + "H";
        std::cout << buf << std::flush;
    };

    std::cout << "\033[?25h" << std::flush;

    while (true) {
        if (curRow < topRow) topRow = curRow;
        if (curRow >= topRow + textRows) topRow = curRow - textRows + 1;
        if (curRow >= static_cast<int>(lines.size())) curRow = static_cast<int>(lines.size()) - 1;
        if (curRow < 0) curRow = 0;
        int lineLen = static_cast<int>(lines[curRow].size());
        if (curCol > lineLen) curCol = lineLen;
        if (curCol < 0) curCol = 0;

        refreshScreen();

        int ch = _getch();
        if (ch == 0 || ch == 224) {
            int code = _getch();
            if (code == 72) {
                if (curRow > 0) curRow--;
            } else if (code == 80) {
                if (curRow + 1 < static_cast<int>(lines.size())) curRow++;
            } else if (code == 75) {
                if (curCol > 0) curCol--;
                else if (curRow > 0) { curRow--; curCol = static_cast<int>(lines[curRow].size()); }
            } else if (code == 77) {
                if (curCol < static_cast<int>(lines[curRow].size())) curCol++;
                else if (curRow + 1 < static_cast<int>(lines.size())) { curRow++; curCol = 0; }
            } else if (code == 83) { // Delete
                if (curCol < static_cast<int>(lines[curRow].size())) {
                    lines[curRow].erase(curCol, 1);
                    modified = true;
                } else if (curRow + 1 < static_cast<int>(lines.size())) {
                    lines[curRow] += lines[curRow + 1];
                    lines.erase(lines.begin() + curRow + 1);
                    modified = true;
                }
            } else if (code == 71) { // Home
                curCol = 0;
            } else if (code == 79) { // End
                curCol = static_cast<int>(lines[curRow].size());
            } else if (code == 73) { // Page Up
                curRow = (curRow >= textRows) ? curRow - textRows : 0;
            } else if (code == 81) { // Page Down
                curRow = std::min(static_cast<int>(lines.size()) - 1, curRow + textRows);
            }
        } else if (ch == 17 || ch == 27) {
            break;
        } else if (ch == 19) {
            saveToDisk();
            modified = false;
        } else if (ch == 9) { // Tab
            lines[curRow].insert(curCol, "  ");
            curCol += 2;
            modified = true;
        } else if (ch == 13 || ch == 10) {
            std::string rest = lines[curRow].substr(curCol);
            lines[curRow] = lines[curRow].substr(0, curCol);
            lines.insert(lines.begin() + curRow + 1, rest);
            curRow++;
            curCol = 0;
            modified = true;
        } else if (ch == 8) {
            if (curCol > 0) {
                lines[curRow].erase(curCol - 1, 1);
                curCol--;
                modified = true;
            } else if (curRow > 0) {
                curCol = static_cast<int>(lines[curRow - 1].size());
                lines[curRow - 1] += lines[curRow];
                lines.erase(lines.begin() + curRow);
                curRow--;
                modified = true;
            }
        } else if (ch >= 32 && ch <= 126) {
            lines[curRow].insert(curCol, 1, static_cast<char>(ch));
            curCol++;
            modified = true;
        }
    }

    std::cout << "\033[2J\033[H\033[0m" << std::flush;
    return true;
}

class VirtualMachine {
    std::vector<Instruction> code;
    std::vector<Value> dataValues;
    std::vector<std::string> symbolNames;
    size_t dataPtr = 0;

    std::vector<Value> globalVariables;
    std::unordered_map<int, ArrayData> arrays;
    std::unordered_map<int, int> virtualMemory;
    std::unordered_map<int, BasicFileHandle> openFiles;
    int optionBase = 0;
    int cursorRow = 1;
    int cursorCol = 1;
    int colorFg = 7;
    int colorBg = 0;
    int screenMode = 0;
    bool onErrorEnabled = false;
    int onErrorTargetIp = -1;
    bool errorActive = false;
    int errorResumeIp = -1;
    int errorResumeNextIp = -1;
    int lastErrorCode = 0;
    int lastErrorLine = 0;
    std::string lastErrorMessage;
    
    struct CallFrame {
        int returnIp = -1;
        std::vector<std::pair<int, Value>> savedVars;
    };
    std::vector<Value> stack;
    std::vector<size_t> callStack;
    std::vector<CallFrame> callFrames;
    std::vector<VMForLoop> forLoopStack;
    struct VMForEachLoop {
        int varIdx;
        std::vector<Value> items;
        size_t nextIdx;
        int startIp;
        int endIpExclusive;
    };
    std::vector<VMForEachLoop> forEachStack;
    std::unordered_map<std::string, UserTypeDefinition> userTypes;
    std::string currentDefType;
    size_t ip = 0;
    int printColumn = 0;
    double lastRndValue = 0.0;
    // Mersenne Twister PRNG: better distribution than rand(). Seeded in run().
    std::mt19937 rng;
    std::uniform_real_distribution<double> rndDist{0.0, 1.0};
    size_t maxInstructionSteps = 50000000;
    // Maximum GOSUB/CALL nesting depth. Prevents unbounded call-stack growth
    // from recursive BASIC programs exhausting memory.
    size_t maxCallStackDepth = 10000;
    std::function<bool(size_t, const Instruction&)> stepHook;
    bool stopped = false;
    size_t stopIp = 0;
    int stopLine = 0;
    bool tracing = false;
    int lastTracedLine = -1;

    void printSpaces(int count) {
        for (int i = 0; i < count; ++i) std::cout << ' ';
        printColumn += count;
    }

    // Minimal PRINT USING formatter. Supports:
    //   #   digit placeholder (##.##, ###, etc.)
    //   .   decimal point within a numeric field
    //   +   leading/trailing sign
    //   ,   thousands separator (when before the decimal point)
    //   !   first character of a string
    //   &   whole string
    // Literal characters are copied through. Extra args are ignored; missing
    // args render as empty/zero.
    std::string formatPrintUsing(const std::string& fmt, const std::vector<Value>& args, int line) {
        std::string out;
        size_t argIdx = 0;

        for (size_t i = 0; i < fmt.size();) {
            char c = fmt[i];

            // Numeric field: one or more '#' with optional '.', '+', ','.
            if (c == '#' || (c == '+' && i + 1 < fmt.size() && fmt[i + 1] == '#')) {
                bool leadingPlus = (c == '+');
                size_t fieldStart = i;
                if (leadingPlus) ++i;

                // Count integer digits and detect thousands separator.
                int intDigits = 0;
                bool thousands = false;
                while (i < fmt.size() && (fmt[i] == '#' || fmt[i] == ',')) {
                    if (fmt[i] == '#') intDigits++;
                    else thousands = true;
                    ++i;
                }
                int fracDigits = 0;
                if (i < fmt.size() && fmt[i] == '.') {
                    ++i;
                    while (i < fmt.size() && fmt[i] == '#') { fracDigits++; ++i; }
                }
                bool trailingPlus = (i < fmt.size() && fmt[i] == '+');
                if (trailingPlus) ++i;

                double val = (argIdx < args.size()) ? asDouble(args[argIdx++]) : 0.0;
                bool neg = val < 0.0;
                double absVal = std::fabs(val);

                // Format the number with the requested precision.
                std::ostringstream oss;
                oss << std::fixed << std::setprecision(fracDigits) << absVal;
                std::string num = oss.str();

                // Split into integer/fraction parts.
                size_t dot = num.find('.');
                std::string intPart = (dot == std::string::npos) ? num : num.substr(0, dot);
                std::string fracPart = (dot == std::string::npos) ? "" : num.substr(dot + 1);

                // Thousands separators.
                if (thousands) {
                    std::string grouped;
                    int cnt = 0;
                    for (int k = static_cast<int>(intPart.size()) - 1; k >= 0; --k) {
                        grouped.insert(grouped.begin(), intPart[k]);
                        if (++cnt % 3 == 0 && k > 0) grouped.insert(grouped.begin(), ',');
                    }
                    intPart = grouped;
                }

                // Pad integer part to the field width.
                int targetIntWidth = intDigits + (thousands ? (intDigits - 1) / 3 : 0);
                if (static_cast<int>(intPart.size()) < targetIntWidth) {
                    intPart.insert(intPart.begin(), targetIntWidth - intPart.size(), ' ');
                }

                std::string field = intPart;
                if (fracDigits > 0) field += "." + fracPart;

                // Sign handling.
                if (leadingPlus) field = (neg ? "-" : "+") + field;
                else if (neg) field = "-" + field;
                if (trailingPlus) field += (neg ? "-" : "+");

                out += field;
                continue;
            }

            // String field: '!' (first char) or '&' (whole string).
            if (c == '!' || c == '&') {
                ++i;
                std::string s = (argIdx < args.size()) ? valueToString(args[argIdx++]) : "";
                if (c == '!') out += s.empty() ? " " : std::string(1, s[0]);
                else out += s;
                continue;
            }

            // Literal character.
            out += c;
            ++i;
        }
        (void)line;
        return out;
    }

    void unwindForLoopsForJump(int targetIp) {
        while (!forLoopStack.empty()) {
            const auto& loop = forLoopStack.back();
            if (targetIp >= loop.startIp && targetIp < loop.endIpExclusive) {
                break;
            }
            forLoopStack.pop_back();
        }
    }

    void push(Value val) { stack.push_back(val); }
    Value pop() {
        // Fail loudly on stack underflow instead of silently returning 0.0,
        // which would mask malformed bytecode / parser bugs as wrong results.
        if (stack.empty()) {
            runtimeError("Internal stack underflow", 0);
        }
        Value val = stack.back();
        stack.pop_back();
        return val;
    }

    void setVariable(int idx, Value val) {
        if (idx >= static_cast<int>(globalVariables.size())) {
            globalVariables.resize(idx + 1, 0.0);
        }
        globalVariables[idx] = val;
    }

    bool variableExpectsString(int idx) const {
        if (idx < 0 || idx >= static_cast<int>(symbolNames.size())) return false;
        const std::string& n = symbolNames[static_cast<size_t>(idx)];
        return !n.empty() && n.back() == '$';
    }

    void assignInputFieldToVariable(int varIdx, const CsvField& field, int line, const char* opName) {
        if (variableExpectsString(varIdx)) {
            setVariable(varIdx, field.text);
            return;
        }

        size_t parsed = 0;
        try {
            double dv = std::stod(field.text, &parsed);
            if (parsed == field.text.size()) {
                setVariable(varIdx, dv);
                return;
            }
        } catch (...) {
        }

        runtimeError(std::string("Type mismatch in ") + opName + " for numeric variable", line);
    }

    Value getVariable(int idx) {
        if (idx >= 0 && idx < static_cast<int>(globalVariables.size())) {
            return globalVariables[idx];
        }
        return 0.0;
    }

    void runtimeError(const std::string& msg, int line) {
        throw RuntimeErrorSignal{msg, line};
    }

    int classifyErrorCode(const std::string& message) const {
        if (message.find("Division by zero") != std::string::npos ||
            message.find("Integer division by zero") != std::string::npos ||
            message.find("Modulo by zero") != std::string::npos) {
            return 11;
        }
        if (message.find("Array index out of bounds") != std::string::npos ||
            message.find("Array upper bound") != std::string::npos ||
            message.find("Array dimension mismatch") != std::string::npos ||
            message.find("Array is too large") != std::string::npos ||
            message.find("Out of memory while allocating array") != std::string::npos) {
            return 9;
        }
        if (message.find("Out of DATA") != std::string::npos) {
            return 4;
        }
        if (message.find("OPEN failed") != std::string::npos ||
            message.find("sandbox violation") != std::string::npos ||
            message.find("channel") != std::string::npos ||
            message.find("RANDOM") != std::string::npos ||
            message.find("FIELD") != std::string::npos ||
            message.find("GET ") != std::string::npos ||
            message.find("PUT ") != std::string::npos) {
            return 52;
        }
        return 5;
    }

    bool isNumber(const Value& val) const {
        return ::isNumber(val);
    }

    bool requireNumericUnary(const Value& val, const char* op, int line) {
        if (isNumber(val)) return true;
        runtimeError(std::string("Type mismatch in '") + op + "' operation", line);
        return false;
    }

    bool requireNumericBinary(const Value& a, const Value& b, const char* op, int line) {
        if (isNumber(a) && isNumber(b)) return true;
        runtimeError(std::string("Type mismatch in '") + op + "' operation", line);
        return false;
    }

    bool parseNumericValue(const Value& val, bool& ok) {
        ok = false;
        if (std::holds_alternative<int64_t>(val)) {
            ok = true;
            return static_cast<double>(std::get<int64_t>(val));
        }
        if (std::holds_alternative<double>(val)) {
            ok = true;
            return std::get<double>(val);
        }
        if (std::holds_alternative<bool>(val)) {
            ok = true;
            return std::get<bool>(val) ? 1.0 : 0.0;
        }
        if (std::holds_alternative<std::string>(val)) {
            const std::string& text = std::get<std::string>(val);
            std::size_t parsed = 0;
            try {
                double converted = std::stod(text, &parsed);
                if (parsed == text.size()) {
                    ok = true;
                    return converted;
                }
            } catch (...) {
            }
        }
        return 0.0;
    }

    bool compareValues(const Value& a, const Value& b, const char* op, int line, bool& result) {
        if (std::holds_alternative<int64_t>(a) && std::holds_alternative<int64_t>(b)) {
            int64_t av = std::get<int64_t>(a);
            int64_t bv = std::get<int64_t>(b);
            if (std::string(op) == "=") result = av == bv;
            else if (std::string(op) == "<") result = av < bv;
            else if (std::string(op) == ">") result = av > bv;
            else if (std::string(op) == "<=") result = av <= bv;
            else if (std::string(op) == ">=") result = av >= bv;
            else if (std::string(op) == "<>") result = av != bv;
            else result = false;
            return true;
        }

        if (isNumber(a) && isNumber(b)) {
            double av = asDouble(a);
            double bv = asDouble(b);
            if (std::string(op) == "=") result = av == bv;
            else if (std::string(op) == "<") result = av < bv;
            else if (std::string(op) == ">") result = av > bv;
            else if (std::string(op) == "<=") result = av <= bv;
            else if (std::string(op) == ">=") result = av >= bv;
            else if (std::string(op) == "<>") result = av != bv;
            else result = false;
            return true;
        }

        bool bothString = std::holds_alternative<std::string>(a) && std::holds_alternative<std::string>(b);
        if (bothString) {
            const std::string& av = std::get<std::string>(a);
            const std::string& bv = std::get<std::string>(b);
            if (std::string(op) == "=") result = av == bv;
            else if (std::string(op) == "<") result = av < bv;
            else if (std::string(op) == ">") result = av > bv;
            else if (std::string(op) == "<=") result = av <= bv;
            else if (std::string(op) == ">=") result = av >= bv;
            else if (std::string(op) == "<>") result = av != bv;
            else result = false;
            return true;
        }

        bool bothBytes = std::holds_alternative<ByteBuffer>(a) && std::holds_alternative<ByteBuffer>(b);
        if (bothBytes) {
            const auto& av = std::get<ByteBuffer>(a);
            const auto& bv = std::get<ByteBuffer>(b);
            if (std::string(op) == "=") result = av == bv;
            else if (std::string(op) == "<>") result = av != bv;
            else result = false;
            return true;
        }

        bool aNumericOk = false;
        bool bNumericOk = false;
        double av = parseNumericValue(a, aNumericOk);
        double bv = parseNumericValue(b, bNumericOk);
        if (aNumericOk && bNumericOk) {
            if (std::string(op) == "=") result = av == bv;
            else if (std::string(op) == "<") result = av < bv;
            else if (std::string(op) == ">") result = av > bv;
            else if (std::string(op) == "<=") result = av <= bv;
            else if (std::string(op) == ">=") result = av >= bv;
            else if (std::string(op) == "<>") result = av != bv;
            else result = false;
            return true;
        }

        if (std::string(op) == "<>") {
            result = true;
            return true;
        }

        result = false;
        return true;
    }

    std::vector<int> popArrayIndices(int dims) {
        std::vector<int> idx(dims, 0);
        for (int i = dims - 1; i >= 0; --i) {
            idx[i] = static_cast<int>(std::lround(asDouble(pop())));
        }
        return idx;
    }

    std::vector<int> popArrayUpperBounds(int dims) {
        std::vector<int> bounds(dims, 0);
        for (int i = dims - 1; i >= 0; --i) {
            bounds[i] = static_cast<int>(std::lround(asDouble(pop())));
        }
        return bounds;
    }

    // Array subsystem delegates to the extracted cbasic_array module, adapting
    // its error-string results to runtimeError() signals.
    int flattenArrayIndex(const ArrayData& arr, const std::vector<int>& indices, int line, bool& ok) {
        int linear = 0;
        std::string err;
        if (!flattenArrayIndexChecked(arr, indices, optionBase, linear, err)) {
            runtimeError(err, line);
            ok = false;
            return 0;
        }
        ok = true;
        return linear;
    }

    ArrayData makeArrayFromUpperBounds(const std::vector<int>& upperBounds, int line, bool& ok) {
        ArrayData arr;
        std::string err;
        if (!makeArrayFromUpperBoundsChecked(upperBounds, optionBase, arr, err)) {
            runtimeError(err, line);
            ok = false;
            return arr;
        }
        ok = true;
        return arr;
    }

    ArrayData makeImplicitArray(int dims, int line) {
        ArrayData arr;
        std::string err;
        if (!makeImplicitArrayChecked(dims, optionBase, arr, err)) {
            runtimeError(err, line);
        }
        return arr;
    }

    int asChannel(const Value& v) {
        return static_cast<int>(std::lround(asDouble(v)));
    }

    int asCheckedInt(const Value& v, int line, const char* what, int minValue, int maxValue) {
        double d = asDouble(v);
        if (!std::isfinite(d)) {
            runtimeError(std::string(what) + " must be a finite number", line);
        }
        double rounded = std::round(d);
        if (std::fabs(d - rounded) > 1e-9) {
            runtimeError(std::string(what) + " must be an integer", line);
        }
        long long ll = static_cast<long long>(rounded);
        if (ll < static_cast<long long>(minValue) || ll > static_cast<long long>(maxValue)) {
            runtimeError(std::string(what) + " is out of supported range", line);
        }
        return static_cast<int>(ll);
    }

    int asCheckedPositiveChannel(const Value& v, int line, const char* opName) {
        int channel = asCheckedInt(v, line, "Channel", 1, std::numeric_limits<int>::max());
        (void)opName;
        return channel;
    }

    static std::string trim(const std::string& s) {
        size_t first = s.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        size_t last = s.find_last_not_of(" \t\r\n");
        return s.substr(first, (last - first + 1));
    }

    static std::vector<CsvField> splitCsvSimple(const std::string& line) {
        std::vector<CsvField> fields;
        std::string cur;
        bool inQuotes = false;
        bool fieldQuoted = false;
        bool atFieldStart = true;

        for (size_t i = 0; i < line.size(); ++i) {
            char ch = line[i];
            if (ch == '"') {
                if (inQuotes && i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    i++;
                    atFieldStart = false;
                    continue;
                }

                if (!inQuotes && atFieldStart) {
                    fieldQuoted = true;
                    inQuotes = true;
                    continue;
                }

                inQuotes = !inQuotes;
                continue;
            }

            if (ch == ',' && !inQuotes) {
                CsvField f;
                f.quoted = fieldQuoted;
                f.text = fieldQuoted ? cur : trim(cur);
                fields.push_back(std::move(f));

                cur.clear();
                inQuotes = false;
                fieldQuoted = false;
                atFieldStart = true;
                continue;
            }

            cur.push_back(ch);
            if (!std::isspace(static_cast<unsigned char>(ch)) || inQuotes || !atFieldStart) {
                atFieldStart = false;
            }
        }

        CsvField f;
        f.quoted = fieldQuoted;
        f.text = fieldQuoted ? cur : trim(cur);
        fields.push_back(std::move(f));
        return fields;
    }

    static std::string toFixedWidth(std::string value, int width) {
        if (width <= 0) return "";
        if (static_cast<int>(value.size()) > width) {
            value = value.substr(0, static_cast<size_t>(width));
        } else if (static_cast<int>(value.size()) < width) {
            value.append(static_cast<size_t>(width - static_cast<int>(value.size())), ' ');
        }
        return value;
    }

    void closeChannel(int channel) {
        auto it = openFiles.find(channel);
        if (it == openFiles.end()) return;
        if (it->second.in.is_open()) it->second.in.close();
        if (it->second.out.is_open()) it->second.out.close();
        if (it->second.random.is_open()) it->second.random.close();
        openFiles.erase(it);
    }

    void closeAllChannels() {
        for (auto& kv : openFiles) {
            if (kv.second.in.is_open()) kv.second.in.close();
            if (kv.second.out.is_open()) kv.second.out.close();
            if (kv.second.random.is_open()) kv.second.random.close();
        }
        openFiles.clear();
    }

public:
    VirtualMachine() = default;
    explicit VirtualMachine(size_t stepLimit) : maxInstructionSteps(stepLimit) {}

    void setStepLimit(size_t stepLimit) {
        maxInstructionSteps = stepLimit;
    }

    void setStepHook(std::function<bool(size_t, const Instruction&)> hook) {
        stepHook = std::move(hook);
    }

    bool singleStepMode = false;
    int stepStartLine = -1;

    bool isStopped() const { return stopped; }

    void resume() {
        if (!stopped) return;
        stopped = false;
        ip = stopIp;
        executeLoop();
    }

    void step() {
        if (!stopped) return;
        stopped = false;
        ip = stopIp;
        singleStepMode = true;
        stepStartLine = (ip < code.size()) ? code[ip].line : -1;
        executeLoop();
    }

    void dumpVariables() const {
        std::cout << "--- ACTIVE VARIABLES ---\n";
        int count = 0;
        for (size_t i = 0; i < symbolNames.size() && i < globalVariables.size(); ++i) {
            std::string valStr = valueToString(globalVariables[i]);
            if (valStr != "0" && !valStr.empty()) {
                std::cout << "  " << symbolNames[i] << " = " << valStr << "\n";
                count++;
            }
        }
        std::cout << count << " variable(s) active.\n";
    }

    void run(std::vector<Instruction> bytecode, std::vector<Value> staticData, const std::vector<std::string>& symbols) {
        closeAllChannels();
        code = std::move(bytecode);
        dataValues = std::move(staticData);
        symbolNames = symbols;
        dataPtr = 0;
        ip = 0;
        stopped = false;
        stopIp = 0;
        stopLine = 0;
        tracing = false;
        lastTracedLine = -1;
        stack.clear();
        callStack.clear();
        forLoopStack.clear();
        globalVariables.assign(symbolNames.size(), 0.0);
        arrays.clear();
        optionBase = 0;
        cursorRow = 1;
        cursorCol = 1;
        colorFg = 7;
        colorBg = 0;
        screenMode = 0;
        onErrorEnabled = false;
        onErrorTargetIp = -1;
        errorActive = false;
        errorResumeIp = -1;
        errorResumeNextIp = -1;
        lastErrorCode = 0;
        lastErrorLine = 0;
        printColumn = 0;
        // Seed the PRNG once per run from the system clock.
        rng.seed(static_cast<unsigned int>(std::time(nullptr)) ^
                 static_cast<unsigned int>(std::chrono::high_resolution_clock::now().time_since_epoch().count()));

        executeLoop();
    }

    void executeLoop() {
        size_t stepCount = 0;

        while (ip < code.size()) {
            const auto& instr = code[ip];

            try {
            ++stepCount;
            if (maxInstructionSteps > 0 && stepCount > maxInstructionSteps) {
                runtimeError("Execution limit exceeded", instr.line);
            }
            if (tracing && instr.line > 0 && instr.line != lastTracedLine) {
                std::cout << "[" << instr.line << "]";
                lastTracedLine = instr.line;
            }
            if (singleStepMode && instr.line > 0 && instr.line != stepStartLine) {
                stopped = true;
                stopIp = ip;
                stopLine = instr.line;
                singleStepMode = false;
                std::cout << "\nBreak in line " << stopLine << "\n";
                return;
            }
            if (stepHook) {
                if (!stepHook(stepCount, instr)) {
                    runtimeError("Execution interrupted by step hook", instr.line);
                }
            }
            switch (instr.op) {
                case OpCode::PUSH_VAL: push(instr.operand); break;
                case OpCode::LOAD_VAR: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    if (arrays.count(varIdx)) {
                        std::string json = "[";
                        bool first = true;
                        for (const auto& elem : arrays[varIdx].data) {
                            if (!first) json += ", ";
                            first = false;
                            if (std::holds_alternative<std::string>(elem)) {
                                json += "\"" + std::get<std::string>(elem) + "\"";
                            } else {
                                json += valueToString(elem);
                            }
                        }
                        json += "]";
                        push(json);
                    } else {
                        push(getVariable(varIdx));
                    }
                    break;
                }
                case OpCode::STORE_VAR: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    Value val = pop();
                    if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(val)) {
                        auto inst = std::get<std::shared_ptr<UserTypeInstance>>(val);
                        if (inst) val = inst->clone();
                    }
                    setVariable(varIdx, val);
                    break;
                }
                case OpCode::DEF_TYPE: {
                    std::string typeName = valueToString(instr.operand);
                    currentDefType = typeName;
                    userTypes[typeName].name = typeName;
                    userTypes[typeName].fields.clear();
                    break;
                }
                case OpCode::DEF_TYPE_FIELD: {
                    std::string fieldName = (instr.targetIp >= 0 && instr.targetIp < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targetIp] : "";
                    userTypes[currentDefType].fields.push_back({fieldName, instr.operand});
                    break;
                }
                case OpCode::END_DEF_TYPE: {
                    currentDefType.clear();
                    break;
                }
                case OpCode::INIT_UDT: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    std::string typeName = (instr.targetIp >= 0 && instr.targetIp < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targetIp] : "";
                    auto inst = std::make_shared<UserTypeInstance>();
                    inst->typeName = typeName;
                    if (userTypes.count(typeName)) {
                        for (const auto& f : userTypes[typeName].fields) {
                            inst->fields[f.name] = f.defaultValue;
                        }
                    }
                    setVariable(varIdx, inst);
                    break;
                }
                case OpCode::INIT_UDT_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    std::string typeName = (instr.targetIp >= 0 && instr.targetIp < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targetIp] : "";
                    if (arrays.count(varIdx)) {
                        for (auto& elem : arrays[varIdx].data) {
                            auto inst = std::make_shared<UserTypeInstance>();
                            inst->typeName = typeName;
                            if (userTypes.count(typeName)) {
                                for (const auto& f : userTypes[typeName].fields) {
                                    inst->fields[f.name] = f.defaultValue;
                                }
                            }
                            elem = inst;
                        }
                    }
                    break;
                }
                case OpCode::LOAD_FIELD: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    std::string fieldName = (instr.targetIp >= 0 && instr.targetIp < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targetIp] : "";
                    Value cur = getVariable(varIdx);
                    if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(cur)) {
                        auto inst = std::get<std::shared_ptr<UserTypeInstance>>(cur);
                        if (inst && inst->fields.count(fieldName)) {
                            push(inst->fields[fieldName]);
                        } else {
                            push(0.0);
                        }
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::STORE_FIELD: {
                    Value val = pop();
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    std::string fieldName = (instr.targetIp >= 0 && instr.targetIp < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targetIp] : "";
                    Value cur = getVariable(varIdx);
                    std::shared_ptr<UserTypeInstance> inst;
                    if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(cur)) {
                        inst = std::get<std::shared_ptr<UserTypeInstance>>(cur);
                    }
                    if (!inst) {
                        inst = std::make_shared<UserTypeInstance>();
                        setVariable(varIdx, inst);
                    }
                    inst->fields[fieldName] = val;
                    break;
                }
                case OpCode::LOAD_ARRAY_FIELD: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    std::string fieldName = (!instr.targets.empty() && instr.targets[0] >= 0 && instr.targets[0] < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targets[0]] : "";
                    if (dims <= 0) {
                        runtimeError("Array reference requires at least one subscript", instr.line);
                        push(0.0);
                        break;
                    }
                    auto indices = popArrayIndices(dims);
                    if (!arrays.count(varIdx)) {
                        arrays[varIdx] = makeImplicitArray(dims, instr.line);
                    }
                    auto& arr = arrays[varIdx];
                    bool ok = false;
                    int linear = flattenArrayIndex(arr, indices, instr.line, ok);
                    if (ok) {
                        Value& elem = arr.data[linear];
                        if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(elem)) {
                            auto inst = std::get<std::shared_ptr<UserTypeInstance>>(elem);
                            if (inst && inst->fields.count(fieldName)) {
                                push(inst->fields[fieldName]);
                            } else {
                                push(0.0);
                            }
                        } else {
                            push(0.0);
                        }
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::STORE_ARRAY_FIELD: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    std::string fieldName = (!instr.targets.empty() && instr.targets[0] >= 0 && instr.targets[0] < static_cast<int>(symbolNames.size())) ? symbolNames[instr.targets[0]] : "";
                    Value val = pop();
                    if (dims <= 0) {
                        runtimeError("Array assignment requires at least one subscript", instr.line);
                        break;
                    }
                    auto indices = popArrayIndices(dims);
                    if (!arrays.count(varIdx)) {
                        arrays[varIdx] = makeImplicitArray(dims, instr.line);
                    }
                    auto& arr = arrays[varIdx];
                    bool ok = false;
                    int linear = flattenArrayIndex(arr, indices, instr.line, ok);
                    if (ok) {
                        Value& elem = arr.data[linear];
                        std::shared_ptr<UserTypeInstance> inst;
                        if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(elem)) {
                            inst = std::get<std::shared_ptr<UserTypeInstance>>(elem);
                        }
                        if (!inst) {
                            inst = std::make_shared<UserTypeInstance>();
                            elem = inst;
                        }
                        inst->fields[fieldName] = val;
                    }
                    break;
                }
                case OpCode::SET_OPTION_BASE: {
                    int base = static_cast<int>(asDouble(instr.operand));
                    if (base == 0 || base == 1) {
                        optionBase = base;
                    } else {
                        runtimeError("OPTION BASE only supports 0 or 1", instr.line);
                    }
                    break;
                }
                case OpCode::ERASE_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    arrays.erase(varIdx);
                    break;
                }
                case OpCode::SET_ON_ERROR: {
                    if (asDouble(instr.operand) == 0.0 || instr.targetIp < 0) {
                        onErrorEnabled = false;
                        onErrorTargetIp = -1;
                    } else {
                        onErrorEnabled = true;
                        onErrorTargetIp = instr.targetIp;
                    }
                    break;
                }
                case OpCode::RESUME_ERROR: {
                    if (!errorActive) {
                        runtimeError("RESUME without active error handler", instr.line);
                    }
                    int mode = static_cast<int>(std::lround(asDouble(instr.operand)));
                    int target = -1;
                    if (mode == 0) target = errorResumeIp;
                    else if (mode == 1) target = errorResumeNextIp;
                    else if (mode == 2) target = instr.targetIp;

                    if (target < 0 || target >= static_cast<int>(code.size())) {
                        runtimeError("RESUME target is invalid", instr.line);
                    }

                    errorActive = false;
                    unwindForLoopsForJump(target);
                    ip = static_cast<size_t>(target);
                    continue;
                }
                case OpCode::FILE_OPEN: {
                    int recLen = 128;
                    if (instr.targetIp == 3) {
                        recLen = asCheckedInt(pop(), instr.line, "Record length", 1, 1 << 20);
                        if (recLen <= 0) {
                            runtimeError("OPEN FOR RANDOM LEN must be positive", instr.line);
                        }
                    }
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "OPEN");
                    std::string filename = valueToString(pop());
                    std::string sandboxedPath;
                    std::string sandboxError;
                    if (!resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
                        runtimeError("OPEN sandbox violation: " + sandboxError, instr.line);
                    }
                    closeChannel(channel);

                    BasicFileHandle handle;
                    if (instr.targetIp == 0) {
                        handle.in.open(sandboxedPath);
                        handle.forInput = handle.in.is_open();
                        if (!handle.forInput) runtimeError("OPEN failed for INPUT: " + sandboxedPath, instr.line);
                    } else if (instr.targetIp == 1) {
                        handle.out.open(sandboxedPath, std::ios::out | std::ios::trunc);
                        handle.forOutput = handle.out.is_open();
                        if (!handle.forOutput) runtimeError("OPEN failed for OUTPUT: " + sandboxedPath, instr.line);
                    } else if (instr.targetIp == 2) {
                        handle.out.open(sandboxedPath, std::ios::out | std::ios::app);
                        handle.forOutput = handle.out.is_open();
                        if (!handle.forOutput) runtimeError("OPEN failed for APPEND: " + sandboxedPath, instr.line);
                    } else if (instr.targetIp == 3) {
                        handle.random.open(sandboxedPath, std::ios::in | std::ios::out | std::ios::binary);
                        if (!handle.random.is_open()) {
                            std::ofstream createFile(sandboxedPath, std::ios::out | std::ios::binary);
                            createFile.close();
                            handle.random.open(sandboxedPath, std::ios::in | std::ios::out | std::ios::binary);
                        }
                        handle.forRandom = handle.random.is_open();
                        handle.recordLen = recLen;
                        handle.currentRecord = 1;
                        if (!handle.forRandom) runtimeError("OPEN failed for RANDOM: " + sandboxedPath, instr.line);
                    } else if (instr.targetIp == 4) {
                        handle.random.open(sandboxedPath, std::ios::in | std::ios::out | std::ios::binary);
                        if (!handle.random.is_open()) {
                            std::ofstream createFile(sandboxedPath, std::ios::out | std::ios::binary);
                            createFile.close();
                            handle.random.open(sandboxedPath, std::ios::in | std::ios::out | std::ios::binary);
                        }
                        handle.forBinary = handle.random.is_open();
                        handle.forRandom = handle.forBinary;
                        if (!handle.forBinary) runtimeError("OPEN failed for BINARY: " + sandboxedPath, instr.line);
                    } else {
                        runtimeError("Unsupported OPEN mode", instr.line);
                    }

                    if (handle.forInput || handle.forOutput || handle.forRandom || handle.forBinary) {
                        openFiles[channel] = std::move(handle);
                    }
                    break;
                }
                case OpCode::FILE_CLOSE: {
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "CLOSE");
                    closeChannel(channel);
                    break;
                }
                case OpCode::CMD_KILL: {
                    std::string filename = valueToString(pop());
                    std::string sandboxedPath;
                    std::string sandboxError;
                    if (!resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
                        runtimeError("KILL sandbox violation: " + sandboxError, instr.line);
                    }
                    std::remove(sandboxedPath.c_str());
                    break;
                }
                case OpCode::FILE_CLOSE_ALL: {
                    closeAllChannels();
                    break;
                }
                case OpCode::FILE_PRINT: {
                    int itemCount = instr.targetIp;
                    int trailingSep = asCheckedInt(instr.operand, instr.line, "PRINT# separator", 0, 2);
                    std::vector<Value> items;
                    items.reserve(static_cast<size_t>(itemCount));
                    for (int i = 0; i < itemCount; ++i) {
                        items.push_back(pop());
                    }
                    std::reverse(items.begin(), items.end());
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "PRINT#");

                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forOutput || !it->second.out.is_open()) {
                        runtimeError("PRINT# channel is not open for output", instr.line);
                        break;
                    }

                    for (int i = 0; i < itemCount; ++i) {
                        int sep = 0;
                        if (i > 0 && i < static_cast<int>(instr.targets.size())) {
                            sep = instr.targets[static_cast<size_t>(i)];
                        }
                        if (i > 0) {
                            if (sep == 2) it->second.out << ',';
                            else if (sep == 0) it->second.out << ' ';
                        }
                        it->second.out << valueToString(items[static_cast<size_t>(i)]);
                    }
                    if (trailingSep == 0) it->second.out << "\n";
                    break;
                }
                case OpCode::FILE_INPUT: {
                    int varCount = instr.targetIp;
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "INPUT#");

                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forInput || !it->second.in.is_open()) {
                        runtimeError("INPUT# channel is not open for input", instr.line);
                        break;
                    }

                    std::string line;
                    if (!std::getline(it->second.in, line)) {
                        for (int i = 0; i < varCount && i < static_cast<int>(instr.targets.size()); ++i) {
                            setVariable(instr.targets[static_cast<size_t>(i)], "");
                        }
                        runtimeError("INPUT# reached end-of-file", instr.line);
                    }

                    auto fields = splitCsvSimple(line);
                    for (int i = 0; i < varCount && i < static_cast<int>(instr.targets.size()); ++i) {
                        CsvField field = (i < static_cast<int>(fields.size())) ? fields[static_cast<size_t>(i)] : CsvField{"", false};
                        assignInputFieldToVariable(instr.targets[static_cast<size_t>(i)], field, instr.line, "INPUT#");
                    }
                    break;
                }
                case OpCode::FILE_RANDOM_FIELD: {
                    int fieldCount = instr.targetIp;
                    if (fieldCount <= 0) {
                        runtimeError("FIELD requires at least one field binding", instr.line);
                    }
                    std::vector<int> lengths(fieldCount, 0);
                    for (int i = fieldCount - 1; i >= 0; --i) {
                        lengths[i] = asCheckedInt(pop(), instr.line, "FIELD length", 0, 1 << 20);
                    }
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "FIELD");

                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forRandom || !it->second.random.is_open()) {
                        runtimeError("FIELD channel is not open for random access", instr.line);
                    }
                    if (static_cast<int>(instr.targets.size()) != fieldCount) {
                        runtimeError("FIELD metadata mismatch", instr.line);
                    }

                    it->second.fields.clear();
                    int offset = 0;
                    for (int i = 0; i < fieldCount; ++i) {
                        int len = lengths[i];
                        if (len < 0) len = 0;
                        BasicFileHandle::FieldBinding fb;
                        fb.varIdx = instr.targets[static_cast<size_t>(i)];
                        fb.length = len;
                        fb.offset = offset;
                        it->second.fields.push_back(fb);
                        offset += len;
                    }
                    if (offset > it->second.recordLen) {
                        runtimeError("FIELD total width exceeds OPEN LEN record size", instr.line);
                    }
                    break;
                }
                case OpCode::FILE_RANDOM_GET: {
                    int recordNum = -1;
                    if (asDouble(instr.operand) != 0.0) {
                        recordNum = asCheckedInt(pop(), instr.line, "GET record", 1, std::numeric_limits<int>::max());
                    }
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "GET");

                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forRandom || !it->second.random.is_open()) {
                        runtimeError("GET channel is not open for random access", instr.line);
                    }
                    if (it->second.fields.empty()) {
                        runtimeError("GET requires FIELD bindings for this channel", instr.line);
                    }

                    if (recordNum <= 0) recordNum = static_cast<int>(it->second.currentRecord);
                    if (recordNum <= 0) recordNum = 1;
                    it->second.currentRecord = static_cast<long long>(recordNum);

                    long long offset = static_cast<long long>(recordNum - 1) * it->second.recordLen;
                    it->second.random.clear();
                    it->second.random.seekg(offset, std::ios::beg);
                    std::string buffer(static_cast<size_t>(it->second.recordLen), ' ');
                    it->second.random.read(&buffer[0], it->second.recordLen);
                    std::streamsize got = it->second.random.gcount();
                    if (got < it->second.recordLen) {
                        for (int i = static_cast<int>(got); i < it->second.recordLen; ++i) buffer[static_cast<size_t>(i)] = ' ';
                    }

                    for (const auto& fb : it->second.fields) {
                        if (fb.offset < 0 || fb.length < 0) continue;
                        if (fb.offset + fb.length > static_cast<int>(buffer.size())) continue;
                        std::string raw = buffer.substr(static_cast<size_t>(fb.offset), static_cast<size_t>(fb.length));
                        setVariable(fb.varIdx, trim(raw));
                    }
                    it->second.currentRecord = static_cast<long long>(recordNum) + 1;
                    break;
                }
                case OpCode::FILE_RANDOM_PUT: {
                    int recordNum = -1;
                    if (asDouble(instr.operand) != 0.0) {
                        recordNum = asCheckedInt(pop(), instr.line, "PUT record", 1, std::numeric_limits<int>::max());
                    }
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "PUT");

                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forRandom || !it->second.random.is_open()) {
                        runtimeError("PUT channel is not open for random access", instr.line);
                    }
                    if (it->second.fields.empty()) {
                        runtimeError("PUT requires FIELD bindings for this channel", instr.line);
                    }

                    if (recordNum <= 0) recordNum = static_cast<int>(it->second.currentRecord);
                    if (recordNum <= 0) recordNum = 1;
                    it->second.currentRecord = static_cast<long long>(recordNum);

                    std::string buffer(static_cast<size_t>(it->second.recordLen), ' ');
                    for (const auto& fb : it->second.fields) {
                        if (fb.offset < 0 || fb.length <= 0) continue;
                        if (fb.offset + fb.length > static_cast<int>(buffer.size())) continue;
                        std::string value = valueToString(getVariable(fb.varIdx));
                        std::string fixed = toFixedWidth(value, fb.length);
                        for (int i = 0; i < fb.length; ++i) {
                            buffer[static_cast<size_t>(fb.offset + i)] = fixed[static_cast<size_t>(i)];
                        }
                    }

                    long long offset = static_cast<long long>(recordNum - 1) * it->second.recordLen;
                    it->second.random.clear();
                    it->second.random.seekp(offset, std::ios::beg);
                    it->second.random.write(buffer.data(), it->second.recordLen);
                    it->second.random.flush();
                    it->second.currentRecord = static_cast<long long>(recordNum) + 1;
                    break;
                }
                case OpCode::CMD_CLS: {
                    std::cout << "\x1B[2J\x1B[H" << std::flush;
                    printColumn = 0;
                    cursorRow = 1;
                    cursorCol = 1;
                    break;
                }
                case OpCode::CMD_LOCATE: {
                    int col = static_cast<int>(std::lround(asDouble(pop())));
                    int row = static_cast<int>(std::lround(asDouble(pop())));
                    if (row < 1) row = 1;
                    if (col < 1) col = 1;
                    cursorRow = row;
                    cursorCol = col;
                    printColumn = col - 1;
                    std::cout << "\x1B[" << row << ";" << col << "H" << std::flush;
                    break;
                }
                case OpCode::CMD_COLOR: {
                    int bg = static_cast<int>(std::lround(asDouble(pop())));
                    int fg = static_cast<int>(std::lround(asDouble(pop())));
                    colorFg = fg;
                    if (bg >= 0) colorBg = bg;
                    static const int fgMap[16] = { 30, 34, 32, 36, 31, 35, 33, 37, 90, 94, 92, 96, 91, 95, 93, 97 };
                    static const int bgMap[16] = { 40, 44, 42, 46, 41, 45, 43, 47, 100, 104, 102, 106, 101, 105, 103, 107 };
                    if (fg < 0) {
                        std::cout << "\x1B[0m" << std::flush;
                    } else {
                        int fgCode = (fg >= 0 && fg < 16) ? fgMap[fg] : 37;
                        std::cout << "\x1B[" << fgCode;
                        if (bg >= 0 && bg < 16) {
                            std::cout << ";" << bgMap[bg];
                        }
                        std::cout << "m" << std::flush;
                    }
                    break;
                }
                case OpCode::CMD_SCREEN: {
                    screenMode = static_cast<int>(std::lround(asDouble(pop())));
                    break;
                }
                case OpCode::CMD_PSET: {
                    int color = (instr.targetIp >= 3) ? static_cast<int>(std::lround(asDouble(pop()))) : colorFg;
                    int y = static_cast<int>(std::lround(asDouble(pop())));
                    int x = static_cast<int>(std::lround(asDouble(pop())));
                    int key = ((x & 0xFFFF) << 16) ^ (y & 0xFFFF);
                    virtualMemory[0x10000000 ^ key] = color;
                    break;
                }
                case OpCode::CMD_LINE: {
                    int color = (instr.targetIp >= 5) ? static_cast<int>(std::lround(asDouble(pop()))) : colorFg;
                    int y2 = static_cast<int>(std::lround(asDouble(pop())));
                    int x2 = static_cast<int>(std::lround(asDouble(pop())));
                    int y1 = static_cast<int>(std::lround(asDouble(pop())));
                    int x1 = static_cast<int>(std::lround(asDouble(pop())));
                    virtualMemory[0x20000001] = x1;
                    virtualMemory[0x20000002] = y1;
                    virtualMemory[0x20000003] = x2;
                    virtualMemory[0x20000004] = y2;
                    virtualMemory[0x20000005] = color;
                    break;
                }
                case OpCode::CMD_PLAY: {
                    std::string score = valueToString(pop());
                    virtualMemory[0x30000001] = static_cast<int>(score.size());
                    break;
                }
                case OpCode::CMD_SOUND: {
                    int duration = static_cast<int>(std::lround(asDouble(pop())));
                    int freq = static_cast<int>(std::lround(asDouble(pop())));
                    virtualMemory[0x30000002] = freq;
                    virtualMemory[0x30000003] = duration;
                    break;
                }
                case OpCode::CMD_STOP: {
                    stopped = true;
                    stopIp = ip + 1;
                    stopLine = instr.line;
                    std::cout << "\nBreak in line " << stopLine << "\n";
                    return;
                }
                case OpCode::CMD_TRON: { tracing = true; break; }
                case OpCode::CMD_TROFF: { tracing = false; break; }
                case OpCode::CMD_WRITE: {
                    int count = static_cast<int>(asDouble(instr.operand));
                    std::vector<Value> vals(count);
                    for (int i = count - 1; i >= 0; --i) vals[i] = pop();
                    for (int i = 0; i < count; ++i) {
                        if (std::holds_alternative<std::string>(vals[i])) {
                            std::cout << "\"" << std::get<std::string>(vals[i]) << "\"";
                        } else {
                            std::cout << valueToString(vals[i]);
                        }
                        if (i + 1 < count) std::cout << ",";
                    }
                    std::cout << "\n";
                    printColumn = 0;
                    break;
                }
                case OpCode::CMD_WRITE_FILE: {
                    int count = static_cast<int>(asDouble(instr.operand));
                    std::vector<Value> vals(count);
                    for (int i = count - 1; i >= 0; --i) vals[i] = pop();
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "WRITE#");
                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forOutput || !it->second.out.is_open()) {
                        runtimeError("File channel is not open for output", instr.line);
                    }
                    for (int i = 0; i < count; ++i) {
                        if (std::holds_alternative<std::string>(vals[i])) {
                            it->second.out << "\"" << std::get<std::string>(vals[i]) << "\"";
                        } else {
                            it->second.out << valueToString(vals[i]);
                        }
                        if (i + 1 < count) it->second.out << ",";
                    }
                    it->second.out << "\n";
                    break;
                }
                case OpCode::LINE_INPUT: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    bool prompt = (instr.targetIp != 0);
                    if (prompt) {
                        std::cout << valueToString(pop());
                    } else {
                        std::cout << "? ";
                    }
                    std::string userLine;
                    std::getline(std::cin, userLine);
                    setVariable(varIdx, userLine);
                    break;
                }
                case OpCode::LINE_INPUT_FILE: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "LINE INPUT#");
                    auto it = openFiles.find(channel);
                    if (it == openFiles.end() || !it->second.forInput || !it->second.in.is_open()) {
                        runtimeError("File channel is not open for input", instr.line);
                    }
                    std::string lineStr;
                    if (std::getline(it->second.in, lineStr)) {
                        setVariable(varIdx, lineStr);
                    } else {
                        setVariable(varIdx, "");
                    }
                    break;
                }
                case OpCode::FN_HEX: {
                    long long n = static_cast<long long>(std::lround(asDouble(pop())));
                    std::stringstream ss;
                    ss << std::uppercase << std::hex << n;
                    push(ss.str());
                    break;
                }
                case OpCode::FN_OCT: {
                    long long n = static_cast<long long>(std::lround(asDouble(pop())));
                    std::stringstream ss;
                    ss << std::oct << n;
                    push(ss.str());
                    break;
                }
                case OpCode::FN_FIX: {
                    double x = asDouble(pop());
                    push(x >= 0.0 ? std::floor(x) : std::ceil(x));
                    break;
                }
                case OpCode::FN_CINT: {
                    double x = asDouble(pop());
                    push(std::round(x));
                    break;
                }
                case OpCode::FN_LOF: {
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "LOF");
                    auto it = openFiles.find(channel);
                    if (it == openFiles.end()) {
                        runtimeError("Channel not open in LOF", instr.line);
                        push(0.0);
                        break;
                    }
                    long long sz = 0;
                    if (it->second.forInput && it->second.in.is_open()) {
                        auto cur = it->second.in.tellg();
                        it->second.in.seekg(0, std::ios::end);
                        sz = it->second.in.tellg();
                        it->second.in.seekg(cur);
                    } else if (it->second.forRandom && it->second.random.is_open()) {
                        auto cur = it->second.random.tellg();
                        it->second.random.seekg(0, std::ios::end);
                        sz = it->second.random.tellg();
                        it->second.random.seekg(cur);
                    }
                    push(static_cast<double>(sz));
                    break;
                }
                case OpCode::CMD_SLEEP: {
                    double sec = asDouble(pop());
                    stepCount = 0; // Reset execution step limit for interactive/daemon loops
                    if (sec > 0.0) {
                        DWORD ms = static_cast<DWORD>(std::lround(sec * 1000.0));
                        Sleep(ms);
                    }
                    break;
                }
                case OpCode::SWAP_VARS: {
                    int idx1 = static_cast<int>(asDouble(instr.operand));
                    int idx2 = instr.targetIp;
                    Value v1 = getVariable(idx1);
                    Value v2 = getVariable(idx2);
                    setVariable(idx1, v2);
                    setVariable(idx2, v1);
                    break;
                }
                case OpCode::RANDOMIZE_RND: {
                    double seedVal = asDouble(pop());
                    unsigned int seed = static_cast<unsigned int>(std::abs(std::lround(seedVal)));
                    if (seed == 0) seed = static_cast<unsigned int>(std::time(nullptr));
                    rng.seed(seed);
                    break;
                }
                case OpCode::EXIT_FOR: {
                    if (!forEachStack.empty()) forEachStack.pop_back();
                    else if (!forLoopStack.empty()) forLoopStack.pop_back();
                    if (instr.targetIp >= 0) { ip = instr.targetIp; continue; }
                    break;
                }
                case OpCode::DIM_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    if (dims <= 0) {
                        runtimeError("DIM requires at least one dimension", instr.line);
                        break;
                    }
                    auto upperBounds = popArrayUpperBounds(dims);
                    bool ok = false;
                    ArrayData arr = makeArrayFromUpperBounds(upperBounds, instr.line, ok);
                    if (ok) arrays[varIdx] = std::move(arr);
                    break;
                }
                case OpCode::LOAD_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    if (dims <= 0) {
                        runtimeError("Array reference requires at least one subscript", instr.line);
                        push(0.0);
                        break;
                    }
                    auto indices = popArrayIndices(dims);
                    if (!arrays.count(varIdx)) {
                        arrays[varIdx] = makeImplicitArray(dims, instr.line);
                    }
                    auto& arr = arrays[varIdx];
                    bool ok = false;
                    int linear = flattenArrayIndex(arr, indices, instr.line, ok);
                    if (ok) push(arr.data[linear]);
                    else push(0.0);
                    break;
                }
                case OpCode::STORE_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    Value val = pop();
                    if (dims <= 0) {
                        runtimeError("Array assignment requires at least one subscript", instr.line);
                        break;
                    }
                    auto indices = popArrayIndices(dims);
                    if (!arrays.count(varIdx)) {
                        arrays[varIdx] = makeImplicitArray(dims, instr.line);
                    }

                    auto& arr = arrays[varIdx];
                    bool ok = false;
                    int linear = flattenArrayIndex(arr, indices, instr.line, ok);
                    if (ok) arr.data[linear] = val;
                    break;
                }
                case OpCode::ADD: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<int64_t>(a) && std::holds_alternative<int64_t>(b)) {
                        int64_t ia = std::get<int64_t>(a);
                        int64_t ib = std::get<int64_t>(b);
                        if ((ib > 0 && ia > std::numeric_limits<int64_t>::max() - ib) ||
                            (ib < 0 && ia < std::numeric_limits<int64_t>::min() - ib)) {
                            push(static_cast<double>(ia) + static_cast<double>(ib));
                        } else {
                            push(ia + ib);
                        }
                    } else if (isNumber(a) && isNumber(b)) {
                        push(asDouble(a) + asDouble(b));
                    } else if (std::holds_alternative<std::string>(a) || std::holds_alternative<std::string>(b)) {
                        push(valueToString(a) + valueToString(b));
                    } else {
                        runtimeError("Type mismatch in '+' operation", instr.line);
                        push(0.0);
                    }
                    break;
                }
                case OpCode::SUB: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<int64_t>(a) && std::holds_alternative<int64_t>(b)) {
                        int64_t ia = std::get<int64_t>(a);
                        int64_t ib = std::get<int64_t>(b);
                        if ((ib < 0 && ia > std::numeric_limits<int64_t>::max() + ib) ||
                            (ib > 0 && ia < std::numeric_limits<int64_t>::min() + ib)) {
                            push(static_cast<double>(ia) - static_cast<double>(ib));
                        } else {
                            push(ia - ib);
                        }
                    } else if (requireNumericBinary(a, b, "-", instr.line)) {
                        push(asDouble(a) - asDouble(b));
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::MUL: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<int64_t>(a) && std::holds_alternative<int64_t>(b)) {
                        int64_t ia = std::get<int64_t>(a);
                        int64_t ib = std::get<int64_t>(b);
                        bool ovf = false;
                        if (ia > 0 && ib > 0 && ia > std::numeric_limits<int64_t>::max() / ib) ovf = true;
                        else if (ia > 0 && ib < 0 && ib < std::numeric_limits<int64_t>::min() / ia) ovf = true;
                        else if (ia < 0 && ib > 0 && ia < std::numeric_limits<int64_t>::min() / ib) ovf = true;
                        else if (ia < 0 && ib < 0 && ia < std::numeric_limits<int64_t>::max() / ib) ovf = true;
                        if (ovf) push(static_cast<double>(ia) * static_cast<double>(ib));
                        else push(ia * ib);
                    } else if (requireNumericBinary(a, b, "*", instr.line)) {
                        push(asDouble(a) * asDouble(b));
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::POW: {
                    Value b = pop(), a = pop();
                    if (requireNumericBinary(a, b, "^", instr.line)) push(std::pow(asDouble(a), asDouble(b)));
                    else push(0.0);
                    break;
                }
                case OpCode::DIV: {
                    Value b = pop(), a = pop();
                    if (!requireNumericBinary(a, b, "/", instr.line)) { push(0.0); break; }
                    double divisor = asDouble(b);
                    if (divisor == 0.0) { runtimeError("Division by zero", instr.line); push(0.0); }
                    else push(asDouble(a) / divisor);
                    break;
                }
                case OpCode::INT_DIV: {
                    Value b = pop(), a = pop();
                    if (!requireNumericBinary(a, b, "\\", instr.line)) { push(0.0); break; }
                    int64_t divisor = asInt64(b);
                    if (divisor == 0) { runtimeError("Integer division by zero", instr.line); push(static_cast<int64_t>(0)); }
                    else push(static_cast<int64_t>(asInt64(a) / divisor));
                    break;
                }
                case OpCode::MODULO: {
                    Value b = pop(), a = pop();
                    if (!requireNumericBinary(a, b, "MOD", instr.line)) { push(0.0); break; }
                    if (std::holds_alternative<int64_t>(a) && std::holds_alternative<int64_t>(b)) {
                        int64_t divisor = std::get<int64_t>(b);
                        if (divisor == 0) { runtimeError("Modulo by zero", instr.line); push(static_cast<int64_t>(0)); }
                        else push(static_cast<int64_t>(std::get<int64_t>(a) % divisor));
                    } else {
                        double divisor = asDouble(b);
                        if (divisor == 0.0) { runtimeError("Modulo by zero", instr.line); push(0.0); }
                        else push(std::fmod(asDouble(a), divisor));
                    }
                    break;
                }
                case OpCode::NEGATE: {
                    Value v = pop();
                    if (std::holds_alternative<int64_t>(v)) {
                        push(-std::get<int64_t>(v));
                    } else if (requireNumericUnary(v, "unary -", instr.line)) {
                        push(-asDouble(v));
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::CMP_EQ: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, "=", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::CMP_LT: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, "<", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::CMP_GT: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, ">", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::CMP_LE: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, "<=", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::CMP_GE: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, ">=", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::CMP_NE: {
                    Value b = pop(), a = pop();
                    bool cmpResult = false;
                    compareValues(a, b, "<>", instr.line, cmpResult);
                    push(cmpResult ? -1.0 : 0.0);
                    break;
                }
                case OpCode::LOGICAL_AND: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<bool>(a) && std::holds_alternative<bool>(b)) {
                        push(std::get<bool>(a) && std::get<bool>(b));
                    } else if (isNumber(a) && isNumber(b)) {
                        push(static_cast<int64_t>(asInt64(a) & asInt64(b)));
                    } else {
                        push(valueToBool(a) && valueToBool(b));
                    }
                    break;
                }
                case OpCode::LOGICAL_OR: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<bool>(a) && std::holds_alternative<bool>(b)) {
                        push(std::get<bool>(a) || std::get<bool>(b));
                    } else if (isNumber(a) && isNumber(b)) {
                        push(static_cast<int64_t>(asInt64(a) | asInt64(b)));
                    } else {
                        push(valueToBool(a) || valueToBool(b));
                    }
                    break;
                }
                case OpCode::LOGICAL_XOR: {
                    Value b = pop(), a = pop();
                    if (std::holds_alternative<bool>(a) && std::holds_alternative<bool>(b)) {
                        push(std::get<bool>(a) != std::get<bool>(b));
                    } else if (isNumber(a) && isNumber(b)) {
                        push(static_cast<int64_t>(asInt64(a) ^ asInt64(b)));
                    } else {
                        push(valueToBool(a) != valueToBool(b));
                    }
                    break;
                }
                case OpCode::LOGICAL_NOT: {
                    Value v = pop();
                    if (std::holds_alternative<bool>(v)) {
                        push(!std::get<bool>(v));
                    } else if (isNumber(v)) {
                        push(static_cast<int64_t>(~asInt64(v)));
                    } else {
                        push(!valueToBool(v));
                    }
                    break;
                }
                case OpCode::PRINT_VAL: {
                    std::string out = valueToString(pop());
                    std::cout << out;
                    printColumn += static_cast<int>(out.size());
                    break;
                }
                case OpCode::PRINT_TAB: {
                    int nextStop = ((printColumn / 14) + 1) * 14;
                    int spaces = nextStop - printColumn;
                    if (spaces <= 0) spaces = 1;
                    printSpaces(spaces);
                    break;
                }
                case OpCode::PRINT_TAB_STOP: {
                    int targetCol = static_cast<int>(asDouble(pop()));
                    if (targetCol < 1) targetCol = 1;
                    int spaces = (targetCol - 1) - printColumn;
                    if (spaces > 0) printSpaces(spaces);
                    break;
                }
                case OpCode::PRINT_NEWLINE: std::cout << "\n"; printColumn = 0; break;
                case OpCode::PRINT_USING: {
                    int argCount = static_cast<int>(asDouble(instr.operand));
                    // Pop args (in reverse) then the format string.
                    std::vector<Value> args(argCount);
                    for (int i = argCount - 1; i >= 0; --i) args[i] = pop();
                    std::string fmt = valueToString(pop());
                    std::string out = formatPrintUsing(fmt, args, instr.line);
                    std::cout << out;
                    printColumn += static_cast<int>(out.size());
                    break;
                }
                case OpCode::INPUT: {
                    int mode = static_cast<int>(std::lround(asDouble(instr.operand)));
                    int varCount = instr.targetIp;

                    if (mode == 1 || mode == 2) {
                        std::string prompt = valueToString(pop());
                        std::cout << prompt;
                        if (mode == 2) {
                            std::cout << "? ";
                        }
                    } else {
                        std::cout << "? ";
                    }

                    std::string userInput;
                    std::getline(std::cin, userInput);
                    auto fields = splitCsvSimple(userInput);

                    for (int i = 0; i < varCount && i < static_cast<int>(instr.targets.size()); ++i) {
                        CsvField field = (i < static_cast<int>(fields.size())) ? fields[static_cast<size_t>(i)] : CsvField{"", false};
                        assignInputFieldToVariable(instr.targets[static_cast<size_t>(i)], field, instr.line, "INPUT");
                    }
                    break;
                }
                case OpCode::FOR_INIT: {
                    double step = asDouble(pop());
                    double limit = asDouble(pop());
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    double currentVal = asDouble(getVariable(varIdx));
                    forLoopStack.push_back({varIdx, limit, step, static_cast<int>(ip + 1), instr.targetIp});

                    bool runLoop = (step >= 0) ? (currentVal <= limit) : (currentVal >= limit);
                    if (!runLoop) {
                        forLoopStack.pop_back();
                        if (instr.targetIp >= 0) { ip = instr.targetIp; continue; }
                    }
                    break;
                }
                case OpCode::FOR_NEXT: {
                    if (!forLoopStack.empty()) {
                        auto& loop = forLoopStack.back();
                        double val = asDouble(getVariable(loop.varIdx)) + loop.step;
                        setVariable(loop.varIdx, val);

                        bool continueLoop = (loop.step >= 0) ? (val <= loop.limit) : (val >= loop.limit);
                        if (continueLoop) {
                            if (instr.targetIp >= 0) { ip = instr.targetIp; continue; }
                        } else {
                            forLoopStack.pop_back();
                        }
                    }
                    break;
                }
                case OpCode::FOR_EACH_INIT: {
                    Value coll = pop();
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    std::vector<Value> items;

                    if (std::holds_alternative<std::string>(coll)) {
                        const std::string& str = std::get<std::string>(coll);
                        size_t first = str.find_first_not_of(" \t\r\n");
                        if (first != std::string::npos && str[first] == '[') {
                            int len = jsonArrayLength(str);
                            for (int i = 0; i < len; ++i) {
                                items.push_back(jsonArrayGetAt(str, i));
                            }
                        } else {
                            int arrSym = -1;
                            for (size_t si = 0; si < symbolNames.size(); ++si) {
                                if (symbolNames[si] == str) { arrSym = static_cast<int>(si); break; }
                            }
                            if (arrSym >= 0 && arrays.count(arrSym)) {
                                for (const auto& v : arrays[arrSym].data) items.push_back(v);
                            } else {
                                std::stringstream ss(str);
                                std::string itm;
                                while (std::getline(ss, itm, ',')) {
                                    size_t f = itm.find_first_not_of(" \t\r\n");
                                    size_t l = itm.find_last_not_of(" \t\r\n");
                                    if (f != std::string::npos) items.push_back(itm.substr(f, l - f + 1));
                                    else items.push_back(std::string(""));
                                }
                            }
                        }
                    } else if (std::holds_alternative<ByteBuffer>(coll)) {
                        const auto& buf = std::get<ByteBuffer>(coll);
                        for (uint8_t b : buf) items.push_back(static_cast<int64_t>(b));
                    } else {
                        items.push_back(coll);
                    }

                    if (items.empty()) {
                        if (instr.targetIp >= 0) { ip = instr.targetIp; continue; }
                    } else {
                        setVariable(varIdx, items[0]);
                        forEachStack.push_back({varIdx, std::move(items), 1, static_cast<int>(ip + 1), instr.targetIp});
                    }
                    break;
                }
                case OpCode::FOR_EACH_NEXT: {
                    if (!forEachStack.empty()) {
                        auto& loop = forEachStack.back();
                        if (loop.nextIdx < loop.items.size()) {
                            setVariable(loop.varIdx, loop.items[loop.nextIdx++]);
                            if (instr.targetIp >= 0) { ip = instr.targetIp; continue; }
                        } else {
                            forEachStack.pop_back();
                        }
                    }
                    break;
                }
                case OpCode::READ_VAR: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    if (dataPtr < dataValues.size()) {
                        setVariable(varIdx, dataValues[dataPtr++]);
                    } else {
                        runtimeError("Out of DATA", instr.line);
                    }
                    break;
                }
                case OpCode::RESTORE_DATA: dataPtr = 0; break;
                case OpCode::POKE_MEM: {
                    int value = static_cast<int>(std::lround(asDouble(pop())));
                    int address = static_cast<int>(std::lround(asDouble(pop())));
                    if (address < 0) {
                        runtimeError("POKE address must be non-negative", instr.line);
                    } else {
                        value %= 256;
                        if (value < 0) value += 256;
                        virtualMemory[address] = value;
                    }
                    break;
                }
                case OpCode::JUMP:
                    if (instr.targetIp >= 0) {
                        unwindForLoopsForJump(instr.targetIp);
                        ip = instr.targetIp;
                        continue;
                    }
                    break;
                case OpCode::JUMP_IF_FALSE:
                    if (!valueToBool(pop())) {
                        if (instr.targetIp >= 0) {
                            unwindForLoopsForJump(instr.targetIp);
                            ip = instr.targetIp;
                            continue;
                        }
                    }
                    break;
                case OpCode::ON_GOTO: {
                    int idx = static_cast<int>(asDouble(pop())) - 1;
                    if (idx >= 0 && idx < static_cast<int>(instr.targets.size())) {
                        unwindForLoopsForJump(instr.targets[idx]);
                        ip = instr.targets[idx];
                        continue;
                    }
                    break;
                }
                case OpCode::ON_GOSUB: {
                    int idx = static_cast<int>(asDouble(pop())) - 1;
                    if (idx >= 0 && idx < static_cast<int>(instr.targets.size())) {
                        if (callStack.size() >= maxCallStackDepth) {
                            runtimeError("GOSUB/CALL nesting too deep (stack overflow)", instr.line);
                        }
                        unwindForLoopsForJump(instr.targets[idx]);
                        callStack.push_back(ip + 1);
                        ip = instr.targets[idx];
                        continue;
                    }
                    break;
                }
                case OpCode::CALL:
                    if (callStack.size() >= maxCallStackDepth) {
                        runtimeError("GOSUB/CALL nesting too deep (stack overflow)", instr.line);
                    }
                    callStack.push_back(ip + 1);
                    if (instr.targetIp >= 0) {
                        unwindForLoopsForJump(instr.targetIp);
                        ip = instr.targetIp;
                        continue;
                    }
                    break;
                case OpCode::RETURN:
                    if (!callStack.empty()) {
                        int returnIp = static_cast<int>(callStack.back());
                        callStack.pop_back();
                        if (!callFrames.empty() && callFrames.back().returnIp == returnIp) {
                            for (const auto& sv : callFrames.back().savedVars) {
                                setVariable(sv.first, sv.second);
                            }
                            callFrames.pop_back();
                        }
                        unwindForLoopsForJump(returnIp);
                        ip = static_cast<size_t>(returnIp);
                        continue;
                    }
                    break;
                case OpCode::ENTER_PROC: {
                    CallFrame frame;
                    frame.returnIp = callStack.empty() ? -1 : static_cast<int>(callStack.back());
                    for (int v : instr.targets) {
                        frame.savedVars.push_back({v, getVariable(v)});
                    }
                    callFrames.push_back(std::move(frame));
                    break;
                }
                case OpCode::REDIM_ARRAY: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int dims = instr.targetIp;
                    bool preserve = (!instr.targets.empty() && instr.targets[0] == 1);
                    std::vector<int> bounds(dims);
                    for (int i = dims - 1; i >= 0; --i) {
                        bounds[i] = static_cast<int>(asDouble(pop()));
                    }
                    std::string err;
                    if (!redimArrayChecked(arrays[varIdx], bounds, optionBase, preserve, err)) {
                        runtimeError(err, instr.line);
                    }
                    break;
                }
                case OpCode::CMD_MID_ASSIGN: {
                    int varIdx = instr.targetIp;
                    bool hasLen = (asDouble(instr.operand) > 0.5);
                    std::string repl = valueToString(pop());
                    int len = static_cast<int>(repl.size());
                    if (hasLen) len = static_cast<int>(asDouble(pop()));
                    int start = static_cast<int>(asDouble(pop()));
                    std::string currentVal = valueToString(getVariable(varIdx));
                    if (start >= 1 && start <= static_cast<int>(currentVal.size()) && len > 0) {
                        int copyLen = std::min(len, static_cast<int>(repl.size()));
                        copyLen = std::min(copyLen, static_cast<int>(currentVal.size()) - (start - 1));
                        for (int i = 0; i < copyLen; ++i) {
                            currentVal[start - 1 + i] = repl[i];
                        }
                        setVariable(varIdx, currentVal);
                    }
                    break;
                }
                case OpCode::FN_LBOUND: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int hasDim = instr.targetIp;
                    int dim = hasDim ? static_cast<int>(asDouble(pop())) : 1;
                    auto it = arrays.find(varIdx);
                    if (it == arrays.end()) push(static_cast<double>(optionBase));
                    else push(static_cast<double>(getArrayLBound(it->second, dim, optionBase)));
                    break;
                }
                case OpCode::FN_UBOUND: {
                    int varIdx = static_cast<int>(asDouble(instr.operand));
                    int hasDim = instr.targetIp;
                    int dim = hasDim ? static_cast<int>(asDouble(pop())) : 1;
                    auto it = arrays.find(varIdx);
                    if (it == arrays.end()) push(-1.0);
                    else push(static_cast<double>(getArrayUBound(it->second, dim, optionBase)));
                    break;
                }
                case OpCode::FN_FREEFILE: {
                    int nextFree = 1;
                    while (openFiles.find(nextFree) != openFiles.end() && nextFree <= 255) nextFree++;
                    push(static_cast<double>(nextFree));
                    break;
                }
                case OpCode::CMD_SHELL: {
                    std::string cmd = valueToString(pop());
                    int ret = std::system(cmd.c_str());
                    (void)ret;
                    break;
                }
                case OpCode::FN_SHELL: {
                    std::string cmd = valueToString(pop());
                    int ret = std::system(cmd.c_str());
                    push(static_cast<double>(ret));
                    break;
                }
                case OpCode::FN_EXEC: {
                    std::string cmd = valueToString(pop());
                    std::string out;
                    FILE* fp = _popen(cmd.c_str(), "r");
                    if (fp) {
                        char buf[512];
                        while (fgets(buf, sizeof(buf), fp)) {
                            out += buf;
                            if (out.size() > 16 * 1024 * 1024) break; // 16MB DoS protection limit
                        }
                        _pclose(fp);
                    }
                    push(out);
                    break;
                }
                case OpCode::FN_ENVIRON: {
                    std::string name = valueToString(pop());
                    char* val = nullptr;
                    size_t len = 0;
                    if (_dupenv_s(&val, &len, name.c_str()) == 0 && val) {
                        std::string res(val);
                        free(val);
                        push(res);
                    } else {
                        push(std::string(""));
                    }
                    break;
                }
                case OpCode::CMD_SETENV: {
                    std::string val = valueToString(pop());
                    std::string name = valueToString(pop());
                    _putenv_s(name.c_str(), val.c_str());
                    break;
                }
                case OpCode::FN_REG_GET: {
                    std::string valName = valueToString(pop());
                    std::string subKey = valueToString(pop());
                    std::string rootStr = valueToString(pop());
                    upperInPlace(rootStr);
                    HKEY hRoot = HKEY_CURRENT_USER;
                    if (rootStr == "HKLM" || rootStr == "HKEY_LOCAL_MACHINE") hRoot = HKEY_LOCAL_MACHINE;
                    else if (rootStr == "HKCU" || rootStr == "HKEY_CURRENT_USER") hRoot = HKEY_CURRENT_USER;
                    else if (rootStr == "HKCR" || rootStr == "HKEY_CLASSES_ROOT") hRoot = HKEY_CLASSES_ROOT;
                    else if (rootStr == "HKU" || rootStr == "HKEY_USERS") hRoot = HKEY_USERS;

                    HKEY hKey = NULL;
                    Value regResult = std::string("");
                    if (RegOpenKeyExA(hRoot, subKey.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
                        DWORD bufSize = 0;
                        DWORD type = 0;
                        if (RegQueryValueExA(hKey, valName.empty() ? NULL : valName.c_str(), NULL, &type, NULL, &bufSize) == ERROR_SUCCESS && bufSize > 0) {
                            std::vector<BYTE> vbuf(bufSize + 2, 0);
                            if (RegQueryValueExA(hKey, valName.empty() ? NULL : valName.c_str(), NULL, &type, vbuf.data(), &bufSize) == ERROR_SUCCESS) {
                                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                                    regResult = std::string(reinterpret_cast<char*>(vbuf.data()));
                                } else if (type == REG_DWORD && bufSize >= sizeof(DWORD)) {
                                    regResult = static_cast<int64_t>(*reinterpret_cast<DWORD*>(vbuf.data()));
                                } else if (type == REG_QWORD && bufSize >= sizeof(uint64_t)) {
                                    regResult = static_cast<int64_t>(*reinterpret_cast<uint64_t*>(vbuf.data()));
                                } else if (type == REG_BINARY) {
                                    ByteBuffer bb(vbuf.begin(), vbuf.begin() + bufSize);
                                    regResult = bb;
                                } else if (type == REG_MULTI_SZ) {
                                    std::string json = "[";
                                    const char* p = reinterpret_cast<char*>(vbuf.data());
                                    bool first = true;
                                    while (*p) {
                                        if (!first) json += ", ";
                                        first = false;
                                        json += escapeJsonString(p);
                                        p += strlen(p) + 1;
                                    }
                                    json += "]";
                                    regResult = json;
                                }
                            }
                        }
                        RegCloseKey(hKey);
                    }
                    push(regResult);
                    break;
                }
                case OpCode::FN_JSON_LEN: {
                    std::string json = valueToString(pop());
                    push(static_cast<double>(jsonArrayLength(json)));
                    break;
                }
                case OpCode::FN_JSON_GET_AT: {
                    int idx = static_cast<int>(asDouble(pop()));
                    std::string json = valueToString(pop());
                    push(jsonArrayGetAt(json, idx));
                    break;
                }
                case OpCode::FN_HTTP_STATUS: {
                    push(static_cast<double>(g_lastHttpStatus));
                    break;
                }
                case OpCode::FN_HTTP_REQUEST: {
                    std::string postData = valueToString(pop());
                    std::string headers = valueToString(pop());
                    std::string url = valueToString(pop());
                    std::string method = valueToString(pop());
                    push(httpRequest(method, url, headers, postData));
                    break;
                }
                case OpCode::FN_GET_BYTES: {
                    int count = static_cast<int>(asInt64(pop()));
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "GET_BYTES");
                    auto it = openFiles.find(channel);
                    ByteBuffer buf;
                    if (it != openFiles.end() && it->second.random.is_open() && count > 0) {
                        buf.resize(count);
                        it->second.random.read(reinterpret_cast<char*>(buf.data()), count);
                        std::streamsize actual = it->second.random.gcount();
                        if (actual < count) buf.resize(static_cast<size_t>(actual));
                    }
                    push(buf);
                    break;
                }
                case OpCode::CMD_PUT_BYTES: {
                    Value v = pop();
                    ByteBuffer bytes = asByteBuffer(v);
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "PUT_BYTES");
                    auto it = openFiles.find(channel);
                    if (it != openFiles.end() && it->second.random.is_open() && !bytes.empty()) {
                        it->second.random.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                        it->second.random.flush();
                    }
                    break;
                }
                case OpCode::FN_BYTES_TO_HEX: {
                    Value v = pop();
                    push(bytesToHex(asByteBuffer(v)));
                    break;
                }
                case OpCode::FN_HEX_TO_BYTES: {
                    std::string h = valueToString(pop());
                    push(hexToBytes(h));
                    break;
                }
                case OpCode::FN_GET_BYTE: {
                    int idx = static_cast<int>(asInt64(pop()));
                    ByteBuffer b = asByteBuffer(pop());
                    if (idx >= 0 && idx < static_cast<int>(b.size())) {
                        push(static_cast<int64_t>(b[idx]));
                    } else {
                        push(static_cast<int64_t>(0));
                    }
                    break;
                }
                case OpCode::FN_BYTE_LEN: {
                    ByteBuffer b = asByteBuffer(pop());
                    push(static_cast<int64_t>(b.size()));
                    break;
                }
                case OpCode::FN_SQRT: push(std::sqrt(asDouble(pop()))); break;
                case OpCode::FN_ABS: push(std::abs(asDouble(pop()))); break;
                case OpCode::FN_RND: {
                    double n = asDouble(pop());
                    if (n < 0.0) {
                        // RND(-n) reseeds the generator (GW-BASIC semantics).
                        rng.seed(static_cast<unsigned int>(std::llabs(static_cast<long long>(std::llround(n)))));
                        lastRndValue = rndDist(rng);
                    } else if (n > 0.0) {
                        lastRndValue = rndDist(rng);
                    }
                    // n == 0 returns the last generated value (lastRndValue).
                    push(lastRndValue);
                    break;
                }
                case OpCode::FN_INT: push(std::floor(asDouble(pop()))); break;
                case OpCode::FN_LEN: push(static_cast<double>(valueToString(pop()).length())); break;
                case OpCode::FN_POS: push(static_cast<double>(printColumn + 1)); break;
                case OpCode::FN_PEEK: {
                    int address = static_cast<int>(std::lround(asDouble(pop())));
                    if (address < 0) {
                        runtimeError("PEEK address must be non-negative", instr.line);
                        push(0.0);
                    } else {
                        auto it = virtualMemory.find(address);
                        push(static_cast<double>((it != virtualMemory.end()) ? it->second : 0));
                    }
                    break;
                }
                case OpCode::FN_USR: {
                    int address = static_cast<int>(std::lround(asDouble(pop())));
                    if (address < 0) {
                        runtimeError("USR address must be non-negative", instr.line);
                        push(0.0);
                    } else {
                        auto it = virtualMemory.find(address);
                        push(static_cast<double>((it != virtualMemory.end()) ? it->second : 0));
                    }
                    break;
                }
                case OpCode::FN_INKEY: {
                    // Non-blocking keyboard read: returns the pressed key as a
                    // one-character string, or "" if no key is pending.
                    if (_kbhit()) {
                        int ch = _getch();
                        if (ch == 0 || ch == 224) {
                            // Extended key (arrows, function keys): consume the
                            // second byte and report it as a two-char sequence.
                            int ext = _getch();
                            std::string s;
                            s.push_back('\0');
                            s.push_back(static_cast<char>(ext));
                            push(s);
                        } else {
                            push(std::string(1, static_cast<char>(ch)));
                        }
                    } else {
                        push(std::string(""));
                    }
                    break;
                }
                case OpCode::FN_ERR: {
                    push(static_cast<double>(lastErrorCode));
                    break;
                }
                case OpCode::FN_ERL: {
                    push(static_cast<double>(lastErrorLine));
                    break;
                }
                case OpCode::FN_EOF: {
                    int channel = asCheckedPositiveChannel(pop(), instr.line, "EOF");
                    auto it = openFiles.find(channel);
                    if (it == openFiles.end()) {
                        runtimeError("EOF channel is not open", instr.line);
                    }

                    if (it->second.forInput && it->second.in.is_open()) {
                        int c = it->second.in.peek();
                        push(c == std::char_traits<char>::eof() ? 1.0 : 0.0);
                    } else if (it->second.forRandom && it->second.random.is_open()) {
                        std::streampos saved = it->second.random.tellg();
                        it->second.random.clear();
                        it->second.random.seekg(0, std::ios::end);
                        std::streamoff endPos = it->second.random.tellg();
                        if (saved != std::streampos(-1)) {
                            it->second.random.seekg(saved, std::ios::beg);
                        }
                        long long nextOffset = static_cast<long long>(it->second.currentRecord - 1) * it->second.recordLen;
                        push((endPos >= 0 && nextOffset >= static_cast<long long>(endPos)) ? 1.0 : 0.0);
                    } else {
                        push(0.0);
                    }
                    break;
                }
                case OpCode::FN_LEFT: {
                    int n = static_cast<int>(asDouble(pop()));
                    std::string str = valueToString(pop());
                    if (n <= 0) push("");
                    else if (n >= static_cast<int>(str.length())) push(str);
                    else push(str.substr(0, n));
                    break;
                }
                case OpCode::FN_RIGHT: {
                    int n = static_cast<int>(asDouble(pop()));
                    std::string str = valueToString(pop());
                    if (n <= 0) push("");
                    else if (n >= static_cast<int>(str.length())) push(str);
                    else push(str.substr(str.length() - n));
                    break;
                }
                case OpCode::FN_MID: {
                    // Use 64-bit math to avoid int overflow in start+len.
                    int64_t len = static_cast<int64_t>(std::llround(asDouble(pop())));
                    int64_t start = static_cast<int64_t>(std::llround(asDouble(pop()))) - 1;
                    std::string str = valueToString(pop());
                    int64_t slen = static_cast<int64_t>(str.length());
                    if (start < 0) start = 0;
                    if (start >= slen) { push(""); break; }
                    if (len < 0 || start + len > slen) push(str.substr(static_cast<size_t>(start)));
                    else push(str.substr(static_cast<size_t>(start), static_cast<size_t>(len)));
                    break;
                }
                case OpCode::FN_CHR: {
                    int codeVal = static_cast<int>(asDouble(pop()));
                    push(std::string(1, static_cast<char>(codeVal)));
                    break;
                }
                case OpCode::FN_ASC: {
                    std::string str = valueToString(pop());
                    push(!str.empty() ? static_cast<double>(static_cast<unsigned char>(str[0])) : 0.0);
                    break;
                }
                case OpCode::FN_VAL: {
                    push(asDouble(pop()));
                    break;
                }
                case OpCode::FN_STR: {
                    push(valueToString(pop()));
                    break;
                }
                // --- Extended math functions ---
                case OpCode::FN_SIN: push(std::sin(asDouble(pop()))); break;
                case OpCode::FN_COS: push(std::cos(asDouble(pop()))); break;
                case OpCode::FN_TAN: push(std::tan(asDouble(pop()))); break;
                case OpCode::FN_ATN: push(std::atan(asDouble(pop()))); break;
                case OpCode::FN_LOG: {
                    double v = asDouble(pop());
                    if (v <= 0.0) { runtimeError("LOG of non-positive number", instr.line); push(0.0); }
                    else push(std::log(v));
                    break;
                }
                case OpCode::FN_EXP: {
                    double v = asDouble(pop());
                    if (v > 709.0) { runtimeError("EXP overflow", instr.line); push(0.0); }
                    else push(std::exp(v));
                    break;
                }
                case OpCode::FN_SGN: {
                    double v = asDouble(pop());
                    push((v > 0.0) ? 1.0 : (v < 0.0) ? -1.0 : 0.0);
                    break;
                }
                // --- Extended string functions ---
                case OpCode::FN_INSTR: {
                    // INSTR([start,] haystack, needle) -> 1-based position or 0
                    std::string needle = valueToString(pop());
                    std::string hay = valueToString(pop());
                    int64_t start = 1;
                    // start is optional; the compiler pushes it as the first arg.
                    // We detect arg count via the operand: 2 = no start, 3 = start.
                    if (static_cast<int>(asDouble(instr.operand)) == 3) {
                        start = static_cast<int64_t>(std::llround(asDouble(pop())));
                        if (start < 1) start = 1;
                    }
                    if (needle.empty() || start > static_cast<int64_t>(hay.length())) { push(0.0); break; }
                    size_t found = hay.find(needle, static_cast<size_t>(start - 1));
                    push(found == std::string::npos ? 0.0 : static_cast<double>(found + 1));
                    break;
                }
                case OpCode::FN_UCASE: {
                    std::string s = valueToString(pop());
                    upperInPlace(s);
                    push(s);
                    break;
                }
                case OpCode::FN_LCASE: {
                    std::string s = valueToString(pop());
                    std::transform(s.begin(), s.end(), s.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    push(s);
                    break;
                }
                case OpCode::FN_LTRIM: {
                    std::string s = valueToString(pop());
                    size_t p = s.find_first_not_of(" \t");
                    push(p == std::string::npos ? std::string("") : s.substr(p));
                    break;
                }
                case OpCode::FN_RTRIM: {
                    std::string s = valueToString(pop());
                    size_t p = s.find_last_not_of(" \t");
                    push(p == std::string::npos ? std::string("") : s.substr(0, p + 1));
                    break;
                }
                case OpCode::FN_TRIM: {
                    std::string s = valueToString(pop());
                    size_t first = s.find_first_not_of(" \t\r\n");
                    if (first == std::string::npos) push(std::string(""));
                    else {
                        size_t last = s.find_last_not_of(" \t\r\n");
                        push(s.substr(first, last - first + 1));
                    }
                    break;
                }
                case OpCode::FN_REPLACE: {
                    std::string repl = valueToString(pop());
                    std::string find = valueToString(pop());
                    std::string str = valueToString(pop());
                    if (!find.empty()) {
                        size_t pos = 0;
                        while ((pos = str.find(find, pos)) != std::string::npos) {
                            str.replace(pos, find.length(), repl);
                            pos += repl.length();
                        }
                    }
                    push(str);
                    break;
                }
                case OpCode::FN_JSON_GET: {
                    std::string key = valueToString(pop());
                    std::string json = valueToString(pop());
                    push(extractJsonKey(json, key));
                    break;
                }
                case OpCode::FN_HTTP_GET: {
                    std::string url = valueToString(pop());
                    push(httpGet(url));
                    break;
                }
                case OpCode::FN_HTTP_POST: {
                    std::string postData = valueToString(pop());
                    std::string url = valueToString(pop());
                    push(httpPost(url, postData));
                    break;
                }
                case OpCode::FN_DICT_SET: {
                    std::string val = valueToString(pop());
                    std::string key = valueToString(pop());
                    std::string dict = valueToString(pop());
                    push(dictSet(dict, key, val));
                    break;
                }
                case OpCode::FN_DICT_GET: {
                    std::string key = valueToString(pop());
                    std::string dict = valueToString(pop());
                    push(dictGet(dict, key));
                    break;
                }
                case OpCode::FN_DICT_HAS: {
                    std::string key = valueToString(pop());
                    std::string dict = valueToString(pop());
                    push(static_cast<double>(dictHas(dict, key)));
                    break;
                }
                case OpCode::FN_DICT_KEYS: {
                    std::string dict = valueToString(pop());
                    push(dictKeys(dict));
                    break;
                }
                case OpCode::FN_DB_OPEN: {
                    std::string fn = valueToString(pop());
                    push(dbOpen(fn));
                    break;
                }
                case OpCode::FN_DB_EXEC: {
                    std::string sql = valueToString(pop());
                    int h = static_cast<int>(asDouble(pop()));
                    push(dbExec(h, sql));
                    break;
                }
                case OpCode::FN_DB_QUERY: {
                    std::string sql = valueToString(pop());
                    int h = static_cast<int>(asDouble(pop()));
                    push(dbQuery(h, sql));
                    break;
                }
                case OpCode::FN_DB_CLOSE: {
                    int h = static_cast<int>(asDouble(pop()));
                    push(dbClose(h));
                    break;
                }
                case OpCode::FN_ZIP_PACK: {
                    std::string src = valueToString(pop());
                    std::string arch = valueToString(pop());
                    push(zipPack(arch, src));
                    break;
                }
                case OpCode::FN_ZIP_UNPACK: {
                    std::string dst = valueToString(pop());
                    std::string arch = valueToString(pop());
                    push(zipUnpack(arch, dst));
                    break;
                }
                case OpCode::CMD_ZIP_PACK: {
                    std::string src = valueToString(pop());
                    std::string arch = valueToString(pop());
                    zipPack(arch, src);
                    break;
                }
                case OpCode::CMD_ZIP_UNPACK: {
                    std::string dst = valueToString(pop());
                    std::string arch = valueToString(pop());
                    zipUnpack(arch, dst);
                    break;
                }
                case OpCode::FN_STRING: {
                    // STRING$(count, charOrString) -> repeated character string.
                    // Stack order: count pushed first, fill second, so fill is on top.
                    Value fill = pop();
                    int64_t count = static_cast<int64_t>(std::llround(asDouble(pop())));
                    if (count <= 0) { push(std::string("")); break; }
                    if (count > 65535) { runtimeError("STRING$ count too large", instr.line); push(std::string("")); break; }
                    char fillChar;
                    if (std::holds_alternative<std::string>(fill)) {
                        std::string fs = std::get<std::string>(fill);
                        fillChar = fs.empty() ? ' ' : fs[0];
                    } else {
                        fillChar = static_cast<char>(static_cast<int>(asDouble(fill)) & 0xFF);
                    }
                    push(std::string(static_cast<size_t>(count), fillChar));
                    break;
                }
                case OpCode::FN_SPACE: {
                    int64_t count = static_cast<int64_t>(std::llround(asDouble(pop())));
                    if (count < 0) count = 0;
                    if (count > 65535) { runtimeError("SPACE$ count too large", instr.line); count = 0; }
                    push(std::string(static_cast<size_t>(count), ' '));
                    break;
                }
                case OpCode::FN_SPC: {
                    int64_t count = static_cast<int64_t>(std::llround(asDouble(pop())));
                    if (count < 0) count = 0;
                    printSpaces(static_cast<int>(count));
                    push(std::string(""));
                    break;
                }
                // --- System / time functions ---
                case OpCode::FN_TIMER: {
                    // Seconds since midnight, with centisecond precision.
                    auto now = std::chrono::system_clock::now();
                    std::time_t tt = std::chrono::system_clock::to_time_t(now);
                    std::tm lt{};
                    localtime_s(&lt, &tt);
                    double secs = lt.tm_hour * 3600.0 + lt.tm_min * 60.0 + lt.tm_sec;
                    auto frac = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
                    push(secs + frac / 1000.0);
                    break;
                }
                case OpCode::FN_DATE: {
                    std::time_t tt = std::time(nullptr);
                    std::tm lt{};
                    localtime_s(&lt, &tt);
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), "%02d-%02d-%04d", lt.tm_mon + 1, lt.tm_mday, lt.tm_year + 1900);
                    push(std::string(buf));
                    break;
                }
                case OpCode::FN_TIME: {
                    std::time_t tt = std::time(nullptr);
                    std::tm lt{};
                    localtime_s(&lt, &tt);
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
                    push(std::string(buf));
                    break;
                }
                case OpCode::FN_ERRSTR: {
                    push(lastErrorMessage);
                    break;
                }
                case OpCode::RAISE_ERROR: {
                    int code = asCheckedInt(pop(), instr.line, "ERROR code", 0, 255);
                    runtimeError("User-defined error " + std::to_string(code), instr.line);
                    break;
                }
                case OpCode::SHOW_HELP: printHelp(); break;
                case OpCode::SHOW_VERSION: printVersion(); break;
                case OpCode::HALT: return;
            }
            } catch (const RuntimeErrorSignal& err) {
                int line = err.line > 0 ? err.line : instr.line;
                lastErrorCode = classifyErrorCode(err.message);
                lastErrorLine = line;
                lastErrorMessage = err.message;

                if (onErrorEnabled && onErrorTargetIp >= 0 && !errorActive) {
                    errorActive = true;
                    errorResumeIp = static_cast<int>(ip);
                    errorResumeNextIp = static_cast<int>(ip + 1);
                    unwindForLoopsForJump(onErrorTargetIp);
                    ip = static_cast<size_t>(onErrorTargetIp);
                    continue;
                }

                std::string message = "Runtime Error";
                if (line > 0) message += " on line " + std::to_string(line);
                message += ": " + err.message;
                printErrorLine(message);
                return;
            }
            ip++;
        }
    }
};

// ============================================================================
// 5. CLI HANDLER & REPL ENVIRONMENT
// ============================================================================

// Normalize BASIC source into line-numbered, sorted form. Lines that begin with
// a valid line number keep it; unnumbered lines are auto-assigned numbers
// (stepping by 10) after the highest existing line. Malformed line numbers are
// treated as unnumbered rather than crashing. Shared by executeSource and the
// REPL LOAD path so both normalize identically.
static std::string normalizeBasicSource(const std::string& source) {
    std::stringstream ss(source);
    std::string line;
    bool isFirst = true;
    struct LineEntry {
        int lineNum;
        std::string text;
    };
    std::vector<LineEntry> allEntries;
    int currentAutoLine = 10;
    bool hasAnyExplicitNumbers = false;

    while (std::getline(ss, line)) {
        size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        std::string trimmed = line.substr(first);
        if (isFirst && trimmed.rfind("#!", 0) == 0) {
            isFirst = false;
            continue;
        }
        isFirst = false;
        if (!trimmed.empty() && safeIsDigit(trimmed[0])) {
            try {
                size_t numEnd = 0;
                long long parsed = std::stoll(trimmed, &numEnd);
                if (numEnd > 0 && parsed >= 0 && parsed <= std::numeric_limits<int>::max()) {
                    hasAnyExplicitNumbers = true;
                    allEntries.push_back({static_cast<int>(parsed), trimmed});
                    currentAutoLine = static_cast<int>(parsed) + 10;
                    continue;
                }
            } catch (...) {}
        }
        allEntries.push_back({currentAutoLine, std::to_string(currentAutoLine) + " " + trimmed});
        currentAutoLine += 10;
    }

    if (hasAnyExplicitNumbers) {
        std::stable_sort(allEntries.begin(), allEntries.end(), [](const LineEntry& a, const LineEntry& b) {
            return a.lineNum < b.lineNum;
        });
    }

    std::stringstream sortedSource;
    for (const auto& entry : allEntries) sortedSource << entry.text << "\n";
    return sortedSource.str();
}

void executeSource(const std::string& source, bool dump = false, bool trace = false) {
    std::string normalized = normalizeBasicSource(source);
    auto tokens = tokenizeSource(normalized);

    Compiler compiler(tokens, normalized);
    auto [bytecode, dataValues, symbolTable] = compiler.compile();

    if (dump) dumpBytecode(bytecode, dataValues, symbolTable);

    VirtualMachine vm;
    if (trace) {
        // Print each source line as it begins executing (deduped per line).
        int lastTracedLine = -1;
        vm.setStepHook([lastTracedLine](size_t, const Instruction& instr) mutable {
            if (instr.line > 0 && instr.line != lastTracedLine) {
                std::cout << "[TRACE] line " << instr.line << "\n";
                lastTracedLine = instr.line;
            }
            return true;
        });
    }
    vm.run(bytecode, dataValues, symbolTable);
}

// Read a REPL input line with up/down-arrow command history recall. Returns
// false on EOF (Ctrl+Z / stream close). Printable characters echo; Backspace
// edits; Up/Down walk the history; Enter accepts.
static bool readReplLine(std::string& outLine, std::vector<std::string>& history, const std::string& initialText = "") {
    outLine.clear();

    static const bool isConsole = []() {
        HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        return hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &mode);
    }();
    if (!isConsole) {
        if (!initialText.empty()) {
            std::cout << initialText << "\n";
            outLine = initialText;
            return true;
        }
        if (std::getline(std::cin, outLine)) {
            std::cout << outLine << "\n";
            return true;
        }
        return false;
    }

    int histIdx = static_cast<int>(history.size());
    size_t cursorPos = 0;

    auto redrawLine = [&](const std::string& newLine, size_t newPos) {
        for (size_t k = 0; k < cursorPos; ++k) std::cout << "\b \b";
        for (size_t k = cursorPos; k < outLine.size(); ++k) std::cout << " ";
        for (size_t k = cursorPos; k < outLine.size(); ++k) std::cout << "\b";
        outLine = newLine;
        std::cout << outLine;
        for (size_t k = outLine.size(); k > newPos; --k) std::cout << "\b";
        cursorPos = newPos;
    };

    if (!initialText.empty()) {
        outLine = initialText;
        cursorPos = outLine.size();
        std::cout << outLine;
    }

    while (true) {
        if (!_kbhit()) {
            Sleep(1);
            continue;
        }
        int c = _getch();

        if (c == '\r' || c == '\n') {
            std::cout << "\n";
            return true;
        }
        if (c == 8) { // Backspace
            if (cursorPos > 0) {
                std::string updated = outLine.substr(0, cursorPos - 1) + outLine.substr(cursorPos);
                redrawLine(updated, cursorPos - 1);
            }
            continue;
        }
        if (c == '\t') {
            size_t wordStart = cursorPos;
            while (wordStart > 0 && (std::isalnum(static_cast<unsigned char>(outLine[wordStart - 1])) || outLine[wordStart - 1] == '_' || outLine[wordStart - 1] == '$')) {
                wordStart--;
            }
            if (wordStart < cursorPos) {
                std::string prefix = outLine.substr(wordStart, cursorPos - wordStart);
                std::string upperPrefix = prefix;
                for (char& ch : upperPrefix) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));

                static const std::vector<std::string> kwList = {
                    "PRINT", "INPUT", "LET", "IF", "THEN", "ELSE", "FOR", "TO", "STEP", "NEXT",
                    "WHILE", "WEND", "DO", "LOOP", "UNTIL", "SUB", "FUNCTION", "CALL", "END", "EXIT",
                    "GOTO", "GOSUB", "RETURN", "STOP", "CONT", "STEP", "VARS", "EDIT", "LIST", "DELETE",
                    "FILES", "DIR", "SAVE", "LOAD", "NEW", "RUN", "RENUM", "AUTO", "HELP", "VERSION",
                    "OPEN", "CLOSE", "WRITE", "KILL", "SWAP", "SLEEP", "RANDOMIZE", "TRON", "TROFF",
                    "TRIM$", "LTRIM$", "RTRIM$", "REPLACE$", "JSON_GET$", "COMMAND$", "HEX$", "OCT$",
                    "FIX", "CINT", "SQR", "ABS", "INT", "LEN", "MID$", "LEFT$", "RIGHT$", "INSTR",
                    "UCASE$", "LCASE$", "CHR$", "ASC", "VAL", "STR$", "LOF", "EOF",
                    "CLS", "LOCATE", "COLOR", "HTTP_GET$", "HTTP_POST$",
                    "DICT_SET", "DICT_SET$", "DICT_GET$", "DICT_HAS", "DICT_KEYS$",
                    "DB_OPEN", "DB_EXEC", "DB_QUERY$", "DB_CLOSE", "ZIP_PACK", "ZIP_UNPACK", "DEMO"
                };
                for (const auto& kw : kwList) {
                    if (kw.rfind(upperPrefix, 0) == 0 && kw.length() > upperPrefix.length()) {
                        std::string completion = kw.substr(upperPrefix.length());
                        std::string updated = outLine.substr(0, cursorPos) + completion + outLine.substr(cursorPos);
                        redrawLine(updated, cursorPos + completion.length());
                        break;
                    }
                }
            }
            continue;
        }
        if (c == 0 || c == 224) { // extended key
            int ext = _getch();
            if (ext == 72) { // Up
                if (histIdx > 0) {
                    histIdx--;
                    std::string h = history[histIdx];
                    redrawLine(h, h.size());
                }
            } else if (ext == 80) { // Down
                if (histIdx < static_cast<int>(history.size())) {
                    histIdx++;
                    std::string h = (histIdx < static_cast<int>(history.size())) ? history[histIdx] : "";
                    redrawLine(h, h.size());
                }
            } else if (ext == 75) { // Left
                if (cursorPos > 0) {
                    std::cout << "\b";
                    cursorPos--;
                }
            } else if (ext == 77) { // Right
                if (cursorPos < outLine.size()) {
                    std::cout << outLine[cursorPos];
                    cursorPos++;
                }
            } else if (ext == 71) { // Home
                while (cursorPos > 0) {
                    std::cout << "\b";
                    cursorPos--;
                }
            } else if (ext == 79) { // End
                while (cursorPos < outLine.size()) {
                    std::cout << outLine[cursorPos];
                    cursorPos++;
                }
            } else if (ext == 83) { // Delete
                if (cursorPos < outLine.size()) {
                    std::string updated = outLine.substr(0, cursorPos) + outLine.substr(cursorPos + 1);
                    redrawLine(updated, cursorPos);
                }
            }
            continue;
        }
        if (c >= 32 && c < 127) {
            std::string updated = outLine.substr(0, cursorPos) + static_cast<char>(c) + outLine.substr(cursorPos);
            redrawLine(updated, cursorPos + 1);
        }
    }
}

void runRepl() {
    std::cout << "CrossBASIC Interpreter & Virtual Machine v5.0\n";
    std::cout << "Type BASIC statements, 'VERSION', 'SAVE', 'LOAD', 'HELP', or 'EXIT' to quit.\n\n";

    VirtualMachine vm;
    std::map<int, std::string> programMemory;

    // Command history for up-arrow recall.
    std::vector<std::string> history;
    std::string histFile = "";
    char* userProf = nullptr;
    size_t upLen = 0;
    if (_dupenv_s(&userProf, &upLen, "USERPROFILE") == 0 && userProf) {
        histFile = std::string(userProf) + "\\.cbasic_history";
        free(userProf);
        std::ifstream hf(histFile);
        std::string hl;
        while (std::getline(hf, hl)) {
            if (!hl.empty()) history.push_back(hl);
        }
    }

    std::string line;
    while (true) {
        std::cout << "BASIC> ";
        if (!readReplLine(line, history)) break;

        size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        size_t last = line.find_last_not_of(" \t\r\n");
        std::string trimmed = line.substr(first, (last - first + 1));

        // Record non-empty commands in history (most recent last, capped at 100).
        if (history.empty() || history.back() != trimmed) {
            history.push_back(trimmed);
            if (history.size() > 100) history.erase(history.begin());
            if (!histFile.empty()) {
                std::ofstream hf(histFile, std::ios::app);
                if (hf.is_open()) hf << trimmed << "\n";
            }
        }

        std::string upperLine = trimmed;
        upperInPlace(upperLine);

        if (upperLine == "EXIT") break;

        // Line number entry
        if (!trimmed.empty() && safeIsDigit(trimmed[0])) {
            std::stringstream lss(trimmed);
            int lineNum;
            lss >> lineNum;
            
            std::string restOfLine;
            std::getline(lss, restOfLine);
            size_t rFirst = restOfLine.find_first_not_of(" \t\r\n");
            
            if (rFirst == std::string::npos) {
                programMemory.erase(lineNum);
                std::cout << "Line " << lineNum << " removed.\n";
            } else {
                programMemory[lineNum] = trimmed;
            }
            continue;
        }

        // Direct Commands
        std::stringstream css(trimmed);
        std::string cmd;
        css >> cmd;
        std::string upperCmd = cmd;
        upperInPlace(upperCmd);

        if (upperCmd == "VERSION") { printVersion(); continue; }
        else if (upperCmd == "HELP") {
            std::string sub;
            css >> sub;
            if (!sub.empty()) {
                printKeywordHelp(sub);
            } else {
                printHelp();
            }
            continue;
        }
        else if (upperCmd == "STEP") {
            if (!vm.isStopped()) {
                std::cout << "Can't step (no active break).\n";
                continue;
            }
            vm.step();
            continue;
        }
        else if (upperCmd == "CONT") {
            if (!vm.isStopped()) {
                std::cout << "Can't continue (no active break).\n";
                continue;
            }
            vm.resume();
            continue;
        }
        else if (upperCmd == "VARS") {
            vm.dumpVariables();
            continue;
        }
        else if (upperCmd == "RUN" || upperCmd == "EXEC") {
            std::string subArg;
            css >> subArg;
            if (!subArg.empty()) {
                std::string filename = ensureExtension(subArg);
                std::string sandboxedPath, sandboxError;
                if (resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
                    std::ifstream sf(sandboxedPath);
                    if (sf.is_open()) {
                        std::stringstream sbuf;
                        sbuf << sf.rdbuf();
                        executeSource(sbuf.str(), false, false);
                        continue;
                    }
                }
            }
            if (programMemory.empty()) { std::cout << "No program stored in memory.\n"; continue; }
            std::stringstream fullSource;
            for (const auto& pair : programMemory) fullSource << pair.second << "\n";
            
            auto tokens = tokenizeSource(fullSource.str());
            Compiler compiler(tokens, fullSource.str());
            auto [bytecode, dataValues, symbolTable] = compiler.compile();
            vm.run(bytecode, dataValues, symbolTable);
            continue;
        }
        else if (upperCmd == "DEMO") {
            std::string arg;
            std::getline(css, arg);
            size_t ap = arg.find_first_not_of(" \t\r\n");
            std::string dname = (ap != std::string::npos) ? arg.substr(ap) : "";
            if (dname.empty()) {
                std::cout << "Available built-in demos: clock, api, db, game\n"
                          << "Usage: DEMO <name> (e.g. DEMO clock)\n";
                continue;
            }
            std::string dsrc = getDemoSource(dname);
            if (dsrc.empty()) {
                std::cout << "Unknown demo '" << dname << "'. Available: clock, api, db, game\n";
                continue;
            }
            programMemory.clear();
            std::stringstream dss(dsrc);
            std::string dline;
            while (std::getline(dss, dline)) {
                size_t f = dline.find_first_not_of(" \t\r\n");
                if (f == std::string::npos) continue;
                std::string tr = dline.substr(f);
                if (safeIsDigit(tr[0])) {
                    size_t sp = tr.find_first_of(" \t");
                    try {
                        int lnum = std::stoi(tr.substr(0, sp));
                        programMemory[lnum] = tr;
                    } catch (...) {}
                }
            }
            std::string fullSource;
            for (const auto& pair : programMemory) fullSource += pair.second + "\n";
            auto tokens = tokenizeSource(fullSource);
            Compiler compiler(tokens);
            auto [bytecode, dataValues, symbolTable] = compiler.compile();
            vm.run(bytecode, dataValues, symbolTable);
            continue;
        }
        else if (upperCmd == "EDIT") {
            int targetLine = -1;
            css >> targetLine;
            if (css.fail()) {
                std::vector<std::string> lines;
                for (const auto& p : programMemory) lines.push_back(p.second);
                runTuiEditor(lines, "Program Memory");
                programMemory.clear();
                for (const auto& l : lines) {
                    size_t f = l.find_first_not_of(" \t\r\n");
                    if (f == std::string::npos) continue;
                    std::string tr = l.substr(f);
                    if (safeIsDigit(tr[0])) {
                        size_t sp = tr.find_first_of(" \t");
                        try {
                            int lnum = std::stoi(tr.substr(0, sp));
                            programMemory[lnum] = tr;
                        } catch (...) {}
                    }
                }
                continue;
            }
            if (programMemory.count(targetLine) == 0) {
                std::cout << "Line not found.\n";
                continue;
            }
            std::string prefill = programMemory[targetLine];
            std::cout << "BASIC> ";
            std::string edited;
            if (readReplLine(edited, history, prefill)) {
                size_t ef = edited.find_first_not_of(" \t\r\n");
                if (ef != std::string::npos) {
                    std::string etrim = edited.substr(ef);
                    std::stringstream lss(etrim);
                    long long lNum = 0;
                    lss >> lNum;
                    if (!lss.fail() && lNum >= 0 && lNum <= std::numeric_limits<int>::max()) {
                        size_t rest = etrim.find_first_not_of("0123456789 \t");
                        if (rest == std::string::npos) {
                            programMemory.erase(static_cast<int>(lNum));
                        } else {
                            programMemory[static_cast<int>(lNum)] = etrim;
                        }
                    } else {
                        programMemory[targetLine] = std::to_string(targetLine) + " " + etrim;
                    }
                }
            }
            continue;
        }
        else if (upperCmd == "LIST") {
            if (programMemory.empty()) {
                std::cout << "Program memory is empty.\n";
                continue;
            }
            std::string arg;
            std::getline(css, arg);
            size_t ap = arg.find_first_not_of(" \t\r\n");
            std::string rangeStr = (ap != std::string::npos) ? arg.substr(ap) : "";

            int startLine = 0;
            int endLine = std::numeric_limits<int>::max();

            if (!rangeStr.empty()) {
                size_t dash = rangeStr.find('-');
                if (dash == std::string::npos) {
                    try {
                        startLine = std::stoi(rangeStr);
                        endLine = startLine;
                    } catch (...) {}
                } else {
                    std::string sPart = rangeStr.substr(0, dash);
                    std::string ePart = rangeStr.substr(dash + 1);
                    if (!sPart.empty()) {
                        try { startLine = std::stoi(sPart); } catch (...) {}
                    }
                    if (!ePart.empty()) {
                        try { endLine = std::stoi(ePart); } catch (...) {}
                    }
                }
            }

            for (const auto& pair : programMemory) {
                if (pair.first >= startLine && pair.first <= endLine) {
                    std::cout << highlightBasicLine(pair.second) << "\n";
                }
            }
            continue;
        }
        else if (upperCmd == "DELETE") {
            std::string arg;
            std::getline(css, arg);
            size_t ap = arg.find_first_not_of(" \t\r\n");
            std::string rangeStr = (ap != std::string::npos) ? arg.substr(ap) : "";
            if (rangeStr.empty()) {
                printErrorLine("Error: DELETE requires line number or range (e.g. DELETE 10 or DELETE 10-50).");
                continue;
            }

            int startLine = 0;
            int endLine = std::numeric_limits<int>::max();
            size_t dash = rangeStr.find('-');
            if (dash == std::string::npos) {
                try {
                    startLine = std::stoi(rangeStr);
                    endLine = startLine;
                } catch (...) {
                    printErrorLine("Error: Invalid line number.");
                    continue;
                }
            } else {
                std::string sPart = rangeStr.substr(0, dash);
                std::string ePart = rangeStr.substr(dash + 1);
                if (!sPart.empty()) {
                    try { startLine = std::stoi(sPart); } catch (...) {}
                }
                if (!ePart.empty()) {
                    try { endLine = std::stoi(ePart); } catch (...) {}
                }
            }

            std::vector<int> toDelete;
            for (const auto& pair : programMemory) {
                if (pair.first >= startLine && pair.first <= endLine) {
                    toDelete.push_back(pair.first);
                }
            }
            for (int ln : toDelete) programMemory.erase(ln);
            std::cout << toDelete.size() << " line(s) deleted.\n";
            continue;
        }
        else if (upperCmd == "FILES" || upperCmd == "DIR") {
            std::cout << "Files in sandbox (" << getSandboxRootDisplay() << "):\n";
            std::error_code fec;
            int count = 0;
            for (const auto& entry : fs::directory_iterator(g_virtualRoot, fec)) {
                if (fec) break;
                if (entry.is_regular_file()) {
                    std::string fname = entry.path().filename().string();
                    std::cout << "  " << fname;
                    auto fsz = entry.file_size();
                    if (fsz < 1024) std::cout << " (" << fsz << " B)\n";
                    else std::cout << " (" << (fsz / 1024) << " KB)\n";
                    count++;
                }
            }
            std::cout << count << " file(s) found.\n";
            continue;
        }
        else if (upperCmd == "NEW") {
            programMemory.clear();
            vm = VirtualMachine();
            std::cout << "Program memory cleared.\n";
            continue;
        }
        else if (upperCmd == "RENUM") {
            // RENUM [newStart][,[oldStart][,step]] -- renumber program lines and
            // rewrite GOTO/GOSUB/ON/THEN/ELSE/RESUME targets.
            std::string arg;
            std::getline(css, arg);
            int newStart = 10, oldStart = 0, step = 10;
            // Parse up to three comma-separated integers.
            std::vector<int> parts;
            std::stringstream ass(arg);
            std::string tok;
            while (std::getline(ass, tok, ',')) {
                size_t tp = tok.find_first_not_of(" \t");
                if (tp != std::string::npos) {
                    try { parts.push_back(std::stoi(tok.substr(tp))); } catch (...) {}
                }
            }
            if (!parts.empty()) newStart = parts[0];
            if (parts.size() > 1) oldStart = parts[1];
            if (parts.size() > 2) step = parts[2];
            if (step <= 0) step = 10;

            // Build old->new line number map.
            std::map<int, int> renumMap;
            int nextNum = newStart;
            for (const auto& pair : programMemory) {
                if (pair.first >= oldStart) {
                    renumMap[pair.first] = nextNum;
                    nextNum += step;
                } else {
                    renumMap[pair.first] = pair.first; // keep lines below oldStart
                }
            }

            // Rewrite each line: new number + remapped jump targets.
            std::map<int, std::string> newMem;
            for (const auto& pair : programMemory) {
                std::string body = pair.second;
                // Strip the leading line number.
                size_t np = body.find_first_not_of(" \t");
                size_t numEnd = 0;
                while (np + numEnd < body.size() && safeIsDigit(body[np + numEnd])) numEnd++;
                std::string rest = body.substr(np + numEnd);

                // Remap line references after GOTO/GOSUB/THEN/ELSE/RESUME/ON.
                std::string rewritten;
                std::stringstream rss(rest);
                std::string word;
                bool expectLineRef = false;
                char ch;
                std::string token;
                // Simple token-wise remap: split on spaces, remap numeric tokens
                // that follow a jump keyword.
                std::vector<std::string> words;
                std::string w;
                std::stringstream wss(rest);
                while (wss >> w) words.push_back(w);
                for (size_t wi = 0; wi < words.size(); ++wi) {
                    std::string uw = words[wi];
                    upperInPlace(uw);
                    bool isJumpKw = (uw == "GOTO" || uw == "GOSUB" || uw == "THEN" ||
                                     uw == "ELSE" || uw == "RESUME");
                    if (isJumpKw && wi + 1 < words.size()) {
                        rewritten += words[wi] + " ";
                        // Remap the following numeric token (possibly comma list for ON).
                        std::string& target = words[wi + 1];
                        std::stringstream tss(target);
                        std::string tpart;
                        std::string remapped;
                        while (std::getline(tss, tpart, ',')) {
                            try {
                                int oldLn = std::stoi(tpart);
                                auto it = renumMap.find(oldLn);
                                remapped += (it != renumMap.end() ? std::to_string(it->second) : tpart);
                            } catch (...) {
                                remapped += tpart;
                            }
                            remapped += ",";
                        }
                        if (!remapped.empty()) remapped.pop_back();
                        rewritten += remapped + " ";
                        ++wi;
                    } else {
                        rewritten += words[wi] + " ";
                    }
                }
                if (!rewritten.empty()) rewritten.pop_back();

                int newLn = renumMap[pair.first];
                newMem[newLn] = std::to_string(newLn) + " " + rewritten;
            }
            programMemory = std::move(newMem);
            std::cout << "Program renumbered.\n";
            continue;
        }
        else if (upperCmd == "AUTO") {
            // AUTO [start][,step] -- auto line-number entry mode.
            std::string arg;
            std::getline(css, arg);
            int autoNum = 10, autoStep = 10;
            std::vector<int> parts;
            std::stringstream ass(arg);
            std::string tok;
            while (std::getline(ass, tok, ',')) {
                size_t tp = tok.find_first_not_of(" \t");
                if (tp != std::string::npos) {
                    try { parts.push_back(std::stoi(tok.substr(tp))); } catch (...) {}
                }
            }
            if (!parts.empty()) autoNum = parts[0];
            if (parts.size() > 1) autoStep = parts[1];
            if (autoStep <= 0) autoStep = 10;
            if (!programMemory.empty() && parts.empty()) {
                autoNum = programMemory.rbegin()->first + 10;
            }

            std::cout << "(AUTO mode -- enter line text, empty line to stop)\n";
            std::string autoLine;
            while (true) {
                std::cout << autoNum << " ";
                if (!std::getline(std::cin, autoLine)) break;
                size_t af = autoLine.find_first_not_of(" \t\r\n");
                if (af == std::string::npos) break; // empty line ends AUTO
                programMemory[autoNum] = std::to_string(autoNum) + " " + autoLine.substr(af);
                autoNum += autoStep;
            }
            continue;
        }
        else if (upperCmd == "SAVE") {
            std::string arg;
            std::getline(css, arg);
            std::string filename = ensureExtension(arg);

            if (filename.empty()) { printErrorLine("Error: Specify filename."); continue; }
            std::string sandboxedPath;
            std::string sandboxError;
            if (!resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
                printErrorLine("Error: SAVE sandbox violation: " + sandboxError);
                continue;
            }

            std::ofstream outFile(sandboxedPath);
            if (!outFile.is_open()) { printErrorLine("Error: Could not open file " + sandboxedPath); continue; }
            for (const auto& pair : programMemory) outFile << pair.second << "\n";
            outFile.close();
            std::cout << "Program saved to " << sandboxedPath << "\n";
            continue;
        }
        else if (upperCmd == "LOAD") {
            std::string arg;
            std::getline(css, arg);
            std::string filename = ensureExtension(arg);

            if (filename.empty()) { printErrorLine("Error: Specify filename."); continue; }
            std::string sandboxedPath;
            std::string sandboxError;
            if (!resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
                printErrorLine("Error: LOAD sandbox violation: " + sandboxError);
                continue;
            }

            std::ifstream inFile(sandboxedPath);
            if (!inFile.is_open()) { printErrorLine("Error: Could not open file " + sandboxedPath); continue; }

            // Read the whole file, normalize it with the shared helper (same
            // line-numbering/sorting as executeSource), then rebuild memory.
            std::stringstream fileContents;
            fileContents << inFile.rdbuf();
            inFile.close();

            std::string normalized = normalizeBasicSource(fileContents.str());
            programMemory.clear();
            int lineCount = 0;
            std::stringstream nss(normalized);
            std::string nline;
            while (std::getline(nss, nline)) {
                size_t nFirst = nline.find_first_not_of(" \t\r\n");
                if (nFirst == std::string::npos) continue;
                std::stringstream lss(nline.substr(nFirst));
                long long lNum = 0;
                lss >> lNum;
                if (!lss.fail() && lNum >= 0 && lNum <= std::numeric_limits<int>::max()) {
                    programMemory[static_cast<int>(lNum)] = nline.substr(nFirst);
                    lineCount++;
                }
            }

            inFile.close();
            std::cout << "Program loaded from " << sandboxedPath << " (" << lineCount << " lines).\n";
            continue;
        }

        // Execute immediate statement
        auto tokens = tokenizeSource(trimmed);
        Compiler compiler(tokens);
        auto [bytecode, dataValues, symbolTable] = compiler.compile();
        vm.run(bytecode, dataValues, symbolTable);
    }
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    if (GetConsoleMode(hOut, &dwMode)) {
        dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        SetConsoleMode(hOut, dwMode);
    }
#endif
    std::string selfExe = getSelfExecutablePath();
    bool hasCliCommand = false;
    if (argc > 1) {
        std::string a1 = argv[1];
        if (a1 == "run" || a1 == "exec" || a1 == "-e" || a1 == "--eval" ||
            a1 == "--help" || a1 == "-h" || a1 == "/?" ||
            a1 == "--version" || a1 == "-v" || a1 == "--demo" ||
            a1 == "--bundle" || a1 == "-b" || a1 == "edit" ||
            a1 == "--no-sandbox" || a1 == "--dump" || a1 == "--trace") {
            hasCliCommand = true;
        }
    }
    if (!hasCliCommand) {
        std::string bundledScript = extractBundledScript(selfExe);
        if (!bundledScript.empty()) {
            std::string cmdArgs;
            for (int i = 1; i < argc; ++i) {
                if (!cmdArgs.empty()) cmdArgs += " ";
                cmdArgs += argv[i];
            }
            g_commandArgs = cmdArgs;
            executeSource(bundledScript, false, false);
            return 0;
        }
    }
    std::srand(static_cast<unsigned int>(std::time(nullptr)));

    std::error_code ec;
    g_virtualRoot = fs::current_path(ec);
    if (ec) {
        printErrorLine("Error: Unable to resolve sandbox root directory.");
        return 1;
    }

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--no-sandbox") {
            g_sandboxDisabled = true;
        } else if ((a == "--sandbox-dir" || a == "-root") && i + 1 < argc) {
            g_virtualRoot = fs::path(argv[++i]);
        }
    }

    if (argc > 1) {
        std::string arg1 = argv[1];
        if (arg1 == "--bundle" || arg1 == "-b") {
            if (argc < 3) {
                printErrorLine("Error: --bundle requires a script filename and optional -o <output>.");
                return 1;
            }
            std::string scriptPath = argv[2];
            std::string outPath = "app.exe";
            for (int i = 3; i < argc; ++i) {
                if ((std::string(argv[i]) == "-o" || std::string(argv[i]) == "--output") && i + 1 < argc) {
                    outPath = argv[++i];
                }
            }
            std::ifstream sfile(scriptPath);
            if (!sfile.is_open()) {
                printErrorLine("Error: Cannot open source script: " + scriptPath);
                return 1;
            }
            std::string scriptCode((std::istreambuf_iterator<char>(sfile)), std::istreambuf_iterator<char>());
            sfile.close();

            std::ifstream ifile(selfExe, std::ios::binary);
            if (!ifile.is_open()) {
                printErrorLine("Error: Cannot read interpreter binary: " + selfExe);
                return 1;
            }
            std::string exeData((std::istreambuf_iterator<char>(ifile)), std::istreambuf_iterator<char>());
            ifile.close();

            std::string startTag = getBundleStartTag();
            std::string endTag = getBundleEndTag();
            size_t existingTag = exeData.rfind(startTag);
            if (existingTag != std::string::npos) {
                exeData = exeData.substr(0, existingTag);
            }

            std::ofstream ofile(outPath, std::ios::binary);
            if (!ofile.is_open()) {
                printErrorLine("Error: Cannot write to output executable: " + outPath);
                return 1;
            }
            ofile.write(exeData.data(), exeData.size());
            ofile.write(startTag.data(), startTag.size());
            ofile.write(scriptCode.data(), scriptCode.size());
            ofile.write(endTag.data(), endTag.size());
            ofile.close();

            std::cout << "Successfully bundled '" << scriptPath << "' into standalone executable '" << outPath << "'\n";
            return 0;
        }
        if (arg1 == "edit" || arg1 == "EDIT") {
            std::string filename = argc > 2 ? ensureExtension(argv[2]) : "scratch.bas";
            std::string sandboxedPath, sError;
            if (!resolveSandboxPath(filename, sandboxedPath, sError)) {
                printErrorLine("Error: Sandbox violation: " + sError);
                return 1;
            }
            std::vector<std::string> lines;
            std::ifstream file(sandboxedPath);
            if (file.is_open()) {
                std::string l;
                while (std::getline(file, l)) lines.push_back(l);
            }
            runTuiEditor(lines, filename, sandboxedPath);
            std::ofstream ofile(sandboxedPath);
            for (const auto& l : lines) ofile << l << "\n";
            return 0;
        }
        if (arg1 == "--demo" || arg1 == "demo" || arg1 == "DEMO") {
            if (argc < 3) {
                std::cout << "Available built-in demos: clock, api, db, game\n"
                          << "Usage: cbasic --demo <name> (e.g. cbasic --demo clock)\n";
                return 0;
            }
            std::string dname = argv[2];
            std::string dsrc = getDemoSource(dname);
            if (dsrc.empty()) {
                printErrorLine("Error: Unknown demo '" + dname + "'. Available: clock, api, db, game");
                return 1;
            }
            executeSource(dsrc, false, false);
            return 0;
        }
        if (arg1 == "--help" || arg1 == "-h" || arg1 == "/?") {
            if (argc > 2) {
                printKeywordHelp(argv[2]);
            } else {
                printHelp();
            }
            return 0;
        }
        if (arg1 == "--version" || arg1 == "-v") { printVersion(); return 0; }

        if (arg1 == "-e" || arg1 == "--eval") {
            if (argc < 3) {
                printErrorLine("Error: -e requires a BASIC code string argument.");
                return 1;
            }
            std::string inlineCode = argv[2];
            bool dump = false;
            bool trace = false;
            std::string cmdArgs;
            for (int i = 3; i < argc; ++i) {
                std::string opt = argv[i];
                if (opt == "--dump") dump = true;
                else if (opt == "--trace") trace = true;
                else {
                    if (!cmdArgs.empty()) cmdArgs += " ";
                    cmdArgs += opt;
                }
            }
            g_commandArgs = cmdArgs;
            executeSource(inlineCode, dump, trace);
            return 0;
        }

        int fileArgIdx = 1;
        if (arg1 == "run" || arg1 == "RUN" || arg1 == "exec" || arg1 == "EXEC") {
            if (argc < 3) {
                printErrorLine("Error: '" + arg1 + "' requires a script filename.");
                return 1;
            }
            fileArgIdx = 2;
        }

        bool dump = false;
        bool trace = false;
        std::string cmdArgs;
        for (int i = fileArgIdx + 1; i < argc; ++i) {
            std::string opt = argv[i];
            if (opt == "--dump") dump = true;
            else if (opt == "--trace") trace = true;
            else {
                if (!cmdArgs.empty()) cmdArgs += " ";
                cmdArgs += opt;
            }
        }
        g_commandArgs = cmdArgs;

        std::string filename = ensureExtension(argv[fileArgIdx]);
        std::string sandboxedPath;
        std::string sandboxError;
        if (!resolveSandboxPath(filename, sandboxedPath, sandboxError)) {
            printErrorLine("Error: LOAD sandbox violation: " + sandboxError);
            return 1;
        }

        std::ifstream file(sandboxedPath);
        if (!file.is_open()) {
            printErrorLine("Error: Could not open file " + sandboxedPath);
            return 1;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        executeSource(buffer.str(), dump, trace);
    } else {
        runRepl();
    }
    return 0;
}
