/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the process and thread creation routines of a driver are told
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include "PsProcessNotify.h"

#define PSNOTIFY_SLOTS 64

typedef struct _PROCESS_SLOT
{
    volatile LONG Ready;
    BOOLEAN Create;
    PSNOTIFY_PROCESS Data;
} PROCESS_SLOT, *PPROCESS_SLOT;

typedef enum _THREAD_ROUTINE_KIND
{
    PlainRoutine,
    NonSystemRoutine,
    SubsystemsRoutine
} THREAD_ROUTINE_KIND;

typedef struct _THREAD_SLOT
{
    volatile LONG Ready;
    THREAD_ROUTINE_KIND Kind;
    ULONG ThreadId;
    ULONG CurrentProcessId;
    ULONG CurrentThreadId;
} THREAD_SLOT, *PTHREAD_SLOT;

static KMT_MESSAGE_HANDLER TestMessageHandler;
static PROCESS_SLOT ProcessSlots[PSNOTIFY_SLOTS];
static THREAD_SLOT ThreadSlots[PSNOTIFY_SLOTS];
static volatile LONG ProcessSlotCount;
static volatile LONG ThreadSlotCount;
static volatile LONG RefusalStatus;
static volatile HANDLE RefusedCreator;

static
VOID
CopyText(
    _Out_writes_(PSNOTIFY_TEXT) PWCHAR Target,
    _In_opt_ PCUNICODE_STRING Source)
{
    ULONG Length;

    if (Source == NULL || Source->Buffer == NULL)
        return;
    Length = min(Source->Length, (PSNOTIFY_TEXT - 1) * sizeof(WCHAR));
    RtlCopyMemory(Target, Source->Buffer, Length);
}

static
VOID
NTAPI
ProcessRoutine(
    _Inout_ PEPROCESS Process,
    _In_ HANDLE ProcessId,
    _Inout_opt_ PPS_CREATE_NOTIFY_INFO CreateInfo)
{
    LONG Slot = InterlockedIncrement(&ProcessSlotCount) - 1;
    PPSNOTIFY_PROCESS Data;
    LONG Refusal;

    UNREFERENCED_PARAMETER(Process);

    if (CreateInfo != NULL && PsGetCurrentProcessId() == RefusedCreator)
    {
        Refusal = InterlockedExchange(&RefusalStatus, STATUS_SUCCESS);
        if (!NT_SUCCESS(Refusal))
            CreateInfo->CreationStatus = Refusal;
    }

    if (Slot >= PSNOTIFY_SLOTS)
        return;

    Data = &ProcessSlots[Slot].Data;
    Data->ProcessId = HandleToUlong(ProcessId);
    if (CreateInfo != NULL)
    {
        ProcessSlots[Slot].Create = TRUE;
        Data->ParentProcessId = HandleToUlong(CreateInfo->ParentProcessId);
        Data->CreatingProcessId = HandleToUlong(CreateInfo->CreatingThreadId.UniqueProcess);
        Data->CreatingThreadId = HandleToUlong(CreateInfo->CreatingThreadId.UniqueThread);
        Data->CurrentProcessId = HandleToUlong(PsGetCurrentProcessId());
        Data->CurrentThreadId = HandleToUlong(PsGetCurrentThreadId());
        Data->Irql = KeGetCurrentIrql();
        Data->NormalApcsDisabled = KeAreApcsDisabled();
        Data->HasFileObject = (CreateInfo->FileObject != NULL);
        Data->FileOpenNameAvailable = CreateInfo->FileOpenNameAvailable;
        Data->CreationStatus = CreateInfo->CreationStatus;
        CopyText(Data->ImageFileName, CreateInfo->ImageFileName);
        CopyText(Data->CommandLine, CreateInfo->CommandLine);
    }
    InterlockedExchange(&ProcessSlots[Slot].Ready, 1);
}

static
VOID
RecordThread(
    _In_ HANDLE ThreadId,
    _In_ THREAD_ROUTINE_KIND Kind)
{
    LONG Slot = InterlockedIncrement(&ThreadSlotCount) - 1;

    if (Slot >= PSNOTIFY_SLOTS)
        return;

    ThreadSlots[Slot].Kind = Kind;
    ThreadSlots[Slot].ThreadId = HandleToUlong(ThreadId);
    ThreadSlots[Slot].CurrentProcessId = HandleToUlong(PsGetCurrentProcessId());
    ThreadSlots[Slot].CurrentThreadId = HandleToUlong(PsGetCurrentThreadId());
    InterlockedExchange(&ThreadSlots[Slot].Ready, 1);
}

static
VOID
NTAPI
ThreadRoutine(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ProcessId);
    if (Create)
        RecordThread(ThreadId, PlainRoutine);
}

static
VOID
NTAPI
NonSystemThreadRoutine(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ProcessId);
    if (Create)
        RecordThread(ThreadId, NonSystemRoutine);
}

static
VOID
NTAPI
SubsystemsThreadRoutine(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ProcessId);
    if (Create)
        RecordThread(ThreadId, SubsystemsRoutine);
}

