/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for RDN value quoting and mangled RDN detection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <ntdsapi.h>
#include <dsparse.h>

#define GUID_TEXT L"12345678-9abc-def0-1234-56789abcdef0"

static const struct
{
    LPCWSTR Input;
    DWORD Error;
    LPCWSTR Output;
} QuoteCases[] =
{
    { L"abc", ERROR_SUCCESS, L"abc" },
    { L"a b", ERROR_SUCCESS, L"a b" },
    { L" ab", ERROR_SUCCESS, L"\\ ab" },
    { L"ab ", ERROR_SUCCESS, L"ab\\ " },
    { L"  ", ERROR_SUCCESS, L"\\ \\ " },
    { L"  ab  ", ERROR_SUCCESS, L"\\  ab \\ " },
    { L"a,b", ERROR_SUCCESS, L"a\\,b" },
    { L"a+b", ERROR_SUCCESS, L"a\\+b" },
    { L"a\"b", ERROR_SUCCESS, L"a\\\"b" },
    { L"a\\b", ERROR_SUCCESS, L"a\\\\b" },
    { L"a<b", ERROR_SUCCESS, L"a\\<b" },
    { L"a>b", ERROR_SUCCESS, L"a\\>b" },
    { L"a;b", ERROR_SUCCESS, L"a\\;b" },
    { L"#ab", ERROR_SUCCESS, L"\\#ab" },
    { L"a#b", ERROR_SUCCESS, L"a\\#b" },
    { L"a=b", ERROR_SUCCESS, L"a\\=b" },
    { L"a\nb", ERROR_SUCCESS, L"a\\0Ab" },
    { L"a\rb", ERROR_SUCCESS, L"a\\0Db" },
    { L"a\tb", ERROR_SUCCESS, L"a\tb" },
    { L"a\x01" L"b", ERROR_SUCCESS, L"a\x01" L"b" },
    { L"a/b", ERROR_SUCCESS, L"a/b" },
    { L"\x00e9t\x00e9", ERROR_SUCCESS, L"\x00e9t\x00e9" },
    { L"\"ab\"", ERROR_SUCCESS, L"\\\"ab\\\"" },
};

static const struct
{
    LPCWSTR Input;
    DWORD Error;
    LPCWSTR Output;
} UnquoteCases[] =
{
    { L"abc", ERROR_SUCCESS, L"abc" },
    { L"\"a,b\"", ERROR_SUCCESS, L"a,b" },
    { L"  \"a\"  ", ERROR_SUCCESS, L"a" },
    { L"\"a\\\"b\"", ERROR_SUCCESS, L"a\"b" },
    { L"\"a\\,b\"", ERROR_SUCCESS, L"a,b" },
    { L"a\\,b", ERROR_SUCCESS, L"a,b" },
    { L"a\\41b", ERROR_SUCCESS, L"aAb" },
    { L"\\89", ERROR_SUCCESS, L"\x0089" },
    { L"a\\e9b", ERROR_SUCCESS, L"a\x00e9" L"b" },
    { L"  ab", ERROR_SUCCESS, L"ab" },
    { L"ab  ", ERROR_SUCCESS, L"ab  " },
    { L"a b", ERROR_SUCCESS, L"a b" },
    { L"\\ ab\\ ", ERROR_SUCCESS, L" ab " },
    { L"\\ \\ \\ ", ERROR_INVALID_PARAMETER, NULL },
    { L"\\ \\ ", ERROR_SUCCESS, L"  " },
    { L"\\#ab", ERROR_SUCCESS, L"#ab" },
    { L"a#b", ERROR_SUCCESS, L"a#b" },
    { L"a\\=b", ERROR_SUCCESS, L"a=b" },
    { L"a\\\\b", ERROR_SUCCESS, L"a\\b" },
    { L"\"a\"\"b\"", ERROR_INVALID_PARAMETER, NULL },
    { L"#616263", ERROR_INVALID_PARAMETER, NULL },
    { L"  #6162", ERROR_INVALID_PARAMETER, NULL },
    { L"a,b", ERROR_INVALID_PARAMETER, NULL },
    { L"a\\xb", ERROR_INVALID_PARAMETER, NULL },
    { L"\"ab", ERROR_INVALID_PARAMETER, NULL },
    { L"\"\"", ERROR_INVALID_PARAMETER, NULL },
    { L"a\"b", ERROR_INVALID_PARAMETER, NULL },
    { L"a\\ b", ERROR_INVALID_PARAMETER, NULL },
    { L"a\\", ERROR_INVALID_PARAMETER, NULL },
    { L"#zz", ERROR_INVALID_PARAMETER, NULL },
    { L"\"a\" b", ERROR_INVALID_PARAMETER, NULL },
    { L"a=b", ERROR_INVALID_PARAMETER, NULL },
    { L"\"a,b\"x", ERROR_INVALID_PARAMETER, NULL },
};

