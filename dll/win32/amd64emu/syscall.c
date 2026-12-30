/*
 * PROJECT:     LiberNT AMD64 emulation host
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Carry guest system services to the native system service table
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "amd64emu.h"
#include "signature.h"

#define SVC_WRAP_(Name, Count) SVC_(Name, Count)

enum
{
#define SVC_(Name, Count) EmuNt##Name,
#include <sysfuncs.h>
#undef SVC_
    EmuNtServiceCount
};

static const UCHAR EmuNtArguments[] =
{
#define SVC_(Name, Count) Count,
#include <sysfuncs.h>
#undef SVC_
};

static const UCHAR EmuWin32kArguments[] =
{
#define W32KSVC(Name, Count, Where, Failure, Error) Count,
#include <w32ksvc.h>
#undef W32KSVC
};

#define SVC_(Name, Count) C_ASSERT(Count <= EMU_MAX_SERVICE_ARGUMENTS);
#include <sysfuncs.h>
#undef SVC_

#define W32KSVC(Name, Count, Where, Failure, Error) C_ASSERT(Count <= EMU_MAX_SERVICE_ARGUMENTS);
#include <w32ksvc.h>
#undef W32KSVC

C_ASSERT(RTL_NUMBER_OF(EmuNtArguments) == EmuNtServiceCount);

static
BOOLEAN
EmuIsCurrentProcess(
    _In_ HANDLE ProcessHandle)
{
    PROCESS_BASIC_INFORMATION Information;

    if (ProcessHandle == NtCurrentProcess()) return TRUE;
    if (!NT_SUCCESS(NtQueryInformationProcess(ProcessHandle,
                                              ProcessBasicInformation,
                                              &Information,
                                              sizeof(Information),
                                              NULL)))
    {
        return FALSE;
    }

    return Information.UniqueProcessId == (ULONG_PTR)NtCurrentTeb()->ClientId.UniqueProcess;
}

static
BOOLEAN
EmuIsForeignImage(
    _In_ PVOID Base)
{
    MEMORY_BASIC_INFORMATION Information;
    PIMAGE_NT_HEADERS Headers;

    if (!NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(),
                                         Base,
                                         MemoryBasicInformation,
                                         &Information,
                                         sizeof(Information),
                                         NULL)) ||
        Information.Type != MEM_IMAGE ||
        Information.AllocationBase != Base)
    {
        return FALSE;
    }

    Headers = RtlImageNtHeader(Base);
    return Headers && Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64;
}

static
VOID
EmuQueryView(
    _In_ PVOID Address,
    _Out_ PVOID *Base,
    _Out_ PSIZE_T Size)
{
    MEMORY_BASIC_INFORMATION Information;
    PVOID AllocationBase;
    PUCHAR Current;

    *Base = NULL;
    *Size = 0;
    if (!NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(),
                                         Address,
                                         MemoryBasicInformation,
                                         &Information,
                                         sizeof(Information),
                                         NULL)) ||
        Information.State == MEM_FREE)
    {
        return;
    }

    AllocationBase = Information.AllocationBase;
    Current = AllocationBase;
    while (NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(),
                                           Current,
                                           MemoryBasicInformation,
                                           &Information,
                                           sizeof(Information),
                                           NULL)) &&
           Information.State != MEM_FREE &&
           Information.AllocationBase == AllocationBase)
    {
        Current += Information.RegionSize;
    }

    *Base = AllocationBase;
    *Size = Current - (PUCHAR)AllocationBase;
}

static
VOID
EmuReportProcessor(
    _In_ ULONG Class,
    _In_ PVOID Buffer,
    _In_ ULONG Length)
{
    PSYSTEM_PROCESSOR_INFORMATION Information = Buffer;

    if ((Class == SystemBasicInformation || Class == SystemEmulationBasicInformation) &&
        Length >= sizeof(SYSTEM_BASIC_INFORMATION))
    {
        PSYSTEM_BASIC_INFORMATION Basic = Buffer;
        if (Basic->PageSize > 4096)
        {
            Basic->NumberOfPhysicalPages *= (Basic->PageSize / 4096);
            Basic->PageSize = 4096;
        }
        return;
    }

    if ((Class != SystemProcessorInformation && Class != SystemEmulationProcessorInformation) ||
        Length < sizeof(*Information))
    {
        return;
    }

    UpdateProcessorInformation(Information);
}

VOID
NTAPI
UpdateProcessorInformation(
    _Inout_ PVOID ProcessorInformation)
{
    PSYSTEM_PROCESSOR_INFORMATION Information = ProcessorInformation;

    Information->ProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
    EmuCoreGetProcessor(&Information->ProcessorLevel, &Information->ProcessorRevision);
}

VOID
NTAPI
NotifyMemoryFree(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG FreeType,
    _In_ BOOLEAN After,
    _In_ NTSTATUS Status)
{
    if (After && NT_SUCCESS(Status))
    {
        EmuCoreForgetCode(Address, Size);
        EmuCoreInvalidate(Address, Size);
    }
}

VOID
NTAPI
NotifyMemoryProtect(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG NewProtect,
    _In_ BOOLEAN After,
    _In_ NTSTATUS Status)
{
    EmuCoreForgetCode(Address, Size);
    if (After && NT_SUCCESS(Status))
    {
        EmuCoreProtectCode(Address, Size, NewProtect);
        EmuCoreInvalidate(Address, Size);
    }
}

VOID
NTAPI
NotifyUnmapViewOfSection(
    _In_ PVOID Address,
    _In_ BOOLEAN After,
    _In_ NTSTATUS Status)
{
    PVOID Base;
    SIZE_T Size;

    if (After) return;
    EmuQueryView(Address, &Base, &Size);
    EmuCoreForgetCode(Base, Size);
    EmuCoreInvalidate(Base, Size);
}

VOID
NTAPI
ProcessTerm(
    _In_opt_ HANDLE ProcessHandle,
    _In_ BOOLEAN After,
    _In_ NTSTATUS Status)
{
    if (ProcessHandle) return;
    if (After)
        EmuCoreEndTermination(NT_SUCCESS(Status));
    else
        EmuCoreBeginTermination();
}

VOID
NTAPI
BTCpu64FlushInstructionCache(
    _In_opt_ const VOID *Address,
    _In_ SIZE_T Size)
{
    if (!Address)
        EmuCoreInvalidate(NULL, EMU_ADDRESS_SPACE_SIZE);
    else
        EmuCoreInvalidate((PVOID)Address, Size);
}

static
NTSTATUS
EmuNtService(
    _In_ PEMU_THREAD Thread,
    _In_ ULONG Service,
    _Inout_ PULONG_PTR Arguments,
    _Out_ PBOOLEAN Resumed)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    WCHAR NameBuffer[MAX_PATH + 16];
    PVOID Base = NULL;
    SIZE_T Size = 0;
    PVOID ApcRecord = NULL;
    ULONG OriginalProtect = 0;
#ifdef _M_ALPHA
    ULONG64 CommitOrigBase = 0;
    SIZE_T CommitOrigSize = 0;
    ULONG64 DecommitOrigBase = 0;
    SIZE_T DecommitOrigSize = 0;
#endif
    NTSTATUS Status;

    switch (Service)
    {
        case EmuNtContinue:
        case EmuNtContinueEx:
            if (EmuIsApcReturn(Thread, (const AMD64_CONTEXT *)Arguments[0]))
                return EmuApcReturn(Thread, (const AMD64_CONTEXT *)Arguments[0]);
            Status = EmuContinue(Thread, (const AMD64_CONTEXT *)Arguments[0]);
            *Resumed = NT_SUCCESS(Status);
            return Status;

        case EmuNtRaiseException:
            Status = EmuRaiseException(Thread,
                                       (const EXCEPTION_RECORD *)Arguments[0],
                                       (const AMD64_CONTEXT *)Arguments[1],
                                       (BOOLEAN)Arguments[2]);
            *Resumed = NT_SUCCESS(Status);
            return Status;

        case EmuNtCreateThread:
            return EmuCreateThread(Service, Arguments);

        case EmuNtTerminateThread:
            if (!Arguments[0] || (HANDLE)Arguments[0] == NtCurrentThread())
                EmuExitThread(Thread, (NTSTATUS)Arguments[1]);
            break;

        case EmuNtGetContextThread:
            return EmuGetContextThread((HANDLE)Arguments[0], (AMD64_CONTEXT *)Arguments[1]);

        case EmuNtSetContextThread:
            return EmuSetContextThread(Thread, (HANDLE)Arguments[0], (const AMD64_CONTEXT *)Arguments[1], Resumed);

        case EmuNtSuspendThread:
            return EmuSuspendThread((HANDLE)Arguments[0], (PULONG)Arguments[1]);

        case EmuNtQueueApcThread:
            return EmuQueueUserApc(Service, Arguments, 1);

        case EmuNtQueueApcThreadEx:
            return EmuQueueUserApc(Service, Arguments, 2);

        case EmuNtQueueApcThreadEx2:
            /* FIXME: special user APCs are delivered as ordinary user APCs */
            Arguments[2] &= ~EMU_QUEUE_USER_APC_FLAGS_SPECIAL_USER_APC;
            return EmuQueueUserApc(Service, Arguments, 3);

        case EmuNtCallbackReturn:
            return EmuCallbackReturn(Thread, (PVOID)Arguments[0], (ULONG)Arguments[1], (NTSTATUS)Arguments[2]);

        case EmuNtReadFile:
        case EmuNtWriteFile:
        case EmuNtReadFileScatter:
        case EmuNtWriteFileGather:
        case EmuNtDeviceIoControlFile:
        case EmuNtFsControlFile:
        case EmuNtLockFile:
        case EmuNtNotifyChangeDirectoryFile:
        case EmuNtNotifyChangeDirectoryFileEx:
        case EmuNtNotifyChangeKey:
            if (!EmuWrapCompletionApc(Arguments, 2, FALSE, &ApcRecord)) return STATUS_NO_MEMORY;
            break;

        case EmuNtSetTimer:
            /* FIXME: the records of timer APC routines are never freed */
            if (!EmuWrapCompletionApc(Arguments, 2, TRUE, &ApcRecord)) return STATUS_NO_MEMORY;
            break;

        case EmuNtNotifyChangeMultipleKeys:
            if (!EmuWrapCompletionApc(Arguments, 4, FALSE, &ApcRecord)) return STATUS_NO_MEMORY;
            break;

        case EmuNtOpenDirectoryObject:
            if (EmuIsKnownDllDirectory((POBJECT_ATTRIBUTES)Arguments[2])) return STATUS_OBJECT_NAME_NOT_FOUND;
            break;

        case EmuNtCreateFile:
        case EmuNtOpenFile:
            if (EmuRedirectObject((POBJECT_ATTRIBUTES)Arguments[2],
                                  &ObjectAttributes,
                                  &Name,
                                  NameBuffer,
                                  sizeof(NameBuffer)))
            {
                Arguments[2] = (ULONG_PTR)&ObjectAttributes;
            }
            break;

        case EmuNtQueryAttributesFile:
        case EmuNtQueryFullAttributesFile:
            if (EmuRedirectObject((POBJECT_ATTRIBUTES)Arguments[0],
                                  &ObjectAttributes,
                                  &Name,
                                  NameBuffer,
                                  sizeof(NameBuffer)))
            {
                Arguments[0] = (ULONG_PTR)&ObjectAttributes;
            }
            break;

        case EmuNtUnmapViewOfSection:
        case EmuNtUnmapViewOfSectionEx:
            if (EmuIsCurrentProcess((HANDLE)Arguments[0])) EmuQueryView((PVOID)Arguments[1], &Base, &Size);
            break;

        case EmuNtAllocateVirtualMemory:
