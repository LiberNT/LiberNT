/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for locale-aware convenience numeric conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef enum LocaleChoice
{
    LocaleC,
    LocaleGerman,
    LocaleNull
} LocaleChoice;

typedef struct SimpleCase
{
    const char *Label;
    const char *Input;
    LocaleChoice Locale;
    unsigned long long DoubleBits;
    unsigned long long IntBits;
    unsigned long long LongBits;
    unsigned long long I64Bits;
    int DoubleErrno;
    int IntErrno;
    int LongErrno;
    int I64Errno;
} SimpleCase;

static const SimpleCase Cases[] =
{
    { "decimal", "123x", LocaleC, 0x405ec00000000000ULL, 0x7bULL, 0x7bULL, 0x7bULL, 7, 7, 7, 7 },
    { "spaces and negative sign", "  -123x", LocaleC, 0xc05ec00000000000ULL, 0xffffff85ULL, 0xffffff85ULL, 0xffffffffffffff85ULL, 7, 7, 7, 7 },
    { "positive sign", "+123x", LocaleC, 0x405ec00000000000ULL, 0x7bULL, 0x7bULL, 0x7bULL, 7, 7, 7, 7 },
    { "C comma decimal", "1,5x", LocaleC, 0x3ff0000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "German comma decimal", "1,5x", LocaleGerman, 0x3ff8000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "null comma decimal", "1,5x", LocaleNull, 0x3ff0000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "C point decimal", "1.5x", LocaleC, 0x3ff8000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "German point decimal", "1.5x", LocaleGerman, 0x3ff0000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "conversion mismatch", "abc", LocaleC, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "empty input", "", LocaleC, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "whitespace-only input", "   ", LocaleC, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "negative sign only", "-", LocaleC, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "int maximum", "2147483647", LocaleC, 0x41dfffffffc00000ULL, 0x7fffffffULL, 0x7fffffffULL, 0x7fffffffULL, 7, 7, 7, 7 },
    { "int overflow", "2147483648", LocaleC, 0x41e0000000000000ULL, 0x7fffffffULL, 0x7fffffffULL, 0x80000000ULL, 7, ERANGE, ERANGE, 7 },
    { "int minimum", "-2147483648", LocaleC, 0xc1e0000000000000ULL, 0x80000000ULL, 0x80000000ULL, 0xffffffff80000000ULL, 7, 7, 7, 7 },
    { "int underflow", "-2147483649", LocaleC, 0xc1e0000000200000ULL, 0x80000000ULL, 0x80000000ULL, 0xffffffff7fffffffULL, 7, ERANGE, ERANGE, 7 },
    { "unsigned long maximum input", "4294967295", LocaleC, 0x41efffffffe00000ULL, 0x7fffffffULL, 0x7fffffffULL, 0xffffffffULL, 7, ERANGE, ERANGE, 7 },
    { "int64 maximum", "9223372036854775807", LocaleC, 0x43e0000000000000ULL, 0x7fffffffULL, 0x7fffffffULL, 0x7fffffffffffffffULL, 7, ERANGE, ERANGE, 7 },
    { "int64 overflow", "9223372036854775808", LocaleC, 0x43e0000000000000ULL, 0x7fffffffULL, 0x7fffffffULL, 0x7fffffffffffffffULL, 7, ERANGE, ERANGE, ERANGE },
    { "int64 minimum", "-9223372036854775808", LocaleC, 0xc3e0000000000000ULL, 0x80000000ULL, 0x80000000ULL, 0x8000000000000000ULL, 7, ERANGE, ERANGE, 7 },
    { "int64 underflow", "-9223372036854775809", LocaleC, 0xc3e0000000000000ULL, 0x80000000ULL, 0x80000000ULL, 0x8000000000000000ULL, 7, ERANGE, ERANGE, ERANGE },
    { "floating overflow", "1e9999", LocaleC, 0x7ff0000000000000ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "floating underflow", "1e-9999", LocaleC, 0x0ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "infinite input", "infx", LocaleC, 0x7ff0000000000000ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "nan input", "nanx", LocaleC, 0x7fffffffffffffffULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "hexadecimal floating input", "0x1.8p1x", LocaleC, 0x4008000000000000ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 }
};

static void ResetState(void)
{
    errno = 7;
    _doserrno = 7;
}

