/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for running guest code through the Windows Hypervisor Platform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define GUEST_SIZE 0x10000
#define CODE_ADDRESS 0x1000
#define ROM_ADDRESS 0x100000
#define HV_TEST_CR4_OSXSAVE 0x00040000
#define HV_TEST_CPUID_XSAVE 0x04000000
#define HV_TEST_CPUID_SVM 0x00000004
#define HV_TEST_CPUID_TOPOLOGY 0x00400000
#define HV_TEST_CPUID_OSXSAVE 0x08000000

typedef struct _GUEST
{
    WHV_PARTITION_HANDLE Partition;
    PUCHAR Memory;
    PUCHAR Rom;
} GUEST, *PGUEST;

static
HRESULT
SetRegister(
    _In_ PGUEST Guest,
    _In_ WHV_REGISTER_NAME Name,
    _In_ UINT64 Value)
{
    WHV_REGISTER_VALUE Register = { 0 };

    Register.Reg64 = Value;
    return WHvSetVirtualProcessorRegisters(Guest->Partition, 0, &Name, 1, &Register);
}

static
UINT64
GetRegister(
    _In_ PGUEST Guest,
    _In_ WHV_REGISTER_NAME Name)
{
    WHV_REGISTER_VALUE Register = { 0 };

    ok_hr(WHvGetVirtualProcessorRegisters(Guest->Partition, 0, &Name, 1, &Register), S_OK);
    return Register.Reg64;
}

static
BOOL
CreateGuest(
    _Out_ PGUEST Guest,
    _In_ BOOL LocalApic)
{
    WHV_X64_LOCAL_APIC_EMULATION_MODE Mode = WHvX64LocalApicEmulationModeXApic;
    UINT32 ExitList[] = { 0x40000005 };
    WHV_PARTITION_PROPERTY Property;
    HRESULT Result;

    ZeroMemory(Guest, sizeof(*Guest));
    Result = WHvCreatePartition(&Guest->Partition);
    ok_hr(Result, S_OK);
    if (FAILED(Result))
        return FALSE;

    ZeroMemory(&Property, sizeof(Property));
    Property.ProcessorCount = 1;
    ok_hr(WHvSetPartitionProperty(Guest->Partition,
                                  WHvPartitionPropertyCodeProcessorCount,
                                  &Property,
                                  sizeof(Property.ProcessorCount)), S_OK);
    ZeroMemory(&Property, sizeof(Property));
    Property.ExtendedVmExits.X64CpuidExit = 1;
    Property.ExtendedVmExits.X64MsrExit = 1;
    ok_hr(WHvSetPartitionProperty(Guest->Partition,
                                  WHvPartitionPropertyCodeExtendedVmExits,
                                  &Property,
                                  sizeof(Property.ExtendedVmExits)), S_OK);
    ok_hr(WHvSetPartitionProperty(Guest->Partition,
                                  WHvPartitionPropertyCodeCpuidExitList,
                                  ExitList,
                                  sizeof(ExitList)), S_OK);
    if (LocalApic)
    {
        ok_hr(WHvSetPartitionProperty(Guest->Partition,
                                      WHvPartitionPropertyCodeLocalApicEmulationMode,
                                      &Mode,
                                      sizeof(Mode)), S_OK);
    }

    Result = WHvSetupPartition(Guest->Partition);
    ok_hr(Result, S_OK);
    if (FAILED(Result))
        return FALSE;

    Guest->Memory = VirtualAlloc(NULL, GUEST_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Guest->Rom = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok_hr(WHvMapGpaRange(Guest->Partition,
                         Guest->Memory,
                         0,
                         GUEST_SIZE,
                         WHvMapGpaRangeFlagRead | WHvMapGpaRangeFlagWrite | WHvMapGpaRangeFlagExecute), S_OK);
    ok_hr(WHvMapGpaRange(Guest->Partition,
                         Guest->Rom,
                         ROM_ADDRESS,
                         0x1000,
                         WHvMapGpaRangeFlagRead | WHvMapGpaRangeFlagExecute), S_OK);

    /* A virtual processor can be deleted and created again, and starts afresh */
    ok_hr(WHvCreateVirtualProcessor(Guest->Partition, 0, 0), S_OK);
    ok_hr(WHvCreateVirtualProcessor(Guest->Partition, 0, 0), WHV_E_VP_ALREADY_EXISTS);
    ok_hr(SetRegister(Guest, WHvX64RegisterRbx, 0x1234), S_OK);
    ok_hr(WHvDeleteVirtualProcessor(Guest->Partition, 0), S_OK);
    Result = WHvCreateVirtualProcessor(Guest->Partition, 0, 0);
    ok_hr(Result, S_OK);
    ok_int((int)GetRegister(Guest, WHvX64RegisterRbx), 0);
    return SUCCEEDED(Result);
}

static
VOID
DeleteGuest(
    _In_ PGUEST Guest)
{
    if (Guest->Partition != NULL)
        ok_hr(WHvDeletePartition(Guest->Partition), S_OK);
    if (Guest->Memory != NULL)
        VirtualFree(Guest->Memory, 0, MEM_RELEASE);
    if (Guest->Rom != NULL)
        VirtualFree(Guest->Rom, 0, MEM_RELEASE);
}

static
VOID
LoadCode(
    _In_ PGUEST Guest,
    _In_reads_bytes_(Length) const VOID *Code,
    _In_ SIZE_T Length)
{
    WHV_REGISTER_NAME Name = WHvX64RegisterCs;
    WHV_REGISTER_VALUE Value;

    CopyMemory(Guest->Memory + CODE_ADDRESS, Code, Length);
    ok_hr(WHvGetVirtualProcessorRegisters(Guest->Partition, 0, &Name, 1, &Value), S_OK);
    Value.Segment.Base = 0;
    Value.Segment.Selector = 0;
    ok_hr(WHvSetVirtualProcessorRegisters(Guest->Partition, 0, &Name, 1, &Value), S_OK);
    ok_hr(SetRegister(Guest, WHvX64RegisterRip, CODE_ADDRESS), S_OK);
    ok_hr(SetRegister(Guest, WHvX64RegisterRsp, 0x8000), S_OK);
}

static
VOID
Run(
    _In_ PGUEST Guest,
    _Out_ WHV_RUN_VP_EXIT_CONTEXT *Exit)
{
    FillMemory(Exit, sizeof(*Exit), 0xCC);
    ok_hr(WHvRunVirtualProcessor(Guest->Partition, 0, Exit, sizeof(*Exit)), S_OK);
}

static
VOID
TestPortAndHalt(VOID)
{
    static const UCHAR Code[] =
    {
        0xB8, 0x34, 0x12,       /* mov ax, 1234h */
        0xE7, 0x70,             /* out 70h, ax */
        0xE4, 0x71,             /* in al, 71h */
        0xA2, 0x00, 0x20,       /* mov [2000h], al */
        0xF4                    /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_int(Exit.IoPortAccess.PortNumber, 0x70);
    ok_int(Exit.IoPortAccess.AccessInfo.IsWrite, 1);
    ok_int(Exit.IoPortAccess.AccessInfo.AccessSize, 2);
    ok_int(Exit.IoPortAccess.AccessInfo.StringOp, 0);
    ok_int((int)(Exit.IoPortAccess.Rax & 0xFFFF), 0x1234);
    ok_int((int)Exit.VpContext.Rip, CODE_ADDRESS + 3);
    ok_int(Exit.VpContext.InstructionLength, 2);
    ok_int(Exit.VpContext.ExecutionState.Cr0Pe, 0);
    ok_int(Exit.VpContext.ExecutionState.EferLma, 0);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, Exit.VpContext.Rip + Exit.VpContext.InstructionLength), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_int(Exit.IoPortAccess.PortNumber, 0x71);
    ok_int(Exit.IoPortAccess.AccessInfo.IsWrite, 0);
    ok_int(Exit.IoPortAccess.AccessInfo.AccessSize, 1);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRax, 0x5A), S_OK);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, Exit.VpContext.Rip + Exit.VpContext.InstructionLength), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)Exit.VpContext.Rip, CODE_ADDRESS + sizeof(Code));
    ok_int(Guest.Memory[0x2000], 0x5A);

    DeleteGuest(&Guest);
}

