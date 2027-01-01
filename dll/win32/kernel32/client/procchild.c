/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a parent writes into a process it made
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <wow64shared.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

/* The start of the 64-bit PEB and RTL_USER_PROCESS_PARAMETERS, laid out as winternl.h and the x64 public symbols give them */
typedef struct _BASEP_NATIVE_PEB64
{
    UCHAR Flags[4];
    UCHAR Padding0[4];
    ULONG64 Mutant;
    ULONG64 ImageBaseAddress;
    ULONG64 Ldr;
    ULONG64 ProcessParameters;
} BASEP_NATIVE_PEB64;

typedef struct _BASEP_NATIVE_PARAMETERS64
{
    ULONG MaximumLength;
    ULONG Length;
    ULONG Flags;
    ULONG DebugFlags;
    ULONG64 ConsoleHandle;
    ULONG ConsoleFlags;
    ULONG Padding0;
    ULONG64 StandardInput;
    ULONG64 StandardOutput;
    ULONG64 StandardError;
} BASEP_NATIVE_PARAMETERS64;

C_ASSERT(FIELD_OFFSET(BASEP_NATIVE_PEB64, ProcessParameters) == 0x20);
C_ASSERT(FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, ConsoleHandle) == 0x10);
C_ASSERT(FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, StandardInput) == 0x20);
C_ASSERT(FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, StandardOutput) == 0x28);
C_ASSERT(FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, StandardError) == 0x30);

typedef struct _BASEP_CHILD_FIELD
{
    ULONG Offset64;
    ULONG Offset32;
} BASEP_CHILD_FIELD;

#define BASEP_CHILD_FIELD_OF(Field) \
    { FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, Field), FIELD_OFFSET(WOW64_USER_PROCESS_PARAMETERS, Field) }

#define BASEP_CHECK_CHILD_FIELD(Field) \
    C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, Field) == \
             (sizeof(PVOID) == sizeof(ULONG64) ? FIELD_OFFSET(BASEP_NATIVE_PARAMETERS64, Field) : \
                                                 FIELD_OFFSET(WOW64_USER_PROCESS_PARAMETERS, Field)))

BASEP_CHECK_CHILD_FIELD(ConsoleHandle);
BASEP_CHECK_CHILD_FIELD(StandardInput);
BASEP_CHECK_CHILD_FIELD(StandardOutput);
BASEP_CHECK_CHILD_FIELD(StandardError);
C_ASSERT(FIELD_OFFSET(PEB, ProcessParameters) ==
         (sizeof(PVOID) == sizeof(ULONG64) ? FIELD_OFFSET(BASEP_NATIVE_PEB64, ProcessParameters) :
                                             FIELD_OFFSET(PEB32, ProcessParameters)));

/* The native parameter block of a process, and the 32-bit one of a process that has both */
typedef struct _BASEP_CHILD_PARAMETERS
{
    HANDLE Process;
    ULONG64 Native;
    ULONG Wow64;
} BASEP_CHILD_PARAMETERS;

static
VOID
BasepWriteChildHandle(
    _In_ const BASEP_CHILD_PARAMETERS *Child,
    _In_ const BASEP_CHILD_FIELD *Field,
    _In_opt_ HANDLE Handle)
{
    ULONG64 Handle64 = (ULONG64)(LONG_PTR)Handle;
    ULONG Handle32 = HandleToUlong(Handle);

    ASSERT(Child->Native != 0);
    if (BasepNativePointerSize() == sizeof(ULONG64))
        BasepWriteNativeMemory(Child->Process, Child->Native + Field->Offset64, &Handle64, sizeof(Handle64));
    else
        BasepWriteNativeMemory(Child->Process, Child->Native + Field->Offset32, &Handle32, sizeof(Handle32));
    if (Child->Wow64)
    {
        NtWriteVirtualMemory(Child->Process, (PVOID)(ULONG_PTR)(Child->Wow64 + Field->Offset32), &Handle32, sizeof(Handle32),
                             NULL);
    }
}

static
VOID
BasepGiveChildHandle(
    _In_ const BASEP_CHILD_PARAMETERS *Child,
    _In_ const BASEP_CHILD_FIELD *Field,
    _In_ HANDLE Handle)
{
    HANDLE Duplicate = NULL;

    if (!NT_SUCCESS(NtDuplicateObject(NtCurrentProcess(), Handle, Child->Process, &Duplicate, 0, 0,
                                      DUPLICATE_SAME_ACCESS | DUPLICATE_SAME_ATTRIBUTES)))
    {
        Duplicate = NULL;
    }
    BasepWriteChildHandle(Child, Field, Duplicate);
}