#ifdef _M_ALPHA
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]) &&
                (Arguments[4] & MEM_COMMIT) && !(Arguments[4] & MEM_RESERVE) &&
                Arguments[1] && Arguments[3])
            {
                ULONG64 ReqBase = (ULONG64)(ULONG_PTR)(*(PVOID *)Arguments[1]);
                SIZE_T ReqSize = *(PSIZE_T)Arguments[3];
                if (ReqBase != 0 && (ReqBase & 0x1FFFULL) != 0)
                {
                    CommitOrigBase = ReqBase;
                    CommitOrigSize = ReqSize;
                }
            }
#endif
            break;

        case EmuNtFreeVirtualMemory:
#ifdef _M_ALPHA
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]) &&
                (Arguments[3] & MEM_DECOMMIT) && !(Arguments[3] & MEM_RELEASE) &&
                Arguments[1] && Arguments[2])
            {
                ULONG64 ReqBase = (ULONG64)(ULONG_PTR)(*(PVOID *)Arguments[1]);
                ULONG64 ReqSize = (ULONG64)(*(PSIZE_T)Arguments[2]);
                ULONG64 Aligned4K = ReqBase & ~0xFFFULL;
                ULONG64 End4K = (ReqBase + ReqSize + 0xFFFULL) & ~0xFFFULL;
                SIZE_T Len4K = (SIZE_T)(End4K - Aligned4K);
                EmuCoreForgetCode((PVOID)(ULONG_PTR)Aligned4K, Len4K);
                EmuCoreInvalidate((PVOID)(ULONG_PTR)Aligned4K, Len4K);
                /* Preserve Windows zero-on-recommit semantics (required by jemalloc calloc)
                   without unmapping adjacent live 4 KB halves of an 8 KB Alpha page. */
                for (ULONG64 pg = Aligned4K; pg < End4K; pg += 0x1000ULL)
                {
                    _SEH2_TRY
                    {
                        ULONG64 *q = (ULONG64 *)(ULONG_PTR)pg;
                        for (ULONG i = 0; i < 512; ++i) q[i] = 0;
                    }
                    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                    {
                    }
                    _SEH2_END;
                }
                *(PVOID *)Arguments[1] = (PVOID)(ULONG_PTR)Aligned4K;
                *(PSIZE_T)Arguments[2] = Len4K;
                return STATUS_SUCCESS;
            }
