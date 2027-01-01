/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The kernel and lxcore routines that lxcore's mm.c calls, on the memory manager of world.c
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include "world.h"

#define HOST_HANDLES 256

typedef enum _HOST_OBJECT_KIND { HostFileObject = 1, HostSectionObject } HOST_OBJECT_KIND;

typedef struct _HOST_SECTION
{
    PVOID Segment;
    ULONG Protect;
    ULONG64 Size;
    struct _HOST_OBJECT *File;
} HOST_SECTION, *PHOST_SECTION;

/* The kernel sees Body, as it does behind an object header */
typedef struct _HOST_OBJECT
{
    LONG References;
    HOST_OBJECT_KIND Kind;
    PVOID World;
    PVOID Segment;
    PUCHAR Data;
    ULONG64 Size;
    SECTION_OBJECT_POINTERS Pointers;
    union
    {
        FILE_OBJECT File;
        HOST_SECTION Section;
    } Body;
} HOST_OBJECT, *PHOST_OBJECT;

typedef struct _LX_TEST_PROC
{
    LX_PROCESS Lx;
    LX_THREAD Thread;
    PVOID Space;
    ULONG64 Capabilities;
} LX_TEST_PROC;

PVOID MmHighestUserAddress = (PVOID)(ULONG_PTR)(LX_WORLD_USER_LIMIT - 1);
static struct _OBJECT_TYPE *FileType = (struct _OBJECT_TYPE *)&FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
LIST_ENTRY LxProcessList = { &LxProcessList, &LxProcessList };
FAST_MUTEX LxProcessListLock;

static PHOST_OBJECT Handles[HOST_HANDLES];
static PVOID CurrentSpace;
static PLX_THREAD CurrentThread;
static ULONG64 Queries, CommittedScan;
static SIZE_T WorkingSetMinimum = 50 * PAGE_SIZE;
static ULONG QuotaRaises, Logged;

static HANDLE HandleInsert(PHOST_OBJECT Object)
{
    for (ULONG Index = 0; Index < HOST_HANDLES; Index++)
    {
        if (!Handles[Index])
        {
            Handles[Index] = Object;
            return (HANDLE)(ULONG_PTR)((Index + 1) * 4);
        }
    }
    HostFail("out of handles");
}

static PHOST_OBJECT HandleObject(HANDLE Handle, ULONG Kind)
{
    ULONG_PTR Index = (ULONG_PTR)Handle / 4;
    PHOST_OBJECT Object = (Index && Index <= HOST_HANDLES) ? Handles[Index - 1] : NULL;

    return (Object && (!Kind || Object->Kind == Kind)) ? Object : NULL;
}

static HANDLE FileInsert(PHOST_OBJECT File, ULONG64 Size)
{
    RtlZeroMemory(File, sizeof(*File));
    File->References = 1;
    File->Kind = HostFileObject;
    File->World = LxWorldFileCreate(Size, &File->Data);
    File->Size = Size;
    File->Body.File.SectionObjectPointer = &File->Pointers;
    return HandleInsert(File);
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Body)
{
    return InterlockedIncrement(&CONTAINING_RECORD(Body, HOST_OBJECT, Body)->References);
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Body)
{
    PHOST_OBJECT Object = CONTAINING_RECORD(Body, HOST_OBJECT, Body);
    LONG References = InterlockedDecrement(&Object->References);

    HOST_CHECK(References >= 0);
    if (References)
        return References;
    if (Object->Kind == HostSectionObject)
    {
        LxWorldSegmentDereference(Object->Body.Section.Segment);
        if (Object->Body.Section.File)
            ObfDereferenceObject(&Object->Body.Section.File->Body);
        free(Object);
    }
    else if (Object->Segment)
    {
        LxWorldSegmentDereference(Object->Segment);
        Object->Segment = NULL;
    }
    return 0;
}

NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Body, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access,
                                     POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    HOST_CHECK(Attributes == OBJ_KERNEL_HANDLE && Mode == KernelMode);
    ObfReferenceObject(Body);
    *Handle = HandleInsert(CONTAINING_RECORD(Body, HOST_OBJECT, Body));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Body, POBJECT_HANDLE_INFORMATION Information)
{
    PHOST_OBJECT Object = HandleObject(Handle, 0);

    if (!Object)
        return STATUS_INVALID_HANDLE;
    if (Type == FileType && Object->Kind != HostFileObject)
        return STATUS_OBJECT_TYPE_MISMATCH;
    *Body = &Object->Body;
    ObfReferenceObject(*Body);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    PHOST_OBJECT Object = HandleObject(Handle, 0);

    if (!Object)
        return STATUS_INVALID_HANDLE;
    Handles[(ULONG_PTR)Handle / 4 - 1] = NULL;
    ObfDereferenceObject(&Object->Body);
    return STATUS_SUCCESS;
}