static
VOID
TestMemoryAndCpuid(VOID)
{
    static const UCHAR Code[] =
    {
        0xB8, 0x00, 0x20,                   /* mov ax, 2000h */
        0x8E, 0xD8,                         /* mov ds, ax */
        0xA0, 0x10, 0x00,                   /* mov al, [0010h]: 20010h, not mapped */
        0xB8, 0x00, 0xF8,                   /* mov ax, F800h */
        0x8E, 0xC0,                         /* mov es, ax */
        0x26, 0xA2, 0x05, 0x80,             /* mov es:[8005h], al: 100005h, read only */
        0x66, 0xB8, 0x05, 0x00, 0x00, 0x40, /* mov eax, 40000005h */
        0x0F, 0xA2,                         /* cpuid */
        0x66, 0xB9, 0x34, 0x12, 0x00, 0xC1, /* mov ecx, C1001234h */
        0x0F, 0x32,                         /* rdmsr */
        0xF4                                /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonMemoryAccess);
    ok_int((int)Exit.MemoryAccess.Gpa, 0x20010);
    ok_int(Exit.MemoryAccess.AccessInfo.AccessType, WHvMemoryAccessRead);
    ok_int(Exit.MemoryAccess.AccessInfo.GpaUnmapped, 1);
    ok(Exit.MemoryAccess.InstructionByteCount == 0 ||
       (Exit.MemoryAccess.InstructionByteCount >= 3 && memcmp(Exit.MemoryAccess.InstructionBytes, Code + 5, 3) == 0),
       "%u instruction bytes, the first is 0x%02x\n",
       Exit.MemoryAccess.InstructionByteCount, Exit.MemoryAccess.InstructionBytes[0]);
    ok_int((int)Exit.VpContext.Rip, CODE_ADDRESS + 5);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS + 8), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonMemoryAccess);
    ok_int((int)Exit.MemoryAccess.Gpa, ROM_ADDRESS + 5);
    ok_int(Exit.MemoryAccess.AccessInfo.AccessType, WHvMemoryAccessWrite);
    ok_int(Exit.MemoryAccess.AccessInfo.GpaUnmapped, 0);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS + 17), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Cpuid);
    ok_int((int)Exit.CpuidAccess.Rax, 0x40000005);
    ok_int((int)Exit.VpContext.Rip, CODE_ADDRESS + 23);
    ok_int(Exit.VpContext.InstructionLength, 2);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS + 25), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64MsrAccess);
    ok_int(Exit.MsrAccess.MsrNumber, 0xC1001234);
    ok_int(Exit.MsrAccess.AccessInfo.IsWrite, 0);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS + 33), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);

    DeleteGuest(&Guest);
}

/* The guest halts in the hypervisor until an interrupt arrives, and reports the interrupt through a port */
static
VOID
TestInterrupt(VOID)
{
    static const UCHAR Code[] =
    {
        0xFB,                               /* sti */
        0xF4,                               /* hlt */
        0xE6, 0x80,                         /* out 80h, al */
        0xF4                                /* hlt */
    };
    static const UCHAR Handler[] =
    {
        0xB0, 0x77,                         /* mov al, 77h */
        0xCF                                /* iret */
    };
    static ULONG Apic[1024];
    WHV_INTERRUPT_CONTROL Interrupt = { 0 };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    UINT32 Written = 0;
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    CopyMemory(Guest.Memory + 0x3000, Handler, sizeof(Handler));
    *(USHORT *)(Guest.Memory + 0x40 * 4) = 0x3000;
    *(USHORT *)(Guest.Memory + 0x40 * 4 + 2) = 0;

    ok_hr(WHvGetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic), &Written), S_OK);
    Apic[0xF0 / 4] |= 0x100;
    ok_hr(WHvSetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic)), S_OK);

    Interrupt.Type = WHvX64InterruptTypeFixed;
    Interrupt.DestinationMode = WHvX64InterruptDestinationModePhysical;
    Interrupt.TriggerMode = WHvX64InterruptTriggerModeEdge;
    Interrupt.Destination = 0;
    Interrupt.Vector = 0x40;
    ok_hr(WHvRequestInterrupt(Guest.Partition, &Interrupt, sizeof(Interrupt)), S_OK);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_int(Exit.IoPortAccess.PortNumber, 0x80);
    ok_int((int)(Exit.IoPortAccess.Rax & 0xFF), 0x77);

    /* A cancellation that arrives first ends the next run at once */
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS + 4), S_OK);
    ok_hr(WHvCancelRunVirtualProcessor(Guest.Partition, 0, 0), S_OK);
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonCanceled);

    DeleteGuest(&Guest);
}

typedef struct _REQUEST
{
    PGUEST Guest;
    volatile LONG Done;
} REQUEST, *PREQUEST;

/* Requests the interrupt once the guest says it is about to halt */
static
DWORD
WINAPI
RequestWhenHalting(
    _In_ PVOID Parameter)
{
    PREQUEST Request = Parameter;
    WHV_INTERRUPT_CONTROL Interrupt = { 0 };

    while (*(volatile UCHAR *)(Request->Guest->Memory + 0x2000) == 0 && !Request->Done)
        YieldProcessor();

    Interrupt.Type = WHvX64InterruptTypeFixed;
    Interrupt.DestinationMode = WHvX64InterruptDestinationModePhysical;
    Interrupt.TriggerMode = WHvX64InterruptTriggerModeEdge;
    Interrupt.Destination = 0;
    Interrupt.Vector = 0x40;
    return (DWORD)WHvRequestInterrupt(Request->Guest->Partition, &Interrupt, sizeof(Interrupt));
}

