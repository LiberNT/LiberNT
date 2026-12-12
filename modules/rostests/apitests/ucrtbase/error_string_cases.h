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
    { 13, "Permission denied", L"Permission denied" },
    { 22, "Invalid argument", L"Invalid argument" },
    { 34, "Result too large", L"Result too large" },
    { 42, "Illegal byte sequence", L"Illegal byte sequence" },
    { 80, "Unknown error", L"Unknown error" },
    { 9999, "Unknown error", L"Unknown error" },
    { -1, "Unknown error", L"Unknown error" }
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
