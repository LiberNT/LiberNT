/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ICU string functions exported by icu.dll and icuuc.dll
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <apitest.h>
#include <stdint.h>
#include <string.h>

typedef int32_t (__cdecl *PFN_U_STRLEN)(const WCHAR *);

static void TestStrlen(PCSTR Dll, PFN_U_STRLEN pu_strlen)
{
    static const WCHAR Empty[] = L"";
    static const WCHAR Ascii[] = L"abc";
    static const WCHAR Pair[] = { 0xd83d, 0xde00, L'x', 0 };
    static const WCHAR Lone[] = { 0xdc00, 0xd800, 0 };
    static const WCHAR Embedded[] = { L'a', L'b', 0, L'c', L'd', 0 };

    ok(pu_strlen(Empty) == 0, "%s: u_strlen(\"\") = %d\n", Dll, pu_strlen(Empty));
    ok(pu_strlen(Ascii) == 3, "%s: u_strlen(\"abc\") = %d\n", Dll, pu_strlen(Ascii));
    ok(pu_strlen(Pair) == 3, "%s: u_strlen(pair) = %d\n", Dll, pu_strlen(Pair));
    ok(pu_strlen(Lone) == 2, "%s: u_strlen(lone) = %d\n", Dll, pu_strlen(Lone));
    ok(pu_strlen(Embedded) == 2, "%s: u_strlen(embedded) = %d\n", Dll, pu_strlen(Embedded));
}

START_TEST(ustring)
{
    HMODULE Icu, IcuUc;
    PFN_U_STRLEN IcuStrlen, IcuUcStrlen;

    Icu = LoadLibraryA("icu.dll");
    ok(Icu != NULL, "LoadLibrary(icu.dll) failed: %lu\n", GetLastError());
    IcuUc = LoadLibraryA("icuuc.dll");
    ok(IcuUc != NULL, "LoadLibrary(icuuc.dll) failed: %lu\n", GetLastError());
    if (!Icu || !IcuUc)
        return;

    IcuStrlen = (PFN_U_STRLEN)GetProcAddress(Icu, "u_strlen");
    ok(IcuStrlen != NULL, "icu.dll: no u_strlen\n");
    IcuUcStrlen = (PFN_U_STRLEN)GetProcAddress(IcuUc, "u_strlen");
    ok(IcuUcStrlen != NULL, "icuuc.dll: no u_strlen\n");
    ok(IcuUcStrlen == IcuStrlen, "icuuc.dll u_strlen %p, icu.dll u_strlen %p\n", IcuUcStrlen, IcuStrlen);

    if (IcuStrlen)
        TestStrlen("icu.dll", IcuStrlen);
    if (IcuUcStrlen)
        TestStrlen("icuuc.dll", IcuUcStrlen);

    FreeLibrary(IcuUc);
    FreeLibrary(Icu);
}

typedef struct UConverter UConverter;

static UConverter *(__cdecl *pucnv_open)(const char *, int32_t *);
static void (__cdecl *pucnv_close)(UConverter *);
static void (__cdecl *pucnv_reset)(UConverter *);
static const char *(__cdecl *pucnv_getName)(const UConverter *, int32_t *);
static void (__cdecl *pucnv_toUnicode)(UConverter *, WCHAR **, const WCHAR *,
                                      const char **, const char *, int32_t *, int8_t, int32_t *);
static int32_t (__cdecl *pucnv_toUCountPending)(const UConverter *, int32_t *);
static void (__cdecl *pucnv_fromUnicode)(UConverter *, char **, const char *,
                                        const WCHAR **, const WCHAR *, int32_t *, int8_t, int32_t *);
static int32_t (__cdecl *pucnv_fromUCountPending)(const UConverter *, int32_t *);

static void TestUtf8Names(void)
{
    static const char *const Names[] = {"UTF-8", "utf8"};

    for (UINT i = 0; i < ARRAYSIZE(Names); ++i)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open(Names[i], &Status);
        ok(Converter && Status <= 0, "Could not open %s, status %d\n", Names[i], Status);
        if (Converter)
        {
            const char *Name = pucnv_getName(Converter, &Status);
            ok(Name && !strcmp(Name, "UTF-8") && Status <= 0,
               "Unexpected canonical name for %s, status %d\n", Names[i], Status);
            pucnv_close(Converter);
        }
    }
}

static void TestDecode(void)
{
    static const char Input[] = "A\xc3\xa9\xf0\x9f\x98\x80Z";
    static const WCHAR Expected[] = {L'A', 0x00e9, 0xd83d, 0xde00, L'Z'};
    WCHAR Buffer[8] = {0};
    int32_t Offsets[ARRAYSIZE(Buffer)] = {-2, -2, -2, -2, -2, -2, -2, -2};
    WCHAR *Target = Buffer;
    const char *Source = Input;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open("UTF-8", &Status);
    int32_t Pending;

    ok(Converter && Status <= 0, "Could not open UTF-8, status %d\n", Status);
    if (!Converter)
        return;

    pucnv_toUnicode(Converter, &Target, Buffer + ARRAYSIZE(Buffer), &Source, Input + 5, Offsets, 0, &Status);
    Pending = pucnv_toUCountPending(Converter, &Status);
    ok(Status <= 0, "Decoding the first chunk failed, status %d\n", Status);
    ok_ptr(Source, Input + 5);
    ok_ptr(Target, Buffer + 2);
    ok_int(Pending, 2);
    ok_int(Offsets[0], 0);
    ok_int(Offsets[1], 1);
    ok_int(Offsets[2], -2);

    pucnv_toUnicode(Converter, &Target, Buffer + ARRAYSIZE(Buffer), &Source, Input + sizeof(Input) - 1,
                    NULL, 1, &Status);
    Pending = pucnv_toUCountPending(Converter, &Status);
    ok(Status <= 0, "Decoding the final chunk failed, status %d\n", Status);
    ok_ptr(Source, Input + sizeof(Input) - 1);
    ok_ptr(Target, Buffer + ARRAYSIZE(Expected));
    ok_int(Pending, 0);
    ok(!memcmp(Buffer, Expected, sizeof(Expected)), "Incorrect UTF-16 output\n");

    pucnv_close(Converter);
}

