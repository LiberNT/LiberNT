/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a desktop handle whose insertion fails after its Open gives back its view and keeps the desktop
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>

#define DESKTOP_READOBJECTS 0x0001

static PETHREAD *FailInsertThread;

static
ULONG
CountMappedViews(VOID)
{
    MEMORY_BASIC_INFORMATION Info;
    PVOID Address = NULL;
    SIZE_T Length;
    ULONG Count = 0;

    while ((ULONG_PTR)Address < (ULONG_PTR)MmHighestUserAddress &&
           NT_SUCCESS(ZwQueryVirtualMemory(NtCurrentProcess(), Address, MemoryBasicInformation,
                                           &Info, sizeof(Info), &Length)))
    {
        if (Info.State == MEM_COMMIT && Info.Type == MEM_MAPPED && Info.BaseAddress == Info.AllocationBase)
            Count++;
        Address = (PUCHAR)Info.BaseAddress + Info.RegionSize;
    }
    return Count;
}

static
NTSTATUS
OpenWinlogonDesktop(
    _Out_ PHANDLE Handle)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    Status = RtlStringCbPrintfW(Buffer, sizeof(Buffer),
                                L"\\Sessions\\%lu\\Windows\\WindowStations\\WinSta0\\Winlogon",
                                PsGetCurrentProcessSessionId());
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ObOpenObjectByName(&Attributes, ExDesktopObjectType, KernelMode, NULL,
                              DESKTOP_READOBJECTS, NULL, Handle);
}

static
VOID
CheckDesktopUsable(
    _In_ HANDLE Handle,
    _In_ PVOID Object)
{
    PVOID Referenced;
    HANDLE Again;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Handle, 0, ExDesktopObjectType, KernelMode, &Referenced, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_pointer(Referenced, Object);
        ObDereferenceObject(Referenced);
    }

    Status = OpenWinlogonDesktop(&Again);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ObCloseHandle(Again, KernelMode);
}

START_TEST(ObWin32HandleRollback)
{
    UNICODE_STRING RoutineName = RTL_CONSTANT_STRING(L"ObpTestFailHandleInsertThread");
    HANDLE Handle, Second = NULL;
    PVOID Object;
    ULONG Before, Mapped;
    NTSTATUS Status;

    FailInsertThread = MmGetSystemRoutineAddress(&RoutineName);
    if (FailInsertThread == NULL)
    {
        skip(FALSE, "This build has no handle insertion fault\n");
        return;
    }

    Before = CountMappedViews();
    Status = OpenWinlogonDesktop(&Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Mapped = CountMappedViews();
    ok(Mapped == Before + 1, "opening the desktop mapped %lu views, expected one\n", Mapped - Before);

    Status = ObReferenceObjectByHandle(Handle, 0, ExDesktopObjectType, KernelMode, &Object, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Handle, KernelMode);
        return;
    }

    *FailInsertThread = PsGetCurrentThread();
    Status = ObOpenObjectByPointer(Object, 0, NULL, DESKTOP_READOBJECTS, ExDesktopObjectType, KernelMode, &Second);
    ok_eq_hex(Status, STATUS_INSUFFICIENT_RESOURCES);
    ok_eq_pointer(*FailInsertThread, NULL);
    if (NT_SUCCESS(Status))
        ObCloseHandle(Second, KernelMode);
    ok_eq_ulong(CountMappedViews(), Mapped);
    CheckDesktopUsable(Handle, Object);
    ok_eq_ulong(CountMappedViews(), Mapped);

    *FailInsertThread = PsGetCurrentThread();
    Status = ZwDuplicateObject(NtCurrentProcess(), Handle, NtCurrentProcess(), &Second, 0, 0, DUPLICATE_SAME_ACCESS);
    ok_eq_hex(Status, STATUS_INSUFFICIENT_RESOURCES);
    ok_eq_pointer(*FailInsertThread, NULL);
    if (NT_SUCCESS(Status))
        ObCloseHandle(Second, KernelMode);
    ok_eq_ulong(CountMappedViews(), Mapped);
    CheckDesktopUsable(Handle, Object);

    *FailInsertThread = NULL;
    ObDereferenceObject(Object);
    ObCloseHandle(Handle, KernelMode);
    ok_eq_ulong(CountMappedViews(), Before);
}