static
BOOLEAN
BasepFindChildParameters(
    _In_ HANDLE Process,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _Out_ BASEP_CHILD_PARAMETERS *Child)
{
    ULONG64 Peb = CreateInfo->SuccessState.PebAddressNative;
    ULONG Peb32 = CreateInfo->SuccessState.PebAddressWow64, Address32 = 0;
    NTSTATUS Status;

    ASSERT(Peb != 0);
    Child->Process = Process;
    Child->Native = 0;
    Child->Wow64 = 0;
    if (BasepNativePointerSize() == sizeof(ULONG64))
    {
        Status = BasepReadNativeMemory(Process, Peb + FIELD_OFFSET(BASEP_NATIVE_PEB64, ProcessParameters), &Child->Native,
                                       sizeof(Child->Native));
    }
    else
    {
        Status = BasepReadNativeMemory(Process, Peb + FIELD_OFFSET(PEB32, ProcessParameters), &Address32, sizeof(Address32));
        Child->Native = Address32;
    }
    if (!NT_SUCCESS(Status) || !Child->Native)
        return FALSE;
    if (Peb32 && !NT_SUCCESS(NtReadVirtualMemory(Process, (PVOID)(ULONG_PTR)(Peb32 + FIELD_OFFSET(PEB32, ProcessParameters)),
                                                 &Child->Wow64, sizeof(Child->Wow64), NULL)))
    {
        Child->Wow64 = 0;
    }
    return TRUE;
}

/* A process that does not inherit handles still gets the console of its parent, and a console program its standard handles */
VOID
BasepInheritConsole(
    _In_ HANDLE Process,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _In_opt_ HANDLE Console,
    _In_ BOOLEAN StandardHandles,
    _In_ BOOLEAN ConsoleProgram)
{
    static const BASEP_CHILD_FIELD ConsoleField = BASEP_CHILD_FIELD_OF(ConsoleHandle);
    static const BASEP_CHILD_FIELD StandardFields[] =
    {
        BASEP_CHILD_FIELD_OF(StandardInput), BASEP_CHILD_FIELD_OF(StandardOutput), BASEP_CHILD_FIELD_OF(StandardError)
    };
    PRTL_USER_PROCESS_PARAMETERS Own = NtCurrentPeb()->ProcessParameters;
    HANDLE Handles[RTL_NUMBER_OF(StandardFields)] = { Own->StandardInput, Own->StandardOutput, Own->StandardError };
    BASEP_CHILD_PARAMETERS Child;
    BOOLEAN RealConsole = (LONG_PTR)Console > 0;
    ULONG i;

    if ((!RealConsole && !StandardHandles) || !BasepFindChildParameters(Process, CreateInfo, &Child))
        return;
    if (RealConsole)
        BasepGiveChildHandle(&Child, &ConsoleField, Console);
    for (i = 0; StandardHandles && i < RTL_NUMBER_OF(StandardFields); i++)
    {
        if (!ConsoleProgram)
            BasepWriteChildHandle(&Child, &StandardFields[i], NULL);
        else if (Handles[i])
            BasepGiveChildHandle(&Child, &StandardFields[i], Handles[i]);
    }
}

NTSTATUS
BasepWriteShimData(
    _In_ HANDLE Process,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    ULONG Peb32 = CreateInfo->SuccessState.PebAddressWow64, Address32;
    PVOID Address = NULL;
    SIZE_T RegionSize = Size;
    NTSTATUS Status;

    Status = NtAllocateVirtualMemory(Process, &Address, Peb32 ? MAXLONG : 0, &RegionSize, MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtWriteVirtualMemory(Process, Address, (PVOID)Data, Size, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    /* TODO: a 32-bit caller does not reach the 64-bit PEB of the process, whose layout is not its own */
    if (BasepNativePointerSize() == sizeof(PVOID))
    {
        PPEB Peb = (PPEB)(ULONG_PTR)CreateInfo->SuccessState.PebAddressNative;

        Status = NtWriteVirtualMemory(Process, &Peb->pShimData, &Address, sizeof(Address), NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (!Peb32)
        return STATUS_SUCCESS;
    Address32 = PtrToUlong(Address);
    return NtWriteVirtualMemory(Process, (PVOID)(ULONG_PTR)(Peb32 + FIELD_OFFSET(PEB32, pShimData)), &Address32,
                                sizeof(Address32), NULL);
}