static void TestEncode(void)
{
    static const WCHAR Input[] = {L'A', 0x00e9, 0xd83d, 0xde00, L'Z'};
    static const char Expected[] = "A\xc3\xa9\xf0\x9f\x98\x80Z";
    char Buffer[16] = {0};
    int32_t Offsets[ARRAYSIZE(Buffer)] = {0};
    char *Target = Buffer;
    const WCHAR *Source = Input;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open("UTF-8", &Status);
    int32_t Pending;

    ok(Converter && Status <= 0, "Could not open UTF-8, status %d\n", Status);
    if (!Converter)
        return;

    pucnv_fromUnicode(Converter, &Target, Buffer + ARRAYSIZE(Buffer), &Source, Input + 3, Offsets, 0, &Status);
    Pending = pucnv_fromUCountPending(Converter, &Status);
    ok(Status <= 0, "Encoding the first chunk failed, status %d\n", Status);
    ok_ptr(Source, Input + 3);
    ok_ptr(Target, Buffer + 3);
    ok_int(Pending, 1);
    ok_int(Offsets[0], 0);
    ok_int(Offsets[1], 1);
    ok_int(Offsets[2], 1);

    pucnv_fromUnicode(Converter, &Target, Buffer + ARRAYSIZE(Buffer), &Source, Input + ARRAYSIZE(Input),
                      Offsets + (Target - Buffer), 1, &Status);
    Pending = pucnv_fromUCountPending(Converter, &Status);
    ok(Status <= 0, "Encoding the final chunk failed, status %d\n", Status);
    ok_ptr(Source, Input + ARRAYSIZE(Input));
    ok_ptr(Target, Buffer + sizeof(Expected) - 1);
    ok_int(Pending, 0);
    for (UINT i = 3; i < 7; ++i)
        ok_int(Offsets[i], -1);
    ok_int(Offsets[7], 1);
    ok(!memcmp(Buffer, Expected, sizeof(Expected) - 1), "Incorrect UTF-8 output\n");

    pucnv_close(Converter);
}

static void TestReset(void)
{
    static const char Utf8Prefix[] = "\xf0\x9f";
    static const WCHAR Utf16Prefix[] = {0xd83d};
    static const char Byte[] = "Z";
    static const WCHAR Unit[] = {L'Z'};
    WCHAR WideBuffer[4] = {0};
    char ByteBuffer[4] = {0};
    WCHAR *WideTarget = WideBuffer;
    char *ByteTarget = ByteBuffer;
    const char *ByteSource = Utf8Prefix;
    const WCHAR *WideSource = Utf16Prefix;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open("UTF-8", &Status);

    ok(Converter && Status <= 0, "Could not open UTF-8, status %d\n", Status);
    if (!Converter)
        return;

    pucnv_toUnicode(Converter, &WideTarget, WideBuffer + ARRAYSIZE(WideBuffer),
                    &ByteSource, Utf8Prefix + sizeof(Utf8Prefix) - 1, NULL, 0, &Status);
    pucnv_fromUnicode(Converter, &ByteTarget, ByteBuffer + ARRAYSIZE(ByteBuffer),
                      &WideSource, Utf16Prefix + ARRAYSIZE(Utf16Prefix), NULL, 0, &Status);
    ok(Status <= 0, "Could not queue the partial input, status %d\n", Status);
    ok_int(pucnv_toUCountPending(Converter, &Status), 2);
    ok_int(pucnv_fromUCountPending(Converter, &Status), 1);

    pucnv_reset(Converter);
    ok_int(pucnv_toUCountPending(Converter, &Status), 0);
    ok_int(pucnv_fromUCountPending(Converter, &Status), 0);

    ByteSource = Byte;
    WideSource = Unit;
    pucnv_toUnicode(Converter, &WideTarget, WideBuffer + ARRAYSIZE(WideBuffer),
                    &ByteSource, Byte + 1, NULL, 1, &Status);
    pucnv_fromUnicode(Converter, &ByteTarget, ByteBuffer + ARRAYSIZE(ByteBuffer),
                      &WideSource, Unit + 1, NULL, 1, &Status);
    ok(Status <= 0, "Conversion after reset failed, status %d\n", Status);
    ok_ptr(WideTarget, WideBuffer + 1);
    ok_ptr(ByteTarget, ByteBuffer + 1);
    ok_int(WideBuffer[0], L'Z');
    ok_int(ByteBuffer[0], 'Z');

    pucnv_close(Converter);
}

