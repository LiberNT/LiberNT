/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared cases for plain error string tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

typedef struct
{
    int Error;
    const char *Text;
    const wchar_t *WideText;
} ERROR_STRING_CASE;

static const ERROR_STRING_CASE ErrorStringCases[] =
{
    { 0, "No error", L"No error" },
    { 1, "Operation not permitted", L"Operation not permitted" },
    { 2, "No such file or directory", L"No such file or directory" },
    { 3, "No such process", L"No such process" },
    { 4, "Interrupted function call", L"Interrupted function call" },
    { 5, "Input/output error", L"Input/output error" },
    { 6, "No such device or address", L"No such device or address" },
    { 7, "Arg list too long", L"Arg list too long" },
    { 8, "Exec format error", L"Exec format error" },
    { 9, "Bad file descriptor", L"Bad file descriptor" },
    { 10, "No child processes", L"No child processes" },
    { 11, "Resource temporarily unavailable", L"Resource temporarily unavailable" },
    { 12, "Not enough space", L"Not enough space" },
    { 13, "Permission denied", L"Permission denied" },
    { 14, "Bad address", L"Bad address" },
    { 15, "Unknown error", L"Unknown error" },
    { 16, "Resource device", L"Resource device" },
    { 17, "File exists", L"File exists" },
    { 18, "Improper link", L"Improper link" },
    { 19, "No such device", L"No such device" },
    { 20, "Not a directory", L"Not a directory" },
    { 21, "Is a directory", L"Is a directory" },
    { 22, "Invalid argument", L"Invalid argument" },
    { 23, "Too many open files in system", L"Too many open files in system" },
    { 24, "Too many open files", L"Too many open files" },
    { 25, "Inappropriate I/O control operation", L"Inappropriate I/O control operation" },
    { 26, "Unknown error", L"Unknown error" },
    { 27, "File too large", L"File too large" },
    { 28, "No space left on device", L"No space left on device" },
    { 29, "Invalid seek", L"Invalid seek" },
    { 30, "Read-only file system", L"Read-only file system" },
    { 31, "Too many links", L"Too many links" },
    { 32, "Broken pipe", L"Broken pipe" },
    { 33, "Domain error", L"Domain error" },
    { 34, "Result too large", L"Result too large" },
    { 35, "Unknown error", L"Unknown error" },
    { 36, "Resource deadlock avoided", L"Resource deadlock avoided" },
    { 37, "Unknown error", L"Unknown error" },
    { 38, "Filename too long", L"Filename too long" },
    { 39, "No locks available", L"No locks available" },
    { 40, "Function not implemented", L"Function not implemented" },
    { 41, "Directory not empty", L"Directory not empty" },
    { 42, "Illegal byte sequence", L"Illegal byte sequence" },
    { 43, "Unknown error", L"Unknown error" },
    { 80, "Unknown error", L"Unknown error" },
    { 9999, "Unknown error", L"Unknown error" },
    { -1, "Unknown error", L"Unknown error" },
};

static const int CustomErrorValues[] = { 0, 2, 22, 34, 9999 };
static const char *CustomErrorPrefixes[] = { NULL, "", "prefix", "two words", "x:y" };
static const wchar_t *CustomErrorWidePrefixes[] = { NULL, L"", L"prefix", L"two words", L"x:y" };

static inline const char *CustomErrorText(int Error)
{
    switch (Error)
    {
        case 0: return "No error";
        case 2: return "No such file or directory";
        case 22: return "Invalid argument";
        case 34: return "Result too large";
        default: return "Unknown error";
    }
}

static inline const wchar_t *CustomErrorWideText(int Error)
{
    switch (Error)
    {
        case 0: return L"No error";
        case 2: return L"No such file or directory";
        case 22: return L"Invalid argument";
        case 34: return L"Result too large";
        default: return L"Unknown error";
    }
}