/* A process object is the LX_TEST_PROC itself */
VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE State)
{
    State->Process = CurrentSpace;
    CurrentSpace = ((LX_TEST_PROC *)Process)->Space;
    LxWorldAttach(CurrentSpace);
}

VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE State)
{
    CurrentSpace = State->Process;
    LxWorldAttach(CurrentSpace);
}

NTSTATUS NTAPI PsLookupProcessByProcessId(HANDLE ProcessId, PEPROCESS *Process) { return STATUS_INVALID_PARAMETER; }
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address) { return (PHYSICAL_ADDRESS){.QuadPart = 0}; }

static NTSTATUS Allocate(PVOID *Base, PSIZE_T Size, ULONG Type, ULONG Protect, PVOID Lowest, PVOID Highest)
{
    uint64_t Start = (ULONG_PTR)*Base, Length = *Size;
    NTSTATUS Status = LxWorldAllocate(CurrentSpace, &Start, &Length, Type, Protect, (ULONG_PTR)Lowest, (ULONG_PTR)Highest);

    *Base = (PVOID)(ULONG_PTR)Start;
    *Size = Length;
    return Status;
}

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type,
                                       ULONG Protect)
{
    HOST_CHECK(Process == NtCurrentProcess() && !ZeroBits);
    return Allocate(Base, Size, Type, Protect, NULL, MmHighestUserAddress);
}

NTSTATUS NTAPI ZwAllocateVirtualMemoryEx(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Type, ULONG Protect,
                                         PMEM_EXTENDED_PARAMETER Parameters, ULONG Count)
{
    PMEM_ADDRESS_REQUIREMENTS Range = Count ? Parameters->Pointer : NULL;

    if (Count > 1 || (Count && (Parameters->Type != MemExtendedParameterAddressRequirements || !Range)))
        return STATUS_INVALID_PARAMETER;
    return Allocate(Base, Size, Type, Protect, Range ? Range->LowestStartingAddress : NULL,
                    (Range && Range->HighestEndingAddress) ? Range->HighestEndingAddress : MmHighestUserAddress);
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Type)
{
    uint64_t Start = (ULONG_PTR)*Base, Length = *Size;
    NTSTATUS Status = LxWorldFree(CurrentSpace, &Start, &Length, Type);

    *Base = (PVOID)(ULONG_PTR)Start;
    *Size = Length;
    return Status;
}

NTSTATUS NTAPI ZwProtectVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Protect, PULONG OldProtect)
{
    uint64_t Start = (ULONG_PTR)*Base, Length = *Size;
    uint32_t Old = 0;
    NTSTATUS Status = LxWorldProtect(CurrentSpace, &Start, &Length, Protect, &Old);

    *Base = (PVOID)(ULONG_PTR)Start;
    *Size = Length;
    if (OldProtect && Old)
        *OldProtect = Old;
    return Status;
}

NTSTATUS NTAPI ZwQueryVirtualMemory(HANDLE Process, PVOID Address, MEMORY_INFORMATION_CLASS Class, PVOID Buffer,
                                    SIZE_T Length, PSIZE_T ReturnLength)
{
    PMEMORY_BASIC_INFORMATION Basic = Buffer;
    LX_WS_EX_ENTRY *Entries = Buffer;
    LX_WORLD_REGION Region;
    NTSTATUS Status;

    Queries++;
    if (Class == MemoryWorkingSetExList)
    {
        for (SIZE_T Index = 0; Index < Length / sizeof(*Entries); Index++)
            Entries[Index].Attributes = LxWorldValid(CurrentSpace, (ULONG_PTR)Entries[Index].VirtualAddress);
        return STATUS_SUCCESS;
    }
    if (Class != MemoryBasicInformation || Length < sizeof(*Basic))
        return STATUS_INVALID_PARAMETER;
    Status = LxWorldQuery(CurrentSpace, (ULONG_PTR)Address, &Region);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Region.State == MEM_COMMIT)
        CommittedScan += Region.Size / PAGE_SIZE;
    RtlZeroMemory(Basic, sizeof(*Basic));
    Basic->BaseAddress = (PVOID)(ULONG_PTR)Region.Base;
    Basic->RegionSize = Region.Size;
    Basic->AllocationBase = (PVOID)(ULONG_PTR)Region.AllocationBase;
    Basic->AllocationProtect = Region.AllocationProtect;
    Basic->State = Region.State;
    Basic->Protect = Region.Protect;
    Basic->Type = Region.Type;
    if (ReturnLength)
        *ReturnLength = sizeof(*Basic);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFlushInstructionCache(HANDLE Process, PVOID Address, ULONG Length) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwFlushVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, PIO_STATUS_BLOCK Iosb)
{
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwLockVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG MapType)
{
    return LxWorldLock(CurrentSpace, (ULONG_PTR)PAGE_ALIGN(*Base), ROUND_TO_PAGES((ULONG_PTR)*Base + *Size),
                       WorkingSetMinimum / PAGE_SIZE);
}

