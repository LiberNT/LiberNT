/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the names of threads and the limit of their length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/psfuncs.h>

#define KEPT 0xdead

static HRESULT (WINAPI *pSet)(HANDLE, PCWSTR);
static HRESULT (WINAPI *pGet)(HANDLE, PWSTR *);
static WCHAR Name[70001];

static HRESULT
SetName(ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        Name[i] = L'n';
    Name[Length] = UNICODE_NULL;
    return pSet(GetCurrentThread(), Name);
}

static void
CheckName(ULONG Length)
{
    PWSTR Got = (PWSTR)1;
    HRESULT Result;

    SetLastError(KEPT);
    Result = pGet(GetCurrentThread(), &Got);
    ok(Result == HRESULT_FROM_NT(STATUS_SUCCESS), "result %lx\n", Result);
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    ok(Got && Got != (PWSTR)1 && wcslen(Got) == Length, "length %Iu, expected %lu\n", Got ? wcslen(Got) : 0, Length);
    LocalFree(Got);
}

static void
CheckNative(void)
{
    static const struct
    {
        USHORT Length, MaximumLength;
        NTSTATUS Status;
    } Names[] =
    {
        { 1, 2, STATUS_INVALID_PARAMETER }, { 2, 1, STATUS_INVALID_PARAMETER }, { 2, 2, STATUS_SUCCESS }, { 2, 3, STATUS_SUCCESS },
        { 1026, 1024, STATUS_INVALID_PARAMETER }, { 1026, 1026, STATUS_SUCCESS }, { 65533, 65534, STATUS_INVALID_PARAMETER },
        { 65534, 65534, STATUS_SUCCESS }, { 65534, 65535, STATUS_SUCCESS }, { 65535, 65535, STATUS_INVALID_PARAMETER },
        { 0, 0, STATUS_SUCCESS }, { 0, 1, STATUS_SUCCESS }
    };
    UNICODE_STRING String;
    ULONG i;

    SetName(40000);
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        String.Length = Names[i].Length;
        String.MaximumLength = Names[i].MaximumLength;
        String.Buffer = Name;
        winetest_push_context("%u of %u bytes", String.Length, String.MaximumLength);
        ok_hex(NtSetInformationThread(GetCurrentThread(), ThreadNameInformation, &String, sizeof(String)), Names[i].Status);
        if (Names[i].Status == STATUS_SUCCESS)
            CheckName(String.Length / sizeof(WCHAR));
        winetest_pop_context();
    }
}

START_TEST(ThreadDescriptionLength)
{
    static const ULONG Lengths[] = { 1, 260, 32765, 32766 }, TooLong[] = { 32767, 32768, 65535, 70000 };
    PWSTR Got;
    HRESULT Result;
    ULONG i;

    pSet = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription");
    pGet = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription");

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Result = SetName(Lengths[i]);
        ok(Result == HRESULT_FROM_NT(STATUS_SUCCESS), "%lu: result %lx\n", Lengths[i], Result);
        CheckName(Lengths[i]);
    }
    for (i = 0; i < RTL_NUMBER_OF(TooLong); i++)
    {
        Result = SetName(TooLong[i]);
        ok(Result == HRESULT_FROM_NT(STATUS_NAME_TOO_LONG), "%lu: result %lx\n", TooLong[i], Result);
    }
    CheckName(32766);
    ok(pSet(GetCurrentThread(), L"") == HRESULT_FROM_NT(STATUS_SUCCESS), "empty name\n");
    CheckName(0);
    ok(pSet(GetCurrentThread(), NULL) == HRESULT_FROM_NT(STATUS_SUCCESS), "no name\n");
    CheckName(0);

    Got = (PWSTR)1;
    Result = pGet(NULL, &Got);
    ok(Result == HRESULT_FROM_NT(STATUS_INVALID_HANDLE), "result %lx\n", Result);
    ok(Got == NULL, "name %p\n", Got);
    Result = pSet(GetCurrentProcess(), L"name");
    ok(Result == HRESULT_FROM_NT(STATUS_OBJECT_TYPE_MISMATCH), "result %lx\n", Result);

    CheckNative();
}
