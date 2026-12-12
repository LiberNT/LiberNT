/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for locale-aware integer string conversion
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

typedef struct IntegerCase
{
    const char *Label;
    const char *Input;
    int Base;
    LocaleChoice Locale;
    long EndOffset;
    unsigned long long LongBits;
    unsigned long long ULongBits;
    unsigned long long I64Bits;
    unsigned long long UI64Bits;
    int LongErrno;
    int ULongErrno;
    int I64Errno;
    int UI64Errno;
} IntegerCase;

static const IntegerCase Cases[] =
{
    { "decimal", "123x", 10, LocaleC, 3, 0x7bULL, 0x7bULL, 0x7bULL, 0x7bULL, 7, 7, 7, 7 },
    { "spaces and negative sign", "  -123x", 10, LocaleC, 6, 0xffffff85ULL, 0xffffff85ULL, 0xffffffffffffff85ULL, 0xffffffffffffff85ULL, 7, 7, 7, 7 },
    { "positive sign", "+123x", 10, LocaleC, 4, 0x7bULL, 0x7bULL, 0x7bULL, 0x7bULL, 7, 7, 7, 7 },
    { "hexadecimal base zero", "0x1fx", 0, LocaleC, 4, 0x1fULL, 0x1fULL, 0x1fULL, 0x1fULL, 7, 7, 7, 7 },
    { "uppercase hexadecimal", "0X1Fx", 16, LocaleC, 4, 0x1fULL, 0x1fULL, 0x1fULL, 0x1fULL, 7, 7, 7, 7 },
    { "octal base zero", "077x", 0, LocaleC, 3, 0x3fULL, 0x3fULL, 0x3fULL, 0x3fULL, 7, 7, 7, 7 },
    { "invalid octal digit", "089x", 0, LocaleC, 1, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "binary input", "101x", 2, LocaleC, 3, 0x5ULL, 0x5ULL, 0x5ULL, 0x5ULL, 7, 7, 7, 7 },
    { "base sixteen letters", "ffx", 16, LocaleC, 2, 0xffULL, 0xffULL, 0xffULL, 0xffULL, 7, 7, 7, 7 },
    { "base thirty six", "zx", 36, LocaleC, 2, 0x50dULL, 0x50dULL, 0x50dULL, 0x50dULL, 7, 7, 7, 7 },
    { "conversion mismatch", "abc", 10, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "empty input", "", 10, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "whitespace-only input", "   ", 10, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "negative sign only", "-", 10, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "positive sign only", "+", 10, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "German comma separator", "1,234", 10, LocaleGerman, 1, 0x1ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "German point separator", "1.234", 10, LocaleGerman, 1, 0x1ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "C comma separator", "1,234", 10, LocaleC, 1, 0x1ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "null comma separator", "1,234", 10, LocaleNull, 1, 0x1ULL, 0x1ULL, 0x1ULL, 0x1ULL, 7, 7, 7, 7 },
    { "tab whitespace", "\t12x", 10, LocaleC, 3, 0xcULL, 0xcULL, 0xcULL, 0xcULL, 7, 7, 7, 7 },
    { "vertical tab whitespace", "\v12x", 10, LocaleC, 3, 0xcULL, 0xcULL, 0xcULL, 0xcULL, 7, 7, 7, 7 },
    { "long overflow", "2147483648x", 10, LocaleC, 10, 0x7fffffffULL, 0x80000000ULL, 0x80000000ULL, 0x80000000ULL, 34, 7, 7, 7 },
    { "long negative overflow", "-2147483649x", 10, LocaleC, 11, 0x80000000ULL, 0x7fffffffULL, 0xffffffff7fffffffULL, 0xffffffff7fffffffULL, 34, 7, 7, 7 },
    { "long long overflow", "9223372036854775808x", 10, LocaleC, 19, 0x7fffffffULL, 0xffffffffULL, 0x7fffffffffffffffULL, 0x8000000000000000ULL, 34, 34, 34, 7 },
    { "long long negative overflow", "-9223372036854775809x", 10, LocaleC, 20, 0x80000000ULL, 0xffffffffULL, 0x8000000000000000ULL, 0x7fffffffffffffffULL, 34, 34, 34, 7 },
    { "unsigned negative one", "-1x", 10, LocaleC, 2, 0xffffffffULL, 0xffffffffULL, 0xffffffffffffffffULL, 0xffffffffffffffffULL, 7, 7, 7, 7 },
    { "unsigned long overflow", "4294967296x", 10, LocaleC, 10, 0x7fffffffULL, 0xffffffffULL, 0x100000000ULL, 0x100000000ULL, 34, 34, 7, 7 },
    { "maximum unsigned long long", "18446744073709551615x", 10, LocaleC, 20, 0x7fffffffULL, 0xffffffffULL, 0x7fffffffffffffffULL, 0xffffffffffffffffULL, 34, 34, 34, 7 },
    { "unsigned long long overflow", "18446744073709551616x", 10, LocaleC, 20, 0x7fffffffULL, 0xffffffffULL, 0x7fffffffffffffffULL, 0xffffffffffffffffULL, 34, 34, 34, 34 },
    { "hexadecimal prefix only", "0x", 0, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "hexadecimal prefix mismatch", "0xz", 0, LocaleC, 0, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 },
    { "octal invalid digit", "09", 8, LocaleC, 1, 0x0ULL, 0x0ULL, 0x0ULL, 0x0ULL, 7, 7, 7, 7 }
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

static void CheckNarrowLong(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtol_l(Case->Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned long)Value == Case->LongBits,
       "%s: _strtol_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)(unsigned long)Value, Case->LongBits);
    ok(End == Case->Input + Case->EndOffset, "%s: _strtol_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Case->Input + Case->EndOffset));
    ok(ErrnoValue == Case->LongErrno, "%s: _strtol_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->LongErrno);
    ok(DosValue == 7, "%s: _strtol_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowULong(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    unsigned long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtoul_l(Case->Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->ULongBits,
       "%s: _strtoul_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)Value, Case->ULongBits);
    ok(End == Case->Input + Case->EndOffset, "%s: _strtoul_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Case->Input + Case->EndOffset));
    ok(ErrnoValue == Case->ULongErrno, "%s: _strtoul_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->ULongErrno);
    ok(DosValue == 7, "%s: _strtoul_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowI64(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtoi64_l(Case->Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->I64Bits,
       "%s: _strtoi64_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)Value, Case->I64Bits);
    ok(End == Case->Input + Case->EndOffset, "%s: _strtoi64_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Case->Input + Case->EndOffset));
    ok(ErrnoValue == Case->I64Errno, "%s: _strtoi64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->I64Errno);
    ok(DosValue == 7, "%s: _strtoi64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckNarrowUI64(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    char *End = NULL;
    unsigned long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    Value = _strtoui64_l(Case->Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(Value == Case->UI64Bits,
       "%s: _strtoui64_l bits are %llx, expected %llx\n", Case->Label,
       Value, Case->UI64Bits);
    ok(End == Case->Input + Case->EndOffset, "%s: _strtoui64_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Case->Input + Case->EndOffset));
    ok(ErrnoValue == Case->UI64Errno, "%s: _strtoui64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->UI64Errno);
    ok(DosValue == 7, "%s: _strtoui64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideLong(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstol_l(Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)(unsigned long)Value == Case->LongBits,
       "%s: _wcstol_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)(unsigned long)Value, Case->LongBits);
    ok(End == Input + Case->EndOffset, "%s: _wcstol_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Input + Case->EndOffset));
    ok(ErrnoValue == Case->LongErrno, "%s: _wcstol_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->LongErrno);
    ok(DosValue == 7, "%s: _wcstol_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideULong(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    unsigned long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstoul_l(Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->ULongBits,
       "%s: _wcstoul_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)Value, Case->ULongBits);
    ok(End == Input + Case->EndOffset, "%s: _wcstoul_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Input + Case->EndOffset));
    ok(ErrnoValue == Case->ULongErrno, "%s: _wcstoul_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->ULongErrno);
    ok(DosValue == 7, "%s: _wcstoul_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideI64(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstoi64_l(Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)Value == Case->I64Bits,
       "%s: _wcstoi64_l bits are %llx, expected %llx\n", Case->Label,
       (unsigned long long)Value, Case->I64Bits);
    ok(End == Input + Case->EndOffset, "%s: _wcstoi64_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Input + Case->EndOffset));
    ok(ErrnoValue == Case->I64Errno, "%s: _wcstoi64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->I64Errno);
    ok(DosValue == 7, "%s: _wcstoi64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static void CheckWideUI64(const IntegerCase *Case, _locale_t CLocale, _locale_t German)
{
    wchar_t Input[64];
    wchar_t *End = NULL;
    unsigned long long Value;
    int ErrnoValue;
    unsigned long DosValue;

    WideInput(Case->Input, Input, 64);
    ResetState();
    Value = _wcstoui64_l(Input, &End, Case->Base, SelectLocale(Case->Locale, CLocale, German));
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok(Value == Case->UI64Bits,
       "%s: _wcstoui64_l bits are %llx, expected %llx\n", Case->Label,
       Value, Case->UI64Bits);
    ok(End == Input + Case->EndOffset, "%s: _wcstoui64_l end is %p, expected %p\n",
       Case->Label, (void *)End, (void *)(Input + Case->EndOffset));
    ok(ErrnoValue == Case->UI64Errno, "%s: _wcstoui64_l errno is %d, expected %d\n",
       Case->Label, ErrnoValue, Case->UI64Errno);
    ok(DosValue == 7, "%s: _wcstoui64_l doserrno is %lu, expected 7\n",
       Case->Label, DosValue);
}

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                                          const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    UNREFERENCED_PARAMETER(Expression);
    UNREFERENCED_PARAMETER(Function);
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Line);
    UNREFERENCED_PARAMETER(Reserved);
    ++InvalidParameters;
}

static void CheckInvalidBase(int Base, _locale_t CLocale)
{
    const char *Input = "123x";
    wchar_t WideInput[] = L"123x";
    char *End;
    wchar_t *WideEnd;

#define CHECK_INVALID_NARROW(Call, Name) \
    do \
    { \
        unsigned long long Value; \
        int ErrnoValue; \
        unsigned long DosValue; \
        End = NULL; \
        ResetState(); \
        InvalidParameters = 0; \
        Value = (unsigned long long)(Call); \
        ErrnoValue = errno; \
        DosValue = (unsigned long)_doserrno; \
        ok(Value == 0, "base %d: " Name " bits are %llx, expected 0\n", Base, Value); \
        ok(End == Input, "base %d: " Name " end is %p, expected %p\n", Base, \
           (void *)End, (void *)Input); \
        ok(ErrnoValue == EINVAL, "base %d: " Name " errno is %d, expected EINVAL\n", Base, ErrnoValue); \
        ok(DosValue == 7, "base %d: " Name " doserrno is %lu, expected 7\n", Base, DosValue); \
        ok(InvalidParameters == 1, "base %d: " Name " invalid parameter count is %u\n", \
           Base, InvalidParameters); \
    } while (0)

#define CHECK_INVALID_WIDE(Call, Name) \
    do \
    { \
        unsigned long long Value; \
        int ErrnoValue; \
        unsigned long DosValue; \
        WideEnd = NULL; \
        ResetState(); \
        InvalidParameters = 0; \
        Value = (unsigned long long)(Call); \
        ErrnoValue = errno; \
        DosValue = (unsigned long)_doserrno; \
        ok(Value == 0, "base %d: " Name " bits are %llx, expected 0\n", Base, Value); \
        ok(WideEnd == WideInput, "base %d: " Name " end is %p, expected %p\n", Base, \
           (void *)WideEnd, (void *)WideInput); \
        ok(ErrnoValue == EINVAL, "base %d: " Name " errno is %d, expected EINVAL\n", Base, ErrnoValue); \
        ok(DosValue == 7, "base %d: " Name " doserrno is %lu, expected 7\n", Base, DosValue); \
        ok(InvalidParameters == 1, "base %d: " Name " invalid parameter count is %u\n", \
           Base, InvalidParameters); \
    } while (0)

    CHECK_INVALID_NARROW(_strtol_l(Input, &End, Base, CLocale), "_strtol_l");
    CHECK_INVALID_NARROW(_strtoul_l(Input, &End, Base, CLocale), "_strtoul_l");
    CHECK_INVALID_NARROW(_strtoi64_l(Input, &End, Base, CLocale), "_strtoi64_l");
    CHECK_INVALID_NARROW(_strtoui64_l(Input, &End, Base, CLocale), "_strtoui64_l");
    CHECK_INVALID_WIDE(_wcstol_l(WideInput, &WideEnd, Base, CLocale), "_wcstol_l");
    CHECK_INVALID_WIDE(_wcstoul_l(WideInput, &WideEnd, Base, CLocale), "_wcstoul_l");
    CHECK_INVALID_WIDE(_wcstoi64_l(WideInput, &WideEnd, Base, CLocale), "_wcstoi64_l");
    CHECK_INVALID_WIDE(_wcstoui64_l(WideInput, &WideEnd, Base, CLocale), "_wcstoui64_l");

#undef CHECK_INVALID_NARROW
#undef CHECK_INVALID_WIDE
}

static void CheckNullEndPointers(_locale_t German)
{
    wchar_t Input[16];
    long LongValue;
    long long I64Value;
    int ErrnoValue;
    unsigned long DosValue;

    ResetState();
    LongValue = _strtol_l("  -123x", NULL, 10, German);
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long)(unsigned long)LongValue == 0xffffff85UL,
       "_strtol_l with a null end pointer bits are %lx\n", (unsigned long)(unsigned long)LongValue);
    ok(ErrnoValue == 7, "_strtol_l with a null end pointer errno is %d\n", ErrnoValue);
    ok(DosValue == 7, "_strtol_l with a null end pointer doserrno is %lu\n", DosValue);

    WideInput("  -123x", Input, 16);
    ResetState();
    I64Value = _wcstoi64_l(Input, NULL, 10, German);
    ErrnoValue = errno;
    DosValue = (unsigned long)_doserrno;
    ok((unsigned long long)I64Value == 0xffffffffffffff85ULL,
       "_wcstoi64_l with a null end pointer bits are %llx\n", (unsigned long long)I64Value);
    ok(ErrnoValue == 7, "_wcstoi64_l with a null end pointer errno is %d\n", ErrnoValue);
    ok(DosValue == 7, "_wcstoi64_l with a null end pointer doserrno is %lu\n", DosValue);
}

START_TEST(stdlib_integer_locale)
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
            CheckNarrowLong(&Cases[Index], CLocale, German);
            CheckNarrowULong(&Cases[Index], CLocale, German);
            CheckNarrowI64(&Cases[Index], CLocale, German);
            CheckNarrowUI64(&Cases[Index], CLocale, German);
            CheckWideLong(&Cases[Index], CLocale, German);
            CheckWideULong(&Cases[Index], CLocale, German);
            CheckWideI64(&Cases[Index], CLocale, German);
            CheckWideUI64(&Cases[Index], CLocale, German);
        }
        CheckNullEndPointers(German);
        {
            static const int InvalidBases[] = { 1, 37, -1 };
            _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

            for (Index = 0; Index < sizeof(InvalidBases) / sizeof(InvalidBases[0]); ++Index)
                CheckInvalidBase(InvalidBases[Index], CLocale);
            _set_thread_local_invalid_parameter_handler(Previous);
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