static char *SaveNumericLocale(void)
{
    const char *Current = setlocale(LC_NUMERIC, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreNumericLocale(const char *Saved)
{
    return setlocale(LC_NUMERIC, Saved) != NULL;
}

static _locale_t SelectLocale(LocaleChoice Choice, _locale_t CLocale, _locale_t German)
{
    if (Choice == LocaleC)
        return CLocale;
    if (Choice == LocaleGerman)
        return German;
    return NULL;
}

static unsigned long long GetDoubleBits(double Value)
{
    unsigned long long Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void WideInput(const char *Input, wchar_t *Output, size_t Count)
{
    size_t Length = strlen(Input);
    size_t Index;

    if (Length >= Count)
        Length = Count - 1;
    for (Index = 0; Index < Length; ++Index)
        Output[Index] = (unsigned char)Input[Index];
    Output[Length] = L'\0';
}

static void CheckNarrowDouble(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    double Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _atof_l(Case->Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(GetDoubleBits(Value) == Case->DoubleBits, "%s: _atof_l bits are %llx, expected %llx\n",
       Case->Label, GetDoubleBits(Value), Case->DoubleBits);
    ok(ErrnoValue == Case->DoubleErrno, "%s: _atof_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->DoubleErrno);
    ok(DosValue == 7, "%s: _atof_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowInt(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    int Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _atoi_l(Case->Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned)Value == Case->IntBits, "%s: _atoi_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)(unsigned)Value, Case->IntBits);
    ok(ErrnoValue == Case->IntErrno, "%s: _atoi_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->IntErrno);
    ok(DosValue == 7, "%s: _atoi_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowLong(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _atol_l(Case->Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned long)Value == Case->LongBits, "%s: _atol_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)(unsigned long)Value, Case->LongBits);
    ok(ErrnoValue == Case->LongErrno, "%s: _atol_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->LongErrno);
    ok(DosValue == 7, "%s: _atol_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowI64(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _atoi64_l(Case->Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->I64Bits, "%s: _atoi64_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)Value, Case->I64Bits);
    ok(ErrnoValue == Case->I64Errno, "%s: _atoi64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->I64Errno);
    ok(DosValue == 7, "%s: _atoi64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideDouble(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    double Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wtof_l(Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(GetDoubleBits(Value) == Case->DoubleBits, "%s: _wtof_l bits are %llx, expected %llx\n",
       Case->Label, GetDoubleBits(Value), Case->DoubleBits);
    ok(ErrnoValue == Case->DoubleErrno, "%s: _wtof_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->DoubleErrno);
    ok(DosValue == 7, "%s: _wtof_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideInt(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    int Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wtoi_l(Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned)Value == Case->IntBits, "%s: _wtoi_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)(unsigned)Value, Case->IntBits);
    ok(ErrnoValue == Case->IntErrno, "%s: _wtoi_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->IntErrno);
    ok(DosValue == 7, "%s: _wtoi_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideLong(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wtol_l(Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned long)Value == Case->LongBits, "%s: _wtol_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)(unsigned long)Value, Case->LongBits);
    ok(ErrnoValue == Case->LongErrno, "%s: _wtol_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->LongErrno);
    ok(DosValue == 7, "%s: _wtol_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideI64(const SimpleCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wtoi64_l(Input, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->I64Bits, "%s: _wtoi64_l bits are %llx, expected %llx\n",
       Case->Label, (unsigned long long)Value, Case->I64Bits);
    ok(ErrnoValue == Case->I64Errno, "%s: _wtoi64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->I64Errno);
    ok(DosValue == 7, "%s: _wtoi64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

START_TEST(stdlib_simple_numeric)
{
    _locale_t CLocale;
    _locale_t German;
    char *SavedLocale = SaveNumericLocale();
    int LocaleSet = SavedLocale && setlocale(LC_NUMERIC, "C") != NULL;
    int LocaleRestored = 1;
    size_t Index;

    CLocale = _create_locale(LC_ALL, "C");
    German = _create_locale(LC_ALL, "de-DE");
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(German != NULL, "failed to create the German locale\n");
    ok(LocaleSet, "failed to select the C numeric locale\n");
    if (CLocale && German && LocaleSet)
    {
        for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
        {
            CheckNarrowDouble(&Cases[Index], CLocale, German);
            CheckNarrowInt(&Cases[Index], CLocale, German);
            CheckNarrowLong(&Cases[Index], CLocale, German);
            CheckNarrowI64(&Cases[Index], CLocale, German);
            CheckWideDouble(&Cases[Index], CLocale, German);
            CheckWideInt(&Cases[Index], CLocale, German);
            CheckWideLong(&Cases[Index], CLocale, German);
            CheckWideI64(&Cases[Index], CLocale, German);
        }
    }
    if (German)
        _free_locale(German);
    if (CLocale)
        _free_locale(CLocale);
    if (SavedLocale)
    {
        LocaleRestored = RestoreNumericLocale(SavedLocale);
        free(SavedLocale);
    }
    ok(LocaleRestored, "failed to restore the numeric locale\n");
}