/* An interrupt requested by another thread while the processor runs ends the guest's halt */
static
VOID
TestInterruptFromAnotherThread(VOID)
{
    static const UCHAR Code[] =
    {
        0xC6, 0x06, 0x00, 0x20, 0x01,       /* mov byte [2000h], 1 */
        0xFB,                               /* sti */
        0xF4,                               /* hlt */
        0xE6, 0x80,                         /* out 80h, al */
        0xF4                                /* hlt */
    };
    static const UCHAR Handler[] =
    {
        0xB0, 0x77,                         /* mov al, 77h */
        0xCF                                /* iret */
    };
    static ULONG Apic[1024];
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    REQUEST Request = { 0 };
    UINT32 Written = 0;
    DWORD Result = MAXDWORD;
    HANDLE Thread;
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    CopyMemory(Guest.Memory + 0x3000, Handler, sizeof(Handler));
    *(USHORT *)(Guest.Memory + 0x40 * 4) = 0x3000;
    *(USHORT *)(Guest.Memory + 0x40 * 4 + 2) = 0;

    ok_hr(WHvGetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic), &Written), S_OK);
    Apic[0xF0 / 4] |= 0x100;
    ok_hr(WHvSetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic)), S_OK);

    Request.Guest = &Guest;
    Thread = CreateThread(NULL, 0, RequestWhenHalting, &Request, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
    {
        DeleteGuest(&Guest);
        return;
    }

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_int(Exit.IoPortAccess.PortNumber, 0x80);
    ok_int((int)(Exit.IoPortAccess.Rax & 0xFF), 0x77);
    ok_int(Guest.Memory[0x2000], 1);

    InterlockedExchange(&Request.Done, 1);
    ok_int(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    ok(GetExitCodeThread(Thread, &Result), "GetExitCodeThread failed with %lu\n", GetLastError());
    ok_hr((HRESULT)Result, S_OK);
    CloseHandle(Thread);

    DeleteGuest(&Guest);
}

typedef struct _RUNNER
{
    PGUEST Guest;
    WHV_RUN_VP_EXIT_CONTEXT Exit;
} RUNNER, *PRUNNER;

static
DWORD
WINAPI
RunUntilExit(
    _In_ PVOID Parameter)
{
    PRUNNER Runner = Parameter;

    WHvRunVirtualProcessor(Runner->Guest->Partition, 0, &Runner->Exit, sizeof(Runner->Exit));
    return 0;
}

/* Returns once the thread sleeps in a request of its own, or FALSE when it ended instead */
static
BOOL
WaitUntilThreadSleeps(
    _In_ HANDLE Thread,
    _In_ DWORD ThreadId)
{
    static UCHAR Buffer[0x100000];
    PSYSTEM_PROCESS_INFORMATION Process;
    PSYSTEM_THREAD_INFORMATION Threads;
    NTSTATUS Status;
    ULONG Index;

    while (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
    {
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, sizeof(Buffer), NULL);
        if (!NT_SUCCESS(Status))
        {
            ok_ntstatus(Status, STATUS_SUCCESS);
            return FALSE;
        }
        for (Process = (PVOID)Buffer; HandleToUlong(Process->UniqueProcessId) != GetCurrentProcessId();
             Process = (PVOID)((PUCHAR)Process + Process->NextEntryOffset))
        {
            if (Process->NextEntryOffset == 0)
            {
                ok(FALSE, "The process is not in the list\n");
                return FALSE;
            }
        }
        Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
        for (Index = 0; Index < Process->NumberOfThreads; Index++)
        {
            if (HandleToUlong(Threads[Index].ClientId.UniqueThread) == ThreadId &&
                Threads[Index].ThreadState == Waiting && Threads[Index].WaitReason == UserRequest)
            {
                return TRUE;
            }
        }
    }
    return FALSE;
}

/* A thread that sleeps because its guest halts can be terminated, and the guest does not run once more */
static
VOID
TestTerminateWhileHalted(VOID)
{
    static const UCHAR Code[] =
    {
        0xC6, 0x06, 0x00, 0x20, 0x01,       /* mov byte [2000h], 1 */
        0xFB,                               /* sti */
        0xF4,                               /* hlt */
        0xEB, 0xFD                          /* jmp to the hlt */
    };
    static const UCHAR Handler[] =
    {
        0xC6, 0x06, 0x01, 0x20, 0x01,       /* mov byte [2001h], 1 */
        0xE6, 0x80,                         /* out 80h, al */
        0xCF                                /* iret */
    };
    static ULONG Apic[1024];
    WHV_INTERRUPT_CONTROL Interrupt = { 0 };
    RUNNER Runner = { 0 };
    DWORD ThreadId, Result = 0;
    UINT32 Written = 0;
    HANDLE Thread;
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    CopyMemory(Guest.Memory + 0x3000, Handler, sizeof(Handler));
    *(USHORT *)(Guest.Memory + 0x40 * 4) = 0x3000;
    *(USHORT *)(Guest.Memory + 0x40 * 4 + 2) = 0;

    ok_hr(WHvGetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic), &Written), S_OK);
    Apic[0xF0 / 4] |= 0x100;
    ok_hr(WHvSetVirtualProcessorInterruptControllerState2(Guest.Partition, 0, Apic, sizeof(Apic)), S_OK);

    Runner.Guest = &Guest;
    Thread = CreateThread(NULL, 0, RunUntilExit, &Runner, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
    {
        DeleteGuest(&Guest);
        return;
    }
    while (*(volatile UCHAR *)(Guest.Memory + 0x2000) == 0)
        YieldProcessor();
    ok(WaitUntilThreadSleeps(Thread, ThreadId), "The run ended with exit reason 0x%x\n", Runner.Exit.ExitReason);

    ok(TerminateThread(Thread, 0x55), "TerminateThread failed with %lu\n", GetLastError());

    /* Ends the halt if the thread still sleeps in it */
    Interrupt.Type = WHvX64InterruptTypeFixed;
    Interrupt.DestinationMode = WHvX64InterruptDestinationModePhysical;
    Interrupt.TriggerMode = WHvX64InterruptTriggerModeEdge;
    Interrupt.Destination = 0;
    Interrupt.Vector = 0x40;
    ok_hr(WHvRequestInterrupt(Guest.Partition, &Interrupt, sizeof(Interrupt)), S_OK);

    ok_int(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    ok(GetExitCodeThread(Thread, &Result), "GetExitCodeThread failed with %lu\n", GetLastError());
    ok_int(Result, 0x55);
    ok_int(Guest.Memory[0x2001], 0);
    CloseHandle(Thread);

    DeleteGuest(&Guest);
}

/* The guest writes EFER: the bits it may set are kept, and a reserved one raises #GP */
static
VOID
TestEferWrites(VOID)
{
    static const UCHAR Code[] =
    {
        0x66, 0xB9, 0x80, 0x00, 0x00, 0xC0, /* mov ecx, C0000080h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC6,                   /* mov esi, eax */
        0x66, 0x0D, 0x01, 0x08, 0x00, 0x00, /* or eax, 801h */
        0x0F, 0x30,                         /* wrmsr */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC7,                   /* mov edi, eax */
        0x66, 0x0D, 0x00, 0x02, 0x00, 0x00, /* or eax, 200h */
        0x0F, 0x30,                         /* wrmsr */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC5,                   /* mov ebp, eax */
        0xF4                                /* hlt */
    };
    static const UCHAR Handler[] =
    {
        0xC6, 0x06, 0x00, 0x21, 0x01,       /* mov byte [2100h], 1 */
        0x55,                               /* push bp */
        0x89, 0xE5,                         /* mov bp, sp */
        0x83, 0x46, 0x02, 0x02,             /* add word [bp+2], 2 */
        0x5D,                               /* pop bp */
        0xCF                                /* iret */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    CopyMemory(Guest.Memory + 0x3000, Handler, sizeof(Handler));
    *(USHORT *)(Guest.Memory + 13 * 4) = 0x3000;
    *(USHORT *)(Guest.Memory + 13 * 4 + 2) = 0;

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int(Exit.VpContext.ExecutionState.EferLma, 0);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRsi), 0);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdi), 0x801);
    ok_int(Guest.Memory[0x2100], 1);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbp), 0x801);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterEfer), 0x801);

    DeleteGuest(&Guest);
}

