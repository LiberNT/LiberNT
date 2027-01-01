/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/concmd.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

#include <ndk/exfuncs.h>
#include <ntstrsafe.h>

#define POWER_COMMAND_DELAY (60 * 10000000LL)

typedef struct _TASK_LIST
{
    SYSTEM_BASIC_INFORMATION Basic;
    SYSTEM_TIMEOFDAY_INFORMATION Time;
    SYSTEM_FILECACHE_INFORMATION Cache;
    SYSTEM_PERFORMANCE_INFORMATION Performance;
    PSYSTEM_PAGEFILE_INFORMATION PageFiles;
    PSYSTEM_PROCESS_INFORMATION Processes;
} TASK_LIST, *PTASK_LIST;

static
VOID
ShowFailure(
    _In_ ULONG MessageIndex,
    _In_ NTSTATUS Status)
{
    PCWSTR Format = GetMessage(SAC_FAIL_PROMPT);
    WCHAR Text[64];

    SacPutSimpleMessage(MessageIndex);
    if (!Format)
        return;

    RtlStringCbPrintfW(Text, sizeof(Text), Format, Status);
    SacPutString(Text);
}

VOID
NTAPI
DoRebootCommand(
    _In_ BOOLEAN Reboot)
{
    LARGE_INTEGER Uptime, Delay;
    NTSTATUS Status;

    /* TODO: count the delay from the end of the boot, once a Phase1InitComplete callback reports it */
    KeQueryTickCount(&Uptime);
    Uptime.QuadPart *= KeQueryTimeIncrement();

    if (Uptime.QuadPart < POWER_COMMAND_DELAY)
    {
        ConMgrSimpleEventMessage(Reboot ? SAC_RESTART_PROMPT : SAC_SHUTDOWN_PROMPT, TRUE);

        Delay.QuadPart = Uptime.QuadPart - POWER_COMMAND_DELAY;
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }

    Status = NtShutdownSystem(Reboot ? ShutdownReboot : ShutdownPowerOff);
    ShowFailure(Reboot ? SAC_RESTART_FAIL_PROMPT : SAC_SHUTDOWN_FAIL_PROMPT, Status);
}

VOID
NTAPI
DoFullInfoCommand(VOID)
{
    GlobalDoThreads = !GlobalDoThreads;
    SacPutSimpleMessage(GlobalDoThreads ? SACDRV_7 : SACDRV_8);
}

VOID
NTAPI
DoPagingCommand(VOID)
{
    GlobalPagingNeeded = !GlobalPagingNeeded;
    SacPutSimpleMessage(GlobalPagingNeeded ? SACDRV_9 : SACDRV_10);
}

VOID
NTAPI
DoCrashCommand(VOID)
{
    KeBugCheckEx(MANUALLY_INITIATED_CRASH, 0, 0, 0, 0);
}

VOID
NTAPI
DoHelpCommand(VOID)
{
    static const UCHAR Messages[] =
    {
        SACDRV_112, SACDRV_119, SACDRV_12, SACDRV_13, SACDRV_14, SACDRV_15, SACDRV_16,
        SACDRV_31, SACDRV_18, SACDRV_19, SACDRV_32, SACDRV_20, SACDRV_21, SACDRV_22,
        SACDRV_23, SACDRV_24, SACDRV_25, SACDRV_27, SACDRV_28, SACDRV_29
    };
    ULONG i;

    /* TODO: with paging on, wait for a key after each full screen */
    for (i = 0; i < RTL_NUMBER_OF(Messages); i++)
        SacPutSimpleMessage(Messages[i]);
}

static
NTSTATUS
QueryList(
    _In_ SYSTEM_INFORMATION_CLASS Class,
    _Outptr_result_maybenull_ PVOID *List)
{
    ULONG Size = PAGE_SIZE, Needed = 0;
    NTSTATUS Status;
    PVOID Buffer;

    *List = NULL;

    while (TRUE)
    {
        Buffer = SacAllocatePool(Size, GLOBAL_BLOCK_TAG);
        if (!Buffer)
            return STATUS_NO_MEMORY;

        Status = ZwQuerySystemInformation(Class, Buffer, Size, &Needed);
        if (NT_SUCCESS(Status) && Needed)
        {
            *List = Buffer;
            return Status;
        }

        SacFreePool(Buffer);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            return Status;

        Size = max(Size, Needed) + PAGE_SIZE;
    }
}

static
VOID
FreeTaskList(
    _In_ PTASK_LIST List)
{
    if (List->Processes)
        SacFreePool(List->Processes);

    if (List->PageFiles)
        SacFreePool(List->PageFiles);

    SacFreePool(List);
}

static
NTSTATUS
QueryTaskList(
    _Out_ PTASK_LIST List)
{
    NTSTATUS Status;

    RtlZeroMemory(List, sizeof(*List));

    Status = ZwQuerySystemInformation(SystemTimeOfDayInformation, &List->Time, sizeof(List->Time), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQuerySystemInformation(SystemBasicInformation, &List->Basic, sizeof(List->Basic), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQuerySystemInformation(SystemFileCacheInformation, &List->Cache, sizeof(List->Cache), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQuerySystemInformation(SystemPerformanceInformation, &List->Performance, sizeof(List->Performance), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The list is shown without the page files when they cannot be read */
    Status = QueryList(SystemPageFileInformation, (PVOID *)&List->PageFiles);
    if (Status == STATUS_NO_MEMORY)
        return Status;

    return QueryList(SystemProcessInformation, (PVOID *)&List->Processes);
}

VOID
NTAPI
DoTlistCommand(VOID)
{
    NTSTATUS Status = STATUS_NO_MEMORY;
    PTASK_LIST List;

    List = SacAllocatePool(sizeof(*List), GLOBAL_BLOCK_TAG);
    if (List)
    {
        Status = QueryTaskList(List);
        /* TODO: show memory, page files and processes, and with GlobalDoThreads the threads too */
        FreeTaskList(List);
    }

    if (Status == STATUS_NO_MEMORY)
        SacPutSimpleMessage(SAC_OUT_OF_MEMORY_PROMPT);
    else if (!NT_SUCCESS(Status))
        ShowFailure(SACDRV_68, Status);
}

VOID
NTAPI
DoSetTimeCommand(
    _In_ PCHAR InputTime)
{
    /* TODO: show the time, or set it when one is given */
}

VOID
NTAPI
DoKillCommand(
    _In_ PCHAR KillString)
{
    /* TODO: end the process with the given id */
}

VOID
NTAPI
DoLowerPriorityCommand(
    _In_ PCHAR PrioString)
{
    /* TODO: give the process the lowest priority */
}

VOID
NTAPI
DoRaisePriorityCommand(
    _In_ PCHAR PrioString)
{
    /* TODO: raise the priority of the process by one */
}

VOID
NTAPI
DoLimitMemoryCommand(
    _In_ PCHAR LimitString)
{
    /* TODO: limit the memory of the process */
}

VOID
NTAPI
DoMachineInformationCommand(VOID)
{
    /* TODO: show the description of the machine */
}

VOID
NTAPI
DoChannelCommand(
    _In_ PCHAR ChannelString)
{
    /* TODO: list, show and close channels */
}

VOID
NTAPI
DoCmdCommand(
    _In_ PCHAR InputString)
{
    /* TODO: ask the command console service for a new channel */
}

VOID
NTAPI
DoLockCommand(VOID)
{
    /* TODO: lock the command console channels */
}

VOID
NTAPI
DoSetIpAddressCommand(
    _In_ PCHAR IpString)
{
    /* TODO: list the addresses of the network interfaces, or set one */
}