START_TEST(converter)
{
    HMODULE Icu = LoadLibraryExW(L"icu.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);

    ok(Icu != NULL, "Could not load icu.dll, error %lu\n", GetLastError());
    if (!Icu)
        return;

    pucnv_open = (void *)GetProcAddress(Icu, "ucnv_open");
    pucnv_close = (void *)GetProcAddress(Icu, "ucnv_close");
    pucnv_getName = (void *)GetProcAddress(Icu, "ucnv_getName");
    ok(pucnv_open && pucnv_close && pucnv_getName, "Missing converter exports\n");
    if (pucnv_open && pucnv_close && pucnv_getName)
        TestUtf8Names();

    pucnv_toUnicode = (void *)GetProcAddress(Icu, "ucnv_toUnicode");
    pucnv_toUCountPending = (void *)GetProcAddress(Icu, "ucnv_toUCountPending");
    ok(pucnv_toUnicode && pucnv_toUCountPending, "Missing UTF-8 decoding exports\n");
    if (pucnv_open && pucnv_close && pucnv_toUnicode && pucnv_toUCountPending)
        TestDecode();

    pucnv_fromUnicode = (void *)GetProcAddress(Icu, "ucnv_fromUnicode");
    pucnv_fromUCountPending = (void *)GetProcAddress(Icu, "ucnv_fromUCountPending");
    ok(pucnv_fromUnicode && pucnv_fromUCountPending, "Missing UTF-16 encoding exports\n");
    if (pucnv_open && pucnv_close && pucnv_fromUnicode && pucnv_fromUCountPending)
        TestEncode();

    pucnv_reset = (void *)GetProcAddress(Icu, "ucnv_reset");
    ok(pucnv_reset != NULL, "Missing converter reset export\n");
    if (pucnv_open && pucnv_close && pucnv_toUnicode && pucnv_fromUnicode &&
        pucnv_toUCountPending && pucnv_fromUCountPending && pucnv_reset)
        TestReset();

    FreeLibrary(Icu);
}

typedef const char *(__cdecl *PFN_U_ERROR_NAME)(int32_t);

static void CheckStatusName(PFN_U_ERROR_NAME ErrorName, int32_t Status, const char *Expected)
{
    const char *Result = ErrorName ? ErrorName(Status) : NULL;
    ok(Result && !strcmp(Result, Expected), "Status %d named %s, expected %s\n",
       Status, Result ? Result : "(null)", Expected);
}

static void TestWarningNames(PFN_U_ERROR_NAME ErrorName)
{
    static const char *const Names[] =
    {
        "U_USING_FALLBACK_WARNING", "U_USING_DEFAULT_WARNING", "U_SAFECLONE_ALLOCATED_WARNING",
        "U_STATE_OLD_WARNING", "U_STRING_NOT_TERMINATED_WARNING", "U_SORT_KEY_TOO_SHORT_WARNING",
        "U_AMBIGUOUS_ALIAS_WARNING", "U_DIFFERENT_UCA_VERSION", "U_PLUGIN_CHANGED_LEVEL_WARNING"
    };

    CheckStatusName(ErrorName, -129, "[BOGUS UErrorCode]");
    for (int32_t Index = 0; Index < (int32_t)ARRAYSIZE(Names); ++Index)
        CheckStatusName(ErrorName, -128 + Index, Names[Index]);
    CheckStatusName(ErrorName, -119, "[BOGUS UErrorCode]");
}

static void TestStandardErrorNames(PFN_U_ERROR_NAME ErrorName)
{
    static const char *const Names[] =
    {
        "U_RESOURCE_TYPE_MISMATCH", "U_ILLEGAL_ESCAPE_SEQUENCE", "U_UNSUPPORTED_ESCAPE_SEQUENCE",
        "U_NO_SPACE_AVAILABLE", "U_CE_NOT_FOUND_ERROR", "U_PRIMARY_TOO_LONG_ERROR",
        "U_STATE_TOO_OLD_ERROR", "U_TOO_MANY_ALIASES_ERROR", "U_ENUM_OUT_OF_SYNC_ERROR",
        "U_INVARIANT_CONVERSION_ERROR", "U_INVALID_STATE_ERROR", "U_COLLATOR_VERSION_MISMATCH",
        "U_USELESS_COLLATOR_ERROR", "U_NO_WRITE_PERMISSION", "U_INPUT_TOO_LONG_ERROR"
    };

    CheckStatusName(ErrorName, 16, "U_UNSUPPORTED_ERROR");
    for (int32_t Index = 0; Index < (int32_t)ARRAYSIZE(Names); ++Index)
        CheckStatusName(ErrorName, 17 + Index, Names[Index]);
    CheckStatusName(ErrorName, 32, "[BOGUS UErrorCode]");
    CheckStatusName(ErrorName, 33, "[BOGUS UErrorCode]");
}

typedef int (__cdecl *PFN_UCNV_COMPARE_NAMES)(const char *, const char *);

static void TestCompareConverterNames(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        const char *Left, *Right;
        int Order;
    } Cases[] =
    {
        {"utf8", "UTF-8", 0}, {"u*T@f08", "UTF 8", 0}, {"utf09", "utf8", 1},
        {"utf8", "utf09", -1}, {"CP01252", "cp1252", 0}, {"a005b00", "a5b0", 0},
        {"A-001B", "a1b", 0}, {"x", "x0", -1}, {"x00", "x0", 0}, {"", "", 0}, {"a", "b", -1},
        {"x0-1", "x1", -1}, {"x0_01", "x1", -1}, {"x1-00", "x100", -1},
        {"iso-8859-01", "iso88591", 0}, {"utf0-8", "utf8", -1},
        {"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzA",
         "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzB", -1}
    };
    PFN_UCNV_COMPARE_NAMES Compare = Icu ? (PFN_UCNV_COMPARE_NAMES)GetProcAddress(Icu, "ucnv_compareNames") : NULL;
    FARPROC ForwardCompare = Forward ? GetProcAddress(Forward, "ucnv_compareNames") : NULL;

    ok(Compare != NULL && (FARPROC)Compare == ForwardCompare, "Expected the ucnv_compareNames forwarder\n");
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int Result = Compare ? Compare(Cases[Index].Left, Cases[Index].Right) : 0;

        ok(Compare && (Result > 0) - (Result < 0) == Cases[Index].Order,
           "Comparison of %s and %s returned %d, expected sign %d\n",
           Cases[Index].Left, Cases[Index].Right, Result, Cases[Index].Order);
    }
}

typedef const char *(__cdecl *PFN_UCNV_STANDARD_NAME)(const char *, const char *, int32_t *);

static void TestFuzzyConverterAlias(HMODULE Icu)
{
    static const char *const Aliases[] = {"u*T@f08", "Utf 8"};
    PFN_UCNV_STANDARD_NAME StandardName =
        Icu ? (PFN_UCNV_STANDARD_NAME)GetProcAddress(Icu, "ucnv_getStandardName") : NULL;

    for (UINT Index = 0; Index < ARRAYSIZE(Aliases); ++Index)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Aliases[Index], &Status) : NULL;
        int32_t NameStatus = 0;
        const char *Result = Converter && pucnv_getName ? pucnv_getName(Converter, &NameStatus) : NULL;

        ok(Converter && Status == 0, "Opening %s returned %p, status %d\n", Aliases[Index], Converter, Status);
        ok(Result && NameStatus == 0 && !strcmp(Result, "UTF-8"),
           "Canonical name for %s was %s, status %d\n", Aliases[Index], Result ? Result : "(null)", NameStatus);
        if (Converter && pucnv_close) pucnv_close(Converter);

        Status = 0;
        Result = StandardName ? StandardName(Aliases[Index], "MIME", &Status) : NULL;
        ok(Result && Status == 0 && !strcmp(Result, "UTF-8"),
           "MIME name for %s was %s, status %d\n", Aliases[Index], Result ? Result : "(null)", Status);
    }
}

typedef const char *(__cdecl *PFN_UCNV_DEFAULT_NAME)(void);