/* 64-bit code in the first 2 MB, with the page of the local APIC at its usual address */
static
VOID
EnterLongMode(
    _In_ PGUEST Guest)
{
    WHV_REGISTER_NAME Names[6] =
    {
        WHvX64RegisterCr3, WHvX64RegisterCr4, WHvX64RegisterEfer,
        WHvX64RegisterCr0, WHvX64RegisterCs, WHvX64RegisterSs
    };
    WHV_REGISTER_VALUE Values[6];
    PULONG64 Table;

    Table = (PULONG64)(Guest->Memory + 0x4000);
    Table[0] = 0x5000 | 3;
    Table = (PULONG64)(Guest->Memory + 0x5000);
    Table[0] = 0x6000 | 3;
    Table[3] = 0x7000 | 3;
    Table = (PULONG64)(Guest->Memory + 0x6000);
    Table[0] = 0x83;
    Table = (PULONG64)(Guest->Memory + 0x7000);
    Table[0x1F7] = 0xFEE00000 | 0x93;

    ZeroMemory(Values, sizeof(Values));
    Values[0].Reg64 = 0x4000;
    Values[1].Reg64 = 0x620;
    Values[2].Reg64 = 0x500;
    Values[3].Reg64 = 0x80000033;
    Values[4].Segment.Limit = 0xFFFFFFFF;
    Values[4].Segment.Selector = 8;
    Values[4].Segment.Attributes = 0xA09B;
    Values[5].Segment.Limit = 0xFFFFFFFF;
    Values[5].Segment.Selector = 16;
    Values[5].Segment.Attributes = 0xC093;
    ok_hr(WHvSetVirtualProcessorRegisters(Guest->Partition, 0, Names, 6, Values), S_OK);
}

/* A 64-bit guest reads EFER, with LMA set, and writes it back with one more bit */
static
VOID
TestEferInLongMode(VOID)
{
    static const UCHAR Code[] =
    {
        0xB9, 0x80, 0x00, 0x00, 0xC0,       /* mov ecx, C0000080h */
        0x0F, 0x32,                         /* rdmsr */
        0x83, 0xC8, 0x01,                   /* or eax, 1 */
        0x0F, 0x30,                         /* wrmsr */
        0x0F, 0x32,                         /* rdmsr */
        0xF4                                /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    EnterLongMode(&Guest);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int(Exit.VpContext.ExecutionState.EferLma, 1);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRax), 0x501);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterEfer), 0x501);

    DeleteGuest(&Guest);
}

/* Sums an array with SSE in 64-bit mode, with paging on, and leaves the result in memory and in XMM0 */
static
VOID
TestLongMode(VOID)
{
    static const UCHAR Code[] =
    {
        0x66, 0x0F, 0xEF, 0xC0,                                     /* pxor xmm0, xmm0 */
        0x48, 0xC7, 0xC1, 0x00, 0x01, 0x00, 0x00,                   /* mov rcx, 100h */
        0x48, 0xC7, 0xC6, 0x00, 0x90, 0x00, 0x00,                   /* mov rsi, 9000h */
        0x66, 0x0F, 0xFE, 0x06,                                     /* paddd xmm0, [rsi] */
        0x48, 0x83, 0xC6, 0x10,                                     /* add rsi, 10h */
        0x48, 0xFF, 0xC9,                                           /* dec rcx */
        0x75, 0xF3,                                                 /* jnz -13 */
        0xF3, 0x0F, 0x7F, 0x04, 0x25, 0x00, 0x80, 0x00, 0x00,       /* movdqu [8000h], xmm0 */
        0xF4                                                        /* hlt */
    };
    WHV_REGISTER_NAME Xmm0 = WHvX64RegisterXmm0;
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    WHV_REGISTER_VALUE Sum;
    PULONG Data;
    GUEST Guest;
    ULONG Index;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    Data = (PULONG)(Guest.Memory + 0x9000);
    for (Index = 0; Index < 0x400; Index++)
        Data[Index] = Index;

    EnterLongMode(&Guest);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int(Exit.VpContext.ExecutionState.EferLma, 1);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRcx), 0);
    Data = (PULONG)(Guest.Memory + 0x8000);
    ok_int(Data[0], 4 * (0xFF * 0x100 / 2));
    ok_int(Data[3], 4 * (0xFF * 0x100 / 2) + 3 * 0x100);
    ZeroMemory(&Sum, sizeof(Sum));
    ok_hr(WHvGetVirtualProcessorRegisters(Guest.Partition, 0, &Xmm0, 1, &Sum), S_OK);
    ok(memcmp(&Sum, Data, 16) == 0, "XMM0 differs from what the guest stored\n");

    DeleteGuest(&Guest);
}

