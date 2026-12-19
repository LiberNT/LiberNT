/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for locale-aware numeric string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef enum LocaleChoice
{
    LocaleC,
    LocaleGerman,
    LocaleNull
} LocaleChoice;

typedef struct NumericCase
{
    const char *Label;
    const char *Input;
    LocaleChoice Locale;
    long EndOffset;
    int ExpectedErrno;
    unsigned long long DoubleBits;
    unsigned long long FloatBits;
} NumericCase;

static const NumericCase LocaleCases[] =
{
    { "C locale stops at a comma", "123,5x", LocaleC, 3, 7, 0x405ec00000000000ULL, 0x42f60000ULL },
    { "German locale accepts a comma", "123,5x", LocaleGerman, 5, 7, 0x405ee00000000000ULL, 0x42f70000ULL },
    { "null locale stops at a comma", "123,5x", LocaleNull, 3, 7, 0x405ec00000000000ULL, 0x42f60000ULL },
    { "C locale accepts a point", "123.5x", LocaleC, 5, 7, 0x405ee00000000000ULL, 0x42f70000ULL },
    { "German locale stops at a point", "123.5x", LocaleGerman, 3, 7, 0x405ec00000000000ULL, 0x42f60000ULL },
    { "null locale accepts a point", "123.5x", LocaleNull, 5, 7, 0x405ee00000000000ULL, 0x42f70000ULL },
    { "German locale accepts a leading comma", ",5x", LocaleGerman, 2, 7, 0x3fe0000000000000ULL, 0x3f000000ULL },
    { "C locale accepts a leading point", ".5x", LocaleC, 2, 7, 0x3fe0000000000000ULL, 0x3f000000ULL },
    { "German locale skips leading whitespace", "  12,5x", LocaleGerman, 6, 7, 0x4029000000000000ULL, 0x41480000ULL },
    { "German locale accepts a negative value", "-12,5x", LocaleGerman, 5, 7, 0xc029000000000000ULL, 0xc1480000ULL },
    { "German locale consumes a trailing comma", "123,", LocaleGerman, 4, 7, 0x405ec00000000000ULL, 0x42f60000ULL },
    { "C locale consumes a trailing point", "123.", LocaleC, 4, 7, 0x405ec00000000000ULL, 0x42f60000ULL },
    { "German locale treats a comma as a decimal separator", "1,234", LocaleGerman, 5, 7, 0x3ff3be76c8b43958ULL, 0x3f9df3b6ULL }
};

