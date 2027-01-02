/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for LoadStringByReference
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wchar.h>
#include <winuser.h>

typedef BOOL (WINAPI *LOAD_STRING_BY_REFERENCE)(DWORD, PCWSTR, PCWSTR, PWSTR, ULONG, PCWSTR, PULONG);

static LOAD_STRING_BY_REFERENCE pLoadStringByReference;
static WCHAR Expected[64];
static ULONG ExpectedCount;

static
VOID
Check(
    _In_ PCSTR What,
    _In_ DWORD Flags,
    _In_opt_ PCWSTR Language,
    _In_opt_ PCWSTR Source,
    _In_ ULONG Count,
    _In_ BOOL NoBuffer,
    _In_opt_ PCWSTR Directory,
    _In_ BOOL NoOut,
    _In_ DWORD ExpectedError)
{
    WCHAR Buffer[128];
    ULONG Out = 0x5555;
    DWORD Error;
    BOOL Result;

    wmemset(Buffer, L'#', RTL_NUMBER_OF(Buffer));
    SetLastError(0xdead);
    Result = pLoadStringByReference(Flags, Language, Source, NoBuffer ? NULL : Buffer, Count, Directory,
                                    NoOut ? NULL : &Out);
    Error = GetLastError();
    ok(Result == (ExpectedError == ERROR_SUCCESS), "%s: returned %d\n", What, Result);
    ok(Error == ExpectedError, "%s: error %lu\n", What, Error);
    if (ExpectedError == ERROR_SUCCESS || ExpectedError == ERROR_INSUFFICIENT_BUFFER)
        ok(Out == (NoOut ? 0x5555 : ExpectedCount), "%s: count %lu\n", What, Out);
    else
        ok(Out == 0x5555, "%s: count %lu\n", What, Out);
    if (ExpectedError == ERROR_SUCCESS && !NoBuffer)
        ok(!wcscmp(Buffer, Expected), "%s: [%ls]\n", What, Buffer);
    else if (!NoBuffer)
        ok(Buffer[0] == L'#', "%s: the buffer was written\n", What);
}

/* A copy of this program whose only strings are the given ones, string 1 of each table being the language */
typedef struct _TABLE
{
    WORD Table;
    WORD Language;
} TABLE;

static
BOOL
MakeFile(
    _Out_writes_(MAX_PATH) PWSTR File,
    _In_reads_(Count) const TABLE *Tables,
    _In_ ULONG Count)
{
    WCHAR Program[MAX_PATH], Directory[MAX_PATH], Data[16 + 8];
    HANDLE Update;
    ULONG i;
    int Length;

    GetModuleFileNameW(NULL, Program, RTL_NUMBER_OF(Program));
    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    if (!GetTempFileNameW(Directory, L"lsr", 0, File) || !CopyFileW(Program, File, FALSE))
        return FALSE;
    Update = BeginUpdateResourceW(File, TRUE);
    if (!Update)
        return FALSE;
    for (i = 0; i < Count; i++)
    {
        memset(Data, 0, sizeof(Data));
        Length = _snwprintf(Data + 2, 8, L"%x", Tables[i].Language);
        Data[1] = (WCHAR)Length;
        Data[2 + Length] = 0;
        if (!UpdateResourceW(Update, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Tables[i].Table), Tables[i].Language, Data,
                             (16 + Length) * sizeof(WCHAR)))
        {
            EndUpdateResourceW(Update, TRUE);
            return FALSE;
        }
    }
    return EndUpdateResourceW(Update, FALSE);
}

