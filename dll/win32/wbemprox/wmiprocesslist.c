/*
 * PROJECT:     LiberNT WMI provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measurements of the running processes for Win32_Process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "wbemcli.h"

#include "wbemprox_private.h"

#define WMI_TICKS_PER_MINUTE (60 * 10000000LL)

WCHAR *
WmiFormatTime(LONGLONG Time)
{
    FILETIME Universal, Local;
    ULARGE_INTEGER LocalTime;
    SYSTEMTIME Fields, LocalFields;
    LONG Offset;
    WCHAR *Text;

    Universal.dwLowDateTime = (DWORD)Time;
    Universal.dwHighDateTime = (DWORD)(Time >> 32);
    if (!FileTimeToSystemTime(&Universal, &Fields) ||
        !SystemTimeToTzSpecificLocalTime(NULL, &Fields, &LocalFields) ||
        !SystemTimeToFileTime(&LocalFields, &Local))
    {
        return NULL;
    }
    LocalTime.LowPart = Local.dwLowDateTime;
    LocalTime.HighPart = Local.dwHighDateTime;
    Offset = (LONG)(((LONGLONG)LocalTime.QuadPart - (Time - Time % 10000)) / WMI_TICKS_PER_MINUTE);
    assert(Offset > -1000);
    assert(Offset < 1000);
    if (!(Text = malloc(26 * sizeof(WCHAR))))
        return NULL;
    swprintf(Text, 26, L"%04u%02u%02u%02u%02u%02u.%06u%+04d", LocalFields.wYear, LocalFields.wMonth,
             LocalFields.wDay, LocalFields.wHour, LocalFields.wMinute, LocalFields.wSecond,
             (UINT)(Time % 10000000 / 10), (int)Offset);
    assert(wcslen(Text) == 25);
    return Text;
}

static const SYSTEM_PROCESS_INFORMATION *
WmiFirstProcess(void)
{
    ULONG Size = 0x10000, Needed;
    NTSTATUS Status;
    void *Buffer;

    for (;;)
    {
        if (!(Buffer = malloc(Size)))
            return NULL;
        Needed = 0;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, &Needed);
        if (!Status)
            return Buffer;
        free(Buffer);
        if (Status != STATUS_INFO_LENGTH_MISMATCH || Size > MAXLONG / 2)
            return NULL;
        Size = max(Size * 2, Needed);
    }
}

static void
WmiWorkingSetLimits(DWORD Id, WMI_PROCESS *Process)
{
    SIZE_T Minimum, Maximum;
    HANDLE Handle;

    Process->MinimumWorkingSetSize = WBEMPROX_NULL_UINT32;
    Process->MaximumWorkingSetSize = WBEMPROX_NULL_UINT32;
    if (!(Handle = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, Id)))
        return;
    if (GetProcessWorkingSetSize(Handle, &Minimum, &Maximum))
    {
        assert(Minimum <= Maximum);
        Process->MinimumWorkingSetSize = (UINT32)(Minimum / 1024);
        Process->MaximumWorkingSetSize = (UINT32)(Maximum / 1024);
    }
    CloseHandle(Handle);
}

static BOOL
WmiFillProcess(const SYSTEM_PROCESS_INFORMATION *Source, WMI_PROCESS *Process)
{
    const VM_COUNTERS_EX *Memory = &Source->vmCounters;
    const IO_COUNTERS *Io = &Source->ioCounters;
    SIZE_T Length = Source->ProcessName.Length;

    Process->Id = HandleToULong(Source->UniqueProcessId);
    if (!Process->Id)
        Process->Name = wcsdup(L"System Idle Process");
    else if ((Process->Name = calloc(1, Length + sizeof(WCHAR))) && Length)
        memcpy(Process->Name, Source->ProcessName.Buffer, Length);
    if (!Process->Name)
        return FALSE;
    Process->ParentId = HandleToULong(Source->ParentProcessId);
    Process->CreationTime = Source->CreationTime.QuadPart;
    Process->KernelTime = Source->KernelTime.QuadPart;
    Process->UserTime = Source->UserTime.QuadPart;
    Process->Priority = Source->dwBasePriority;
    Process->Threads = Source->dwThreadCount;
    Process->Handles = Source->HandleCount;
    Process->SessionId = Source->SessionId;
    Process->PageFaults = Memory->PageFaultCount;
    Process->PageFileUsage = (UINT32)(Memory->PagefileUsage / 1024);
    Process->PeakPageFileUsage = (UINT32)(Memory->PeakPagefileUsage / 1024);
    Process->PeakWorkingSetSize = (UINT32)(Memory->PeakWorkingSetSize / 1024);
    Process->WorkingSetSize = Memory->WorkingSetSize;
    Process->VirtualSize = Memory->VirtualSize;
    Process->PeakVirtualSize = Memory->PeakVirtualSize;
    Process->PrivatePageCount = Memory->PrivateUsage;
    Process->QuotaPagedPoolUsage = (UINT32)((Memory->QuotaPagedPoolUsage + 1023) / 1024);
    Process->QuotaPeakPagedPoolUsage = (UINT32)((Memory->QuotaPeakPagedPoolUsage + 1023) / 1024);
    Process->QuotaNonPagedPoolUsage = (UINT32)((Memory->QuotaNonPagedPoolUsage + 1023) / 1024);
    Process->QuotaPeakNonPagedPoolUsage = (UINT32)((Memory->QuotaPeakNonPagedPoolUsage + 1023) / 1024);
    Process->ReadOperationCount = Io->ReadOperationCount;
    Process->WriteOperationCount = Io->WriteOperationCount;
    Process->OtherOperationCount = Io->OtherOperationCount;
    Process->ReadTransferCount = Io->ReadTransferCount;
    Process->WriteTransferCount = Io->WriteTransferCount;
    Process->OtherTransferCount = Io->OtherTransferCount;
    WmiWorkingSetLimits(Process->Id, Process);
    return TRUE;
}

void
WmiFreeProcesses(WMI_PROCESS *Processes, ULONG Count)
{
    ULONG Index;

    assert(Processes || !Count);
    for (Index = 0; Index < Count; Index++)
        free(Processes[Index].Name);
    free(Processes);
}

WMI_PROCESS *
WmiListProcesses(ULONG *Count)
{
    const SYSTEM_PROCESS_INFORMATION *First = WmiFirstProcess(), *Entry = First;
    WMI_PROCESS *Processes;
    ULONG Total = 1;

    *Count = 0;
    if (!First)
        return NULL;
    while (Entry->NextEntryOffset)
    {
        Entry = (const SYSTEM_PROCESS_INFORMATION *)((const BYTE *)Entry + Entry->NextEntryOffset);
        Total++;
    }
    Processes = calloc(Total, sizeof(*Processes));
    for (Entry = First; Processes && *Count < Total; (*Count)++)
    {
        if (!WmiFillProcess(Entry, &Processes[*Count]))
        {
            WmiFreeProcesses(Processes, *Count);
            Processes = NULL;
            *Count = 0;
            break;
        }
        Entry = (const SYSTEM_PROCESS_INFORMATION *)((const BYTE *)Entry + Entry->NextEntryOffset);
    }
    free((void *)First);
    return Processes;
}
