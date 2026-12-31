/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests opening console driver objects relative to server and console handles
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"
#include <wincon.h>

static NTSTATUS
OpenConDrv(PHANDLE Handle, PCWSTR Name, ACCESS_MASK Access, HANDLE Root, ULONG Options)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    *Handle = NULL;
    return NtOpenFile(Handle, Access, &Attributes, &IoStatus,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Options);
}

static VOID
TestReference(PCWSTR Name)
{
    HANDLE Server, Reference, Second, Handle;
    NTSTATUS Status;

    Status = OpenConDrv(&Server, L"\\Device\\ConDrv\\Server", GENERIC_ALL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = OpenConDrv(&Reference, Name, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok(NT_SUCCESS(Status), "Opening %S relative to the server failed with 0x%lx\n", Name, Status);
    if (NT_SUCCESS(Status))
    {
        Status = OpenConDrv(&Second, Name, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            NtClose(Second);

        Status = OpenConDrv(&Handle, L"\\NoSuchObject", GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Reference,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        if (NT_SUCCESS(Status))
            NtClose(Handle);

        NtClose(Reference);
    }

    NtClose(Server);
}

static VOID
TestConsoleSelection(VOID)
{
    static const struct
    {
        PCWSTR Name;
        ACCESS_MASK Mode;
        NTSTATUS Expected;
    } Cases[] =
    {
        {L"\\Device\\ConDrv", FILE_GENERIC_READ, STATUS_NOT_FOUND},
        {L"\\Device\\ConDrv\\", FILE_GENERIC_WRITE, STATUS_NOT_FOUND},
        {L"\\Device\\ConDrv\\Console", FILE_READ_ATTRIBUTES, STATUS_INVALID_PARAMETER},
        {L"\\Device\\ConDrv\\Console", FILE_WRITE_ATTRIBUTES, STATUS_INVALID_PARAMETER},
        {L"\\Device\\ConDrv\\Console", FILE_READ_DATA | SYNCHRONIZE, STATUS_INVALID_PARAMETER},
        {L"\\Device\\ConDrv\\Console", FILE_WRITE_DATA | SYNCHRONIZE, STATUS_INVALID_PARAMETER},
        {L"\\Device\\ConDrv\\Console", FILE_GENERIC_READ | FILE_GENERIC_WRITE, STATUS_INVALID_PARAMETER},
        {L"\\??\\CON", FILE_READ_ATTRIBUTES, STATUS_INVALID_PARAMETER},
        {L"\\??\\CON", FILE_GENERIC_READ, STATUS_SUCCESS},
        {L"\\??\\CON", FILE_GENERIC_WRITE, STATUS_SUCCESS},
        {L"\\??\\CON", FILE_GENERIC_READ | FILE_WRITE_DATA, STATUS_SUCCESS},
        {L"\\??\\CON", FILE_GENERIC_WRITE | FILE_READ_DATA, STATUS_SUCCESS},
        {L"\\??\\CONIN$", FILE_READ_ATTRIBUTES, STATUS_SUCCESS},
        {L"\\??\\CONOUT$", FILE_READ_ATTRIBUTES, STATUS_SUCCESS}
    };
    HANDLE File;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        if (Cases[Index].Expected == STATUS_SUCCESS && !GetConsoleCP())
        {
            skip("No attached console for %S\n", Cases[Index].Name);
            continue;
        }
        Status = OpenConDrv(&File, Cases[Index].Name, Cases[Index].Mode, NULL, 0);
        ok(Status == Cases[Index].Expected, "%S mode %#lx returned %#lx, expected %#lx\n",
           Cases[Index].Name, Cases[Index].Mode, Status, Cases[Index].Expected);
        if (NT_SUCCESS(Status))
            NtClose(File);
    }
}

static VOID
TestDetached(VOID)
{
    static const PCWSTR Names[] = {L"\\??\\CON", L"\\??\\CONIN$", L"\\??\\CONOUT$"};
    static const ACCESS_MASK Modes[] =
    {
        FILE_READ_ATTRIBUTES, FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_READ | FILE_GENERIC_WRITE
    };
    HANDLE File;
    ULONG Name, Mode;
    NTSTATUS Status;

    FreeConsole();
    for (Name = 0; Name < ARRAYSIZE(Names); ++Name)
    {
        for (Mode = 0; Mode < ARRAYSIZE(Modes); ++Mode)
        {
            Status = OpenConDrv(&File, Names[Name], Modes[Mode], NULL, 0);
            ok(Status == STATUS_INVALID_HANDLE, "Detached %S mode %#lx returned %#lx\n", Names[Name], Modes[Mode], Status);
            if (NT_SUCCESS(Status))
                NtClose(File);
        }
    }
}

static VOID
RunDetached(PCSTR Program)
{
    STARTUPINFOA Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 40];
    BOOL Result;

    StringCbPrintfA(Command, sizeof(Command), "\"%s\" ConDrvRelativeOpen detached", Program);
    Result = CreateProcessA(NULL, Command, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, &Process);
    ok(Result, "Cannot start the detached process, error %lu\n", GetLastError());
    if (!Result)
        return;
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(ConDrvRelativeOpen)
{
    HANDLE Server, Handle;
    NTSTATUS Status;
    PSTR *Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        TestDetached();
        return;
    }
    RunDetached(Arguments[0]);
    TestConsoleSelection();
    TestReference(L"\\Reference");

    Status = OpenConDrv(&Server, L"\\Device\\ConDrv\\Server", GENERIC_ALL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = OpenConDrv(&Handle, L"\\NoSuchObject", GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        if (NT_SUCCESS(Status))
            NtClose(Handle);
        NtClose(Server);
    }
}
