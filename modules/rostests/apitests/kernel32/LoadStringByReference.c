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

START_TEST(LoadStringByReference)
{
    WCHAR System[MAX_PATH], Reference[MAX_PATH + 32];
    static const PCWSTR Unknown[] = { L"zz", L"en-XX", L"de-ZZ", L"en-US-x-foo", L"!" };
    ULONG Index;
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
    for (Index = 0; Index < RTL_NUMBER_OF(Unknown); Index++)
    {
        WCHAR List[32] = { 0 };

        wcscpy(List, Unknown[Index]);
        Check(wine_dbgstr_w(List), 0, List, L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_INVALID_PARAMETER);
    }
    Check("language without an id", 0, L"aa-DJ\0", L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("language in capitals", 0, L"EN-us\0", L"@user32.dll,-800", 128, FALSE, NULL, FALSE, ERROR_SUCCESS);
    Check("wrong directory", 0, NULL, L"@user32.dll,-800", 128, FALSE, L"C:\\nowhere", FALSE, ERROR_FILE_NOT_FOUND);
    Check("missing file", 0, NULL, L"@nosuch.dll,-800", 128, FALSE, NULL, FALSE, ERROR_FILE_NOT_FOUND);
    Check("missing string", 0, NULL, L"@user32.dll,-65000", 128, FALSE, NULL, FALSE, ERROR_RESOURCE_NAME_NOT_FOUND);
    Check("one character short", 0, NULL, L"@user32.dll,-800", ExpectedCount - 1, FALSE, NULL, FALSE,
          ERROR_INSUFFICIENT_BUFFER);
    Check("one character", 0, NULL, L"@user32.dll,-800", 1, FALSE, NULL, FALSE, ERROR_INSUFFICIENT_BUFFER);
    Check("no room", 0, NULL, L"@user32.dll,-800", 0, FALSE, NULL, FALSE, ERROR_INSUFFICIENT_BUFFER);
}