NTSTATUS NTAPI ZwUnlockVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG MapType)
{
    return LxWorldUnlock(CurrentSpace, (ULONG_PTR)PAGE_ALIGN(*Base), ROUND_TO_PAGES((ULONG_PTR)*Base + *Size))
               ? STATUS_SUCCESS : STATUS_NOT_LOCKED;
}

NTSTATUS NTAPI ZwQueryInformationProcess(HANDLE Process, PROCESSINFOCLASS Class, PVOID Buffer, ULONG Length,
                                         PULONG ReturnLength)
{
    PQUOTA_LIMITS Quota = Buffer;

    if (Class != ProcessQuotaLimits || Length < sizeof(*Quota))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Quota, sizeof(*Quota));
    Quota->MinimumWorkingSetSize = WorkingSetMinimum;
    Quota->MaximumWorkingSetSize = max(WorkingSetMinimum, 345 * PAGE_SIZE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationProcess(HANDLE Process, PROCESSINFOCLASS Class, PVOID Buffer, ULONG Length)
{
    PQUOTA_LIMITS Quota = Buffer;

    if (Class != ProcessQuotaLimits || Length < sizeof(*Quota) ||
        Quota->MinimumWorkingSetSize > Quota->MaximumWorkingSetSize)
        return STATUS_INVALID_PARAMETER;
    WorkingSetMinimum = Quota->MinimumWorkingSetSize;
    QuotaRaises++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PLARGE_INTEGER Maximum,
                               ULONG Protect, ULONG Allocation, HANDLE FileHandle)
{
    PHOST_OBJECT File = NULL, Object;
    NTSTATUS Status = STATUS_SUCCESS;

    if (FileHandle)
    {
        File = HandleObject(FileHandle, HostFileObject);
        if (!File)
            return STATUS_INVALID_HANDLE;
        if (!File->Size)
            return STATUS_MAPPED_FILE_SIZE_ZERO;
    }
    else if (!Maximum || Maximum->QuadPart <= 0)
    {
        return STATUS_INVALID_PARAMETER_4;
    }
    Object = calloc(1, sizeof(*Object));
    Object->References = 1;
    Object->Kind = HostSectionObject;
    Object->Body.Section.Protect = Protect;
    Object->Body.Section.Size = File ? File->Size : (ULONG64)Maximum->QuadPart;
    if (!File)
        Status = LxWorldSegmentCreate(NULL, ROUND_TO_PAGES(Maximum->QuadPart), &Object->Body.Section.Segment);
    else if (!File->Segment)
        Status = LxWorldSegmentCreate(File->World, File->Size, &File->Segment);
    if (!NT_SUCCESS(Status))
    {
        free(Object);
        return Status;
    }
    if (File)
    {
        LxWorldSegmentReference(File->Segment);
        ObfReferenceObject(&File->Body);
        Object->Body.Section.Segment = File->Segment;
        Object->Body.Section.File = File;
    }
    *Handle = HandleInsert(Object);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwMapViewOfSection(HANDLE Handle, HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, SIZE_T Commit,
                                  PLARGE_INTEGER Offset, PSIZE_T ViewSize, SECTION_INHERIT Inherit, ULONG Type,
                                  ULONG Protect)
{
    PHOST_OBJECT Object = HandleObject(Handle, HostSectionObject);
    uint64_t First = Offset ? (ULONG64)Offset->QuadPart : 0, Size = *ViewSize, Limit, Delta = First & (PAGE_SIZE - 1);
    uint64_t Start = (ULONG_PTR)PAGE_ALIGN(*Base);
    NTSTATUS Status;

    if (!Object)
        return STATUS_INVALID_HANDLE;
    if (Inherit != ViewShare && Inherit != ViewUnmap)
        return STATUS_INVALID_PARAMETER;
    Limit = Object->Body.Section.Size;
    if (First >= Limit || Size > MAXULONGLONG - First || (!(Type & MEM_RESERVE) && Size > Limit - First))
        return STATUS_INVALID_VIEW_SIZE;
    First -= Delta;
    Size = Size ? Size + Delta : Limit - First;
    Status = LxWorldMap(CurrentSpace, Object->Body.Section.Segment, &Start, First, &Size, Type, Protect,
                        Object->Body.Section.Protect, Inherit == ViewShare);
    if (!NT_SUCCESS(Status))
        return Status;
    *Base = (PVOID)(ULONG_PTR)Start;
    *ViewSize = Size;
    if (Offset)
        Offset->QuadPart = First;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE Process, PVOID Base) { return LxWorldUnmap(CurrentSpace, (ULONG_PTR)Base); }

NTSTATUS NTAPI ZwQuerySection(HANDLE Handle, SECTION_INFORMATION_CLASS Class, PVOID Buffer, SIZE_T Length,
                              PSIZE_T ReturnLength)
{
    PHOST_OBJECT Object = HandleObject(Handle, HostSectionObject);
    PSECTION_BASIC_INFORMATION Basic = Buffer;

    if (!Object)
        return STATUS_INVALID_HANDLE;
    if (Class != SectionBasicInformation || Length < sizeof(*Basic))
        return STATUS_INVALID_PARAMETER;
    Basic->BaseAddress = NULL;
    Basic->Attributes = SEC_COMMIT;
    Basic->Size.QuadPart = Object->Body.Section.Size;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    PHOST_OBJECT File = HandleObject(Handle, HostFileObject);
    PFILE_STANDARD_INFORMATION Standard = Buffer;

    if (!File)
        return STATUS_INVALID_HANDLE;
    if (Class != FileStandardInformation || Length < sizeof(*Standard))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Standard, sizeof(*Standard));
    Standard->EndOfFile.QuadPart = File->Size;
    Standard->AllocationSize.QuadPart = ROUND_TO_PAGES(File->Size);
    Standard->NumberOfLinks = 1;
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = sizeof(*Standard);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS NTAPI ZwWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb,
                           PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    PHOST_OBJECT File = HandleObject(Handle, HostFileObject);

    if (!File)
        return STATUS_INVALID_HANDLE;
    if ((ULONG64)Offset->QuadPart < File->Size)
        memcpy(File->Data + Offset->QuadPart, Buffer, min(Length, File->Size - Offset->QuadPart));
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = Length;
    return STATUS_SUCCESS;
}

ULONG DbgPrint(PCSTR Format, ...)
{
    va_list Arguments;

    Logged++;
    va_start(Arguments, Format);
    vDbgPrintEx(0, 0, Format, Arguments);
    va_end(Arguments);
    return 0;
}

/* mm.c copies from and to user memory in guarded blocks: an address below the user limit is one of the test machine */
VOID UserCopy(PVOID Destination, const VOID *Source, SIZE_T Length)
{
    BOOLEAN ToUser = (ULONG_PTR)Destination < LX_WORLD_USER_LIMIT, FromUser = (ULONG_PTR)Source < LX_WORLD_USER_LIMIT;
    PUCHAR Bounce;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!ToUser && !FromUser)
    {
        memcpy(Destination, Source, Length);
        return;
    }
    if (!Length)
        return;
    Bounce = malloc(Length);
    if (FromUser)
        Status = LxWorldRead((ULONG_PTR)Source, Bounce, Length);
    else
        memcpy(Bounce, Source, Length);
    if (NT_SUCCESS(Status) && ToUser)
        Status = LxWorldWrite((ULONG_PTR)Destination, Bounce, Length);
    else if (NT_SUCCESS(Status))
        memcpy(Destination, Bounce, Length);
    free(Bounce);
    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);
}

