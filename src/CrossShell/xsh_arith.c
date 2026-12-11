#include "xsh_internal.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long long evaluateArithmetic(char **cursor, bool *valid);

static long long arithmeticAtom(char **cursor, bool *valid) {
    while (isspace((unsigned char)**cursor)) (*cursor)++;
    if (**cursor == '(') {
        (*cursor)++;
        long long value = evaluateArithmetic(cursor, valid);
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        if (**cursor == ')') (*cursor)++;
        else *valid = false;
        return value;
    }
    if (isalpha((unsigned char)**cursor) || **cursor == '_') {
        char name[128] = {0};
        size_t length = 0;
        while (isalnum((unsigned char)**cursor) || **cursor == '_') {
            if (length + 1 < sizeof(name)) name[length++] = **cursor;
            (*cursor)++;
        }
        name[length] = '\0';
        char environment[MAX_ENV_VALUE] = {0};
        if (!getEnvironmentValue(name, environment, sizeof(environment)) || !environment[0]) return 0;
        char *end = NULL;
        long long result = strtoll(environment, &end, 0);
        if (end == environment) *valid = false;
        return result;
    }
    if (**cursor == '!') {
        (*cursor)++;
        return !arithmeticAtom(cursor, valid);
    }
    if (**cursor == '~') {
        (*cursor)++;
        return ~arithmeticAtom(cursor, valid);
    }
    if (**cursor == '-' || **cursor == '+') {
        char sign = *(*cursor)++;
        long long value = arithmeticAtom(cursor, valid);
        return sign == '-' ? -value : value;
    }
    errno = 0;
    char *end = NULL;
    long long value = 0;
    if ((*cursor)[0] == '0' && (((*cursor)[1] | 32) == 'x')) value = strtoll(*cursor, &end, 16);
    else value = strtoll(*cursor, &end, 0);
    if (end == *cursor || errno == ERANGE) *valid = false;
    *cursor = end;
    return value;
}

static long long arithmeticProduct(char **cursor, bool *valid) {
    long long result = arithmeticAtom(cursor, valid);
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        char op = **cursor;
        if (op != '*' && op != '/' && op != '%') break;
        (*cursor)++;
        long long right = arithmeticAtom(cursor, valid);
        if (op == '*') result *= right;
        else if (!right) *valid = false;
        else if (op == '/') result /= right;
        else result %= right;
    }
    return result;
}

static long long arithmeticSum(char **cursor, bool *valid) {
    long long result = arithmeticProduct(cursor, valid);
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        char op = **cursor;
        if (op != '+' && op != '-') break;
        (*cursor)++;
        long long right = arithmeticProduct(cursor, valid);
        result += op == '+' ? right : -right;
    }
    return result;
}

static long long evaluateArithmetic(char **cursor, bool *valid) {
    long long result = arithmeticSum(cursor, valid);
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        if ((*cursor)[0] != '<' || (*cursor)[1] != '<') {
            if ((*cursor)[0] != '>' || (*cursor)[1] != '>') break;
        }
        bool left = (*cursor)[0] == '<';
        (*cursor) += 2;
        long long right = arithmeticSum(cursor, valid);
        result = left ? (result << right) : (result >> right);
    }
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        if (**cursor != '&' || (*cursor)[1] == '&') break;
        (*cursor)++;
        result &= arithmeticSum(cursor, valid);
    }
    return result;
}

long long arithmeticValue(const char *text, bool *valid) {
    char *cursor = (char *)text;
    *valid = true;
    long long result = evaluateArithmetic(&cursor, valid);
    while (*cursor && isspace((unsigned char)*cursor)) cursor++;
    if (*cursor) *valid = false;
    return result;
}

static double evaluateFloatExpression(char **cursor, bool *valid);

