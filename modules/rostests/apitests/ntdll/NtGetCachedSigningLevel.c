/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cached signing level ABI and Win32 forwarding
 */

#include <apitest.h>

typedef LONG (WINAPI *QUERY_NATIVE_SIGNING)(HANDLE, PULONG, PUCHAR, PUCHAR, PULONG, PULONG);
typedef BOOL (WINAPI *QUERY_WIN32_SIGNING)(HANDLE, PULONG, PULONG, PUCHAR, PULONG, PULONG);

static void TestShortThumbprint(QUERY_NATIVE_SIGNING Query)
{
    WCHAR Path[MAX_PATH];
    UCHAR Thumbprint[256], Byte = 0xa5, Level = 0, ShortLevel = 0xff;
    ULONG Length, Size = sizeof(Thumbprint), ShortSize = 0;
    ULONG Flags = 0, Algorithm = 0, ShortFlags, ShortAlgorithm;
    HANDLE File;
    LONG Status;

    Length = GetModuleFileNameW(GetModuleHandleW(L"kernel32.dll"), Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "Could not identify kernel32.dll\n");
    if (!Length || Length >= ARRAYSIZE(Path))
        return;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not open kernel32.dll: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Status = Query(File, &Flags, &Level, Thumbprint, &Size, &Algorithm);
    if (Status == (LONG)0xc0000225)
    {
        skip("No persistent signing thumbprint on this kernel32.dll\n");
    }
    else
    {
        ok_eq_hex(Status, 0);
        if (!Status)
        {
            ok(Size && Size <= sizeof(Thumbprint), "Invalid thumbprint length %lu\n", Size);
            ShortFlags = ~Flags;
            ShortAlgorithm = ~Algorithm;
            Status = Query(File, &ShortFlags, &ShortLevel, &Byte, &ShortSize, &ShortAlgorithm);
            ok_eq_hex(Status, 0xc0000023);
            ok_eq_ulong(ShortSize, Size);
            ok_eq_hex(ShortAlgorithm, Algorithm);
            ok_eq_hex(ShortFlags, Flags);
            ok_eq_uint(ShortLevel, Level);
            ok_eq_uint(Byte, 0xa5);
        }
    }
    CloseHandle(File);
}

START_TEST(NtGetCachedSigningLevel)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    QUERY_NATIVE_SIGNING QueryNative, QueryZw;
    QUERY_WIN32_SIGNING QueryWin32;
    WCHAR Path[MAX_PATH];
    DWORD Length;
    HANDLE File, Metadata;
    ULONG Flags = 0, Level = 0xcafebabe, Size = 256, Algorithm = 0;
    UCHAR LevelBytes[4] = {0, 0xca, 0xfe, 0x42};
    UCHAR Thumbprint[256];
    LONG Status;
    BOOL Result;

    QueryNative = (QUERY_NATIVE_SIGNING)(PVOID)GetProcAddress(Ntdll, "NtGetCachedSigningLevel");
    QueryZw = (QUERY_NATIVE_SIGNING)(PVOID)GetProcAddress(Ntdll, "ZwGetCachedSigningLevel");
    QueryWin32 = (QUERY_WIN32_SIGNING)(PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                           "GetCachedSigningLevel");
    ok(QueryNative != NULL, "Missing NtGetCachedSigningLevel\n");
    ok(QueryZw != NULL, "Missing ZwGetCachedSigningLevel\n");
    ok(QueryWin32 != NULL, "Missing GetCachedSigningLevel\n");
    if (QueryNative == NULL || QueryZw == NULL || QueryWin32 == NULL)
        return;

    Length = GetModuleFileNameW(Ntdll, Path, ARRAYSIZE(Path));
    ok(Length != 0 && Length < ARRAYSIZE(Path), "Could not identify ntdll.dll\n");
    if (Length == 0 || Length >= ARRAYSIZE(Path))
        return;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not open ntdll.dll: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Status = QueryNative(File, &Flags, LevelBytes, NULL, NULL, NULL);
    ok_eq_hex(Status, 0);
    ok_eq_hex(Flags, 0x100);
    ok_eq_uint(LevelBytes[0], 12);
    ok_eq_hex(LevelBytes[1], 0xca);
    ok_eq_hex(LevelBytes[2], 0xfe);
    ok_eq_hex(LevelBytes[3], 0x42);

    Status = QueryNative(File, &Flags, LevelBytes, NULL, &Size, NULL);
    ok_eq_hex(Status, 0);
    ok_eq_uint(Size, 0);
    ok_eq_uint(LevelBytes[0], 12);

    Algorithm = 0x12345678;
    Status = QueryNative(File, &Flags, LevelBytes, NULL, NULL, &Algorithm);
    ok_eq_hex(Status, 0);
    ok_eq_hex(Algorithm, 0x12345678);
    ok_eq_uint(LevelBytes[0], 12);
    Size = sizeof(Thumbprint);
    Algorithm = 0;

    Flags = 0;
    LevelBytes[0] = 0;
    Status = QueryZw(File, &Flags, LevelBytes, NULL, NULL, NULL);
    ok_eq_hex(Status, 0);
    ok_eq_hex(Flags, 0x100);
    ok_eq_uint(LevelBytes[0], 12);

    Flags = 0;
    Result = QueryWin32(File, &Flags, &Level, NULL, NULL, NULL);
    ok(Result, "Level-only Win32 query failed: %lu\n", GetLastError());
    ok_eq_hex(Flags, 0x100);
    ok_eq_uint(Level, 12);

    Flags = 0;
    LevelBytes[0] = 0;
    Status = QueryNative(File, &Flags, LevelBytes, Thumbprint, &Size, &Algorithm);
    ok_eq_hex(Status, 0xc0000225);
    ok_eq_hex(Flags, 0);
    ok_eq_uint(LevelBytes[0], 0);
    ok_eq_uint(Size, sizeof(Thumbprint));
    ok_eq_hex(Algorithm, 0);
    Result = QueryWin32(File, &Flags, &Level, Thumbprint, &Size, &Algorithm);
    ok(!Result, "Win32 returned an unexpected thumbprint for ntdll.dll\n");
    if (!Result)
        ok_eq_ulong(GetLastError(), ERROR_NOT_FOUND);
    CloseHandle(File);

    Metadata = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    ok(Metadata != INVALID_HANDLE_VALUE, "Could not obtain a metadata handle: %lu\n", GetLastError());
    if (Metadata != INVALID_HANDLE_VALUE)
    {
        Status = QueryNative(Metadata, &Flags, LevelBytes, NULL, NULL, NULL);
        ok_eq_hex(Status, 0xc0000022);
        CloseHandle(Metadata);
    }

    TestShortThumbprint(QueryNative);
}