static const struct
{
    LPCWSTR Rdn;
    BOOL Cracked;
    DS_MANGLE_FOR Type;
    BOOL Deleted;
    BOOL Conflict;
    BOOL Unknown;
} MangleCases[] =
{
    { L"foo\nDEL:" GUID_TEXT, TRUE, DS_MANGLE_OBJECT_RDN_FOR_DELETION, TRUE, FALSE, FALSE },
    { L"foo\nCNF:" GUID_TEXT, TRUE, DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT, FALSE, TRUE, FALSE },
    { L"foo\nDEL:12345678-9ABC-DEF0-1234-56789ABCDEF0", TRUE, DS_MANGLE_OBJECT_RDN_FOR_DELETION, TRUE, FALSE, FALSE },
    { L"foo\ndel:" GUID_TEXT, TRUE, DS_MANGLE_UNKNOWN, FALSE, FALSE, TRUE },
    { L"foo\nXYZ:" GUID_TEXT, TRUE, DS_MANGLE_UNKNOWN, FALSE, FALSE, TRUE },
    { L"a\nDEL:" GUID_TEXT L"\nCNF:" GUID_TEXT, TRUE, DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT, FALSE, TRUE, FALSE },
    { L"foo\nDEL:12345678-9abc-def0-1234-56789abcdef", FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo\nDEL:{12345678-9abc-def0-1234-56789abcdef0}", FALSE, 0, FALSE, FALSE, FALSE },
    { L"\nDEL:" GUID_TEXT, FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo DEL:" GUID_TEXT, FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo\nDEL:" GUID_TEXT L"x", FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo\nDEL:12345678-9abc-def0-1234_56789abcdef0", FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo", FALSE, 0, FALSE, FALSE, FALSE },
    { L"foo\\0ADEL:" GUID_TEXT, FALSE, 0, TRUE, FALSE, FALSE },
    { L"\"foo\nDEL:" GUID_TEXT L"\"", FALSE, 0, TRUE, FALSE, FALSE },
};

static VOID TestQuote(VOID)
{
    WCHAR Buffer[128];
    char BufferA[64];
    DWORD Index, Length, Error;

    for (Index = 0; Index < ARRAYSIZE(QuoteCases); Index++)
    {
        Length = ARRAYSIZE(Buffer);
        Error = DsQuoteRdnValueW(wcslen(QuoteCases[Index].Input), QuoteCases[Index].Input, &Length, Buffer);
        ok(Error == QuoteCases[Index].Error, "quote %lu: %lu\n", Index, Error);
        if (Error == ERROR_SUCCESS)
        {
            ok(Length == wcslen(QuoteCases[Index].Output) &&
               !memcmp(Buffer, QuoteCases[Index].Output, Length * sizeof(WCHAR)), "quote %lu: [%.*ls]\n", Index,
               (int)Length, Buffer);
        }
    }
    Length = ARRAYSIZE(Buffer);
    ok(DsQuoteRdnValueW(3, L"a\0b", &Length, Buffer) == ERROR_SUCCESS && Length == 3 && !memcmp(Buffer, L"a\0b", 6),
       "quote with a NUL\n");
    Length = 2;
    ok(DsQuoteRdnValueW(3, L"a,b", &Length, Buffer) == ERROR_BUFFER_OVERFLOW && Length == 4, "quote short: %lu\n",
       Length);
    Length = 2;
    ok(DsQuoteRdnValueW(2, L"ab", &Length, Buffer) == ERROR_SUCCESS && Length == 2, "quote exact: %lu\n", Length);
    Length = 1;
    ok(DsQuoteRdnValueW(2, L"ab", &Length, Buffer) == ERROR_BUFFER_OVERFLOW && Length == 2, "quote plain short: %lu\n",
       Length);
    Length = 8;
    ok(DsQuoteRdnValueW(0, L"ab", &Length, Buffer) == ERROR_INVALID_PARAMETER && Length == 8, "quote empty\n");
    ok(DsQuoteRdnValueW(2, NULL, &Length, Buffer) == ERROR_INVALID_PARAMETER, "quote without input\n");
    ok(DsQuoteRdnValueW(2, L"ab", NULL, Buffer) == ERROR_INVALID_PARAMETER, "quote without length\n");
    ok(DsQuoteRdnValueW(2, L"ab", &Length, NULL) == ERROR_INVALID_PARAMETER && Length == 8, "quote without output\n");

    Length = sizeof(BufferA);
    Error = DsQuoteRdnValueA(3, "a,b", &Length, BufferA);
    ok(Error == ERROR_SUCCESS && Length == 4 && !memcmp(BufferA, "a\\,b", 4), "ANSI quote: %lu %lu\n", Error, Length);
    Length = sizeof(BufferA);
    Error = DsQuoteRdnValueA(3, "\xe9t\xe9", &Length, BufferA);
    ok(Error == ERROR_SUCCESS && Length == 3 && !memcmp(BufferA, "\xe9t\xe9", 3), "ANSI quote high: %lu %lu\n", Error,
       Length);
}

static VOID TestUnquote(VOID)
{
    WCHAR Buffer[128];
    char BufferA[64];
    DWORD Index, Length, Error;

    for (Index = 0; Index < ARRAYSIZE(UnquoteCases); Index++)
    {
        Length = ARRAYSIZE(Buffer);
        Error = DsUnquoteRdnValueW(wcslen(UnquoteCases[Index].Input), UnquoteCases[Index].Input, &Length, Buffer);
        ok(Error == UnquoteCases[Index].Error, "unquote %lu [%ls]: %lu\n", Index, UnquoteCases[Index].Input, Error);
        if (Error == ERROR_SUCCESS && UnquoteCases[Index].Output)
        {
            ok(Length == wcslen(UnquoteCases[Index].Output) &&
               !memcmp(Buffer, UnquoteCases[Index].Output, Length * sizeof(WCHAR)), "unquote %lu: [%.*ls]\n", Index,
               (int)Length, Buffer);
        }
        else if (Error != ERROR_SUCCESS)
        {
            ok(Length == ARRAYSIZE(Buffer), "unquote %lu: length %lu\n", Index, Length);
        }
    }
    Length = 1;
    ok(DsUnquoteRdnValueW(5, L"\"a,b\"", &Length, Buffer) == ERROR_BUFFER_OVERFLOW && Length == 3,
       "unquote short: %lu\n", Length);
    Length = 8;
    ok(DsUnquoteRdnValueW(0, L"ab", &Length, Buffer) == ERROR_INVALID_PARAMETER && Length == 8, "unquote empty\n");

    Length = sizeof(BufferA);
    Error = DsUnquoteRdnValueA(5, "\"a,b\"", &Length, BufferA);
    ok(Error == ERROR_SUCCESS && Length == 3 && !memcmp(BufferA, "a,b", 3), "ANSI unquote: %lu %lu\n", Error, Length);
    Length = sizeof(BufferA);
    Error = DsUnquoteRdnValueA(3, "\\89", &Length, BufferA);
    ok(Error == ERROR_SUCCESS && Length == 1 && BufferA[0] == '?', "ANSI unquote hex: %lu %lu %02x\n", Error, Length,
       (BYTE)BufferA[0]);
}

static VOID TestMangled(VOID)
{
    DS_MANGLE_FOR Type;
    DWORD Index, Length;
    GUID Guid;
    BOOL Cracked;

    for (Index = 0; Index < ARRAYSIZE(MangleCases); Index++)
    {
        Length = wcslen(MangleCases[Index].Rdn);
        memset(&Guid, 0xcc, sizeof(Guid));
        Type = (DS_MANGLE_FOR)77;
        Cracked = DsCrackUnquotedMangledRdnW(MangleCases[Index].Rdn, Length, &Guid, &Type);
        ok(Cracked == MangleCases[Index].Cracked, "mangle %lu: cracked %d\n", Index, Cracked);
        if (Cracked)
        {
            ok(Type == MangleCases[Index].Type && Guid.Data1 == 0x12345678 && Guid.Data2 == 0x9abc &&
               Guid.Data3 == 0xdef0 && Guid.Data4[0] == 0x12 && Guid.Data4[7] == 0xf0, "mangle %lu: type %d guid %08lx\n",
               Index, Type, Guid.Data1);
        }
        else
        {
            ok(Type == DS_MANGLE_UNKNOWN && Guid.Data1 == 0xcccccccc, "mangle %lu: type %d guid %08lx\n", Index, Type,
               Guid.Data1);
        }
        ok(DsIsMangledRdnValueW(MangleCases[Index].Rdn, Length, DS_MANGLE_OBJECT_RDN_FOR_DELETION) ==
           MangleCases[Index].Deleted, "mangle %lu: deleted\n", Index);
        ok(DsIsMangledRdnValueW(MangleCases[Index].Rdn, Length, DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT) ==
           MangleCases[Index].Conflict, "mangle %lu: conflict\n", Index);
        ok(DsIsMangledRdnValueW(MangleCases[Index].Rdn, Length, DS_MANGLE_UNKNOWN) == MangleCases[Index].Unknown,
           "mangle %lu: unknown\n", Index);
    }
    ok(DsCrackUnquotedMangledRdnW(L"foo\nDEL:" GUID_TEXT, 44, NULL, NULL), "crack without outputs\n");

    ok(DsIsMangledDnW(L"CN=foo\\0ADEL:" GUID_TEXT L",DC=x", DS_MANGLE_OBJECT_RDN_FOR_DELETION), "deleted DN\n");
    ok(!DsIsMangledDnW(L"CN=foo\\0ADEL:" GUID_TEXT L",DC=x", DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT), "deleted DN type\n");
    ok(DsIsMangledDnW(L"CN=foo\\0ACNF:" GUID_TEXT L",DC=x", DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT), "conflict DN\n");
    ok(!DsIsMangledDnW(L"CN=foo,DC=x", DS_MANGLE_OBJECT_RDN_FOR_DELETION), "plain DN\n");
    ok(DsIsMangledDnW(L"CN=\"foo\nDEL:" GUID_TEXT L"\",DC=x", DS_MANGLE_OBJECT_RDN_FOR_DELETION), "quoted DN\n");
    ok(DsIsMangledDnW(L"OU=foo\\0ADEL:" GUID_TEXT, DS_MANGLE_OBJECT_RDN_FOR_DELETION), "single RDN\n");
    ok(!DsIsMangledDnW(L"", DS_MANGLE_OBJECT_RDN_FOR_DELETION), "empty DN\n");

    ok(DsCrackUnquotedMangledRdnA("foo\nDEL:12345678-9abc-def0-1234-56789abcdef0", 44, NULL, NULL), "ANSI crack\n");
    ok(DsIsMangledDnA("CN=foo\\0ADEL:12345678-9abc-def0-1234-56789abcdef0,DC=x", DS_MANGLE_OBJECT_RDN_FOR_DELETION),
       "ANSI DN\n");
    ok(DsIsMangledRdnValueA("foo\\0ADEL:12345678-9abc-def0-1234-56789abcdef0", 46, DS_MANGLE_OBJECT_RDN_FOR_DELETION),
       "ANSI RDN\n");
}

START_TEST(RdnValue)
{
    TestQuote();
    TestUnquote();
    TestMangled();
}