/* A guest that sees an instruction set also has to find the register state that goes with it */
static
VOID
TestCpuidStates(VOID)
{
    static const struct
    {
        PCSTR Name;
        UINT32 Leaf;
        UINT32 Register;
        UINT32 Bit;
        UINT64 States;
    } Features[] =
    {
        { "AVX", 1, 2, 28, 0x4 },
        { "AVX2", 7, 1, 5, 0x4 },
        { "AVX512F", 7, 1, 16, 0xE0 },
        { "PKU", 7, 2, 3, 0x200 },
        { "AMX-TILE", 7, 3, 24, 0x60000 }
    };
    WHV_CPUID_OUTPUT Output;
    UINT64 States;
    GUEST Guest;
    UINT32 Index;

    if (!CreateGuest(&Guest, TRUE))
        return;

    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 0xD, 0, &Output), S_OK);
    States = Output.Eax | ((UINT64)Output.Edx << 32);
    ok((States & 3) == 3, "States = 0x%I64x\n", States);
    for (Index = 0; Index < RTL_NUMBER_OF(Features); Index++)
    {
        ZeroMemory(&Output, sizeof(Output));
        ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, Features[Index].Leaf, 0, &Output), S_OK);
        if (((&Output.Eax)[Features[Index].Register] & (1UL << Features[Index].Bit)) != 0)
        {
            ok((States & Features[Index].States) == Features[Index].States,
               "%s is offered without its state, states 0x%I64x\n",
               Features[Index].Name,
               States);
        }
    }
    DeleteGuest(&Guest);
}

/* The one processor of this guest shares its caches with nobody, whatever the processor below it does */
static
VOID
TestCpuidTopology(VOID)
{
    static const UINT32 CacheLeaves[] = { 4, 0x8000001D };
    WHV_CPUID_OUTPUT Features, Output, Topology;
    UINT32 Entry, Index;
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    for (Entry = 0; Entry < RTL_NUMBER_OF(CacheLeaves); Entry++)
    {
        for (Index = 0; Index < 4; Index++)
        {
            ZeroMemory(&Output, sizeof(Output));
            ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, CacheLeaves[Entry], Index, &Output), S_OK);
            ok(((Output.Eax >> 14) & 0xFFF) == 0,
               "Leaf 0x%x, cache %u: shared by %u processors\n",
               CacheLeaves[Entry],
               Index,
               ((Output.Eax >> 14) & 0xFFF) + 1);
        }
    }

    ZeroMemory(&Features, sizeof(Features));
    ZeroMemory(&Topology, sizeof(Topology));
    ZeroMemory(&Output, sizeof(Output));
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 0x80000001, 0, &Features), S_OK);
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 0xB, 1, &Topology), S_OK);
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 0x8000001E, 0, &Output), S_OK);
    ok_hex(Output.Eax, (Features.Ecx & HV_TEST_CPUID_TOPOLOGY) ? Topology.Edx : 0);

    ZeroMemory(&Output, sizeof(Output));
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 0x8000000A, 0, &Output), S_OK);
    ok((Features.Ecx & HV_TEST_CPUID_SVM) != 0 || (Output.Eax | Output.Ebx | Output.Ecx | Output.Edx) == 0,
       "SVM is not offered, but described: 0x%08x 0x%08x 0x%08x 0x%08x\n",
       Output.Eax,
       Output.Ebx,
       Output.Ecx,
       Output.Edx);
    DeleteGuest(&Guest);
}