static void TestDefaultConverter(HMODULE Icu, HMODULE Forward)
{
    PFN_UCNV_DEFAULT_NAME DefaultName = Icu ? (PFN_UCNV_DEFAULT_NAME)GetProcAddress(Icu, "ucnv_getDefaultName") : NULL;
    FARPROC ForwardName = Forward ? GetProcAddress(Forward, "ucnv_getDefaultName") : NULL;
    const char *Expected = DefaultName ? DefaultName() : NULL;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open ? pucnv_open(NULL, &Status) : NULL;
    int32_t NameStatus = 0;
    const char *Name = Converter && pucnv_getName ? pucnv_getName(Converter, &NameStatus) : NULL;

    ok(DefaultName && (FARPROC)DefaultName == ForwardName, "Expected the ucnv_getDefaultName forwarder\n");
    ok(Expected && *Expected, "Expected a default converter name\n");
    ok(Converter && Status == 0, "Opening the default converter returned %p, status %d\n", Converter, Status);
    ok(Name && NameStatus == 0 && Expected && !strcmp(Name, Expected),
       "Expected default %s, got %s, status %d\n", Expected ? Expected : "(null)", Name ? Name : "(null)", NameStatus);
    if (Converter && pucnv_close) pucnv_close(Converter);

    Status = 0;
    Converter = pucnv_open ? pucnv_open("", &Status) : NULL;
    ok(!Converter && Status == 1, "Opening an empty converter name returned %p, status %d\n", Converter, Status);
    if (Converter && pucnv_close) pucnv_close(Converter);

    Status = 15;
    Converter = pucnv_open ? pucnv_open("", &Status) : NULL;
    ok(!Converter && Status == 15, "Opening with a prior error returned %p, status %d\n", Converter, Status);
    if (Converter && pucnv_close) pucnv_close(Converter);
}

static void TestStandardConverterLabels(HMODULE Icu)
{
    static const struct
    {
        const char *Mime, *Iana;
    } Cases[] =
    {
        {"ISO-8859-1", "ISO_8859-1:1987"},
        {"ISO-8859-2", "ISO_8859-2:1987"},
        {"ISO-8859-3", "ISO_8859-3:1988"},
        {"ISO-8859-4", "ISO_8859-4:1988"},
        {"ISO-8859-5", "ISO_8859-5:1988"},
        {"ISO-8859-6", "ISO_8859-6:1987"},
        {"ISO-8859-7", "ISO_8859-7:1987"},
        {"ISO-8859-8", "ISO_8859-8:1988"},
        {"ISO-8859-9", "ISO_8859-9:1989"},
        {"ISO-8859-13", "ISO-8859-13"},
        {"ISO-8859-15", "ISO-8859-15"},
        {"US-ASCII", "ANSI_X3.4-1968"},
    };
    PFN_UCNV_STANDARD_NAME StandardName =
        Icu ? (PFN_UCNV_STANDARD_NAME)GetProcAddress(Icu, "ucnv_getStandardName") : NULL;

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0;
        const char *Name = StandardName ? StandardName(Cases[Index].Mime, "IANA", &Status) : NULL;

        ok(Name && Status == 0 && !strcmp(Name, Cases[Index].Iana),
           "IANA name for %s was %s, status %d\n",
           Cases[Index].Mime, Name ? Name : "(null)", Status);
        Status = 0;
        Name = StandardName ? StandardName(Cases[Index].Mime, "MIME", &Status) : NULL;
        ok(Name && Status == 0 && !strcmp(Name, Cases[Index].Mime),
           "MIME name for %s was %s, status %d\n",
           Cases[Index].Mime, Name ? Name : "(null)", Status);
    }
}

static void TestConverterOptions(void)
{
    static const struct
    {
        const char *Input, *Name;
        int32_t Status;
    } Cases[] =
    {
        {"UTF-8", "UTF-8", 0}, {"UTF-8,ignored=1", "UTF-8", 0},
        {"UTF-8,locale=ja", "UTF-8", 0}, {"UTF-8,version=1", "UTF-8", 0},
        {"UTF-8,swaplfnl", "UTF-8", 0}, {"utf8,", "UTF-8", 0},
        {"utf8,,x", "UTF-8", 0}, {"u*T@f08,locale=fr", "UTF-8", 0},
        {"ISO-8859-1", "ISO-8859-1", 0}, {"ISO-8859-1,version=1", "ISO-8859-1", 0},
        {",locale=en", NULL, 1},
    };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0, NameStatus = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Cases[Index].Input, &Status) : NULL;
        const char *Name = Converter && pucnv_getName ? pucnv_getName(Converter, &NameStatus) : NULL;

        ok(!!Converter == !!Cases[Index].Name && Status == Cases[Index].Status,
           "Opening %s returned %p, status %d\n", Cases[Index].Input, Converter, Status);
        ok(Cases[Index].Name ? Name && !strcmp(Name, Cases[Index].Name) && NameStatus == 0 : Name == NULL,
           "Converter name for %s was %s, name status %d\n",
           Cases[Index].Input, Name ? Name : "(null)", NameStatus);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }
}

typedef int8_t (__cdecl *PFN_UCNV_CHAR_SIZE)(const UConverter *);
typedef int (__cdecl *PFN_UCNV_TYPE)(const UConverter *);
typedef int8_t (__cdecl *PFN_UCNV_FIXED)(const UConverter *, int32_t *);
typedef int32_t (__cdecl *PFN_UCNV_PROPERTY)(const UConverter *, int32_t *);