#endif
            break;

        case EmuNtProtectVirtualMemory:
#ifdef _M_ALPHA
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]) &&
                ((Arguments[3] & 0xFF) == PAGE_NOACCESS) &&
                Arguments[1] && Arguments[2])
            {
                ULONG64 ReqBase = (ULONG64)(ULONG_PTR)(*(PVOID *)Arguments[1]);
                ULONG64 ReqSize = (ULONG64)(*(PSIZE_T)Arguments[2]);
                ULONG64 Start = (ReqBase + 0x1FFFULL) & ~0x1FFFULL;
                ULONG64 End = (ReqBase + ReqSize) & ~0x1FFFULL;
                if (End <= Start)
                {
                    if (Arguments[4]) *(PULONG)Arguments[4] = PAGE_READWRITE;
                    return STATUS_SUCCESS;
                }
                DecommitOrigBase = ReqBase;
                DecommitOrigSize = ReqSize;
                *(PVOID *)Arguments[1] = (PVOID)(ULONG_PTR)Start;
                *(PSIZE_T)Arguments[2] = (SIZE_T)(End - Start);
            }
#endif
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]))
                OriginalProtect = EmuCoreForgetCode(*(PVOID *)Arguments[1], *(PSIZE_T)Arguments[2]);
            break;

        case EmuNtTerminateProcess:
            if (!Arguments[0]) EmuCoreBeginTermination();
            break;
    }

    {
        static volatile LONG SyscallCount = 0;
        (void)InterlockedIncrement(&SyscallCount);
    }

    Status = (NTSTATUS)EmuInvokeSystemService(Service, Arguments);
    if (Service == EmuNtTerminateProcess && !Arguments[0]) EmuCoreEndTermination(NT_SUCCESS(Status));
    EmuCompleteApcWrap(ApcRecord, Status);
    if (!NT_SUCCESS(Status)) return Status;

    switch (Service)
    {
        case EmuNtUnmapViewOfSection:
        case EmuNtUnmapViewOfSectionEx:
            if (Size)
            {
                EmuCoreForgetCode(Base, Size);
                EmuCoreInvalidate(Base, Size);
            }
            break;

        case EmuNtAllocateVirtualMemory:
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]))
            {
                EmuCoreForgetCode(*(PVOID *)Arguments[1], *(PSIZE_T)Arguments[3]);
#ifdef _M_ALPHA
                if (CommitOrigBase != 0)
                {
                    ULONG64 Aligned4K = CommitOrigBase & ~0xFFFULL;
                    ULONG64 End4K = (CommitOrigBase + CommitOrigSize + 0xFFFULL) & ~0xFFFULL;
                    *(PVOID *)Arguments[1] = (PVOID)(ULONG_PTR)Aligned4K;
                    *(PSIZE_T)Arguments[3] = (SIZE_T)(End4K - Aligned4K);
                }
#endif
            }
            break;

        case EmuNtMapViewOfSection:
            if (EmuIsCurrentProcess((HANDLE)Arguments[1]) && EmuIsForeignImage(*(PVOID *)Arguments[2]))
                return STATUS_IMAGE_MACHINE_TYPE_MISMATCH;
            break;

        case EmuNtFreeVirtualMemory:
        case EmuNtProtectVirtualMemory:
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]))
            {
                EmuCoreForgetCode(*(PVOID *)Arguments[1], *(PSIZE_T)Arguments[2]);
                if (Service == EmuNtProtectVirtualMemory)
                    EmuCoreProtectCode(*(PVOID *)Arguments[1], *(PSIZE_T)Arguments[2], (ULONG)Arguments[3]);
                if (OriginalProtect != 0)
                    *(PULONG)Arguments[4] = OriginalProtect;
                EmuCoreInvalidate(*(PVOID *)Arguments[1], *(PSIZE_T)Arguments[2]);
#ifdef _M_ALPHA
                if (Service == EmuNtFreeVirtualMemory && DecommitOrigBase != 0)
                {
                    ULONG64 Aligned4K = DecommitOrigBase & ~0xFFFULL;
                    ULONG64 End4K = (DecommitOrigBase + DecommitOrigSize + 0xFFFULL) & ~0xFFFULL;
                    *(PVOID *)Arguments[1] = (PVOID)(ULONG_PTR)Aligned4K;
                    *(PSIZE_T)Arguments[2] = (SIZE_T)(End4K - Aligned4K);
                }
#endif
            }
            break;

        case EmuNtFlushInstructionCache:
        case EmuNtWriteVirtualMemory:
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]))
            {
                if (Service == EmuNtFlushInstructionCache && !Arguments[1])
                    EmuCoreInvalidate(NULL, EMU_ADDRESS_SPACE_SIZE);
                else
                    EmuCoreInvalidate((PVOID)Arguments[1], Service == EmuNtFlushInstructionCache ? Arguments[2] : Arguments[3]);
            }
            break;

        case EmuNtQueryVirtualMemory:
