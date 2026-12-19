/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Test for NtQuerySystemInformation
 * COPYRIGHT:   Copyright 2019 Thomas Faber (thomas.faber@reactos.org)
 */

#include "precomp.h"

static
BOOLEAN
IsTerminatedProcessName(
    _In_ PCUNICODE_STRING Name)
{
    ULONG Minimum = Name->Length + sizeof(WCHAR);

    if (Name->Buffer == NULL)
        return FALSE;
    if ((Name->MaximumLength < Minimum) || (Name->MaximumLength > ALIGN_UP_BY(Minimum, 8)))
        return FALSE;
    return (Name->Buffer[Name->Length / sizeof(WCHAR)] == UNICODE_NULL);
}

static
BOOLEAN
IsNameInRecord(
    _In_ const UCHAR *Record,
    _In_ PCUNICODE_STRING ImageName,
    _In_ ULONG RecordLength)
{
    ULONG_PTR Start = (ULONG_PTR)Record;
    ULONG_PTR Name = (ULONG_PTR)ImageName->Buffer;

    if (Name % sizeof(WCHAR) || ImageName->Length % sizeof(WCHAR) ||
        ImageName->MaximumLength % sizeof(WCHAR))
        return FALSE;
    if ((Name < Start + sizeof(SYSTEM_PROCESS_INFORMATION)) || (Name - Start > RecordLength))
        return FALSE;
    RecordLength -= (ULONG)(Name - Start);
    return ImageName->MaximumLength <= RecordLength &&
           ImageName->Length + sizeof(WCHAR) <= RecordLength;
}