static void TestConverterTraits(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        const char *Name;
        int MaxSize, Type, Fixed, Ccsid, PlatformId;
    } Cases[] =
    {
        {"UTF-8", 3, 4, 0, 1208, 0}, {"US-ASCII", 1, 26, 1, 367, 0}, {"ISO-8859-1", 1, 3, 0, 819, 0}, {"ISO-8859-2", 1, 0, 1, 912, 0},
        {"windows-1252", 1, 0, 1, 5348, 0}, {"windows-874", 1, 0, 1, 0, -1}, {"IBM437", 1, 0, 1, 437, 0}, {"macintosh", 1, 0, 1, 0, -1},
        {"Shift_JIS", 2, 2, 0, 943, 0}, {"GBK", 2, 2, 0, 0, -1}, {"windows-949", 2, 2, 0, 0, -1}, {"Big5", 2, 2, 0, 0, -1},
    };
    PFN_UCNV_CHAR_SIZE Min = Icu ? (PFN_UCNV_CHAR_SIZE)GetProcAddress(Icu, "ucnv_getMinCharSize") : NULL;
    FARPROC ForwardMin = Forward ? GetProcAddress(Forward, "ucnv_getMinCharSize") : NULL;
    PFN_UCNV_CHAR_SIZE Max = Icu ? (PFN_UCNV_CHAR_SIZE)GetProcAddress(Icu, "ucnv_getMaxCharSize") : NULL;

    PFN_UCNV_TYPE Type = Icu ? (PFN_UCNV_TYPE)GetProcAddress(Icu, "ucnv_getType") : NULL;
    FARPROC ForwardType = Forward ? GetProcAddress(Forward, "ucnv_getType") : NULL;
    PFN_UCNV_FIXED Fixed = Icu ? (PFN_UCNV_FIXED)GetProcAddress(Icu, "ucnv_isFixedWidth") : NULL;
    FARPROC ForwardFixed = Forward ? GetProcAddress(Forward, "ucnv_isFixedWidth") : NULL;
    PFN_UCNV_PROPERTY Ccsid = Icu ? (PFN_UCNV_PROPERTY)GetProcAddress(Icu, "ucnv_getCCSID") : NULL;
    FARPROC ForwardCcsid = Forward ? GetProcAddress(Forward, "ucnv_getCCSID") : NULL;
    PFN_UCNV_PROPERTY Platform = Icu ? (PFN_UCNV_PROPERTY)GetProcAddress(Icu, "ucnv_getPlatform") : NULL;
    FARPROC ForwardPlatform = Forward ? GetProcAddress(Forward, "ucnv_getPlatform") : NULL;

    ok(Min && (FARPROC)Min == ForwardMin, "Expected the ucnv_getMinCharSize forwarder\n");
    ok(Type && (FARPROC)Type == ForwardType, "Expected the ucnv_getType forwarder\n");
    ok(Fixed && (FARPROC)Fixed == ForwardFixed, "Expected the ucnv_isFixedWidth forwarder\n");
    ok(Ccsid && (FARPROC)Ccsid == ForwardCcsid, "Expected the ucnv_getCCSID forwarder\n");
    ok(Platform && (FARPROC)Platform == ForwardPlatform, "Expected the ucnv_getPlatform forwarder\n");
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Cases[Index].Name, &Status) : NULL;
        int MinSize = Min && Converter ? Min(Converter) : 0;
        int MaxSize = Max && Converter ? Max(Converter) : 0;
        int Kind = Type && Converter ? Type(Converter) : -1;

        ok(Converter && Status <= 0, "Opening %s returned %p, status %d\n", Cases[Index].Name, Converter, Status);
        ok(MinSize == 1, "%s smallest unit is %d bytes\n", Cases[Index].Name, MinSize);
        ok(MaxSize == Cases[Index].MaxSize, "%s largest unit is %d bytes\n", Cases[Index].Name, MaxSize);
        ok(Kind == Cases[Index].Type, "%s converter type is %d\n", Cases[Index].Name, Kind);
        Status = 0;
        int ConstantWidth = Fixed && Converter ? Fixed(Converter, &Status) : -1;
        ok(ConstantWidth == Cases[Index].Fixed && Status == 0,
           "%s fixed width returned %d with status %d\n", Cases[Index].Name, ConstantWidth, Status);
        Status = 15;
        ConstantWidth = Fixed && Converter ? Fixed(Converter, &Status) : -1;
        ok(ConstantWidth == 0 && Status == 15, "%s changed a prior failure, fixed width %d, status %d\n",
           Cases[Index].Name, ConstantWidth, Status);
        Status = 0;
        int32_t Identifier = Ccsid && Converter ? Ccsid(Converter, &Status) : -1;
        ok(Identifier == Cases[Index].Ccsid && Status == 0,
           "%s CCSID is %d, status %d\n", Cases[Index].Name, Identifier, Status);
        Status = 0;
        int32_t PlatformId = Platform && Converter ? Platform(Converter, &Status) : -2;
        ok(PlatformId == Cases[Index].PlatformId && Status == 0,
           "%s platform is %d, status %d\n", Cases[Index].Name, PlatformId, Status);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }
}

typedef void (__cdecl *PFN_UCNV_GET_SUBST)(const UConverter *, char *, int8_t *, int32_t *);

static void TestReadSubstitution(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        int8_t Capacity, Length;
        int32_t InitialStatus, Status;
        char Bytes[4];
    } Cases[] =
    {
        {4, 3, 0, 0, "\xef\xbf\xbd~"},
        {0, 0, 0, 8, "~~~~"},
        {1, 1, 0, 8, "~~~~"},
        {4, 4, 15, 15, "~~~~"},
    };
    PFN_UCNV_GET_SUBST Get = Icu ? (PFN_UCNV_GET_SUBST)GetProcAddress(Icu, "ucnv_getSubstChars") : NULL;
    FARPROC ForwardGet = Forward ? GetProcAddress(Forward, "ucnv_getSubstChars") : NULL;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open ? pucnv_open("UTF-8", &Status) : NULL;

    ok(Get && (FARPROC)Get == ForwardGet, "Expected the ucnv_getSubstChars forwarder\n");
    ok(Converter && Status == 0, "Opening UTF-8 returned %p, status %d\n", Converter, Status);
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        char Bytes[4] = {'~', '~', '~', '~'};
        int8_t Length = Cases[Index].Capacity;

        Status = Cases[Index].InitialStatus;
        if (Get && Converter) Get(Converter, Bytes, &Length, &Status);
        ok(Get && Converter && Length == Cases[Index].Length && Status == Cases[Index].Status &&
           !memcmp(Bytes, Cases[Index].Bytes, sizeof(Bytes)),
           "Substitution check %u returned length %d, status %d\n", Index, Length, Status);
    }

    if (Converter && pucnv_close) pucnv_close(Converter);
}