#ifdef _M_ALPHA
            if (EmuIsCurrentProcess((HANDLE)Arguments[0]) &&
                (MEMORY_INFORMATION_CLASS)Arguments[2] == MemoryBasicInformation &&
                Arguments[3] && Arguments[4] >= sizeof(MEMORY_BASIC_INFORMATION))
            {
                PMEMORY_BASIC_INFORMATION Mbi = (PMEMORY_BASIC_INFORMATION)Arguments[3];
                if (Mbi->State == MEM_COMMIT && Mbi->Type != MEM_IMAGE && Mbi->AllocationBase)
                {
                    _SEH2_TRY
                    {
                        if (*(const USHORT *)Mbi->AllocationBase == IMAGE_DOS_SIGNATURE)
                            Mbi->Type = MEM_IMAGE;
                    }
                    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                    {
                    }
                    _SEH2_END;
                }
                if (Mbi->Type == MEM_IMAGE && Mbi->Protect == PAGE_EXECUTE_WRITECOPY)
                {
                    Mbi->Protect = PAGE_EXECUTE_READ;
                }
            }
#endif
            break;

        case EmuNtQuerySystemInformation:
            EmuReportProcessor((ULONG)Arguments[0], (PVOID)Arguments[1], (ULONG)Arguments[2]);
            break;
    }

    return Status;
}