static
VOID
TestLanguages(VOID)
{
    static const TABLE Neutral[] = { { 1, 0x09 } }, Region[] = { { 1, 0x409 } }, None[] = { { 1, 0 } };
    static const TABLE All[] = { { 1, 0 }, { 1, 0x09 }, { 1, 0x0c }, { 1, 0x409 }, { 1, 0x40c }, { 1, 0x809 } };
    static const TABLE Tables[] = { { 1, 0x409 }, { 2, 0x40c }, { 3, 0x407 } };
    static const struct
    {
        const TABLE *Tables;
        ULONG Count;
        PCWSTR Language;
        UINT Id;
        DWORD Error;
        PCWSTR String;
    } Tests[] =
    {
        { Neutral, 1, L"en-US", 1, ERROR_SUCCESS, L"9" },
        { Neutral, 1, L"en-GB", 1, ERROR_SUCCESS, L"9" },
        { Neutral, 1, L"en", 1, ERROR_SUCCESS, L"9" },
        { Neutral, 1, L"yo-BJ", 1, ERROR_SUCCESS, L"9" },
        { Neutral, 1, L"en-US", 2, ERROR_NOT_FOUND },
        { Neutral, 1, NULL, 2, ERROR_NOT_FOUND },
        { Neutral, 1, L"fr-FR", 1, ERROR_RESOURCE_LANG_NOT_FOUND },
        { Neutral, 1, L"", 1, ERROR_RESOURCE_LANG_NOT_FOUND },
        { Region, 1, L"en-US", 1, ERROR_SUCCESS, L"409" },
        { Region, 1, L"EN_us", 1, ERROR_SUCCESS, L"409" },
        { Region, 1, L"yo-BJ", 1, ERROR_SUCCESS, L"409" },
        { Region, 1, L"en", 1, ERROR_RESOURCE_LANG_NOT_FOUND },
        { Region, 1, L"en-GB", 1, ERROR_RESOURCE_LANG_NOT_FOUND },
        { Region, 1, L"en-GB", 2, ERROR_RESOURCE_LANG_NOT_FOUND },
        { None, 1, L"en-US", 1, ERROR_SUCCESS, L"0" },
        { None, 1, L"fr", 1, ERROR_SUCCESS, L"0" },
        { None, 1, L"", 1, ERROR_SUCCESS, L"0" },
        { None, 1, L"fr", 2, ERROR_NOT_FOUND },
        { All, 6, L"en-US", 1, ERROR_SUCCESS, L"409" },
        { All, 6, L"en-GB", 1, ERROR_SUCCESS, L"809" },
        { All, 6, L"en-CA", 1, ERROR_SUCCESS, L"9" },
        { All, 6, L"fr-FR", 1, ERROR_SUCCESS, L"40c" },
        { All, 6, L"fr-CA", 1, ERROR_SUCCESS, L"c" },
        { All, 6, L"fr", 1, ERROR_SUCCESS, L"c" },
        { All, 6, L"de-DE", 1, ERROR_SUCCESS, L"0" },
        { All, 6, L"yo-BJ", 1, ERROR_SUCCESS, L"409" },
        { Tables, 3, L"en-US", 1, ERROR_SUCCESS, L"409" },
        { Tables, 3, L"fr-FR", 17, ERROR_SUCCESS, L"40c" },
        { Tables, 3, NULL, 33, ERROR_SUCCESS, L"407" },
        { Tables, 3, L"en-US", 17, ERROR_RESOURCE_LANG_NOT_FOUND },
        { Tables, 3, L"de-DE", 1, ERROR_RESOURCE_LANG_NOT_FOUND },
    };
    WCHAR File[MAX_PATH] = L"", Source[MAX_PATH + 32], Buffer[16];
    HMODULE Module;
    DWORD Error, FindError;
    BOOL Result;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (!i || Tests[i].Tables != Tests[i - 1].Tables)
        {
            DeleteFileW(File);
            Result = MakeFile(File, Tests[i].Tables, Tests[i].Count);
            ok(Result, "cannot make a file, error %lu\n", GetLastError());
            if (!Result)
                break;
        }
        _snwprintf(Source, RTL_NUMBER_OF(Source), L"@%ls,-%u", File, Tests[i].Id);
        wmemset(Buffer, 0, RTL_NUMBER_OF(Buffer));
        SetLastError(ERROR_SUCCESS);
        Result = pLoadStringByReference(0, Tests[i].Language, Source, Buffer, RTL_NUMBER_OF(Buffer), NULL, NULL);
        Error = GetLastError();
        ok(Result == (Tests[i].Error == ERROR_SUCCESS), "%lu: returned %d\n", i, Result);
        ok(Error == Tests[i].Error, "%lu: error %lu, expected %lu\n", i, Error, Tests[i].Error);
        if (Tests[i].String)
            ok(!wcscmp(Buffer, Tests[i].String), "%lu: [%ls], expected [%ls]\n", i, Buffer, Tests[i].String);
    }

    /* A table that the file does not have gives the error of the search for it */
    Module = LoadLibraryExW(File, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "error %lu\n", GetLastError());
    SetLastError(ERROR_SUCCESS);
    ok(!FindResourceW(Module, MAKEINTRESOURCEW(4), (PCWSTR)RT_STRING), "table 4 exists\n");
    FindError = GetLastError();
    trace("the search gives %lu\n", FindError);
    FreeLibrary(Module);
    _snwprintf(Source, RTL_NUMBER_OF(Source), L"@%ls,-49", File);
    for (i = 0; i < 3; i++)
    {
        SetLastError(ERROR_SUCCESS);
        Result = pLoadStringByReference(0, i == 0 ? NULL : i == 1 ? L"en-US" : L"es-ES", Source, Buffer,
                                        RTL_NUMBER_OF(Buffer), NULL, NULL);
        Error = GetLastError();
        ok(!Result && Error == FindError, "no table, %lu: returned %d, error %lu, expected %lu\n", i, Result, Error, FindError);
    }
    DeleteFileW(File);
}

