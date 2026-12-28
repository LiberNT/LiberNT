/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process, object, image, DPC, list and thread exports used by drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#include <ndk/psfuncs.h>

NTKERNELAPI NTSTATUS NTAPI PsAcquireProcessExitSynchronization(_Inout_ PEPROCESS Process);
NTKERNELAPI VOID NTAPI PsReleaseProcessExitSynchronization(_Inout_ PEPROCESS Process);

typedef PVOID (NTAPI *PPC_TO_FILE_HEADER)(PVOID, PVOID *);
typedef USHORT (NTAPI *PQUERY_DEPTH)(PSLIST_HEADER);

static
VOID
CheckProcess(VOID)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PROCESS_BASIC_INFORMATION Basic;
    ULONG_PTR Wow64;
    NTSTATUS Status;
    KIRQL OldIrql;
    BOOLEAN Disabled = KeAreApcsDisabled();

    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok_eq_pointer(PsGetProcessInheritedFromUniqueProcessId(Process), (HANDLE)Basic.InheritedFromUniqueProcessId);
    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessWow64Information, &Wow64, sizeof(Wow64), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
#ifdef _WIN64
        ok_eq_bool(PsGetProcessWow64Process(Process) != NULL, Wow64 != 0);
#else
        ok_eq_ulongptr(Wow64, 0);
#endif
    }

    Status = PsAcquireProcessExitSynchronization(Process);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_irql(PASSIVE_LEVEL);
    if (NT_SUCCESS(Status))
    {
        KeRaiseIrql(APC_LEVEL, &OldIrql);
        Status = PsAcquireProcessExitSynchronization(Process);
        if (NT_SUCCESS(Status))
            PsReleaseProcessExitSynchronization(Process);
        ok_irql(APC_LEVEL);
        KeLowerIrql(OldIrql);
        PsReleaseProcessExitSynchronization(Process);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    ok_eq_bool(KeAreApcsDisabled(), Disabled);
    ok_irql(PASSIVE_LEVEL);
}

#ifdef _WIN64
static
VOID
CheckImage(VOID)
{
    PPC_TO_FILE_HEADER Lookup = (PPC_TO_FILE_HEADER)KmtGetSystemRoutineAddress(L"RtlPcToFileHeader");
    PVOID Image = KmtDriverObject->DriverStart, Base, Result;
    PVOID Addresses[] = { Image, CheckImage, (PUCHAR)Image + KmtDriverObject->DriverSize - 1, NULL, &Base };
    ULONG Index;
    KIRQL OldIrql;

    if (!ok(Lookup != NULL, "RtlPcToFileHeader missing\n"))
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Addresses); Index++)
    {
        Base = &Base;
        OldIrql = KeRaiseIrqlToDpcLevel();
        Result = Lookup(Addresses[Index], &Base);
        ok_irql(DISPATCH_LEVEL);
        KeLowerIrql(OldIrql);
        ok_eq_pointer(Result, Index < 3 ? Image : NULL);
        ok_eq_pointer(Base, Result);
    }
}
#endif

static
VOID
NTAPI
CancelledDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    InterlockedIncrement((PLONG)Context);
}

static
VOID
CheckRemoveDpc(VOID)
{
    KDPC Dpc;
    LONG Calls = 0;
    KIRQL OldIrql, Returned;
    BOOLEAN Removed, Again, Inserted;

    KeInitializeDpc(&Dpc, CancelledDpc, &Calls);
    Removed = KeRemoveQueueDpc(&Dpc);
    ok_eq_bool(Removed, FALSE);
    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    Inserted = KeInsertQueueDpc(&Dpc, &Dpc, &Calls);
    Removed = KeRemoveQueueDpc(&Dpc);
    Again = KeRemoveQueueDpc(&Dpc);
    Returned = KeGetCurrentIrql();
    KeLowerIrql(OldIrql);
    KeFlushQueuedDpcs();
    ok_eq_bool(Inserted, TRUE);
    ok_eq_bool(Removed, TRUE);
    ok_eq_bool(Again, FALSE);
    ok_eq_uint(Returned, HIGH_LEVEL);
    ok_eq_long(Calls, 0);
    ok_eq_pointer(Dpc.DpcData, NULL);
    ok_eq_pointer(Dpc.SystemArgument1, &Dpc);
    ok_eq_pointer(Dpc.SystemArgument2, &Calls);
}