VOID
EmuSystemService(
    _In_ PVOID Owner,
    _Inout_ PEMU_REGISTERS Registers)
{
    PEMU_THREAD Thread = Owner;
    ULONG_PTR Arguments[EMU_MAX_SERVICE_ARGUMENTS];
    ULONG Service = (ULONG)Registers->Gpr[EmuRax];
    ULONG Table = Service >> 12;
    ULONG Index = Service & 0xFFF;
    ULONG Count, Argument;
    ULONG64 Signature = 0;
    ULONG_PTR Result;
    BOOLEAN Resumed = FALSE;
    ULONG64 ServiceRip = Registers->Rip;
    ULONG64 ReturnRip = Registers->Gpr[EmuRcx];

    if (Service >= EMU_HOST_SERVICE_BASE)
    {
        EmuHostService(Thread, Service, Registers);
        return;
    }

    if (EmuProcess.Attached)
    {
        EmuX64SystemService(Service, Registers);
        return;
    }

    if (Table == 0 && Index < EmuNtServiceCount)
    {
        Count = EmuNtArguments[Index];
        Signature = EmuNtSignatures[Index];
    }
    else if (Table == 1 && Index < RTL_NUMBER_OF(EmuWin32kArguments))
    {
        Count = EmuWin32kArguments[Index];
        Signature = EmuWin32kSignatures[Index];
    }
    else
    {
        Registers->Gpr[EmuRax] = (ULONG)STATUS_INVALID_SYSTEM_SERVICE;
        return;
    }

    RtlZeroMemory(Arguments, sizeof(Arguments));
    Arguments[0] = Registers->Gpr[EmuR10];
    Arguments[1] = Registers->Gpr[EmuRdx];
    Arguments[2] = Registers->Gpr[EmuR8];
    Arguments[3] = Registers->Gpr[EmuR9];

    Registers->Rip = ReturnRip;
    Thread->HostDepth++;
    _SEH2_TRY
    {
        for (Argument = 4; Argument < Count; Argument++)
            Arguments[Argument] = ((PULONG_PTR)Registers->Gpr[EmuRsp])[Argument + 1];

        for (Argument = 0; Signature; Argument++, Signature >>= EMU_ARGUMENT_BITS)
        {
            switch (Signature & EMU_ARGUMENT_MASK)
            {
                case EMU_ARGUMENT_INT32:
                    Arguments[Argument] = (ULONG_PTR)(LONG)Arguments[Argument];
                    break;
                case EMU_ARGUMENT_INT16:
                    Arguments[Argument] = (ULONG_PTR)(SHORT)Arguments[Argument];
                    break;
                case EMU_ARGUMENT_INT8:
                    Arguments[Argument] = (ULONG_PTR)(CHAR)Arguments[Argument];
                    break;
                case EMU_ARGUMENT_UINT16:
                    Arguments[Argument] = (USHORT)Arguments[Argument];
                    break;
                case EMU_ARGUMENT_UINT8:
                    Arguments[Argument] = (UCHAR)Arguments[Argument];
                    break;
            }
        }

        if (Table)
            Result = EmuInvokeSystemService(Service, Arguments);
        else
            Result = (ULONG)EmuNtService(Thread, Index, Arguments, &Resumed);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = (ULONG)_SEH2_GetExceptionCode();
    }
    _SEH2_END;
    Thread->HostDepth--;

    if (Registers->Rip == ReturnRip) Registers->Rip = ServiceRip;
    if (!Resumed) Registers->Gpr[EmuRax] = Result;
}