static
VOID
TestFlags(VOID)
{
    static const PCWSTR Unknown[] =
    {
        L"xx", L"zz-ZZ", L"en-XX", L"iv", L"und", L"tlh", L"en-US-foo", L"en-US;fr-FR", L"0409", L"x-none", L"!!",
        L"toolongtoolongtool"
    };
    ULONG i;

    for (i = 0; i < 0x20; i++)
    {
        DWORD Relative = ERROR_SUCCESS, Absolute = ERROR_SUCCESS;

        if ((i & 3) == 3)
            Relative = Absolute = ERROR_INVALID_PARAMETER;
        else if (i & 2)
            Relative = Absolute = ERROR_INVALID_DATA;
        else if (i & 4)
            Relative = ERROR_FILE_NOT_FOUND;
        winetest_push_context("flags %lx", i);
        Check("relative", i, NULL, L"@user32.dll,-800", 128, FALSE, NULL, FALSE, Relative);
        Check("environment", i, NULL, L"@%SystemRoot%\\system32\\user32.dll,-800", 128, FALSE, NULL, FALSE, Absolute);
        winetest_pop_context();
    }
    for (i = 0x20; i; i <<= 1)
        Check("unknown flag", i, NULL, L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);

    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
    {
        winetest_push_context("%ls", Unknown[i]);
        Check("language", 0, Unknown[i], L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
        Check("language, bad source", 0, Unknown[i], L"hello", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
        Check("language, no file", 0, Unknown[i], L"@nosuch.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    Check("known language, bad source", 0, L"fr-FR", L"hello", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("known language, no file", 0, L"fr-FR", L"@nosuch.dll,-800", 128, FALSE, NULL, FALSE, ERROR_FILE_NOT_FOUND);
    Check("second name", 0, L"en-US\0xx-XX\0", L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("no strings", 0, NULL, L"@msvcrt.dll,-800", 128, FALSE, NULL, FALSE, ERROR_RESOURCE_TYPE_NOT_FOUND);
    Check("no strings, language", 0, L"fr-FR", L"@msvcrt.dll,-800", 128, FALSE, NULL, FALSE, ERROR_RESOURCE_TYPE_NOT_FOUND);
    Check("empty directory", 0, NULL, L"@user32.dll,-800", 128, FALSE, L"", FALSE, ERROR_FILE_NOT_FOUND);
    Check("quoted name", 0, NULL, L"@\"user32.dll\",-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("no extension", 0, NULL, L"@user32,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
}

START_TEST(LoadStringByReference)
{
    WCHAR System[MAX_PATH], Reference[MAX_PATH + 32];
    int Length;

    pLoadStringByReference = (LOAD_STRING_BY_REFERENCE)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"),
                                                                      "LoadStringByReference");
    ok(pLoadStringByReference != NULL, "LoadStringByReference is missing\n");
    if (!pLoadStringByReference)
        return;
    Length = LoadStringW(LoadLibraryW(L"user32.dll"), 800, Expected, RTL_NUMBER_OF(Expected));
    ok(Length > 0, "user32 string 800 is missing\n");
    ExpectedCount = Length + 1;
    GetSystemDirectoryW(System, MAX_PATH);
    _snwprintf(Reference, RTL_NUMBER_OF(Reference), L"@%ls\\user32.dll,-800", System);

    Check("relative", 0, NULL, L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("absolute", 0, NULL, Reference, 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("environment", 0, NULL, L"@%SystemRoot%\\system32\\user32.dll,-800", 128, FALSE, NULL, FALSE,
          ERROR_SUCCESS);
    Check("directory", 0, NULL, L"@user32.dll,-800", 128, FALSE, System, FALSE, ERROR_SUCCESS);
    Check("version suffix", 0, NULL, L"@user32.dll,-800;v1", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("flags", 1, NULL, L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("language", 0, L"en-US\0", L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("no count pointer", 0, NULL, L"@user32.dll,-800", 128, FALSE, NULL, TRUE, ERROR_SUCCESS);
    Check("size query", 0, NULL, L"@user32.dll,-800", 0, TRUE, NULL, FALSE, ERROR_SUCCESS);

    Check("no at sign", 0, NULL, L"user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("plain string", 0, NULL, L"hello", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("plain string, short buffer", 0, NULL, L"hello", 2, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("empty", 0, NULL, L"", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("positive id", 0, NULL, L"@user32.dll,800", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("no id", 0, NULL, L"@user32.dll", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("spaces", 0, NULL, L"@ user32.dll, -800", 128, FALSE, NULL, FALSE, ERROR_INVALID_DATA);
    Check("no source", 0, NULL, NULL, 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
    Check("no buffer", 0, NULL, L"@user32.dll,-800", 128, TRUE, NULL, FALSE, ERROR_INVALID_PARAMETER);
    Check("unknown language", 0, L"xx-XX\0", L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
    Check("wrong directory", 0, NULL, L"@user32.dll,-800", 128, FALSE, L"C:\\nowhere", FALSE, ERROR_FILE_NOT_FOUND);
    Check("missing file", 0, NULL, L"@nosuch.dll,-800", 128, FALSE, NULL, FALSE, ERROR_FILE_NOT_FOUND);
    Check("missing string", 0, NULL, L"@user32.dll,-65000", 128, FALSE, NULL, FALSE, ERROR_RESOURCE_NAME_NOT_FOUND);
    Check("one character short", 0, NULL, L"@user32.dll,-800", ExpectedCount - 1, FALSE, NULL, FALSE,
          ERROR_INSUFFICIENT_BUFFER);
    Check("one character", 0, NULL, L"@user32.dll,-800", 1, FALSE, NULL, FALSE, ERROR_INSUFFICIENT_BUFFER);
    Check("no room", 0, NULL, L"@user32.dll,-800", 0, FALSE, NULL, FALSE, ERROR_INSUFFICIENT_BUFFER);

    TestFlags();
    TestLanguages();
}