/* Any thread may ask for the CPUID values of a virtual processor, whether it runs or not */
static
VOID
TestCpuidWhileRunning(VOID)
{
    static const UCHAR Code[] =
    {
        0x0F, 0x20, 0xE0,                   /* mov eax, cr4 */
        0x66, 0x0D, 0x00, 0x00, 0x04, 0x00, /* or eax, 40000h */
        0x0F, 0x22, 0xE0,                   /* mov cr4, eax */
        0x66, 0xB8, 0x01, 0x00, 0x00, 0x00, /* mov eax, 1 */
        0x0F, 0xA2,                         /* cpuid */
        0xC6, 0x06, 0x00, 0x20, 0x01,       /* mov byte [2000h], 1 */
        0x80, 0x3E, 0x01, 0x20, 0x00,       /* cmp byte [2001h], 0 */
        0x74, 0xF9,                         /* je to the cmp */
        0x0F, 0x20, 0xE0,                   /* mov eax, cr4 */
        0x66, 0x25, 0xFF, 0xFF, 0xFB, 0xFF, /* and eax, FFFBFFFFh */
        0x0F, 0x22, 0xE0,                   /* mov cr4, eax */
        0xE6, 0x80,                         /* out 80h, al */
        0xF4                                /* hlt */
    };
    static const UINT32 Leaves[] = { 0, 1, 4, 7, 0xA, 0xB, 0xD, 0x12, 0x40000000, 0x80000000, 0x80000001, 0x80000008 };
    WHV_CPUID_OUTPUT Before[RTL_NUMBER_OF(Leaves)], Output;
    RUNNER Runner = { 0 };
    HANDLE Thread;
    GUEST Guest;
    UINT64 Cr4;
    ULONG Index;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Leaves); Index++)
        ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, Leaves[Index], 0, &Before[Index]), S_OK);
    if ((Before[1].Ecx & HV_TEST_CPUID_XSAVE) == 0)
    {
        skip("The processor has no XSAVE\n");
        DeleteGuest(&Guest);
        return;
    }

    /* One bit tells what the guest has in CR4 */
    ok((Before[1].Ecx & HV_TEST_CPUID_OSXSAVE) == 0, "Ecx = 0x%08x\n", Before[1].Ecx);
    Cr4 = GetRegister(&Guest, WHvX64RegisterCr4);
    ok_hr(SetRegister(&Guest, WHvX64RegisterCr4, Cr4 | HV_TEST_CR4_OSXSAVE), S_OK);
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 1, 0, &Output), S_OK);
    ok_hex(Output.Ecx, Before[1].Ecx | HV_TEST_CPUID_OSXSAVE);
    ok_hr(SetRegister(&Guest, WHvX64RegisterCr4, Cr4), S_OK);
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 1, 0, &Output), S_OK);
    ok_hex(Output.Ecx, Before[1].Ecx);

    LoadCode(&Guest, Code, sizeof(Code));
    Runner.Guest = &Guest;
    Thread = CreateThread(NULL, 0, RunUntilExit, &Runner, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
    {
        DeleteGuest(&Guest);
        return;
    }
    while (*(volatile UCHAR *)(Guest.Memory + 0x2000) == 0 && WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
        YieldProcessor();
    ok_int(Guest.Memory[0x2000], 1);

    for (Index = 0; Index < RTL_NUMBER_OF(Leaves); Index++)
    {
        ZeroMemory(&Output, sizeof(Output));
        ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, Leaves[Index], 0, &Output), S_OK);
        if (Leaves[Index] == 1)
            Before[Index].Ecx |= HV_TEST_CPUID_OSXSAVE;
        ok(memcmp(&Output, &Before[Index], sizeof(Output)) == 0,
           "Leaf 0x%x: 0x%08x 0x%08x 0x%08x 0x%08x instead of 0x%08x 0x%08x 0x%08x 0x%08x\n",
           Leaves[Index],
           Output.Eax, Output.Ebx, Output.Ecx, Output.Edx,
           Before[Index].Eax, Before[Index].Ebx, Before[Index].Ecx, Before[Index].Edx);
    }

    *(volatile UCHAR *)(Guest.Memory + 0x2001) = 1;
    ok_int(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    CloseHandle(Thread);
    ok_int(Runner.Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_hr(WHvGetVirtualProcessorCpuidOutput(Guest.Partition, 0, 1, 0, &Output), S_OK);
    ok_hex(Output.Ecx, Before[1].Ecx & ~HV_TEST_CPUID_OSXSAVE);

    DeleteGuest(&Guest);
}

/* Offset of a component in the packed state, behind the components that are stored before it (Intel SDM volume 1, 13.4.3) */
static
ULONG
PackedOffset(
    _In_ UINT64 Components,
    _In_ ULONG Component)
{
    ULONG Offset = sizeof(XSAVE_AREA), Index;
    int Regs[4];

    for (Index = 2; Index <= Component; Index++)
    {
        if ((Components & (1ULL << Index)) == 0)
            continue;
        __cpuidex(Regs, 0xD, Index);
        if (Regs[2] & 2)
            Offset = (Offset + 63) & ~63;
        if (Index != Component)
            Offset += Regs[0];
    }
    return Offset;
}

/* The state of a processor goes in and out in the packed form that XSAVEC stores */
static
VOID
TestExtendedState(VOID)
{
    static const UCHAR Code[] =
    {
        0x31, 0xC9,                                             /* xor ecx, ecx */
        0x31, 0xD2,                                             /* xor edx, edx */
        0xB8, 0x07, 0x00, 0x00, 0x00,                           /* mov eax, 7 */
        0x0F, 0x01, 0xD1,                                       /* xsetbv */
        0xC5, 0xFE, 0x7F, 0x0C, 0x25, 0x00, 0x20, 0x00, 0x00,   /* vmovdqu [2000h], ymm1 */
        0xC5, 0xFE, 0x6F, 0x14, 0x25, 0x00, 0x21, 0x00, 0x00,   /* vmovdqu ymm2, [2100h] */
        0xE6, 0x80                                              /* out 80h, al */
    };
    /* The upper halves of the YMM registers, the mask registers, both parts of the ZMM registers, and PKRU */
    static const ULONG Plain[] = { 2, 5, 6, 7, 9 };
    static DECLSPEC_ALIGN(64) UCHAR State[0x4000], Again[0x4000];
    PXSAVE_AREA Area = (PXSAVE_AREA)State, Second = (PXSAVE_AREA)Again;
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    UINT32 Needed = 0, Written = 0;
    ULONG Index, Byte, Offset, Last;
    UINT64 States;
    GUEST Guest;
    int Regs[4];

    States = GetEnabledXStateFeatures();
    if ((States & 4) == 0)
    {
        skip("The YMM registers are not there or not enabled\n");
        return;
    }
    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }

    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, 64, &Needed),
          WHV_E_INSUFFICIENT_BUFFER);
    ok(Needed >= sizeof(XSAVE_AREA) && Needed <= sizeof(State), "Needed = %u\n", Needed);
    FillMemory(State, sizeof(State), 0xCC);
    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, sizeof(State), &Written),
          S_OK);
    ok_int(Written, Needed);
    ok(Written < sizeof(State) && State[Written] == 0xCC, "The state is longer than %u\n", Written);
    ok((Area->Header.CompactionMask >> 63) == 1, "CompactionMask = 0x%I64x\n", Area->Header.CompactionMask);
    ok((Area->Header.CompactionMask & States) == States, "CompactionMask = 0x%I64x, states 0x%I64x\n",
       Area->Header.CompactionMask, States);
    ok((Area->Header.Mask & ~Area->Header.CompactionMask) == 0, "Mask = 0x%I64x\n", Area->Header.Mask);
    ok_int(Area->LegacyState.ControlWord, 0x37F);
    ok_int(Area->LegacyState.MxCsr, 0x1F80);
    if ((Area->Header.CompactionMask >> 63) == 0)
        Area->Header.CompactionMask = States | (1ULL << 63);

    Last = 1;
    for (Index = 2; Index < 63; Index++)
    {
        if (Area->Header.CompactionMask & (1ULL << Index))
            Last = Index;
    }
    __cpuidex(Regs, 0xD, Last);
    ok_int(Written, PackedOffset(Area->Header.CompactionMask, Last) + Regs[0]);

    /* Every register gets a value of its own */
    Area->Header.Mask = 3;
    for (Byte = 0; Byte < sizeof(Area->LegacyState.XmmRegisters); Byte++)
        ((PUCHAR)Area->LegacyState.XmmRegisters)[Byte] = (UCHAR)(Byte * 7 + 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Plain); Index++)
    {
        if ((States & (1ULL << Plain[Index])) == 0)
            continue;
        __cpuidex(Regs, 0xD, Plain[Index]);
        Offset = PackedOffset(Area->Header.CompactionMask, Plain[Index]);
        Area->Header.Mask |= 1ULL << Plain[Index];
        ZeroMemory(State + Offset, Regs[0]);
        for (Byte = 0; Byte < (ULONG)(Plain[Index] == 9 ? 4 : Regs[0]); Byte++)
            State[Offset + Byte] = (UCHAR)(Byte * 5 + Plain[Index]);
    }
    ok_hr(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, Written), S_OK);

    ZeroMemory(Again, sizeof(Again));
    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, Again, sizeof(Again), &Written),
          S_OK);
    ok_int(Written, Needed);
    ok((Second->Header.Mask & Area->Header.Mask) == Area->Header.Mask, "Mask = 0x%I64x, set 0x%I64x\n",
       Second->Header.Mask, Area->Header.Mask);

    /* The guest stores YMM1 and loads YMM2 */
    LoadCode(&Guest, Code, sizeof(Code));
    EnterLongMode(&Guest);
    ok_hr(SetRegister(&Guest, WHvX64RegisterCr4, GetRegister(&Guest, WHvX64RegisterCr4) | 0x40600), S_OK);
    for (Byte = 0; Byte < 32; Byte++)
        Guest.Memory[0x2100 + Byte] = (UCHAR)(0xE0 - Byte);
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok(memcmp(Guest.Memory + 0x2000, &Area->LegacyState.XmmRegisters[1], 16) == 0, "The guest has another XMM1\n");
    ok(memcmp(Guest.Memory + 0x2010, State + sizeof(XSAVE_AREA) + 16, 16) == 0, "The guest has another upper half of YMM1\n");

    ZeroMemory(Again, sizeof(Again));
    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, Again, sizeof(Again), &Written),
          S_OK);
    ok((Second->Header.CompactionMask >> 63) == 1, "CompactionMask = 0x%I64x\n", Second->Header.CompactionMask);
    CopyMemory(&Area->LegacyState.XmmRegisters[2], Guest.Memory + 0x2100, 16);
    CopyMemory(State + sizeof(XSAVE_AREA) + 32, Guest.Memory + 0x2110, 16);
    /* A 256-bit load clears the rest of the register */
    if (States & 0x40)
        ZeroMemory(State + PackedOffset(Area->Header.CompactionMask, 6) + 2 * 32, 32);
    ok(memcmp(Area->LegacyState.XmmRegisters, Second->LegacyState.XmmRegisters, sizeof(Area->LegacyState.XmmRegisters)) == 0,
       "The XMM registers are different\n");
    for (Index = 0; Index < RTL_NUMBER_OF(Plain); Index++)
    {
        if ((States & (1ULL << Plain[Index])) == 0)
            continue;
        __cpuidex(Regs, 0xD, Plain[Index]);
        Offset = PackedOffset(Area->Header.CompactionMask, Plain[Index]);
        ok(memcmp(State + Offset, Again + Offset, Regs[0]) == 0, "Component %lu at %lu is different\n", Plain[Index], Offset);
    }

    /* A component that is absent has its initial state */
    Area->Header.Mask &= ~4ULL;
    ok_hr(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, Needed), S_OK);
    ok_hr(SetRegister(&Guest, WHvX64RegisterRip, CODE_ADDRESS), S_OK);
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ZeroMemory(Again, 16);
    ok(memcmp(Guest.Memory + 0x2010, Again, 16) == 0, "The guest has an upper half of YMM1\n");

    /* States that do not hold together are refused and change nothing */
    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, Again, sizeof(Again), &Written),
          S_OK);
    CopyMemory(State, Again, sizeof(State));
    FillMemory(Area->LegacyState.XmmRegisters, 16, 0x5A);
    ok(FAILED(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, Needed - 1)),
       "A state that is cut off was taken\n");
    ok(FAILED(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, 512)),
       "A state without its header was taken\n");
    Area->Header.CompactionMask &= ~4ULL;
    Area->Header.Mask |= 4;
    ok(FAILED(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, Needed)),
       "A component without a place was taken\n");
    Area->Header.CompactionMask |= 4 | (1ULL << 62);
    Area->Header.Mask |= 1ULL << 62;
    ok(FAILED(WHvSetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, Needed)),
       "A component that does not exist was taken\n");
    ok_hr(WHvGetVirtualProcessorState(Guest.Partition, 0, WHvVirtualProcessorStateTypeXsaveState, State, sizeof(State), &Written),
          S_OK);
    ok(memcmp(State, Again, Needed) == 0, "The state changed\n");

    DeleteGuest(&Guest);
}