static double floatAtom(char **cursor, bool *valid) {
    while (isspace((unsigned char)**cursor)) (*cursor)++;
    if (**cursor == '(') {
        (*cursor)++;
        double value = evaluateFloatExpression(cursor, valid);
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        if (**cursor == ')') (*cursor)++;
        else *valid = false;
        return value;
    }
    if (**cursor == '-' || **cursor == '+') {
        char sign = *(*cursor)++;
        double value = floatAtom(cursor, valid);
        return sign == '-' ? -value : value;
    }
    if (isalpha((unsigned char)**cursor) || **cursor == '_') {
        char name[128] = "";
        size_t length = 0;
        while (isalnum((unsigned char)**cursor) || **cursor == '_') {
            if (length + 1 < sizeof(name)) name[length++] = **cursor;
            (*cursor)++;
        }
        name[length] = '\0';
        if (_stricmp(name, "pi") == 0) return 3.14159265358979323846;
        if (_stricmp(name, "e") == 0) return 2.71828182845904523536;
        char value[MAX_ENV_VALUE] = "";
        if (!getEnvironmentValue(name, value, sizeof(value))) return 0.0;
        char *end = NULL;
        double result = strtod(value, &end);
        if (end == value) *valid = false;
        return result;
    }
    char *end = NULL;
    double value = strtod(*cursor, &end);
    if (end == *cursor) {
        *valid = false;
        return 0.0;
    }
    *cursor = end;
    return value;
}

static double floatPower(char **cursor, bool *valid) {
    double value = floatAtom(cursor, valid);
    while (isspace((unsigned char)**cursor)) (*cursor)++;
    if (**cursor == '*' && (*cursor)[1] == '*') {
        (*cursor) += 2;
        value = pow(value, floatPower(cursor, valid));
    }
    return value;
}

static double floatProduct(char **cursor, bool *valid) {
    double value = floatPower(cursor, valid);
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        char operator = **cursor;
        if (operator != '*' && operator != '/' && operator != '%') break;
        (*cursor)++;
        double right = floatPower(cursor, valid);
        if (operator == '*') value *= right;
        else if (operator == '/') value /= right;
        else value = fmod(value, right);
    }
    return value;
}

static double evaluateFloatExpression(char **cursor, bool *valid) {
    double value = floatProduct(cursor, valid);
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        char operator = **cursor;
        if (operator != '+' && operator != '-') break;
        (*cursor)++;
        double right = floatProduct(cursor, valid);
        value += operator == '+' ? right : -right;
    }
    for (;;) {
        while (isspace((unsigned char)**cursor)) (*cursor)++;
        if (strncmp(*cursor, "<=", 2) == 0 || strncmp(*cursor, ">=", 2) == 0 ||
            strncmp(*cursor, "==", 2) == 0 || strncmp(*cursor, "!=", 2) == 0 ||
            **cursor == '<' || **cursor == '>') {
            char operation[3] = {(*cursor)[0], (*cursor)[1], '\0'};
            int length = 1;
            if (operation[1] == '=') length = 2;
            *cursor += length;
            double right = floatProduct(cursor, valid);
            if (length == 2 && operation[0] == '<') value = value <= right;
            else if (length == 2 && operation[0] == '>') value = value >= right;
            else if (length == 2 && operation[0] == '=') value = value == right;
            else if (length == 2 && operation[0] == '!') value = value != right;
            else if (operation[0] == '<') value = value < right;
            else value = value > right;
        } else break;
    }
    return value;
}

double floatingArithmeticValue(const char *text, bool *valid) {
    char *cursor = (char *)text;
    *valid = true;
    double value = evaluateFloatExpression(&cursor, valid);
    while (isspace((unsigned char)*cursor)) cursor++;
    if (*cursor) *valid = false;
    return value;
}

bool formatArithmeticResult(char *out, size_t outSize, double value) {
    double integral;
    if (modf(value, &integral) == 0.0 && isfinite(value) &&
        value >= (double)LLONG_MIN && value <= (double)LLONG_MAX) {
        snprintf(out, outSize, "%lld", (long long)integral);
        return true;
    }
    return snprintf(out, outSize, "%.17g", value) > 0;
}