VOID UserZero(PVOID Destination, SIZE_T Length)
{
    PVOID Zero;

    if ((ULONG_PTR)Destination >= LX_WORLD_USER_LIMIT)
    {
        memset(Destination, 0, Length);
        return;
    }
    Zero = calloc(1, Length);
    _SEH2_TRY
    {
        UserCopy(Destination, Zero, Length);
    }
    _SEH2_FINALLY
    {
        free(Zero);
    }
    _SEH2_END;
}

PVOID LxAlloc(SIZE_T Size) { return calloc(1, Size); }
VOID LxFree(PVOID Buffer) { free(Buffer); }
PVOID LxAllocPaged(SIZE_T Size) { return calloc(1, Size); }
VOID LxFreePaged(PVOID Buffer) { free(Buffer); }

LONG LxStatusToErrno(NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_NO_MEMORY:
        case STATUS_COMMITMENT_LIMIT:
        case STATUS_CONFLICTING_ADDRESSES:
            return LX_ENOMEM;
        case STATUS_ACCESS_VIOLATION:
            return LX_EFAULT;
        case STATUS_INVALID_PAGE_PROTECTION:
        case STATUS_SECTION_PROTECTION:
            return LX_EACCES;
        default:
            return LX_EINVAL;
    }
}

LONG64 LxCopyToUser(ULONG64 Destination, const VOID *Source, SIZE_T Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    while (Length && !NT_SUCCESS(Status = LxWorldWrite(Destination, Source, Length)))
    {
        if (!LxMmFaultIn(Destination, Length, TRUE))
            break;
    }
    return NT_SUCCESS(Status) ? 0 : -LX_EFAULT;
}

