/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wcrtomb and wcrtomb_s
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <wchar.h>

typedef size_t (__cdecl *PFN_wcrtomb)(char *, wchar_t, mbstate_t *);
typedef int (__cdecl *PFN_wcrtomb_s)(size_t *, char *, size_t, wchar_t, mbstate_t *);
typedef char *(__cdecl *PFN_setlocale)(int, const char *);
typedef int *(__cdecl *PFN_errno)(void);

static PFN_wcrtomb p_wcrtomb;
static PFN_wcrtomb_s p_wcrtomb_s;
static PFN_setlocale p_setlocale;
static PFN_errno p_errno;

#define NO_BUFFER ((size_t)-2)
#define PLAIN ((size_t)-3)

static const char *const Locales[] = { "C", ".932", ".1252" };
static const wchar_t Chars[] = { 0x41, 0xe9, 0x3042, 0xffff, 0x100, 0xd800, 0 };
static const size_t Sizes[] = { 0, 1, 2, 5, 6, (size_t)0x80000000u, NO_BUFFER, PLAIN };

typedef struct
{
    int Status;
    int Error;
    int Length;
    unsigned char Bytes[3];
} WCRTOMB_RESULT;

static const WCRTOMB_RESULT Expected[ARRAY_SIZE(Locales)][ARRAY_SIZE(Chars)][ARRAY_SIZE(Sizes)] =
{
    {
        {
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x55, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x55, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x55, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x55, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
        },
    },
    {
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x65, 0x55, 0x55 } },
            { 0, 7, 1, { 0x65, 0x55, 0x55 } },
            { 0, 7, 1, { 0x65, 0x55, 0x55 } },
            { 0, 7, 1, { 0x65, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x65, 0x55, 0x55 } },
        },
        {
            { 0, 7, 2, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 2, { 0x82, 0xa0, 0x55 } },
            { 0, 7, 2, { 0x82, 0xa0, 0x55 } },
            { 0, 7, 2, { 0x82, 0xa0, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 2, { 0x55, 0x55, 0x55 } },
            { 0, 7, 2, { 0x82, 0xa0, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
        },
    },
    {
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0xe9, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x41, 0x55, 0x55 } },
        },
        {
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x3f, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 42, -1, { 0x3f, 0x55, 0x55 } },
        },
        {
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
            { 42, 42, -1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x55, 0x55, 0x55 } },
            { 0, 7, 1, { 0x00, 0x55, 0x55 } },
        },
    },
};

static void RunRow(wchar_t Char, size_t Size, WCRTOMB_RESULT *Result, mbstate_t *State)
{
    unsigned char Buffer[8];
    size_t Length = 777;

    memset(Buffer, 0x55, sizeof(Buffer));
    *State = 5;
    *p_errno() = 7;
    if (Size == PLAIN)
    {
        Length = p_wcrtomb((char *)Buffer, Char, State);
        Result->Status = 0;
    }
    else if (Size == NO_BUFFER)
    {
        Result->Status = p_wcrtomb_s(&Length, NULL, 0, Char, State);
    }
    else
    {
        Result->Status = p_wcrtomb_s(&Length, (char *)Buffer, Size, Char, State);
    }
    Result->Error = *p_errno();
    Result->Length = (int)Length;
    memcpy(Result->Bytes, Buffer, sizeof(Result->Bytes));
}

static BOOL Init(void)
{
    HMODULE Module = LoadLibraryA(TEST_DLL_NAME);

    p_wcrtomb = (PFN_wcrtomb)GetProcAddress(Module, "wcrtomb");
    p_wcrtomb_s = (PFN_wcrtomb_s)GetProcAddress(Module, "wcrtomb_s");
    p_setlocale = (PFN_setlocale)GetProcAddress(Module, "setlocale");
    p_errno = (PFN_errno)GetProcAddress(Module, "_errno");
    return p_wcrtomb && p_wcrtomb_s && p_setlocale && p_errno;
}

START_TEST(wcrtomb)
{
    unsigned int Locale, Char, Size;
    WCRTOMB_RESULT Result;
    mbstate_t State;
    size_t Length;
    int Error;

    if (!Init())
    {
        skip("wcrtomb exports missing from %s\n", TEST_DLL_NAME);
        return;
    }

    for (Locale = 0; Locale < ARRAY_SIZE(Locales); Locale++)
    {
        if (!p_setlocale(LC_ALL, Locales[Locale]))
        {
            skip("locale %s is not available\n", Locales[Locale]);
            continue;
        }

        for (Char = 0; Char < ARRAY_SIZE(Chars); Char++)
        {
            for (Size = 0; Size < ARRAY_SIZE(Sizes); Size++)
            {
                const WCRTOMB_RESULT *Expect = &Expected[Locale][Char][Size];

                RunRow(Chars[Char], Sizes[Size], &Result, &State);
                ok(Result.Status == Expect->Status, "locale %s char %04x size #%u: status %d, expected %d\n",
                   Locales[Locale], Chars[Char], Size, Result.Status, Expect->Status);
                ok(Result.Error == Expect->Error, "locale %s char %04x size #%u: errno %d, expected %d\n",
                   Locales[Locale], Chars[Char], Size, Result.Error, Expect->Error);
                ok(Result.Length == Expect->Length, "locale %s char %04x size #%u: length %d, expected %d\n",
                   Locales[Locale], Chars[Char], Size, Result.Length, Expect->Length);
                ok(!memcmp(Result.Bytes, Expect->Bytes, sizeof(Result.Bytes)),
                   "locale %s char %04x size #%u: bytes %02x %02x %02x, expected %02x %02x %02x\n",
                   Locales[Locale], Chars[Char], Size, Result.Bytes[0], Result.Bytes[1], Result.Bytes[2],
                   Expect->Bytes[0], Expect->Bytes[1], Expect->Bytes[2]);
                ok(State == 0, "locale %s char %04x size #%u: state %d\n",
                   Locales[Locale], Chars[Char], Size, (int)State);
            }
        }
    }

    p_setlocale(LC_ALL, "C");

    State = 5;
    *p_errno() = 7;
    Length = p_wcrtomb(NULL, 0x41, &State);
    Error = *p_errno();
    ok(Length == 1, "wcrtomb without a buffer returned %d\n", (int)Length);
    ok(State == 0, "wcrtomb without a buffer left state %d\n", (int)State);
    ok(Error == 7, "wcrtomb without a buffer set errno %d\n", Error);

    *p_errno() = 7;
    Length = p_wcrtomb(NULL, 0x3042, NULL);
    Error = *p_errno();
    ok(Length == (size_t)-1, "wcrtomb without a buffer returned %d for U+3042\n", (int)Length);
    ok(Error == EILSEQ, "wcrtomb without a buffer set errno %d, expected %d\n", Error, EILSEQ);
}