static
VOID
TestProcessImageName(VOID)
{
    PUNICODE_STRING ImagePath = &NtCurrentPeb()->ProcessParameters->ImagePathName;
    SYSTEM_PROCESS_INFORMATION Info, Current = { 0 };
    PUCHAR Buffer;
    UNICODE_STRING BaseName;
    const ULONG Size = 0x100000;
    ULONG Length = 0;
    USHORT Index;
    NTSTATUS Status;

    Index = ImagePath->Length / sizeof(WCHAR);
    while (Index != 0 && ImagePath->Buffer[Index - 1] != L'\\')
        Index--;
    BaseName.Buffer = &ImagePath->Buffer[Index];
    BaseName.Length = BaseName.MaximumLength = ImagePath->Length - Index * sizeof(WCHAR);

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!Buffer)
    {
        skip("Could not allocate process information\n");
        return;
    }
    RtlFillMemory(Buffer, Size, 0xCC);
    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Length <= Size, "Returned length %lu for a %lu-byte buffer\n", Length, Size);
    if (NT_SUCCESS(Status))
    {
        BOOLEAN CurrentFound = FALSE, CurrentNamed = FALSE;
        ULONG Offset = 0, Record, Named = 0, Unterminated = 0, Malformed = 0;

        Length = min(Length, Size);
        for (;;)
        {
            if (Length - Offset < sizeof(Info))
            {
                Malformed++;
                trace("Record at offset %lu ends past the %lu returned bytes\n", Offset, Length);
                break;
            }
            /* Records are pointer aligned, which can be less than the structure's alignment */
            RtlCopyMemory(&Info, Buffer + Offset, sizeof(Info));
            Record = (Info.NextEntryOffset != 0) ? Info.NextEntryOffset : Length - Offset;
            if (Info.NextEntryOffset &&
                (Record < sizeof(Info) || Record % sizeof(PVOID) ||
                 Record > Length - Offset - sizeof(Info)))
            {
                Malformed++;
                trace("Record at offset %lu has next entry offset %lu in %lu returned bytes\n",
                      Offset, Info.NextEntryOffset, Length);
                break;
            }
            if (Info.ImageName.Buffer || Info.ImageName.Length || Info.ImageName.MaximumLength)
            {
                Named++;
                if (!IsNameInRecord(Buffer + Offset, &Info.ImageName, Record))
                {
                    Malformed++;
                    trace("pid %p: name at %p with length %u lies outside its %lu-byte record\n",
                          Info.UniqueProcessId, Info.ImageName.Buffer, Info.ImageName.Length, Record);
                }
                else
                {
                    if (Info.UniqueProcessId == NtCurrentTeb()->ClientId.UniqueProcess)
                        CurrentNamed = TRUE;
                    if (!IsTerminatedProcessName(&Info.ImageName))
                    {
                        Unterminated++;
                        trace("pid %p %.*ls: length %u, maximum %u\n",
                              Info.UniqueProcessId,
                              Info.ImageName.Length / (int)sizeof(WCHAR), Info.ImageName.Buffer,
                              Info.ImageName.Length, Info.ImageName.MaximumLength);
                    }
                }
            }
            if (Info.UniqueProcessId == NtCurrentTeb()->ClientId.UniqueProcess)
            {
                CurrentFound = TRUE;
                Current = Info;
            }
            if (Info.NextEntryOffset == 0)
                break;
            Offset += Info.NextEntryOffset;
        }
        ok(Malformed == 0, "%lu process records are malformed\n", Malformed);
        ok(Named != 0, "No process has a name\n");
        ok(Unterminated == 0, "%lu of %lu process names are not terminated inside their maximum length\n",
           Unterminated, Named);

        ok(CurrentFound, "Current process not listed\n");
        ok(CurrentNamed, "Current process has no name inside its record\n");
        if (CurrentNamed)
        {
            ok(RtlEqualUnicodeString(&Current.ImageName, &BaseName, TRUE),
               "Image name %.*ls, expected %.*ls\n",
               Current.ImageName.Length / (int)sizeof(WCHAR), Current.ImageName.Buffer,
               BaseName.Length / (int)sizeof(WCHAR), BaseName.Buffer);
            ok(IsTerminatedProcessName(&Current.ImageName),
               "Image name length %u, maximum length %u\n",
               Current.ImageName.Length, Current.ImageName.MaximumLength);
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

static
VOID
TestHandleCount(VOID)
{
    SYSTEM_HANDLE_INFORMATION Handles;
    PSYSTEM_HANDLE_INFORMATION Buffer;
    ULONG Length = 0;
    ULONG Count;
    NTSTATUS Status;

    RtlFillMemory(&Handles, sizeof(Handles), 0xCC);
    Status = NtQuerySystemInformation(SystemHandleInformation, &Handles, sizeof(Handles), NULL);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok(Handles.NumberOfHandles != 0xCCCCCCCC, "Handle count not written on a short buffer\n");
    Count = Handles.NumberOfHandles;

    RtlFillMemory(&Handles, sizeof(Handles), 0xCC);
    Status = NtQuerySystemInformation(SystemHandleInformation, &Handles, sizeof(Handles), &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok(Handles.NumberOfHandles != 0xCCCCCCCC, "Handle count not written on a short buffer\n");
    ok(Length > sizeof(Handles), "Handle information length %lu\n", Length);
    trace("Handle count %lu, length %lu\n", Handles.NumberOfHandles, Length);

    Length += 0x10000;
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!Buffer)
    {
        skip("Could not allocate handle information\n");
        return;
    }
    Status = NtQuerySystemInformation(SystemHandleInformation, Buffer, Length, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(Buffer->NumberOfHandles > 1, "Handle count %lu\n", Buffer->NumberOfHandles);
        ok(Length == FIELD_OFFSET(SYSTEM_HANDLE_INFORMATION, Handles) + Buffer->NumberOfHandles * sizeof(Buffer->Handles[0]),
           "Length %lu for %lu handles\n", Length, Buffer->NumberOfHandles);
        ok(Count <= Buffer->NumberOfHandles + 64 && Count + 64 >= Buffer->NumberOfHandles,
           "Short-buffer count %lu, full count %lu\n", Count, Buffer->NumberOfHandles);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

static VOID
TestShortModuleBuffer(VOID)
{
    struct
    {
        RTL_PROCESS_MODULES Modules;
        RTL_PROCESS_MODULE_INFORMATION Second;
        UCHAR Guard[16];
    } Short;
    PRTL_PROCESS_MODULES Full;
    ULONG Length = 0, FullLength = 0, Index;
    NTSTATUS Status;

    RtlFillMemory(&Short, sizeof(Short), 0xCC);
    Status = NtQuerySystemInformation(SystemModuleInformation, &Short, FIELD_OFFSET(RTL_PROCESS_MODULES, Modules), &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok(Short.Modules.NumberOfModules != 0xCCCCCCCC, "Module count not written on a header-only buffer\n");
    ok(Short.Modules.Modules[0].ImageSize == 0xCCCCCCCC, "A module was written past a header-only buffer\n");

    RtlFillMemory(&Short, sizeof(Short), 0xCC);
    Status = NtQuerySystemInformation(SystemModuleInformation, &Short, FIELD_OFFSET(RTL_PROCESS_MODULES, Modules) +
                                      2 * sizeof(RTL_PROCESS_MODULE_INFORMATION), &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok(Short.Modules.NumberOfModules != 0xCCCCCCCC && Short.Modules.NumberOfModules > 2,
       "Module count %lu on a two-module buffer\n", Short.Modules.NumberOfModules);
    ok(Short.Modules.Modules[0].ImageSize != 0xCCCCCCCC && (UCHAR)Short.Modules.Modules[0].FullPathName[0] != 0xCC,
       "First module not written on a two-module buffer\n");
    ok(Short.Second.ImageSize != 0xCCCCCCCC && (UCHAR)Short.Second.FullPathName[0] != 0xCC,
       "Second module not written on a two-module buffer\n");
    for (Index = 0; Index < sizeof(Short.Guard); Index++)
    {
        if (Short.Guard[Index] != 0xCC)
            break;
    }
    ok(Index == sizeof(Short.Guard), "Guard byte %lu written past a two-module buffer\n", Index);
    ok(Length == FIELD_OFFSET(RTL_PROCESS_MODULES, Modules) +
                 Short.Modules.NumberOfModules * sizeof(RTL_PROCESS_MODULE_INFORMATION),
       "Length %lu for %lu modules\n", Length, Short.Modules.NumberOfModules);
    trace("Short module buffer: count %lu, length %lu, first %s, second %s\n", Short.Modules.NumberOfModules, Length,
          Short.Modules.Modules[0].FullPathName, Short.Second.FullPathName);

    Full = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length + 4096);
    if (!Full)
    {
        skip("Could not allocate module information\n");
        return;
    }
    Status = NtQuerySystemInformation(SystemModuleInformation, Full, Length + 4096, &FullLength);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Full->NumberOfModules >= 2)
    {
        ok(strcmp((PCSTR)Full->Modules[0].FullPathName, (PCSTR)Short.Modules.Modules[0].FullPathName) == 0,
           "First module differs: %s\n", Full->Modules[0].FullPathName);
        ok(strcmp((PCSTR)Full->Modules[1].FullPathName, (PCSTR)Short.Second.FullPathName) == 0,
           "Second module differs: %s\n", Full->Modules[1].FullPathName);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Full);
}

static
VOID
TestBootIdentifier(VOID)
{
    SYSTEM_BOOT_ENVIRONMENT_INFORMATION Environment;
    static const GUID Zero;
    NTSTATUS Status;

    RtlZeroMemory(&Environment, sizeof(Environment));
    Status = NtQuerySystemInformation(SystemBootEnvironmentInformation, &Environment, sizeof(Environment), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    ok(!IsEqualGUID(&Environment.BootIdentifier, &Zero), "the boot entry identifier is missing\n");
}

static
VOID
TestBootGraphics(VOID)
{
    SYSTEM_BOOT_ENVIRONMENT_INFORMATION Environment;
    SYSTEM_BOOT_GRAPHICS_INFORMATION Graphics;
    UCHAR Large[sizeof(Graphics) + 8];
    ULONG Length;
    NTSTATUS Status;

    RtlZeroMemory(&Environment, sizeof(Environment));
    Status = NtQuerySystemInformation(SystemBootEnvironmentInformation, &Environment, sizeof(Environment), NULL);
    if (!NT_SUCCESS(Status) || Environment.FirmwareType != FirmwareTypeUefi)
    {
        skip("boot graphics information is measured on UEFI firmware only\n");
        return;
    }

    RtlFillMemory(&Graphics, sizeof(Graphics), 0xA5);
    Length = 0;
    Status = NtQuerySystemInformation(SystemBootGraphicsInformation, &Graphics, sizeof(Graphics), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok_long(Length, sizeof(Graphics));
    ok(Graphics.FrameBuffer.QuadPart == 0, "user mode was given the framebuffer address\n");
    ok(Graphics.Width != 0 && Graphics.Height != 0, "no boot framebuffer size\n");
    ok(Graphics.PixelStride >= Graphics.Width, "pixel stride %lu below the width %lu\n", Graphics.PixelStride, Graphics.Width);
    ok_long(Graphics.Flags, 0);

    RtlFillMemory(Large, sizeof(Large), 0xA5);
    Length = 0;
    Status = NtQuerySystemInformation(SystemBootGraphicsInformation, Large, sizeof(Large), &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok_long(Length, sizeof(Graphics));
    ok(Large[0] == 0xA5, "a refused query wrote the buffer\n");
}

static
void
TestCodeIntegrityAndEdid(void)
{
    SYSTEM_CODEINTEGRITY_INFORMATION Integrity;
    UCHAR Edid[SYSTEM_EDID_INFORMATION_SIZE + 16];
    ULONG Length;
    NTSTATUS Status;

    Integrity.Length = sizeof(Integrity);
    Integrity.CodeIntegrityOptions = 0xA5A5A5A5;
    Length = 0;
    Status = NtQuerySystemInformation(SystemCodeIntegrityInformation, &Integrity, sizeof(Integrity), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok_long(Length, sizeof(Integrity));
    ok(Integrity.CodeIntegrityOptions != 0xA5A5A5A5, "the code integrity options were not written\n");

    /* Windows 11 takes exactly one 128-byte EDID block and names that size when given another */
    RtlFillMemory(Edid, sizeof(Edid), 0xA5);
    Length = 0;
    Status = NtQuerySystemInformation(SystemEdidInformation, Edid, SYSTEM_EDID_INFORMATION_SIZE, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok_long(Length, SYSTEM_EDID_INFORMATION_SIZE);

    Length = 0;
    Status = NtQuerySystemInformation(SystemEdidInformation, NULL, 0, &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok_long(Length, SYSTEM_EDID_INFORMATION_SIZE);

    Length = 0;
    Status = NtQuerySystemInformation(SystemEdidInformation, Edid, sizeof(Edid), &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok_long(Length, SYSTEM_EDID_INFORMATION_SIZE);
}

static
BOOLEAN
QueryOwnProcessMemory(
    _Out_ PLONGLONG PrivateWorkingSet,
    _Out_ PSIZE_T WorkingSet,
    _Out_ PSIZE_T PrivateCommit)
{
    PSYSTEM_PROCESS_INFORMATION Info, Buffer;
    ULONG Length = 0x100000;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!Buffer)
        return FALSE;

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    for (Info = Buffer; NT_SUCCESS(Status);
         Info = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Info + Info->NextEntryOffset))
    {
        if (Info->UniqueProcessId == UlongToHandle(GetCurrentProcessId()))
        {
            *PrivateWorkingSet = Info->WorkingSetPrivateSize.QuadPart;
            *WorkingSet = Info->WorkingSetSize;
            *PrivateCommit = Info->PagefileUsage;
            Found = TRUE;
            break;
        }
        if (!Info->NextEntryOffset)
            break;
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Found;
}

static
VOID
TestPrivatePageCount(VOID)
{
    PSYSTEM_PROCESS_INFORMATION Info, Buffer;
    ULONG Length = 0x100000;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!Buffer)
    {
        skip("No memory for the process list\n");
        return;
    }

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    for (Info = Buffer; NT_SUCCESS(Status);
         Info = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Info + Info->NextEntryOffset))
    {
        if (Info->UniqueProcessId == UlongToHandle(GetCurrentProcessId()))
        {
            ok(Info->PagefileUsage != 0, "No private commit reported\n");
            ok(Info->PrivatePageCount == Info->PagefileUsage, "PrivatePageCount %I64u, PagefileUsage %I64u\n",
               (ULONGLONG)Info->PrivatePageCount, (ULONGLONG)Info->PagefileUsage);
            Found = TRUE;
            break;
        }
        if (!Info->NextEntryOffset)
            break;
    }
    ok(Found, "The current process is not in the process list\n");

    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

static
BOOLEAN
QueryIdleAndSystemKernelTime(
    _Out_ PLONGLONG IdleTime,
    _Out_ PLONGLONG SystemTime)
{
    PSYSTEM_PROCESS_INFORMATION Info, Buffer;
    ULONG Length = 0x100000;
    ULONG Found = 0;
    NTSTATUS Status;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!Buffer)
        return FALSE;

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        SYSTEM_INFO SystemInfo;

        GetSystemInfo(&SystemInfo);
        ok(Buffer->UniqueProcessId == NULL, "first process %p\n", Buffer->UniqueProcessId);
        ok(Buffer->ImageName.Length == 0, "first process name length %u\n", Buffer->ImageName.Length);
        ok(Buffer->ImageName.Buffer == NULL, "first process name buffer %p\n", Buffer->ImageName.Buffer);
        ok(Buffer->NumberOfThreads >= SystemInfo.dwNumberOfProcessors,
           "first process has %lu threads, %lu processors\n", Buffer->NumberOfThreads, SystemInfo.dwNumberOfProcessors);
    }
    for (Info = Buffer; NT_SUCCESS(Status);
         Info = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Info + Info->NextEntryOffset))
    {
        if (Info->UniqueProcessId == NULL)
        {
            *IdleTime = Info->KernelTime.QuadPart;
            Found |= 1;
        }
        else if (Info->UniqueProcessId == UlongToHandle(4))
        {
            *SystemTime = Info->KernelTime.QuadPart;
            Found |= 2;
        }
        if (!Info->NextEntryOffset)
            break;
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Found == 3;
}

static
LONGLONG
FileTimeToQuad(
    _In_ FILETIME Time)
{
    return ((LONGLONG)Time.dwHighDateTime << 32) | Time.dwLowDateTime;
}

static
VOID
TestIdleProcessTime(VOID)
{
    LONGLONG Idle0 = 0, Idle1 = 0, System0 = 0, System1 = 0;
    FILETIME IdleFt0, IdleFt1, KernelFt, UserFt;

    ok(GetSystemTimes(&IdleFt0, &KernelFt, &UserFt), "GetSystemTimes failed %lu\n", GetLastError());
    ok(QueryIdleAndSystemKernelTime(&Idle0, &System0), "Idle or System process missing\n");
    ok(QueryIdleAndSystemKernelTime(&Idle1, &System1), "Idle or System process missing\n");
    ok(GetSystemTimes(&IdleFt1, &KernelFt, &UserFt), "GetSystemTimes failed %lu\n", GetLastError());

    ok(Idle1 >= Idle0, "Idle process time went back from %I64d to %I64d\n", Idle0, Idle1);
    ok(System1 >= System0, "System process time went back from %I64d to %I64d\n", System0, System1);
    ok(FileTimeToQuad(IdleFt1) >= FileTimeToQuad(IdleFt0), "Processor idle time went back from %I64d to %I64d\n",
       FileTimeToQuad(IdleFt0), FileTimeToQuad(IdleFt1));
    /* TODO: that idle time is charged to the Idle process, not the System process, needs a non-timing check */
}

static
VOID
TestPrivateWorkingSet(VOID)
{
    const SIZE_T Size = 16 * 1024 * 1024;
    LONGLONG PrivateWorkingSet;
    SIZE_T WorkingSet, PrivateCommit, Offset;
    PUCHAR Block;

    Block = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Block)
    {
        skip("VirtualAlloc failed with %lu\n", GetLastError());
        return;
    }
    for (Offset = 0; Offset < Size; Offset += 4096)
        Block[Offset] = 1;

    ok(QueryOwnProcessMemory(&PrivateWorkingSet, &WorkingSet, &PrivateCommit), "Own process not listed\n");
    ok(PrivateWorkingSet >= (LONGLONG)Size, "Private working set %I64d below %I64u touched bytes\n",
       PrivateWorkingSet, (ULONGLONG)Size);
    ok(PrivateWorkingSet <= (LONGLONG)WorkingSet, "Private working set %I64d above working set %I64u\n",
       PrivateWorkingSet, (ULONGLONG)WorkingSet);
    ok(PrivateCommit >= Size, "Private commit %I64u below %I64u\n", (ULONGLONG)PrivateCommit, (ULONGLONG)Size);

    ok(SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1),
       "SetProcessWorkingSetSize failed with %lu\n", GetLastError());

    ok(QueryOwnProcessMemory(&PrivateWorkingSet, &WorkingSet, &PrivateCommit), "Own process not listed\n");
    ok(PrivateWorkingSet < (LONGLONG)Size / 4, "Private working set %I64d still counts trimmed pages\n",
       PrivateWorkingSet);
    ok(PrivateWorkingSet <= (LONGLONG)WorkingSet, "Private working set %I64d above working set %I64u\n",
       PrivateWorkingSet, (ULONGLONG)WorkingSet);
    ok(PrivateCommit >= Size, "Private commit %I64u dropped below %I64u after trimming\n", (ULONGLONG)PrivateCommit, (ULONGLONG)Size);

    VirtualFree(Block, 0, MEM_RELEASE);
}

static
VOID
TestCommitLimit(VOID)
{
    SYSTEM_PERFORMANCE_INFORMATION Performance;
    SYSTEM_BASIC_INFORMATION Basic;
    PSYSTEM_PAGEFILE_INFORMATION PageFile, Buffer;
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    ULONGLONG PageFilePages = 0;
    ULONG Length = 0x10000;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    if (!NT_SUCCESS(Status) || !Buffer)
    {
        skip("No basic information or buffer\n");
        return;
    }

    Status = NtQuerySystemInformation(SystemPageFileInformation, Buffer, Length, &Length);
    ok(Status == STATUS_SUCCESS, "SystemPageFileInformation: 0x%lx\n", Status);
    for (PageFile = Buffer; NT_SUCCESS(Status) && Length && PageFile->TotalSize;
         PageFile = (PSYSTEM_PAGEFILE_INFORMATION)((PUCHAR)PageFile + PageFile->NextEntryOffset))
    {
        trace("Paging file %.*ls: %lu pages, %lu in use\n", (int)(PageFile->PageFileName.Length / sizeof(WCHAR)), PageFile->PageFileName.Buffer, PageFile->TotalSize,
              PageFile->TotalInUse);
        ok(PageFile->TotalInUse <= PageFile->TotalSize, "%lu pages in use of %lu\n", PageFile->TotalInUse,
           PageFile->TotalSize);
        PageFilePages += PageFile->TotalSize;
        if (!PageFile->NextEntryOffset)
            break;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);

    Status = NtQuerySystemInformation(SystemPerformanceInformation, &Performance, sizeof(Performance), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    trace("Commit %lu of %lu pages, %lu physical, %I64u in paging files, paged pool %lu, nonpaged pool %lu\n",
          Performance.CommittedPages, Performance.CommitLimit, Basic.NumberOfPhysicalPages, PageFilePages,
          Performance.PagedPoolPages, Performance.NonPagedPoolPages);
    ok(Performance.CommitLimit > PageFilePages, "Commit limit %lu does not exceed %I64u paging file pages\n",
       Performance.CommitLimit, PageFilePages);
    ok(Performance.CommitLimit - PageFilePages <= Basic.NumberOfPhysicalPages,
       "Commit limit %lu exceeds %lu physical and %I64u paging file pages\n", Performance.CommitLimit,
       Basic.NumberOfPhysicalPages, PageFilePages);
    ok(Performance.CommitLimit - PageFilePages >= Basic.NumberOfPhysicalPages / 2,
       "Commit limit %lu leaves out the physical memory beside %I64u paging file pages\n",
       Performance.CommitLimit, PageFilePages);
    ok(Performance.CommittedPages <= Performance.CommitLimit, "Committed %lu above limit %lu\n",
       Performance.CommittedPages, Performance.CommitLimit);
    ok(Performance.PagedPoolPages != 0, "No paged pool reported\n");
    ok(Performance.NonPagedPoolPages != 0, "No nonpaged pool reported\n");

    ok(GlobalMemoryStatusEx(&Memory), "GlobalMemoryStatusEx failed with %lu\n", GetLastError());
    ok(Memory.ullTotalPageFile / Basic.PageSize >= (ULONGLONG)Performance.CommitLimit * 15 / 16 &&
       Memory.ullTotalPageFile / Basic.PageSize <= (ULONGLONG)Performance.CommitLimit * 17 / 16,
       "Total page file %I64u bytes, commit limit %lu pages\n", Memory.ullTotalPageFile, Performance.CommitLimit);
}

static
BOOLEAN
QueryPerformance(
    _Out_ PSYSTEM_PERFORMANCE_INFORMATION Performance)
{
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemPerformanceInformation, Performance, sizeof(*Performance), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status);
}

static
VOID
TestFaultCounters(VOID)
{
    const ULONG Pages = 64;
    SYSTEM_PERFORMANCE_INFORMATION Before, After;
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    volatile UCHAR *Block, *View, *Copy;
    HANDLE Section, File;
    ULONG Index, Sum = 0;
    DWORD Written;

    Block = VirtualAlloc(NULL, Pages * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Block)
    {
        skip("VirtualAlloc failed with %lu\n", GetLastError());
        return;
    }

    if (!QueryPerformance(&Before))
        return;
    for (Index = 0; Index < Pages; Index++)
        Block[Index * PAGE_SIZE] = 1;
    if (!QueryPerformance(&After))
        return;
    ok(After.PageFaultCount - Before.PageFaultCount >= Pages, "%lu page faults for %lu new pages\n",
       After.PageFaultCount - Before.PageFaultCount, Pages);
    ok(After.DemandZeroCount - Before.DemandZeroCount >= Pages, "%lu demand-zero faults for %lu new pages\n",
       After.DemandZeroCount - Before.DemandZeroCount, Pages);

    ok(SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1),
       "SetProcessWorkingSetSize failed with %lu\n", GetLastError());
    if (!QueryPerformance(&Before))
        return;
    for (Index = 0; Index < Pages; Index++)
        Sum += Block[Index * PAGE_SIZE];
    if (!QueryPerformance(&After))
        return;
    ok(Sum == Pages, "Trimmed pages read back %lu\n", Sum);
    ok(After.TransitionCount - Before.TransitionCount >= Pages, "%lu transition faults for %lu trimmed pages\n",
       After.TransitionCount - Before.TransitionCount, Pages);
    VirtualFree((PVOID)Block, 0, MEM_RELEASE);

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, Pages * PAGE_SIZE, NULL);
    ok(Section != NULL, "CreateFileMappingW failed with %lu\n", GetLastError());
    if (Section)
    {
        View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
        Copy = MapViewOfFile(Section, FILE_MAP_COPY, 0, 0, 0);
        ok(View != NULL && Copy != NULL, "MapViewOfFile failed with %lu\n", GetLastError());
        if (View && Copy)
        {
            for (Index = 0; Index < Pages; Index++)
                View[Index * PAGE_SIZE] = 2;
            for (Index = 0, Sum = 0; Index < Pages; Index++)
                Sum += Copy[Index * PAGE_SIZE];
            ok(Sum == 2 * Pages, "Copy view read back %lu\n", Sum);
            if (QueryPerformance(&Before))
            {
                for (Index = 0; Index < Pages; Index++)
                    Copy[Index * PAGE_SIZE] = 3;
                if (QueryPerformance(&After))
                    ok(After.CopyOnWriteCount - Before.CopyOnWriteCount >= Pages,
                       "%lu copy-on-write faults for %lu written pages\n",
                       After.CopyOnWriteCount - Before.CopyOnWriteCount, Pages);
            }
            ok(View[0] == 2, "Shared view changed to %u by a copy-on-write store\n", View[0]);
        }
        if (Copy)
            UnmapViewOfFile((PVOID)Copy);
        if (View)
            UnmapViewOfFile((PVOID)View);
        CloseHandle(Section);
    }

    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed with %lu\n", GetLastError());
    ok(GetTempFileNameW(Directory, L"flt", 0, Path) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    Block = VirtualAlloc(NULL, Pages * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Block && File != INVALID_HANDLE_VALUE)
    {
        for (Index = 0; Index < Pages; Index++)
            Block[Index * PAGE_SIZE] = 4;
        ok(WriteFile(File, (PVOID)Block, Pages * PAGE_SIZE, &Written, NULL) && Written == Pages * PAGE_SIZE,
           "Unbuffered write failed with %lu, %lu bytes\n", GetLastError(), Written);
        Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        ok(Section != NULL, "CreateFileMappingW failed with %lu\n", GetLastError());
        View = Section ? MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0) : NULL;
        ok(View != NULL, "MapViewOfFile failed with %lu\n", GetLastError());
        if (View && QueryPerformance(&Before))
        {
            for (Index = 0, Sum = 0; Index < Pages; Index++)
                Sum += View[Index * PAGE_SIZE];
            if (QueryPerformance(&After))
            {
                ok(Sum == 4 * Pages, "File view read back %lu\n", Sum);
                ok(After.PageReadCount - Before.PageReadCount >= Pages, "%lu pages read for %lu uncached file pages\n",
                   After.PageReadCount - Before.PageReadCount, Pages);
                ok(After.PageReadIoCount - Before.PageReadIoCount != 0, "No page read I/O for %lu uncached file pages\n",
                   Pages);
                ok(After.PageReadIoCount - Before.PageReadIoCount <= After.PageReadCount - Before.PageReadCount,
                   "%lu page read I/Os for %lu pages\n", After.PageReadIoCount - Before.PageReadIoCount,
                   After.PageReadCount - Before.PageReadCount);
            }
        }
        if (View)
            UnmapViewOfFile((PVOID)View);
        if (Section)
            CloseHandle(Section);
    }
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Block)
        VirtualFree((PVOID)Block, 0, MEM_RELEASE);
    /* TODO: the dirty and mapped page write counters need memory pressure, not a sequential check */
}

START_TEST(NtQuerySystemInformation)
{
    TestBootIdentifier();
    TestBootGraphics();
    TestCodeIntegrityAndEdid();
    NTSTATUS Status;
    ULONG Length = 0;
    PRTL_PROCESS_MODULES Modules;
    SYSTEM_BASIC_INFORMATION Basic;

    Status = NtQuerySystemInformation(0, NULL, 0, NULL);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    Status = NtQuerySystemInformation(0x80000000, NULL, 0, NULL);
    ok_hex(Status, STATUS_INVALID_INFO_CLASS);

    RtlZeroMemory(&Basic, sizeof(Basic));
    Status = NtQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(Basic.NumberOfPhysicalPages != 0, "No physical memory reported\n");
        ok(SharedUserData->NumberOfPhysicalPages == Basic.NumberOfPhysicalPages,
           "Shared physical pages %lu, system information %lu\n",
           SharedUserData->NumberOfPhysicalPages, Basic.NumberOfPhysicalPages);
        trace("Physical pages: shared %lu, queried %lu\n",
              SharedUserData->NumberOfPhysicalPages, Basic.NumberOfPhysicalPages);
    }

    TestProcessImageName();
    TestPrivatePageCount();
    TestPrivateWorkingSet();
    TestCommitLimit();
    TestIdleProcessTime();
    TestFaultCounters();
    TestHandleCount();
    TestShortModuleBuffer();

    /* Both loaded-image lists must be initialized even when no user images
     * have been registered with the kernel's module list. */
    Status = NtQuerySystemInformation(SystemModuleInformation, NULL, 0, &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok(Length >= sizeof(*Modules), "Module information length %lu\n", Length);
    Modules = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length + 4096);
    if (!Modules)
    {
        skip("Could not allocate module information\n");
        return;
    }
    Status = NtQuerySystemInformation(SystemModuleInformation, Modules, Length + 4096, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(Modules->NumberOfModules != 0, "No kernel modules reported\n");
    RtlFreeHeap(RtlGetProcessHeap(), 0, Modules);
}