#ifndef _M_IX86
static
VOID
CheckDepth(VOID)
{
    PQUERY_DEPTH Depth = (PQUERY_DEPTH)KmtGetSystemRoutineAddress(L"ExQueryDepthSList");
    SLIST_HEADER Head;
    SLIST_ENTRY Entries[2];
    PSLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (!ok(Depth != NULL, "ExQueryDepthSList missing\n"))
        return;
    ExInitializeSListHead(&Head);
    ok_eq_uint(Depth(&Head), 0);
    OldIrql = KeRaiseIrqlToDpcLevel();
    Entry = InterlockedPushEntrySList(&Head, &Entries[0]);
    ok_eq_pointer(Entry, NULL);
    ok_eq_uint(Depth(&Head), 1);
    Entry = InterlockedPushEntrySList(&Head, &Entries[1]);
    ok_eq_pointer(Entry, &Entries[0]);
    ok_eq_uint(Depth(&Head), 2);
    Entry = InterlockedPopEntrySList(&Head);
    ok_eq_pointer(Entry, &Entries[1]);
    ok_eq_uint(Depth(&Head), 1);
    Entry = InterlockedFlushSList(&Head);
    ok_eq_pointer(Entry, &Entries[0]);
    ok_eq_uint(Depth(&Head), 0);
    ok_irql(DISPATCH_LEVEL);
    KeLowerIrql(OldIrql);
}
#endif

static
VOID
NTAPI
CheckPriority(
    _In_opt_ PVOID Unused)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KPRIORITY Initial, First, Second, Restore;
    KIRQL OldIrql, Returned;

    UNREFERENCED_PARAMETER(Unused);
    Initial = KeQueryPriorityThread(Thread);
    OldIrql = KeRaiseIrqlToDpcLevel();
    First = KeSetPriorityThread(Thread, 17);
    Second = KeSetPriorityThread(Thread, 18);
    Restore = KeSetPriorityThread(Thread, Initial);
    Returned = KeGetCurrentIrql();
    KeLowerIrql(OldIrql);
    ok_eq_long(First, Initial);
    ok_eq_long(Second, 17);
    ok_eq_long(Restore, 18);
    ok_eq_uint(Returned, DISPATCH_LEVEL);
}

START_TEST(KeDriverExports)
{
    PKTHREAD Thread;
    KIRQL OldIrql;

    CheckProcess();
    OldIrql = KeRaiseIrqlToDpcLevel();
    ok_eq_uint(ObGetFilterVersion(), OB_FLT_REGISTRATION_VERSION);
    ok_eq_pointer(ObGetObjectType(PsGetCurrentProcess()), *PsProcessType);
    ok_eq_pointer(ObGetObjectType(PsGetCurrentThread()), *PsThreadType);
    ok_eq_pointer(ObGetObjectType(KmtDriverObject), IoDriverObjectType);
    ok_eq_pointer(ObGetObjectType(KmtDriverObject->DeviceObject), IoDeviceObjectType);
    ok_irql(DISPATCH_LEVEL);
    KeLowerIrql(OldIrql);
#ifdef _WIN64
    CheckImage();
#endif
#ifndef _M_IX86
    CheckDepth();
#endif
    CheckRemoveDpc();
    Thread = KmtStartThread(CheckPriority, NULL);
    if (Thread)
        KmtFinishThread(Thread, NULL);
    ok_irql(PASSIVE_LEVEL);
}