static const NumericCase SpecialCases[] =
{
    { "conversion mismatch", "abc", LocaleGerman, 0, 7, 0x0ULL, 0x0ULL },
    { "empty input", "", LocaleGerman, 0, 7, 0x0ULL, 0x0ULL },
    { "whitespace-only input", "   ", LocaleGerman, 0, 7, 0x0ULL, 0x0ULL },
    { "incomplete exponent", "1e", LocaleC, 1, 7, 0x3ff0000000000000ULL, 0x0ULL },
    { "hexadecimal floating input", "0x1.8p1x", LocaleC, 7, 7, 0x4008000000000000ULL, 0x0ULL },
    { "infinite input", "infx", LocaleC, 3, 7, 0x7ff0000000000000ULL, 0x0ULL },
    { "infinity input", "INFINITYx", LocaleC, 8, 7, 0x7ff0000000000000ULL, 0x0ULL },
    { "nan input", "nanx", LocaleC, 3, 7, 0x7fffffffffffffffULL, 0x0ULL },
    { "nan payload input", "nan(123)x", LocaleC, 8, 7, 0x7fffffffffffffffULL, 0x0ULL },
    { "overflow input", "1e9999", LocaleC, 6, ERANGE, 0x7ff0000000000000ULL, 0x0ULL },
    { "underflow input", "1e-9999", LocaleC, 7, ERANGE, 0x0ULL, 0x0ULL }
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

static unsigned long long DoubleBits(double Value)
{
    unsigned long long Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static unsigned long long FloatBits(float Value)
{
    unsigned Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static unsigned long long LongDoubleBits(long double Value)
{
    unsigned long long Bits = 0;

    memcpy(&Bits, &Value, sizeof(Value) < sizeof(Bits) ? sizeof(Value) : sizeof(Bits));
    return Bits;
}

static _locale_t SelectLocale(LocaleChoice Choice, _locale_t CLocale, _locale_t German)
{
    if (Choice == LocaleC)
        return CLocale;
    if (Choice == LocaleGerman)
        return German;
    return NULL;
}

static void CheckResult(const char *Label, const char *Api,
                        unsigned long long Bits, unsigned long long ExpectedBits,
                        const void *End, const void *ExpectedEnd,
                        int ErrnoValue, unsigned long DosValue, int ExpectedErrno)
{
    ok(Bits == ExpectedBits, "%s %s bits are %llx, expected %llx\n",
       Label, Api, Bits, ExpectedBits);
    ok(End == ExpectedEnd, "%s %s end is %p, expected %p\n",
       Label, Api, End, ExpectedEnd);
    ok(ErrnoValue == ExpectedErrno, "%s %s errno is %d, expected %d\n",
       Label, Api, ErrnoValue, ExpectedErrno);
    ok(DosValue == 7, "%s %s doserrno is %lu, expected 7\n",
       Label, Api, DosValue);
}

static void CheckNarrowDouble(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    double Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtod_l(Case->Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_strtod_l", DoubleBits(Value), Case->DoubleBits,
                End, Case->Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
}

static void CheckNarrowFloat(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    float Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtof_l(Case->Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_strtof_l", FloatBits(Value), Case->FloatBits,
                End, Case->Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
}

static void CheckNarrowLongDouble(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    long double Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtold_l(Case->Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_strtold_l", LongDoubleBits(Value), Case->DoubleBits,
                End, Case->Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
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

static void CheckWideDouble(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    double Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstod_l(Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_wcstod_l", DoubleBits(Value), Case->DoubleBits,
                End, Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
}

static void CheckWideFloat(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    float Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstof_l(Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_wcstof_l", FloatBits(Value), Case->FloatBits,
                End, Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
}

static void CheckWideLongDouble(const NumericCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    long double Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstold_l(Input, &End, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    CheckResult(Case->Label, "_wcstold_l", LongDoubleBits(Value), Case->DoubleBits,
                End, Input + Case->EndOffset, ErrnoValue, DosValue, Case->ExpectedErrno);
}

static void CheckNullEndPointers(_locale_t German)
{
    wchar_t Input[64];
    double NarrowValue;
    double WideValue;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    NarrowValue = _strtod_l("123,5x", NULL, German);
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(DoubleBits(NarrowValue) == 0x405ee00000000000ULL,
       "_strtod_l with a null end pointer bits are %llx\n", DoubleBits(NarrowValue));
    ok(ErrnoValue == 7, "_strtod_l with a null end pointer errno is %d\n", ErrnoValue);
    ok(DosValue == 7, "_strtod_l with a null end pointer doserrno is %lu\n", DosValue);

    WideInput("123,5x", Input, 64);
    ResetState();
    WideValue = _wcstod_l(Input, NULL, German);
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(DoubleBits(WideValue) == 0x405ee00000000000ULL,
       "_wcstod_l with a null end pointer bits are %llx\n", DoubleBits(WideValue));
    ok(ErrnoValue == 7, "_wcstod_l with a null end pointer errno is %d\n", ErrnoValue);
    ok(DosValue == 7, "_wcstod_l with a null end pointer doserrno is %lu\n", DosValue);
}

START_TEST(stdlib_numeric_locale)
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
    ok(sizeof(long double) == 8, "long double size is %u, expected 8\n", (unsigned)sizeof(long double));
    if (CLocale && German && LocaleSet)
    {
        for (Index = 0; Index < sizeof(LocaleCases) / sizeof(LocaleCases[0]); ++Index)
        {
            CheckNarrowDouble(&LocaleCases[Index], CLocale, German);
            CheckNarrowFloat(&LocaleCases[Index], CLocale, German);
            CheckNarrowLongDouble(&LocaleCases[Index], CLocale, German);
            CheckWideDouble(&LocaleCases[Index], CLocale, German);
            CheckWideFloat(&LocaleCases[Index], CLocale, German);
            CheckWideLongDouble(&LocaleCases[Index], CLocale, German);
        }
        for (Index = 0; Index < sizeof(SpecialCases) / sizeof(SpecialCases[0]); ++Index)
        {
            CheckNarrowDouble(&SpecialCases[Index], CLocale, German);
            CheckWideDouble(&SpecialCases[Index], CLocale, German);
        }
        CheckNullEndPointers(German);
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