/* Monitors unmap ranges without knowing whether anything was mapped there, as QEMU does for flash memory */
static
VOID
TestUnmap(VOID)
{
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
        return;

    ok_hr(WHvUnmapGpaRange(Guest.Partition, 0x200000, 0x3000), S_OK);
    ok_hr(WHvUnmapGpaRange(Guest.Partition, ROM_ADDRESS - 0x1000, 0x3000), S_OK);
    /* The range is free again */
    ok_hr(WHvMapGpaRange(Guest.Partition, Guest.Rom, ROM_ADDRESS, 0x1000, WHvMapGpaRangeFlagRead), S_OK);
    ok_hr(WHvUnmapGpaRange(Guest.Partition, ROM_ADDRESS, 0x1000), S_OK);
    ok_hr(WHvUnmapGpaRange(Guest.Partition, ROM_ADDRESS, 0x1000), S_OK);
    ok(FAILED(WHvUnmapGpaRange(Guest.Partition, 0x200800, 0x1000)), "A range that is not page aligned was unmapped\n");
    DeleteGuest(&Guest);
}

/* Kernels also touch registers that the local APIC of this processor does not have, such as the ones at 500h */
static
VOID
TestLocalApicRegisters(VOID)
{
    static const UCHAR Code[] =
    {
        0xBB, 0x00, 0x00, 0xE0, 0xFE,                               /* mov ebx, 0FEE00000h */
        0xC7, 0x83, 0xF0, 0x00, 0x00, 0x00, 0xFF, 0x01, 0x00, 0x00, /* mov dword ptr [rbx+0F0h], 1FFh */
        0xC7, 0x83, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, /* mov dword ptr [rbx+500h], 10000h */
        0x8B, 0x8B, 0x00, 0x05, 0x00, 0x00,                         /* mov ecx, [rbx+500h] */
        0x8B, 0x93, 0xF0, 0x00, 0x00, 0x00,                         /* mov edx, [rbx+0F0h] */
        0xE6, 0x80                                                  /* out 80h, al */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, TRUE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Code, sizeof(Code));
    EnterLongMode(&Guest);

    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64IoPortAccess);
    ok_int(Exit.IoPortAccess.PortNumber, 0x80);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdx), 0x1FF);
    DeleteGuest(&Guest);
}

/* The guest and its owner both see what the other one wrote to the system call MSRs */
static
VOID
TestSyscallMsrs(VOID)
{
    static const UCHAR Write[] =
    {
        0x66, 0xB9, 0x83, 0x00, 0x00, 0xC0, /* mov ecx, C0000083h (CSTAR) */
        0x66, 0xB8, 0x34, 0x12, 0xF0, 0xDE, /* mov eax, DEF01234h */
        0x66, 0xBA, 0xBC, 0x7A, 0x00, 0x00, /* mov edx, 00007ABCh */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x82, 0x00, 0x00, 0xC0, /* mov ecx, C0000082h (LSTAR) */
        0x66, 0xB8, 0x44, 0x33, 0x22, 0x11, /* mov eax, 11223344h */
        0x66, 0xBA, 0xFF, 0x7F, 0x00, 0x00, /* mov edx, 00007FFFh */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x83, 0x00, 0x00, 0xC0, /* mov ecx, C0000083h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC6,                   /* mov esi, eax */
        0x66, 0x89, 0xD7,                   /* mov edi, edx */
        0x66, 0xB9, 0x82, 0x00, 0x00, 0xC0, /* mov ecx, C0000082h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC3,                   /* mov ebx, eax */
        0x66, 0x89, 0xD5,                   /* mov ebp, edx */
        0xF4                                /* hlt */
    };
    static const UCHAR Read[] =
    {
        0x66, 0xB9, 0x83, 0x00, 0x00, 0xC0, /* mov ecx, C0000083h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC6,                   /* mov esi, eax */
        0x66, 0x89, 0xD7,                   /* mov edi, edx */
        0xF4                                /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Write, sizeof(Write));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRsi), (int)0xDEF01234);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdi), 0x7ABC);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbx), 0x11223344);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbp), 0x7FFF);
    ok(GetRegister(&Guest, WHvX64RegisterCstar) == 0x00007ABCDEF01234ULL, "CSTAR is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterCstar));
    ok(GetRegister(&Guest, WHvX64RegisterLstar) == 0x00007FFF11223344ULL, "LSTAR is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterLstar));

    ok_hr(SetRegister(&Guest, WHvX64RegisterCstar, 0x0000111122223333ULL), S_OK);
    LoadCode(&Guest, Read, sizeof(Read));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRsi), 0x22223333);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdi), 0x1111);
    ok(GetRegister(&Guest, WHvX64RegisterLstar) == 0x00007FFF11223344ULL, "LSTAR is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterLstar));

    DeleteGuest(&Guest);
}