LONG64 LxCopyFromUser(PVOID Destination, ULONG64 Source, SIZE_T Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    while (Length && !NT_SUCCESS(Status = LxWorldRead(Source, Destination, Length)))
    {
        if (!LxMmFaultIn(Source, Length, FALSE))
            break;
    }
    return NT_SUCCESS(Status) ? 0 : -LX_EFAULT;
}

LONG64 LxZeroUser(ULONG64 Destination, SIZE_T Length)
{
    PVOID Zero = calloc(1, Length);
    LONG64 Result = LxCopyToUser(Destination, Zero, Length);

    free(Zero);
    return Result;
}

PLX_THREAD LxCurrentThread(VOID) { return CurrentThread; }
VOID LxProcessReference(PLX_PROCESS Process) { }
VOID LxProcessDereference(PLX_PROCESS Process) { }
BOOLEAN LxCapable(PLX_PROCESS Process, ULONG Capability)
{
    return (CONTAINING_RECORD(Process, LX_TEST_PROC, Lx)->Capabilities >> Capability) & 1;
}
LONG LxNtCheckExecute(PLX_FILE File) { return 0; }
VOID LxFileReference(PLX_FILE File) { InterlockedIncrement(&File->RefCount); }
VOID LxFileDereference(PLX_FILE File) { InterlockedDecrement(&File->RefCount); }
PLX_FILE LxFdGet(PLX_PROCESS Process, LONG Fd) { return NULL; }

LONG64 LxFileReadKernel(PLX_FILE File, PVOID Buffer, ULONG Length, ULONG64 Offset)
{
    PHOST_OBJECT Host = HandleObject(File->Handle, HostFileObject);

    if (!Host)
        return -LX_EBADF;
    if (Offset >= Host->Size)
        return 0;
    Length = (ULONG)min(Length, Host->Size - Offset);
    memcpy(Buffer, Host->Data + Offset, Length);
    return Length;
}

NTSTATUS LxFillRandom(PUCHAR Buffer, ULONG Length)
{
    memset(Buffer, 0, Length);
    return STATUS_SUCCESS;
}

VOID LxArchMmapRndBits(PULONG Minimum, PULONG Maximum)
{
    *Minimum = 18;
    *Maximum = 30;
}

ULONG64 LxArchStackRndMask(VOID) { return 0x3FFFF; }

/* No file of these tests is on tmpfs, hugetlbfs, a DRM device or System V shared memory */
PLX_TMPFS_INODE LxTmpfsFileInode(PLX_FILE File) { return NULL; }
VOID LxTmpfsFileAccessed(PLX_FILE File) { }
VOID LxTmpfsFileModified(PLX_FILE File) { }
BOOLEAN LxDrmIsFile(PLX_FILE File) { return FALSE; }
ULONG64 LxHugePageSize(VOID) { return 0; }
