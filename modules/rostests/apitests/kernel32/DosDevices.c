/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for DefineDosDevice and QueryDosDevice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead
#define FILL 0x5555
#define DEVICE L"LntTestDevice"

#define EXPECT(Call, Result, LastError) do { \
    DWORD Value_, Error_; \
    SetLastError(KEPT); \
    Value_ = (Call); \
    Error_ = GetLastError(); \
    ok(Value_ == (DWORD)(Result), #Call ": %lu, expected %lu\n", Value_, (DWORD)(Result)); \
    ok(Error_ == (DWORD)(LastError), #Call ": error %lu, expected %lu\n", Error_, (DWORD)(LastError)); \
} while (0)

static void
CheckTarget(int Line, PCWSTR Device, PCWSTR Expected, DWORD Length)
{
    WCHAR Buffer[300];
    DWORD Result, Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    SetLastError(KEPT);
    Result = QueryDosDeviceW(Device, Buffer, ARRAYSIZE(Buffer));
    Error = GetLastError();
    ok_(__FILE__, Line)(Result == Length, "%lu characters, expected %lu\n", Result, Length);
    ok_(__FILE__, Line)(Error == (Length ? KEPT : ERROR_FILE_NOT_FOUND), "error %lu\n", Error);
    if (Length && Result == Length)
        ok_(__FILE__, Line)(!memcmp(Buffer, Expected, Length * sizeof(WCHAR)), "wrong target '%S'\n", Buffer);
    ok_(__FILE__, Line)(Buffer[Length] == FILL, "wrote %x past the end\n", Buffer[Length]);
}

static void
TestQuery(void)
{
    WCHAR Buffer[300], Drive[3] = L"?:";
    CHAR BufferA[300];
    DWORD Length, i;

    GetSystemWindowsDirectoryW(Buffer, ARRAYSIZE(Buffer));
    Drive[0] = Buffer[0];

    memset(Buffer, 0x55, sizeof(Buffer));
    SetLastError(KEPT);
    Length = QueryDosDeviceW(Drive, Buffer, ARRAYSIZE(Buffer));
    ok(Length > 2 && Length < ARRAYSIZE(Buffer) && GetLastError() == KEPT, "%lu/%lu\n", Length, GetLastError());
    if (Length <= 2 || Length >= ARRAYSIZE(Buffer))
        return;
    ok(wcslen(Buffer) == Length - 2 && !Buffer[Length - 1] && Buffer[Length] == FILL, "'%S' ends wrongly\n", Buffer);

    EXPECT(QueryDosDeviceW(Drive, Buffer, Length), Length, KEPT);
    for (i = 0; i < Length; i++)
    {
        winetest_push_context("%lu", i);
        EXPECT(QueryDosDeviceW(Drive, Buffer, i), 0, ERROR_INSUFFICIENT_BUFFER);
        EXPECT(QueryDosDeviceA("NUL", BufferA, min(i, 12)), 0, ERROR_INSUFFICIENT_BUFFER);
        winetest_pop_context();
    }

    CheckTarget(__LINE__, L"NUL", L"\\Device\\Null\0", 14);
    CheckTarget(__LINE__, L"nul", L"\\Device\\Null\0", 14);
    CheckTarget(__LINE__, L"PIPE", L"\\Device\\NamedPipe\0", 19);
    CheckTarget(__LINE__, L"Global", L"\\GLOBAL??\0", 11);
    CheckTarget(__LINE__, L"GLOBALROOT", L"\0", 2);
    CheckTarget(__LINE__, L"nul:", NULL, 0);
    CheckTarget(__LINE__, L"lnt-no-such-device", NULL, 0);
    EXPECT(QueryDosDeviceW(L"", Buffer, ARRAYSIZE(Buffer)), 0, ERROR_INVALID_HANDLE);
    EXPECT(QueryDosDeviceW(L"a\\b", Buffer, ARRAYSIZE(Buffer)), 0, ERROR_PATH_NOT_FOUND);
    EXPECT(QueryDosDeviceW(L"\\\\.\\NUL", Buffer, ARRAYSIZE(Buffer)), 0, ERROR_BAD_PATHNAME);
    EXPECT(QueryDosDeviceW(L"lnt-no-such-device", Buffer, 0), 0, ERROR_FILE_NOT_FOUND);

    memset(BufferA, 0x55, sizeof(BufferA));
    EXPECT(QueryDosDeviceA("NUL", BufferA, sizeof(BufferA)), 14, KEPT);
    ok(!memcmp(BufferA, "\\Device\\Null\0", 14) && BufferA[14] == 0x55, "wrong target '%s'\n", BufferA);
    EXPECT(QueryDosDeviceA("lnt-no-such-device", BufferA, sizeof(BufferA)), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(QueryDosDeviceA("", BufferA, sizeof(BufferA)), 0, ERROR_INVALID_HANDLE);
}

static BOOL
ListHas(PCWSTR List, PCWSTR Name)
{
    for (; *List; List += wcslen(List) + 1)
    {
        if (!_wcsicmp(List, Name))
            return TRUE;
    }
    return FALSE;
}

static void
TestList(void)
{
    const DWORD Size = 0x10000;
    PWSTR List = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
    DWORD Length;

    ok(List != NULL, "no memory\n");
    if (!List)
        return;
    memset(List, 0x55, Size * sizeof(WCHAR));
    EXPECT(DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, DEVICE, L"C:\\"), TRUE, KEPT);
    SetLastError(KEPT);
    Length = QueryDosDeviceW(NULL, List, Size);
    ok(Length > 2 && Length < Size && GetLastError() == KEPT, "%lu/%lu\n", Length, GetLastError());
    if (Length > 2 && Length < Size)
    {
        ok(List[Length - 3] && !List[Length - 2] && !List[Length - 1] && List[Length] == FILL, "the list ends wrongly\n");
        ok(ListHas(List, DEVICE), "the new device is missing\n");
        ok(ListHas(List, L"NUL"), "NUL is missing\n");
    }
    EXPECT(DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION, DEVICE, NULL), TRUE, KEPT);
    EXPECT(QueryDosDeviceW(NULL, List, 0), 0, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(QueryDosDeviceW(NULL, List, 1), 0, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(QueryDosDeviceW(NULL, List, 100), 0, ERROR_INSUFFICIENT_BUFFER);
    HeapFree(GetProcessHeap(), 0, List);
}

static void
TestDefine(void)
{
    static const DWORD Invalid[] = { 0x4, 0x10, 0x20, 0x80000000 };
    WCHAR Buffer[10];
    ULONG i;

    EXPECT(DefineDosDeviceW(0, DEVICE, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(DefineDosDeviceW(DDD_RAW_TARGET_PATH, DEVICE, NULL), FALSE, ERROR_INVALID_PARAMETER);
    for (i = 0; i < ARRAYSIZE(Invalid); i++)
    {
        winetest_push_context("%lx", Invalid[i]);
        EXPECT(DefineDosDeviceW(Invalid[i], DEVICE, L"C:\\"), FALSE, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    EXPECT(DefineDosDeviceW(0, NULL, L"C:\\"), TRUE, KEPT);
    EXPECT(DefineDosDeviceA(0, NULL, "C:\\"), FALSE, ERROR_INVALID_NAME);
    EXPECT(DefineDosDeviceW(0, L"", L"C:\\"), FALSE, ERROR_INVALID_NAME);
    EXPECT(DefineDosDeviceW(0, DEVICE, L""), FALSE, ERROR_INVALID_NAME);
    EXPECT(DefineDosDeviceW(0, L"A\\B", L"C:\\"), FALSE, ERROR_PATH_NOT_FOUND);
    CheckTarget(__LINE__, DEVICE, NULL, 0);

    EXPECT(DefineDosDeviceW(0, DEVICE, L"C:\\"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\\0", 9);
    EXPECT(DefineDosDeviceW(0, DEVICE, L"C:\\one"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\one\0\\??\\C:\\\0\0", 21);
    EXPECT(DefineDosDeviceW(DDD_RAW_TARGET_PATH, DEVICE, L"\\Device\\Raw"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\Device\\Raw\0\\??\\C:\\one\0\\??\\C:\\\0\0", 33);
    EXPECT(QueryDosDeviceW(DEVICE, Buffer, ARRAYSIZE(Buffer)), 0, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, NULL), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\one\0\\??\\C:\\\0\0", 21);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, L"C:\\one"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\\0\0", 10);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, DEVICE, L"C:\\nomatch"), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, L"C:\\"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, NULL, 0);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, L"C:\\"), FALSE, ERROR_FILE_NOT_FOUND);

    EXPECT(DefineDosDeviceW(0, DEVICE, L"\\\\srv\\share"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\UNC\\srv\\share\0", 19);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, NULL), TRUE, KEPT);
    EXPECT(DefineDosDeviceW(0, DEVICE, L"\\\\?\\C:\\x"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\x\0", 10);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, NULL), TRUE, KEPT);
    EXPECT(DefineDosDeviceW(DDD_RAW_TARGET_PATH, DEVICE, L"C:\\x"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"C:\\x\0", 6);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, DEVICE, NULL), TRUE, KEPT);
    EXPECT(DefineDosDeviceA(0, "LntTestDevice", "C:\\"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, L"\\??\\C:\\\0", 9);
    EXPECT(DefineDosDeviceA(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, "LntTestDevice", "C:\\"), TRUE, KEPT);
    CheckTarget(__LINE__, DEVICE, NULL, 0);
}

START_TEST(DosDevices)
{
    TestQuery();
    TestList();
    TestDefine();
}