static void TestDefaultSubstitution(HMODULE Icu)
{
    static const struct
    {
        const char *Name, *Bytes;
        int8_t Length;
    } Cases[] =
    {
        {"US-ASCII", "\x1a", 1},
        {"ISO-8859-1", "\x1a", 1},
        {"windows-1252", "\x1a", 1},
        {"IBM437", "\x7f", 1},
        {"Shift_JIS", "\xfc\xfc", 2},
        {"GBK", "\x3f", 1},
    };
    static const WCHAR Input[] = {0xd83d, 0xde42};
    PFN_UCNV_GET_SUBST Get = Icu ? (PFN_UCNV_GET_SUBST)GetProcAddress(Icu, "ucnv_getSubstChars") : NULL;

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Cases[Index].Name, &Status) : NULL;
        char Bytes[8] = {0};
        int8_t Length = sizeof(Bytes);
        char *Target = Bytes;
        const WCHAR *Source = Input;

        ok(Converter && Status <= 0, "Opening %s returned %p, status %d\n", Cases[Index].Name, Converter, Status);
        Status = 0;
        if (Get && Converter) Get(Converter, Bytes, &Length, &Status);
        ok(Get && Converter && Status == 0 && Length == Cases[Index].Length &&
           !memcmp(Bytes, Cases[Index].Bytes, Cases[Index].Length),
           "%s reported substitution length %d, status %d\n", Cases[Index].Name, Length, Status);

        memset(Bytes, 0, sizeof(Bytes));
        Status = 0;
        if (pucnv_fromUnicode && Converter)
            pucnv_fromUnicode(Converter, &Target, Bytes + sizeof(Bytes), &Source, Input + ARRAYSIZE(Input),
                             NULL, 1, &Status);
        ok(Status == 0 && Source == Input + ARRAYSIZE(Input) && Target == Bytes + Cases[Index].Length &&
           !memcmp(Bytes, Cases[Index].Bytes, Cases[Index].Length),
           "%s wrote %Id default substitution bytes, status %d\n", Cases[Index].Name, Target - Bytes, Status);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }
}

typedef void (__cdecl *PFN_UCNV_SET_SUBST)(UConverter *, const char *, int8_t, int32_t *);

static void TestWriteSubstitution(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        const char *Name, *Input, *Expected;
        int8_t InputLength, Length;
        int32_t Status;
    } Cases[] =
    {
        {"UTF-8", "!", "\xef\xbf\xbd", 0, 3, 1},
        {"UTF-8", "!", "!", 1, 1, 0},
        {"UTF-8", "\xc3\xa9", "\xc3\xa9", 2, 2, 0},
        {"UTF-8", "\xe2\x82\xac", "\xe2\x82\xac", 3, 3, 0},
        {"UTF-8", "\xf0\x9f\x99\x82", "\xef\xbf\xbd", 4, 3, 1},
        {"US-ASCII", "AB", "\x1a", 2, 1, 1},
        {"Shift_JIS", "\x82\xa0", "\x82\xa0", 2, 2, 0},
        {"Shift_JIS", "ABC", "\xfc\xfc", 3, 2, 1},
        {"GBK", "ABC", "?", 3, 1, 1},
    };
    PFN_UCNV_SET_SUBST Set = Icu ? (PFN_UCNV_SET_SUBST)GetProcAddress(Icu, "ucnv_setSubstChars") : NULL;
    FARPROC ForwardSet = Forward ? GetProcAddress(Forward, "ucnv_setSubstChars") : NULL;
    PFN_UCNV_GET_SUBST Get = Icu ? (PFN_UCNV_GET_SUBST)GetProcAddress(Icu, "ucnv_getSubstChars") : NULL;

    ok(Set && (FARPROC)Set == ForwardSet, "Expected the ucnv_setSubstChars forwarder\n");
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Cases[Index].Name, &Status) : NULL;
        char Bytes[4] = {0};
        int8_t Length = sizeof(Bytes);

        ok(Converter && Status <= 0, "Opening %s returned %p, status %d\n", Cases[Index].Name, Converter, Status);
        Status = 0;
        if (Set && Converter) Set(Converter, Cases[Index].Input, Cases[Index].InputLength, &Status);
        ok(Set && Converter && Status == Cases[Index].Status,
           "Setting %s substitution of size %d returned status %d\n", Cases[Index].Name, Cases[Index].InputLength, Status);
        Status = 0;
        if (Get && Converter) Get(Converter, Bytes, &Length, &Status);
        ok(Get && Converter && Status == 0 && Length == Cases[Index].Length &&
           !memcmp(Bytes, Cases[Index].Expected, Cases[Index].Length),
           "Reading %s substitution returned length %d, status %d\n", Cases[Index].Name, Length, Status);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }
}

static void TestSubstitutionState(HMODULE Icu)
{
    static const WCHAR Input[] = {0xd83d, 0xde42};
    PFN_UCNV_SET_SUBST Set = Icu ? (PFN_UCNV_SET_SUBST)GetProcAddress(Icu, "ucnv_setSubstChars") : NULL;
    PFN_UCNV_GET_SUBST Get = Icu ? (PFN_UCNV_GET_SUBST)GetProcAddress(Icu, "ucnv_getSubstChars") : NULL;
    int32_t Status = 0;
    UConverter *Converter = pucnv_open ? pucnv_open("ISO-8859-1", &Status) : NULL;
    UConverter *Fresh = pucnv_open ? pucnv_open("ISO-8859-1", &Status) : NULL;
    char Bytes[4] = {0};
    char *Target = Bytes;
    const WCHAR *Source = Input;
    int8_t Length = sizeof(Bytes);

    ok(Converter && Fresh && Status == 0, "Opening two ISO-8859-1 instances returned status %d\n", Status);
    Status = 0;
    if (Set && Converter) Set(Converter, "!", 1, &Status);
    ok(Set && Converter && Status == 0, "Setting ISO-8859-1 substitution returned status %d\n", Status);
    if (pucnv_reset && Converter) pucnv_reset(Converter);
    Status = 0;
    if (pucnv_fromUnicode && Converter)
        pucnv_fromUnicode(Converter, &Target, Bytes + sizeof(Bytes), &Source, Input + ARRAYSIZE(Input),
                         NULL, 1, &Status);
    ok(Source == Input + ARRAYSIZE(Input) && Target == Bytes + 1 && Bytes[0] == '!' && Status == 0,
       "The reset ISO-8859-1 converter did not emit its new substitution, status %d\n", Status);
    Status = 0;
    if (Get && Fresh) Get(Fresh, Bytes, &Length, &Status);
    ok(Get && Fresh && Length == 1 && Bytes[0] == 0x1a && Status == 0,
       "The other ISO-8859-1 converter changed its substitution, status %d\n", Status);
    if (Converter && pucnv_close) pucnv_close(Converter);
    if (Fresh && pucnv_close) pucnv_close(Fresh);
}