/* STAR and SFMASK keep the guest's values whether or not they equal the ones of the system that runs it */
static
VOID
TestSyscallTargetAndMask(VOID)
{
    static const UCHAR Change[] =
    {
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h (STAR) */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xD6,                   /* mov esi, edx */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h (SFMASK) */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC7,                   /* mov edi, eax */
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h */
        0x66, 0x31, 0xC0,                   /* xor eax, eax */
        0x66, 0xBA, 0x08, 0x00, 0x1B, 0x00, /* mov edx, 001B0008h */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h */
        0x66, 0xB8, 0x00, 0x77, 0x04, 0x00, /* mov eax, 00047700h */
        0x66, 0x31, 0xD2,                   /* xor edx, edx */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xD3,                   /* mov ebx, edx */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC5,                   /* mov ebp, eax */
        0xF4                                /* hlt */
    };
    static const UCHAR Restore[] =
    {
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h */
        0x66, 0x31, 0xC0,                   /* xor eax, eax */
        0x66, 0xBA, 0x10, 0x00, 0x23, 0x00, /* mov edx, 00230010h */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h */
        0x66, 0xB8, 0x00, 0x47, 0x00, 0x00, /* mov eax, 00004700h */
        0x66, 0x31, 0xD2,                   /* xor edx, edx */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xD3,                   /* mov ebx, edx */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC5,                   /* mov ebp, eax */
        0xF4                                /* hlt */
    };
    static const UCHAR Read[] =
    {
        0x66, 0xB9, 0x81, 0x00, 0x00, 0xC0, /* mov ecx, C0000081h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xD6,                   /* mov esi, edx */
        0x66, 0xB9, 0x84, 0x00, 0x00, 0xC0, /* mov ecx, C0000084h */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC7,                   /* mov edi, eax */
        0xF4                                /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }

    /* The values a 64-bit Windows kernel uses */
    ok_hr(SetRegister(&Guest, WHvX64RegisterStar, 0x0023001000000000ULL), S_OK);
    ok_hr(SetRegister(&Guest, WHvX64RegisterSfmask, 0x4700), S_OK);
    LoadCode(&Guest, Change, sizeof(Change));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRsi), 0x00230010);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdi), 0x4700);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbx), 0x001B0008);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbp), 0x47700);
    ok(GetRegister(&Guest, WHvX64RegisterStar) == 0x001B000800000000ULL, "STAR is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterStar));
    ok(GetRegister(&Guest, WHvX64RegisterSfmask) == 0x47700, "SFMASK is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterSfmask));

    LoadCode(&Guest, Restore, sizeof(Restore));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbx), 0x00230010);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbp), 0x4700);
    ok(GetRegister(&Guest, WHvX64RegisterStar) == 0x0023001000000000ULL, "STAR is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterStar));
    ok(GetRegister(&Guest, WHvX64RegisterSfmask) == 0x4700, "SFMASK is 0x%I64x\n", GetRegister(&Guest, WHvX64RegisterSfmask));

    ok_hr(SetRegister(&Guest, WHvX64RegisterStar, 0x0013000800000000ULL), S_OK);
    ok_hr(SetRegister(&Guest, WHvX64RegisterSfmask, 0x300), S_OK);
    LoadCode(&Guest, Read, sizeof(Read));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRsi), 0x00130008);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRdi), 0x300);

    DeleteGuest(&Guest);
}

/* A guest that is offered the branch history control can turn it on */
static
VOID
TestBranchHistoryControl(VOID)
{
    static const UCHAR Query[] =
    {
        0x66, 0xB8, 0x07, 0x00, 0x00, 0x00, /* mov eax, 7 */
        0x66, 0x31, 0xC9,                   /* xor ecx, ecx */
        0x0F, 0xA2,                         /* cpuid */
        0x66, 0x89, 0xC6,                   /* mov esi, eax */
        0x66, 0xB8, 0x07, 0x00, 0x00, 0x00, /* mov eax, 7 */
        0x66, 0xB9, 0x02, 0x00, 0x00, 0x00, /* mov ecx, 2 */
        0x0F, 0xA2,                         /* cpuid */
        0x66, 0x89, 0xD7,                   /* mov edi, edx */
        0xF4                                /* hlt */
    };
    static const UCHAR Control[] =
    {
        0x66, 0xB9, 0x48, 0x00, 0x00, 0x00, /* mov ecx, 48h (SPEC_CTRL) */
        0x66, 0xB8, 0x00, 0x04, 0x00, 0x00, /* mov eax, 400h (BHI_DIS_S) */
        0x66, 0x31, 0xD2,                   /* xor edx, edx */
        0x0F, 0x30,                         /* wrmsr */
        0x66, 0x31, 0xC0,                   /* xor eax, eax */
        0x0F, 0x32,                         /* rdmsr */
        0x66, 0x89, 0xC3,                   /* mov ebx, eax */
        0xF4                                /* hlt */
    };
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    GUEST Guest;

    if (!CreateGuest(&Guest, FALSE))
    {
        DeleteGuest(&Guest);
        return;
    }
    LoadCode(&Guest, Query, sizeof(Query));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    if (GetRegister(&Guest, WHvX64RegisterRsi) < 2 || (GetRegister(&Guest, WHvX64RegisterRdi) & 0x10) == 0)
    {
        skip("The branch history control is not offered\n");
        DeleteGuest(&Guest);
        return;
    }

    LoadCode(&Guest, Control, sizeof(Control));
    Run(&Guest, &Exit);
    ok_int(Exit.ExitReason, WHvRunVpExitReasonX64Halt);
    ok_int((int)GetRegister(&Guest, WHvX64RegisterRbx), 0x400);

    DeleteGuest(&Guest);
}

START_TEST(RunVirtualProcessor)
{
    BOOL Present = FALSE;
    UINT32 Written = 0;

    ok_hr(WHvGetCapability(WHvCapabilityCodeHypervisorPresent, &Present, sizeof(Present), &Written), S_OK);
    ok_int(Written, sizeof(Present));
    if (!Present)
    {
        skip("The hypervisor is not there or not enabled\n");
        return;
    }

    TestPortAndHalt();
    TestMemoryAndCpuid();
    TestInterrupt();
    TestInterruptFromAnotherThread();
    TestTerminateWhileHalted();
    TestEferWrites();
    TestLongMode();
    TestEferInLongMode();
    TestCpuidStates();
    TestCpuidTopology();
    TestCpuidWhileRunning();
    TestExtendedState();
    TestUnmap();
    TestLocalApicRegisters();
    TestSyscallMsrs();
    TestSyscallTargetAndMask();
    TestBranchHistoryControl();
}
