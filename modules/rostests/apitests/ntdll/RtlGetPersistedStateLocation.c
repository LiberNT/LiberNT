/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RtlGetPersistedStateLocation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum _TEST_STATE_LOCATION_TYPE
{
    TestLocationTypeRegistry,
    TestLocationTypeFileSystem,
    TestLocationTypeMaximum
} TEST_STATE_LOCATION_TYPE;

typedef NTSTATUS (NTAPI *PRTL_GET_PERSISTED_STATE_LOCATION)(PCWSTR, PCWSTR, PCWSTR, TEST_STATE_LOCATION_TYPE, PWCHAR, ULONG, PULONG);

static const WCHAR TcpipSource[] = L"DnscacheTcpipParameters";
static const WCHAR TcpipPath[] = L"System\\CurrentControlSet\\Services\\Tcpip\\Parameters";

static VOID
FillBuffer(
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
        Buffer[Index] = L'x';
}

START_TEST(RtlGetPersistedStateLocation)
{
    PRTL_GET_PERSISTED_STATE_LOCATION Routine;
    WCHAR Buffer[MAX_PATH];
    ULONG Length;
    NTSTATUS Status;

    Routine = (PRTL_GET_PERSISTED_STATE_LOCATION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetPersistedStateLocation");
    ok(Routine != NULL, "ntdll does not export RtlGetPersistedStateLocation\n");
    if (Routine == NULL)
        return;

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);
    ok_long(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(Buffer), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(L"LiberNTTestNoSuchSource", NULL, L"C:\\State", TestLocationTypeFileSystem, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"C:\\State") == 0, "Buffer is %ls\n", Buffer);
    ok_long(Length, sizeof(L"C:\\State"));

    FillBuffer(Buffer, _countof(Buffer));
    Status = Routine(TcpipSource, L"Value", TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(Buffer), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, 8, &Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_long(Length, sizeof(TcpipPath));
    ok_int(Buffer[0], L'x');

    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, NULL, 0, &Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_long(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(TcpipPath), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);
    ok_long(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(TcpipPath) - sizeof(WCHAR), &Length);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_long(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(L"LiberNTTestNoSuchSource", NULL, NULL, TestLocationTypeRegistry, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    ok_int(Buffer[0], L'x');
    ok_long(Length, 0xCCCCCCCC);

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(NULL, NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);
    ok_long(Length, sizeof(TcpipPath));

    FillBuffer(Buffer, _countof(Buffer));
    Length = 0xCCCCCCCC;
    Status = Routine(TcpipSource, NULL, TcpipPath, TestLocationTypeMaximum, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_3);
    ok_int(Buffer[0], L'x');
    ok_long(Length, 0xCCCCCCCC);

    FillBuffer(Buffer, _countof(Buffer));
    Status = Routine(L"", NULL, TcpipPath, TestLocationTypeRegistry, Buffer, sizeof(Buffer), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(wcscmp(Buffer, TcpipPath) == 0, "Buffer is %ls\n", Buffer);
}