static
VOID
NTAPI
SystemThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);
    PAGED_CODE();

    *DeviceName = L"PsProcessNotify";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);

    Status = PsSetCreateProcessNotifyRoutineEx(ProcessRoutine, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = PsSetCreateThreadNotifyRoutine(ThreadRoutine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = PsSetCreateThreadNotifyRoutineEx(PsCreateThreadNotifyNonSystem, (PVOID)NonSystemThreadRoutine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = PsSetCreateThreadNotifyRoutineEx(PsCreateThreadNotifySubsystems, (PVOID)SubsystemsThreadRoutine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    PAGED_CODE();

    PsRemoveCreateThreadNotifyRoutine(SubsystemsThreadRoutine);
    PsRemoveCreateThreadNotifyRoutine(NonSystemThreadRoutine);
    PsRemoveCreateThreadNotifyRoutine(ThreadRoutine);
    PsSetCreateProcessNotifyRoutineEx(ProcessRoutine, TRUE);
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    switch (ControlCode)
    {
        case IOCTL_PSNOTIFY_PROCESS:
        {
            PPSNOTIFY_PROCESS Result = Buffer;
            ULONG Creations = 0, Exits = 0, ProcessId, i;

            if (Buffer == NULL || InLength < sizeof(ULONG) || *OutLength < sizeof(*Result))
                return STATUS_BUFFER_TOO_SMALL;

            ProcessId = Result->ProcessId;
            RtlZeroMemory(Result, sizeof(*Result));
            for (i = 0; i < PSNOTIFY_SLOTS; i++)
            {
                if (InterlockedCompareExchange(&ProcessSlots[i].Ready, 0, 0) == 0)
                    continue;

                /* A refused process has no identifier the caller could know */
                if (ProcessId == 0 ? NT_SUCCESS(ProcessSlots[i].Data.CreationStatus)
                                   : ProcessSlots[i].Data.ProcessId != ProcessId)
                    continue;

                if (!ProcessSlots[i].Create)
                {
                    Exits++;
                    continue;
                }
                *Result = ProcessSlots[i].Data;
                Creations++;
            }
            Result->Creations = Creations;
            Result->Exits = Exits;
            *OutLength = sizeof(*Result);
            return STATUS_SUCCESS;
        }

        case IOCTL_PSNOTIFY_THREAD:
        {
            PPSNOTIFY_THREAD Result = Buffer;
            ULONG ThreadId, i;

            if (Buffer == NULL || InLength < sizeof(ULONG) || *OutLength < sizeof(*Result))
                return STATUS_BUFFER_TOO_SMALL;

            ThreadId = Result->ThreadId;
            RtlZeroMemory(Result, sizeof(*Result));
            Result->ThreadId = ThreadId;
            for (i = 0; i < PSNOTIFY_SLOTS; i++)
            {
                if (InterlockedCompareExchange(&ThreadSlots[i].Ready, 0, 0) == 0 ||
                    ThreadSlots[i].ThreadId != ThreadId)
                {
                    continue;
                }

                if (ThreadSlots[i].Kind == NonSystemRoutine)
                {
                    Result->NonSystemCreations++;
                    Result->NonSystemCurrentProcessId = ThreadSlots[i].CurrentProcessId;
                    Result->NonSystemCurrentThreadId = ThreadSlots[i].CurrentThreadId;
                }
                else if (ThreadSlots[i].Kind == SubsystemsRoutine)
                {
                    Result->SubsystemsCreations++;
                    Result->SubsystemsCurrentProcessId = ThreadSlots[i].CurrentProcessId;
                    Result->SubsystemsCurrentThreadId = ThreadSlots[i].CurrentThreadId;
                }
                else
                {
                    Result->Creations++;
                    Result->CurrentProcessId = ThreadSlots[i].CurrentProcessId;
                    Result->CurrentThreadId = ThreadSlots[i].CurrentThreadId;
                }
            }
            *OutLength = sizeof(*Result);
            return STATUS_SUCCESS;
        }

        case IOCTL_PSNOTIFY_REFUSE:
            if (Buffer == NULL || InLength < sizeof(LONG))
                return STATUS_BUFFER_TOO_SMALL;
            RefusedCreator = PsGetCurrentProcessId();
            InterlockedExchange(&RefusalStatus, *(PLONG)Buffer);
            *OutLength = 0;
            return STATUS_SUCCESS;

        case IOCTL_PSNOTIFY_SYSTEM_THREAD:
        {
            CLIENT_ID ClientId;
            PETHREAD Thread;
            HANDLE Handle;
            NTSTATUS Status;

            if (Buffer == NULL || *OutLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;

            Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, &ClientId, SystemThread, NULL);
            if (!NT_SUCCESS(Status))
                return Status;
            Status = ObReferenceObjectByHandle(Handle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID*)&Thread, NULL);
            ZwClose(Handle);
            if (!NT_SUCCESS(Status))
                return Status;
            KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
            ObDereferenceObject(Thread);
            *(PULONG)Buffer = HandleToUlong(ClientId.UniqueThread);
            *OutLength = sizeof(ULONG);
            return STATUS_SUCCESS;
        }

        default:
            return STATUS_NOT_SUPPORTED;
    }
}
