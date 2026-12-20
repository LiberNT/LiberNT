/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _strlwr_s, _strlwr_s_l, _strupr_s and _strupr_s_l
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <wchar.h>

typedef int (__cdecl *PFN_STRCASE_S)(char *, size_t);
typedef int (__cdecl *PFN_STRCASE_S_L)(char *, size_t, _locale_t);

static PFN_STRCASE_S p_strlwr_s;
static PFN_STRCASE_S p_strupr_s;
static PFN_STRCASE_S_L p_strlwr_s_l;
static PFN_STRCASE_S_L p_strupr_s_l;
static int TestCase;

static int __cdecl CallLower(char *Str, size_t Size, _locale_t Locale)
{
    return p_strlwr_s_l(Str, Size, Locale);
}

static int __cdecl CallUpper(char *Str, size_t Size, _locale_t Locale)
{
    return p_strupr_s_l(Str, Size, Locale);
}

static int __cdecl CallLowerSimple(char *Str, size_t Size, _locale_t Locale)
{
    return p_strlwr_s(Str, Size);
}

static int __cdecl CallUpperSimple(char *Str, size_t Size, _locale_t Locale)
{
    return p_strupr_s(Str, Size);
}

static void
CheckConversion(PFN_STRCASE_S_L Function, const char *Input, size_t Size,
                _locale_t Locale, const char *Expected, const char *Label)
{
    char Buffer[16];
    int CaseNo = ++TestCase;
    int Status;

    memset(Buffer, 'X', sizeof(Buffer));
    strcpy(Buffer, Input);
    *_errno() = 0;
    Status = Function(Buffer, Size, Locale);
    ok(Status == 0 && strcmp(Buffer, Expected) == 0,
       "case %d %s status %d errno %d output <%s>\n",
       CaseNo, Label, Status, *_errno(), Buffer);
}

static void
CheckTail(PFN_STRCASE_S_L Function, const char *Input, char Fill,
          _locale_t Locale, const char *Expected, const char *Label)
{
    char Buffer[10];
    int CaseNo = ++TestCase;
    int Status;

    memset(Buffer, Fill, sizeof(Buffer));
    strcpy(Buffer, Input);
    *_errno() = 0;
    Status = Function(Buffer, sizeof(Buffer), Locale);
    ok(Status == 0 && strcmp(Buffer, Expected) == 0 &&
       Buffer[strlen(Expected) + 1] == Fill && Buffer[sizeof(Buffer) - 1] == Fill,
       "case %d %s status %d errno %d output <%s> tail %c %c\n",
       CaseNo, Label, Status, *_errno(), Buffer,
       Buffer[strlen(Expected) + 1], Buffer[sizeof(Buffer) - 1]);
}

static void
CheckValidation(PFN_STRCASE_S_L Function, _locale_t Locale, const char *Label)
{
    int CaseNo;
    int Status;

    CaseNo = ++TestCase;
    *_errno() = 0;
    Status = Function(NULL, 8, Locale);
    ok(Status == EINVAL && *_errno() == EINVAL,
       "case %d %s null status %d errno %d\n",
       CaseNo, Label, Status, *_errno());

    {
        char Buffer[4] = { 'a', 'b', 'c', 0 };

        CaseNo = ++TestCase;
        *_errno() = 0;
        Status = Function(Buffer, 0, Locale);
        ok(Status == EINVAL && *_errno() == EINVAL &&
           Buffer[0] == 0 && Buffer[1] == 'b' && Buffer[2] == 'c' && Buffer[3] == 0,
           "case %d %s zero-size status %d errno %d output %02x %02x %02x %02x\n",
           CaseNo, Label, Status, *_errno(),
           (unsigned char)Buffer[0], (unsigned char)Buffer[1],
           (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
    }

    {
        char Buffer[4] = { 'A', 'B', 'C', 0 };

        CaseNo = ++TestCase;
        *_errno() = 0;
        Status = Function(Buffer, 4, Locale);
        ok(Status == 0,
           "case %d %s exact-size status %d errno %d output <%s>\n",
           CaseNo, Label, Status, *_errno(), Buffer);
    }

    {
        char Buffer[3] = { 'A', 'B', 'C' };

        CaseNo = ++TestCase;
        *_errno() = 0;
        Status = Function(Buffer, sizeof(Buffer), Locale);
        ok(Status == EINVAL && *_errno() == EINVAL && Buffer[0] == '\0',
           "case %d %s unterminated status %d errno %d output %02x %02x %02x\n",
           CaseNo, Label, Status, *_errno(),
           (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2]);
    }
}

static void
RunCasePair(PFN_STRCASE_S_L Lower, PFN_STRCASE_S_L Upper, _locale_t Locale, const char *Label)
{
    CheckConversion(Lower, "AbC-xyZ", 8, Locale, "abc-xyz", Label);
    CheckConversion(Upper, "aBc-xyZ", 8, Locale, "ABC-XYZ", Label);
    CheckConversion(Lower, "", 1, Locale, "", Label);
    CheckConversion(Upper, "", 1, Locale, "", Label);
    CheckTail(Lower, "AbC", 'q', Locale, "abc", Label);
    CheckTail(Upper, "aBc", 'q', Locale, "ABC", Label);
    CheckValidation(Lower, Locale, Label);
    CheckValidation(Upper, Locale, Label);
}

START_TEST(_strlwrupr_s)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    _locale_t CLocale;

    p_strlwr_s = (PFN_STRCASE_S)GetProcAddress(Msvcrt, "_strlwr_s");
    p_strupr_s = (PFN_STRCASE_S)GetProcAddress(Msvcrt, "_strupr_s");
    p_strlwr_s_l = (PFN_STRCASE_S_L)GetProcAddress(Msvcrt, "_strlwr_s_l");
    p_strupr_s_l = (PFN_STRCASE_S_L)GetProcAddress(Msvcrt, "_strupr_s_l");
    ok(p_strlwr_s != NULL, "_strlwr_s is not exported\n");
    ok(p_strupr_s != NULL, "_strupr_s is not exported\n");
    ok(p_strlwr_s_l != NULL, "_strlwr_s_l is not exported\n");
    ok(p_strupr_s_l != NULL, "_strupr_s_l is not exported\n");
    if (!p_strlwr_s || !p_strupr_s || !p_strlwr_s_l || !p_strupr_s_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "_create_locale failed for C\n");

    RunCasePair(CallLowerSimple, CallUpperSimple, NULL, "simple");
    if (CLocale)
    {
        RunCasePair(CallLower, CallUpper, CLocale, "c-locale");
        _free_locale(CLocale);
    }
}
