/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the GetPersistedRegistryLocationW export of kernelbase
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef LSTATUS (WINAPI *PGET_PERSISTED_REGISTRY_LOCATION)(PCWSTR, PCWSTR, PWSTR, DWORD, PDWORD);

static const WCHAR TcpipSource[] = L"DnscacheTcpipParameters";
static const WCHAR TcpipPath[] = L"System\\CurrentControlSet\\Services\\Tcpip\\Parameters";

static VOID
FillBuffer(
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ DWORD Count)
{
    DWORD Index;

    for (Index = 0; Index < Count; ++Index)
        Buffer[Index] = L'x';
}

START_TEST(GetPersistedRegistryLocationW)
{
    PGET_PERSISTED_REGISTRY_LOCATION Routine;
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    WCHAR Buffer[MAX_PATH];
    DWORD Length;
    LSTATUS Result;

    ok(KernelBase != NULL, "kernelbase is not loaded\n");
    if (KernelBase == NULL)
        return;

    Routine = (PGET_PERSISTED_REGISTRY_LOCATION)GetProcAddress(KernelBase, "GetPersistedRegistryLocationW");
    ok(Routine != NULL, "kernelbase does not export GetPersistedRegistryLocationW\n");
    if (Routine == NULL)
        return;

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Result = Routine(TcpipSource, TcpipPath, Buffer, sizeof(Buffer), &Length);
    ok_hex(Result, ERROR_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);
    ok_hex(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Result = Routine(TcpipSource, TcpipPath, Buffer, sizeof(Buffer), NULL);
    ok_hex(Result, ERROR_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Result = Routine(TcpipSource, TcpipPath, Buffer, 8, &Length);
    ok_hex(Result, ERROR_MORE_DATA);
    ok_hex(Length, sizeof(TcpipPath));
    ok_int(Buffer[0], L'x');

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Result = Routine(L"LiberNTTestNoSuchSource", NULL, Buffer, sizeof(Buffer), &Length);
    ok_hex(Result, ERROR_FILE_NOT_FOUND);
    ok_int(Buffer[0], L'x');
    ok_hex(Length, 0xCCCCCCCC);

    FillBuffer(Buffer, _countof(Buffer));
    Result = Routine(NULL, TcpipPath, Buffer, sizeof(Buffer), NULL);
    ok_hex(Result, ERROR_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);

    FillBuffer(Buffer, _countof(Buffer));
    SetLastError(0xDEADBEEF);
    Result = Routine(TcpipSource, TcpipPath, Buffer, sizeof(Buffer), NULL);
    ok_hex(Result, ERROR_SUCCESS);
    ok_hex(GetLastError(), 0xDEADBEEF);
}