static void TestAliasWarnings(HMODULE Icu)
{
    static const struct
    {
        const char *Input, *Iana;
        int32_t OpenStatus, LabelStatus;
    } Cases[] =
    {
        {"windows-1250", "windows-1250", -122, -122}, {"cp1250", "windows-1250", 0, 0},
        {"windows-1252", "windows-1252", -122, -122}, {"cp1252", "windows-1252", 0, 0},
        {"windows-1258", "windows-1258", -122, -122}, {"cp1258", "windows-1258", 0, 0},
        {"Windows_01252", "windows-1252", -122, -122}, {"windows-1252,ignored=1", NULL, -122, 0},
        {"latin1", "ISO_8859-1:1987", 0, 0},
        {"Shift_JIS", "Shift_JIS", -122, -122}, {"SJIS", "Shift_JIS", 0, 0},
        {"windows-31j", "Shift_JIS", 0, 0}, {"cp932", "Shift_JIS", -122, -122},
        {"windows-932", "Shift_JIS", 0, 0}, {"ms_kanji", "Shift_JIS", 0, 0},
    };
    PFN_UCNV_STANDARD_NAME StandardName =
        Icu ? (PFN_UCNV_STANDARD_NAME)GetProcAddress(Icu, "ucnv_getStandardName") : NULL;

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0;
        UConverter *Converter = pucnv_open ? pucnv_open(Cases[Index].Input, &Status) : NULL;

        ok(Converter && Status == Cases[Index].OpenStatus,
           "Opening %s returned %p, status %d\n", Cases[Index].Input, Converter, Status);
        if (Converter && pucnv_close) pucnv_close(Converter);
        Status = 0;
        const char *Name = StandardName ? StandardName(Cases[Index].Input, "IANA", &Status) : NULL;
        ok(StandardName && Status == Cases[Index].LabelStatus &&
           (Cases[Index].Iana ? Name && !strcmp(Name, Cases[Index].Iana) : !Name),
           "IANA for %s returned %s, status %d\n", Cases[Index].Input, Name ? Name : "(null)", Status);
    }
}

static void TestAnsiMimeLabels(HMODULE Icu)
{
    static const char *const Aliases[] =
    {
        "cp1250", "cp1251", "cp1252", "cp1253", "cp1254", "cp1255", "cp1256", "cp1257", "cp1258"
    };
    PFN_UCNV_STANDARD_NAME StandardName =
        Icu ? (PFN_UCNV_STANDARD_NAME)GetProcAddress(Icu, "ucnv_getStandardName") : NULL;

    for (UINT Index = 0; Index < ARRAYSIZE(Aliases); ++Index)
    {
        int32_t Status = 0;
        const char *Name = StandardName ? StandardName(Aliases[Index], "MIME", &Status) : NULL;

        ok(StandardName && !Name && Status == 0, "MIME for %s returned %s, status %d\n",
           Aliases[Index], Name ? Name : "(null)", Status);
    }
}

typedef void (__cdecl *PFN_UCNV_SET_DEFAULT_NAME)(const char *);

static void TestDefaultConverterSetting(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        const char *Input, *Name;
    } Cases[] =
    {
        {"UTF8", "UTF-8"}, {"latin1", "ISO-8859-1"},
        {"unknown-encoding", "ISO-8859-1"}, {"", "ISO-8859-1"},
    };
    PFN_UCNV_SET_DEFAULT_NAME Set = Icu ? (PFN_UCNV_SET_DEFAULT_NAME)GetProcAddress(Icu, "ucnv_setDefaultName") : NULL;
    FARPROC ForwardSet = Forward ? GetProcAddress(Forward, "ucnv_setDefaultName") : NULL;
    PFN_UCNV_DEFAULT_NAME Get = Icu ? (PFN_UCNV_DEFAULT_NAME)GetProcAddress(Icu, "ucnv_getDefaultName") : NULL;
    const char *Current = Get ? Get() : NULL;
    char Initial[64] = {0};
    BOOL Saved = Current && *Current && strlen(Current) < sizeof(Initial);

    ok(Set && (FARPROC)Set == ForwardSet, "Expected the ucnv_setDefaultName forwarder\n");
    ok(Saved, "Expected the initial default converter name\n");
    if (Saved) strcpy(Initial, Current);
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0, NameStatus = 0;

        if (Set) Set(Cases[Index].Input);
        Current = Get ? Get() : NULL;
        ok(Set && Current && !strcmp(Current, Cases[Index].Name),
           "Setting %s produced default %s\n", Cases[Index].Input, Current ? Current : "(null)");
        UConverter *Converter = pucnv_open ? pucnv_open(NULL, &Status) : NULL;
        const char *Name = Converter && pucnv_getName ? pucnv_getName(Converter, &NameStatus) : NULL;
        ok(Set && Converter && Name && !strcmp(Name, Cases[Index].Name) && Status == 0 && NameStatus == 0,
           "Opening after setting %s returned %s, status %d\n", Cases[Index].Input, Name ? Name : "(null)", Status);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }

    if (Set) Set(NULL);
    Current = Get ? Get() : NULL;
    ok(Set && Saved && Current && !strcmp(Current, Initial),
       "Resetting default returned %s, expected %s\n", Current ? Current : "(null)", Initial);
}

typedef UConverter *(__cdecl *PFN_UCNV_OPEN_U)(const WCHAR *, int32_t *);

static void TestWideConverterNames(HMODULE Icu, HMODULE Forward)
{
    static const struct
    {
        const WCHAR *Input;
        const char *Name;
        int32_t Status;
    } Cases[] =
    {
        {NULL, NULL, 0}, {L"", NULL, 1}, {L"utf8", "UTF-8", 0},
        {L"u*T@f08", "UTF-8", 0}, {L"UTF-8,locale=en", "UTF-8", 0},
        {L"ISO-8859-1", "ISO-8859-1", 0}, {L"windows-1252", NULL, -122},
        {L"Shift_JIS", NULL, -122}, {L"unknown-encoding", NULL, 4},
        {L"\x00e9", NULL, 4}, {L"UTF-8\x00e9", "UTF-8", 0},
        {L"\x00e9" L"UTF-8", "UTF-8", 0}, {L"UTF-8,version=1", "UTF-8", 0},
        {L"utf8,", "UTF-8", 0}, {L",locale=en", NULL, 1},
    };
    PFN_UCNV_OPEN_U Open = Icu ? (PFN_UCNV_OPEN_U)GetProcAddress(Icu, "ucnv_openU") : NULL;
    FARPROC ForwardOpen = Forward ? GetProcAddress(Forward, "ucnv_openU") : NULL;
    PFN_UCNV_DEFAULT_NAME DefaultName = Icu ? (PFN_UCNV_DEFAULT_NAME)GetProcAddress(Icu, "ucnv_getDefaultName") : NULL;

    ok(Open && (FARPROC)Open == ForwardOpen, "Expected the ucnv_openU forwarder\n");
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int32_t Status = 0, NameStatus = 0;
        BOOL Success = Cases[Index].Status <= 0;
        UConverter *Converter = Open ? Open(Cases[Index].Input, &Status) : NULL;
        const char *Name = Converter && pucnv_getName ? pucnv_getName(Converter, &NameStatus) : NULL;
        const char *Expected = Cases[Index].Name;

        if (!Cases[Index].Input && DefaultName) Expected = DefaultName();
        ok(Open && (Converter != NULL) == Success && Status == Cases[Index].Status,
           "Wide converter case %u opened %p, status %d\n", Index, Converter, Status);
        ok(Open && (Success ? Name && *Name && (!Expected || !strcmp(Name, Expected)) && NameStatus == 0 : !Name),
           "Wide converter case %u returned name %s, status %d\n", Index, Name ? Name : "(null)", NameStatus);
        if (Converter && pucnv_close) pucnv_close(Converter);
    }
}

static void TestConverterNameLengths(HMODULE Icu)
{
    static const UINT Lengths[] = {59, 60, 64, 128};
    PFN_UCNV_OPEN_U OpenWide = Icu ? (PFN_UCNV_OPEN_U)GetProcAddress(Icu, "ucnv_openU") : NULL;

    for (UINT Options = 0; Options < 2; ++Options)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Lengths); ++Index)
        {
            char Narrow[129];
            WCHAR Wide[129];
            UINT Length = Lengths[Index];
            int32_t Status = 0, WideStatus = 0;
            BOOL FitsWide = Length < 60;
            BOOL FitsNarrow = Options || FitsWide;

            for (UINT Byte = 0; Byte < Length; ++Byte)
            {
                char Value = '-';

                if (Byte < 5) Value = "UTF-8"[Byte];
                else if (Options) Value = Byte == 5 ? ',' : 'x';
                Narrow[Byte] = Value;
                Wide[Byte] = Value;
            }
            Narrow[Length] = 0;
            Wide[Length] = 0;

            UConverter *Converter = pucnv_open ? pucnv_open(Narrow, &Status) : NULL;
            UConverter *WideConverter = OpenWide ? OpenWide(Wide, &WideStatus) : NULL;
            ok(pucnv_open && (Converter != NULL) == FitsNarrow && Status == (FitsNarrow ? 0 : 1),
               "Narrow name of size %u with options %u returned %p, status %d\n", Length, Options, Converter, Status);
            ok(OpenWide && (WideConverter != NULL) == FitsWide && WideStatus == (FitsWide ? 0 : 1),
               "Wide name of size %u with options %u returned %p, status %d\n", Length, Options, WideConverter, WideStatus);
            if (Converter && pucnv_close) pucnv_close(Converter);
            if (WideConverter && pucnv_close) pucnv_close(WideConverter);
        }
    }
}

START_TEST(converter_metadata)
{
    HMODULE Icu = LoadLibraryA("icu.dll");
    HMODULE Forward = LoadLibraryA("icuuc.dll");
    PFN_U_ERROR_NAME ErrorName = Icu ? (PFN_U_ERROR_NAME)GetProcAddress(Icu, "u_errorName") : NULL;
    FARPROC ForwardName = Forward ? GetProcAddress(Forward, "u_errorName") : NULL;

    ok(Icu != NULL, "LoadLibrary(icu.dll) failed\n");
    ok(Forward != NULL, "LoadLibrary(icuuc.dll) failed\n");
    ok(ErrorName != NULL && (FARPROC)ErrorName == ForwardName, "Expected the u_errorName forwarder\n");
    TestWarningNames(ErrorName);
    TestStandardErrorNames(ErrorName);
    TestCompareConverterNames(Icu, Forward);
    pucnv_open = Icu ? (void *)GetProcAddress(Icu, "ucnv_open") : NULL;
    pucnv_close = Icu ? (void *)GetProcAddress(Icu, "ucnv_close") : NULL;
    pucnv_getName = Icu ? (void *)GetProcAddress(Icu, "ucnv_getName") : NULL;
    TestFuzzyConverterAlias(Icu);
    TestDefaultConverter(Icu, Forward);
    TestStandardConverterLabels(Icu);
    TestConverterOptions();
    TestConverterTraits(Icu, Forward);
    TestReadSubstitution(Icu, Forward);
    pucnv_fromUnicode = Icu ? (void *)GetProcAddress(Icu, "ucnv_fromUnicode") : NULL;
    TestDefaultSubstitution(Icu);
    pucnv_reset = Icu ? (void *)GetProcAddress(Icu, "ucnv_reset") : NULL;
    TestWriteSubstitution(Icu, Forward);
    TestSubstitutionState(Icu);
    TestAliasWarnings(Icu);
    TestAnsiMimeLabels(Icu);
    TestDefaultConverterSetting(Icu, Forward);
    TestWideConverterNames(Icu, Forward);
    TestConverterNameLengths(Icu);
    if (Forward) FreeLibrary(Forward);
    if (Icu) FreeLibrary(Icu);
}
