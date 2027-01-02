/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for Alpha64
 * LICENSE:     LGPL-2.1-or-later
 * PURPOSE:     BTCpu* WoW64 bridge driving the portable x86-32 interpreter
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <winbase.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/ntndk.h>
#include <pseh/pseh2.h>
#include <libernt/wow64shared.h>
#include "x86_cpu.h"
#include "x86_jit.h"

#define WOW64X86_TLS_THREAD      2
#define WOW64X86_INT_FASTFAIL    0x29
#define WOW64X86_INT_ASSERT      0x2C
#define WOW64X86_INT_DEBUG       0x2D

typedef struct _WOW64X86_THREAD
{
    X86_CPU Cpu;
    ULONG   InService;
    BOOLEAN RaisingGuest;
} WOW64X86_THREAD, *PWOW64X86_THREAD;

#pragma pack(push, 1)
typedef struct _X86_FXSAVE
{
    USHORT ControlWord;
    USHORT StatusWord;
    UCHAR  TagWord;
    UCHAR  Reserved1;
    USHORT ErrorOpcode;
    ULONG  ErrorOffset;
    USHORT ErrorSelector;
    USHORT Reserved2;
    ULONG  DataOffset;
    USHORT DataSelector;
    USHORT Reserved3;
    ULONG  MxCsr;
    ULONG  MxCsrMask;
    UCHAR  FloatRegisters[8][16];
    UCHAR  XmmRegisters[8][16];
    UCHAR  Reserved4[224];
} X86_FXSAVE, *PX86_FXSAVE;
#pragma pack(pop)

C_ASSERT(sizeof(X86_FXSAVE) == WOW64_MAXIMUM_SUPPORTED_EXTENSION);

NTSYSAPI
NTSTATUS
NTAPI
RtlWow64GetCurrentCpuArea(
    _Out_opt_ PUSHORT Machine,
    _Out_opt_ PVOID *Context,
    _Out_opt_ PVOID *ContextEx);

NTSYSAPI
NTSTATUS
NTAPI
RtlWow64GetThreadContext(
    _In_ HANDLE ThreadHandle,
    _Inout_ PWOW64_CONTEXT ThreadContext);

NTSYSAPI
NTSTATUS
NTAPI
RtlWow64SetThreadContext(
    _In_ HANDLE ThreadHandle,
    _In_ PWOW64_CONTEXT ThreadContext);

NTSTATUS
WINAPI
Wow64SystemServiceEx(
    _In_ UINT Number,
    _In_ PUINT Arguments);

static UCHAR *X86BopCode;

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
    if (Reason == DLL_PROCESS_ATTACH)
        LdrDisableThreadCalloutsForDll(Instance);
    return TRUE;
}

static
DECLSPEC_NORETURN
VOID
X86Fatal(
    _In_ NTSTATUS Status,
    _In_ PCSTR Message)
{
    DbgPrint("WOW64X86: %s: %08lx\n", Message, Status);
    NtTerminateProcess(NtCurrentProcess(), Status);
    for (;;) NtYieldExecution();
}

static
PWOW64X86_THREAD
X86CurrentThread(VOID)
{
    return (PWOW64X86_THREAD)NtCurrentTeb()->TlsSlots[WOW64X86_TLS_THREAD];
}

static
PWOW64_CONTEXT
X86CpuArea(VOID)
{
    WOW64_CPURESERVED *Cpu = (WOW64_CPURESERVED *)NtCurrentTeb()->TlsSlots[WOW64_TLS_CPURESERVED];
    ULONG_PTR Align = __alignof__(WOW64_CONTEXT);
    if (!Cpu)
        X86Fatal(STATUS_INVALID_PARAMETER, "thread has no WoW64 CPU area");
    return (PWOW64_CONTEXT)(((ULONG_PTR)(Cpu + 1) + Align - 1) & ~(Align - 1));
}

static
VOID
X86SaveState(
    _In_ const X86_CPU *Cpu,
    _Out_ PWOW64_CONTEXT Context)
{
    PX86_FXSAVE Fx;
    ULONG i;

    Context->ContextFlags = WOW64_CONTEXT_FULL | WOW64_CONTEXT_FLOATING_POINT |
                            WOW64_CONTEXT_EXTENDED_REGISTERS | WOW64_CONTEXT_DEBUG_REGISTERS;
    Context->Eax = Cpu->gpr[X86_REG_EAX];
    Context->Ecx = Cpu->gpr[X86_REG_ECX];
    Context->Edx = Cpu->gpr[X86_REG_EDX];
    Context->Ebx = Cpu->gpr[X86_REG_EBX];
    Context->Esp = Cpu->gpr[X86_REG_ESP];
    Context->Ebp = Cpu->gpr[X86_REG_EBP];
    Context->Esi = Cpu->gpr[X86_REG_ESI];
    Context->Edi = Cpu->gpr[X86_REG_EDI];
    Context->Eip = Cpu->eip;
    Context->EFlags = Cpu->eflags;
    Context->SegCs = X86_SEG_CS;
    Context->SegDs = X86_SEG_DS;
    Context->SegEs = X86_SEG_DS;
    Context->SegSs = X86_SEG_DS;
    Context->SegGs = X86_SEG_DS;
    Context->SegFs = X86_SEG_FS;

    RtlZeroMemory(Context->ExtendedRegisters, sizeof(Context->ExtendedRegisters));
    Fx = (PX86_FXSAVE)Context->ExtendedRegisters;
    Fx->ControlWord = Cpu->fpu_cw;
    Fx->StatusWord = (USHORT)((Cpu->fpu_sw & ~0x3800u) | ((Cpu->fpu_top & 7u) << 11));
    Fx->MxCsr = Cpu->mxcsr;
    Fx->MxCsrMask = 0xFFFF;
    for (i = 0; i < 8; i++)
    {
        RtlCopyMemory(Fx->XmmRegisters[i], &Cpu->xmm[i], 16);
    }

    Context->FloatSave.ControlWord = 0xFFFF0000u | Cpu->fpu_cw;
    Context->FloatSave.StatusWord = 0xFFFF0000u | Fx->StatusWord;
    Context->FloatSave.TagWord = 0xFFFF0000u | Cpu->fpu_tw;
    Context->FloatSave.Cr0NpxState = 0;
}

static
VOID
X86LoadState(
    _Inout_ X86_CPU *Cpu,
    _In_ const WOW64_CONTEXT *Context)
{
    ULONG Flags = Context->ContextFlags;
    ULONG i;

    if ((Flags & WOW64_CONTEXT_INTEGER) == WOW64_CONTEXT_INTEGER)
    {
        Cpu->gpr[X86_REG_EAX] = Context->Eax;
        Cpu->gpr[X86_REG_ECX] = Context->Ecx;
        Cpu->gpr[X86_REG_EDX] = Context->Edx;
        Cpu->gpr[X86_REG_EBX] = Context->Ebx;
        Cpu->gpr[X86_REG_ESI] = Context->Esi;
        Cpu->gpr[X86_REG_EDI] = Context->Edi;
    }
    if ((Flags & WOW64_CONTEXT_CONTROL) == WOW64_CONTEXT_CONTROL)
    {
        Cpu->gpr[X86_REG_ESP] = Context->Esp;
        Cpu->gpr[X86_REG_EBP] = Context->Ebp;
        Cpu->eip = Context->Eip;
        Cpu->eflags = (Context->EFlags & 0x003F7FD5u) | 0x202u;
    }
    if ((Flags & WOW64_CONTEXT_EXTENDED_REGISTERS) == WOW64_CONTEXT_EXTENDED_REGISTERS)
    {
        const X86_FXSAVE *Fx = (const X86_FXSAVE *)Context->ExtendedRegisters;
        Cpu->fpu_cw = Fx->ControlWord ? Fx->ControlWord : 0x027Fu;
        Cpu->fpu_sw = Fx->StatusWord;
        Cpu->fpu_top = (uint8_t)((Fx->StatusWord >> 11) & 7u);
        Cpu->mxcsr = Fx->MxCsr ? Fx->MxCsr : 0x1F80u;
        for (i = 0; i < 8; i++)
            RtlCopyMemory(&Cpu->xmm[i], Fx->XmmRegisters[i], 16);
    }
    else if ((Flags & WOW64_CONTEXT_FLOATING_POINT) == WOW64_CONTEXT_FLOATING_POINT)
    {
        Cpu->fpu_cw = (uint16_t)(Context->FloatSave.ControlWord & 0xFFFFu);
        Cpu->fpu_sw = (uint16_t)(Context->FloatSave.StatusWord & 0xFFFFu);
        Cpu->fpu_tw = (uint16_t)(Context->FloatSave.TagWord & 0xFFFFu);
        Cpu->fpu_top = (uint8_t)((Cpu->fpu_sw >> 11) & 7u);
    }
}

static
VOID
X86LoadCpuArea(
    _Inout_ PWOW64X86_THREAD Thread,
    _In_opt_ const NTSTATUS *Status,
    _In_ ULONG BopAddr)
{
    WOW64_CONTEXT Context = *X86CpuArea();

    Context.ContextFlags = WOW64_CONTEXT_FULL |
        (Context.ContextFlags & (WOW64_CONTEXT_FLOATING_POINT | WOW64_CONTEXT_EXTENDED_REGISTERS));
    if (Status && Context.Eip == BopAddr)
    {
        Context.Eax = (ULONG)*Status;
        Context.Eip = BopAddr + 2; /* skip 'int 0x80' to 'ret' */
    }
    X86LoadState(&Thread->Cpu, &Context);
}

static
VOID
X86RaiseGuest(
    _Inout_ PWOW64X86_THREAD Thread,
    _In_ PEXCEPTION_RECORD Record)
{
    ULONG InService = Thread->InService;
    volatile BOOLEAN Raised = FALSE;
    CONTEXT Context;

    X86SaveState(&Thread->Cpu, X86CpuArea());
    Thread->InService = InService + 1;
    RtlCaptureContext(&Context);
    if (!Raised)
    {
        Raised = TRUE;
        Thread->RaisingGuest = TRUE;
        NtRaiseException(Record, &Context, TRUE);
    }
    Thread->RaisingGuest = FALSE;
    Thread->InService = InService;
    X86LoadCpuArea(Thread, NULL, 0);
}

static
BOOLEAN
X86HandleDebugService(
    _Inout_ X86_CPU *Cpu,
    _In_ ULONG NextEip)
{
    UCHAR Insn = 0;
    ULONG Length;

    _SEH2_TRY
    {
        Insn = *(volatile UCHAR *)(ULONG_PTR)NextEip;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    if (Insn != 0xCC)
        return FALSE;

    if (Cpu->gpr[X86_REG_EAX] == BREAKPOINT_PRINT)
    {
        Length = min((USHORT)Cpu->gpr[X86_REG_EDX], 512);
        _SEH2_TRY
        {
            DbgPrintEx(Cpu->gpr[X86_REG_EBX],
                       Cpu->gpr[X86_REG_EDI],
                       "%.*s",
                       Length,
                       (PCSTR)(ULONG_PTR)Cpu->gpr[X86_REG_ECX]);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
        }
        _SEH2_END;
    }

    Cpu->gpr[X86_REG_EAX] = STATUS_SUCCESS;
    Cpu->eip = NextEip + 1;
    return TRUE;
}

VOID
WINAPI
BTCpuProcessInit(VOID)
{
    WOW64INFO *Info = (WOW64INFO *)NtCurrentTeb()->TlsSlots[WOW64_TLS_WOW64INFO];
    PVOID Base = NULL;
    SIZE_T Size = PAGE_SIZE;
    ULONG OldProtect;
    NTSTATUS Status;

    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0x7FFFFFFF, &Size,
                                     MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        X86Fatal(Status, "cannot allocate syscall gate");

    X86BopCode = (UCHAR *)Base;
    X86BopCode[0] = 0xCD; /* int 0x80 */
    X86BopCode[1] = 0x80;
    X86BopCode[2] = 0xC3; /* ret */

    Status = NtProtectVirtualMemory(NtCurrentProcess(), &Base, &Size, PAGE_EXECUTE_READ, &OldProtect);
    if (!NT_SUCCESS(Status))
        X86Fatal(Status, "cannot protect syscall gate");

    if (Info)
        Info->CpuFlags |= WOW64_CPUFLAGS_SOFTWARE;
    Wow64X86JitProcessInit();
    DbgPrint("WOW64X86: BTCpuProcessInit ok bop=%p\n", X86BopCode);
}

VOID
WINAPI
BTCpuProcessTerm(
    _In_ HANDLE Process,
    _In_ BOOL After,
    _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Status);
    if (!After)
    {
        PWOW64X86_THREAD Thread = X86CurrentThread();
        if (Thread)
            Wow64X86JitLogStats(&Thread->Cpu);
    }
}

VOID
WINAPI
BTCpuThreadInit(VOID)
{
    PTEB Teb = NtCurrentTeb();
    PWOW64X86_THREAD Thread;
    uint32_t FsBase;

    Thread = (PWOW64X86_THREAD)RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Thread));
    if (!Thread)
        X86Fatal(STATUS_NO_MEMORY, "cannot allocate thread state");

    FsBase = (uint32_t)((ULONG_PTR)Teb + (LONG_PTR)Teb->WowTebOffset);
    x86_cpu_init(&Thread->Cpu, FsBase, (uint32_t)(ULONG_PTR)X86BopCode);
    Wow64X86JitThreadInit(&Thread->Cpu);
    Teb->TlsSlots[WOW64X86_TLS_THREAD] = Thread;
    DbgPrint("WOW64X86: BTCpuThreadInit ok fs_base=%08x\n", FsBase);
}

VOID
WINAPI
BTCpuThreadTerm(
    _In_ HANDLE ThreadHandle,
    _In_ LONG ExitCode)
{
    THREAD_BASIC_INFORMATION Info;
    PWOW64X86_THREAD Thread;

    UNREFERENCED_PARAMETER(ExitCode);
    if (ThreadHandle != NtCurrentThread() &&
        (!NT_SUCCESS(NtQueryInformationThread(ThreadHandle, ThreadBasicInformation, &Info, sizeof(Info), NULL)) ||
         Info.ClientId.UniqueThread != NtCurrentTeb()->ClientId.UniqueThread))
    {
        return;
    }

    Thread = X86CurrentThread();
    if (!Thread) return;
    Wow64X86JitThreadDestroy(&Thread->Cpu);
    NtCurrentTeb()->TlsSlots[WOW64X86_TLS_THREAD] = NULL;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Thread);
}

PVOID
WINAPI
BTCpuGetBopCode(VOID)
{
    return X86BopCode;
}

NTSTATUS
WINAPI
BTCpuGetContext(
    _In_ HANDLE Thread,
    _In_ HANDLE Process,
    _In_opt_ PVOID Unknown,
    _Inout_ PWOW64_CONTEXT Context)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Unknown);
    return RtlWow64GetThreadContext(Thread, Context);
}

NTSTATUS
WINAPI
BTCpuSetContext(
    _In_ HANDLE Thread,
    _In_ HANDLE Process,
    _In_opt_ PVOID Unknown,
    _In_ PWOW64_CONTEXT Context)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Unknown);
    return RtlWow64SetThreadContext(Thread, Context);
}

NTSTATUS
WINAPI
BTCpuSuspendLocalThread(
    _In_ HANDLE ThreadHandle,
    _Out_opt_ PULONG Count)
{
    return NtSuspendThread(ThreadHandle, Count);
}

static
LONG
X86FaultFilter(
    _In_ PWOW64X86_THREAD Thread,
    _In_ PEXCEPTION_POINTERS Ptrs,
    _Out_ EXCEPTION_RECORD *OutRecord)
{
    Wow64X86JitRecoverFault(&Thread->Cpu, Ptrs);
    *OutRecord = *Ptrs->ExceptionRecord;
    return EXCEPTION_EXECUTE_HANDLER;
}

VOID
WINAPI
BTCpuSimulate(VOID)
{
    PWOW64X86_THREAD Thread = X86CurrentThread();
    X86_EXIT_INFO ExitInfo;
    EXCEPTION_RECORD Record;
    BOOLEAN HostFault;

    if (!Thread)
        X86Fatal(STATUS_INVALID_THREAD, "thread has no x86 CPU");

    Thread->InService = 0;
    X86LoadCpuArea(Thread, NULL, 0);
    DbgPrint("WOW64X86: BTCpuSimulate enter eip=%08x esp=%08x eax=%08x\n",
               Thread->Cpu.eip, Thread->Cpu.gpr[X86_REG_ESP], Thread->Cpu.gpr[X86_REG_EAX]);

    for (;;)
    {
        HostFault = FALSE;
        RtlZeroMemory(&ExitInfo, sizeof(ExitInfo));

        _SEH2_TRY
        {
            x86_cpu_run(&Thread->Cpu, &ExitInfo);
        }
        _SEH2_EXCEPT(X86FaultFilter(Thread, _SEH2_GetExceptionInformation(), &Record))
        {
            HostFault = TRUE;
        }
        _SEH2_END;

        if (HostFault)
        {
            static int FaultLogCount = 0;
            if (FaultLogCount < 5)
            {
                FaultLogCount++;
                DbgPrint("WOW64X86: HostFault #%d code=%08lx eip=%08x esp=%08x eax=%08x ecx=%08x edx=%08x ebx=%08x esi=%08x edi=%08x info1=%p insns=%lu\n",
                         FaultLogCount,
                         (ULONG)Record.ExceptionCode,
                         Thread->Cpu.cur_eip,
                         Thread->Cpu.gpr[X86_REG_ESP],
                         Thread->Cpu.gpr[X86_REG_EAX],
                         Thread->Cpu.gpr[X86_REG_ECX],
                         Thread->Cpu.gpr[X86_REG_EDX],
                         Thread->Cpu.gpr[X86_REG_EBX],
                         Thread->Cpu.gpr[X86_REG_ESI],
                         Thread->Cpu.gpr[X86_REG_EDI],
                         (PVOID)Record.ExceptionInformation[1],
                         (ULONG)Thread->Cpu.insn_count);
                DbgPrint("WOW64X86: HistEIP: %08x %08x %08x %08x %08x %08x %08x %08x\n",
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 8) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 7) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 6) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 5) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 4) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 3) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 2) & 7],
                         Thread->Cpu.hist_eip[(Thread->Cpu.hist_idx - 1) & 7]);
            }
            Thread->Cpu.eip = Thread->Cpu.cur_eip;
            Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
            X86RaiseGuest(Thread, &Record);
            continue;
        }

        switch (ExitInfo.reason)
        {
            case X86_EXIT_SYSCALL:
            {
                ULONG Bop = Thread->Cpu.bop_addr;
                ULONG InService = Thread->InService;
                NTSTATUS Status;

                Thread->Cpu.eip = Bop;
                X86SaveState(&Thread->Cpu, X86CpuArea());
                Thread->InService = InService + 1;
                Status = Wow64SystemServiceEx(
                    Thread->Cpu.gpr[X86_REG_EAX],
                    (UINT *)(ULONG_PTR)(Thread->Cpu.gpr[X86_REG_ESP] + 8));
                Thread->InService = InService;
                X86LoadCpuArea(Thread, &Status, Bop);
                break;
            }

            case X86_EXIT_INT3:
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_WX86_BREAKPOINT;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                Record.NumberParameters = 1;
                Thread->Cpu.eip = ExitInfo.next_eip;
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_SINGLESTEP:
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_WX86_SINGLE_STEP;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.eip;
                Thread->Cpu.eflags &= ~X86_TF;
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_INT:
                RtlZeroMemory(&Record, sizeof(Record));
                if (ExitInfo.vector == WOW64X86_INT_DEBUG)
                {
                    if (X86HandleDebugService(&Thread->Cpu, ExitInfo.next_eip))
                        break;
                    Thread->Cpu.eip = ExitInfo.next_eip + 1;
                    Record.ExceptionCode = STATUS_WX86_BREAKPOINT;
                    Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.eip;
                    Record.NumberParameters = 1;
                    Record.ExceptionInformation[0] = Thread->Cpu.gpr[X86_REG_EAX];
                }
                else if (ExitInfo.vector == WOW64X86_INT_FASTFAIL)
                {
                    NtTerminateProcess(NtCurrentProcess(), STATUS_STACK_BUFFER_OVERRUN);
                    return;
                }
                else if (ExitInfo.vector == WOW64X86_INT_ASSERT)
                {
                    Record.ExceptionCode = STATUS_ASSERTION_FAILURE;
                    Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                }
                else
                {
                    Record.ExceptionCode = STATUS_ACCESS_VIOLATION;
                    Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                    Record.NumberParameters = 2;
                    Record.ExceptionInformation[1] = 0xFFFFFFFFu;
                }
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_DIV0:
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_INTEGER_DIVIDE_BY_ZERO;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_OVERFLOW:
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_INTEGER_OVERFLOW;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_BOUND:
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_ARRAY_BOUNDS_EXCEEDED;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                X86RaiseGuest(Thread, &Record);
                break;

            case X86_EXIT_UD:
            default:
                DbgPrint("WOW64X86: illegal instruction at %08lx (bytes: %02x %02x %02x %02x)\n",
                         (ULONG)Thread->Cpu.cur_eip,
                         *(const UCHAR *)(ULONG_PTR)Thread->Cpu.cur_eip,
                         *(const UCHAR *)(ULONG_PTR)(Thread->Cpu.cur_eip + 1),
                         *(const UCHAR *)(ULONG_PTR)(Thread->Cpu.cur_eip + 2),
                         *(const UCHAR *)(ULONG_PTR)(Thread->Cpu.cur_eip + 3));
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_ILLEGAL_INSTRUCTION;
                Record.ExceptionAddress = (PVOID)(ULONG_PTR)Thread->Cpu.cur_eip;
                X86RaiseGuest(Thread, &Record);
                break;
        }
    }
}

NTSTATUS
WINAPI
BTCpuResetToConsistentState(
    _Inout_ PEXCEPTION_POINTERS Pointers)
{
    PWOW64X86_THREAD Thread = X86CurrentThread();
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;

    if (!Thread) return STATUS_SUCCESS;
    if (Thread->RaisingGuest)
    {
        Thread->RaisingGuest = FALSE;
        if (Record->ExceptionCode == STATUS_WX86_BREAKPOINT)
            Record->ExceptionCode = STATUS_BREAKPOINT;
        else if (Record->ExceptionCode == STATUS_WX86_SINGLE_STEP)
            Record->ExceptionCode = STATUS_SINGLE_STEP;
    }
    return STATUS_SUCCESS;
}

BOOLEAN
WINAPI
BTCpuIsProcessorFeaturePresent(
    _In_ UINT Feature)
{
    switch (Feature)
    {
        case PF_COMPARE_EXCHANGE_DOUBLE:
        case PF_RDTSC_INSTRUCTION_AVAILABLE:
        case PF_MMX_INSTRUCTIONS_AVAILABLE:
        case PF_XMMI_INSTRUCTIONS_AVAILABLE:
        case PF_XMMI64_INSTRUCTIONS_AVAILABLE:
        case PF_NX_ENABLED:
        case PF_FASTFAIL_AVAILABLE:
            return TRUE;
        default:
            return FALSE;
    }
}

VOID
WINAPI
BTCpuUpdateProcessorInformation(
    _Inout_ PSYSTEM_PROCESSOR_INFORMATION Information)
{
    Information->ProcessorArchitecture = PROCESSOR_ARCHITECTURE_INTEL;
    Information->ProcessorLevel = 6;
    Information->ProcessorRevision = 0x0F01;
}

VOID WINAPI BTCpuFlushInstructionCache2(_In_ const VOID *Address, _In_ SIZE_T Size)
{
    Wow64X86JitNotifyInvalidateRange((PVOID)Address, Size);
}

VOID WINAPI BTCpuFlushInstructionCacheHeavy(_In_ const VOID *Address, _In_ SIZE_T Size)
{
    if (!Address || Size == 0) Wow64X86JitNotifyInvalidateAll();
    else Wow64X86JitNotifyInvalidateRange((PVOID)Address, Size);
}

VOID WINAPI BTCpuNotifyMemoryDirty(_In_ PVOID Address, _In_ SIZE_T Size)
{
    Wow64X86JitNotifyInvalidateRange(Address, Size);
}

VOID WINAPI BTCpuNotifyMemoryFree(_In_ PVOID Address, _In_ SIZE_T Size, _In_ ULONG FreeType, _In_ BOOL After, _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(FreeType);
    if (After && NT_SUCCESS(Status))
        Wow64X86JitNotifyInvalidateRange(Address, Size);
}

VOID WINAPI BTCpuNotifyMemoryProtect(_In_ PVOID Address, _In_ SIZE_T Size, _In_ ULONG NewProtection, _In_ BOOL After, _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(NewProtection);
    if (After && NT_SUCCESS(Status))
        Wow64X86JitNotifyInvalidateRange(Address, Size);
}

VOID WINAPI BTCpuNotifyMemoryAlloc(_In_ PVOID Address, _In_ SIZE_T Size, _In_ ULONG Type, _In_ ULONG Protection, _In_ BOOL After, _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(Address); UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Type); UNREFERENCED_PARAMETER(Protection);
    UNREFERENCED_PARAMETER(After); UNREFERENCED_PARAMETER(Status);
}

NTSTATUS WINAPI BTCpuNotifyMapViewOfSection(_In_opt_ PVOID Unknown1, _In_ PVOID Address, _In_opt_ PVOID Unknown2, _In_ SIZE_T Size, _In_ ULONG AllocationType, _In_ ULONG Protection)
{
    UNREFERENCED_PARAMETER(Unknown1); UNREFERENCED_PARAMETER(Unknown2);
    UNREFERENCED_PARAMETER(AllocationType); UNREFERENCED_PARAMETER(Protection);
    Wow64X86JitNotifyInvalidateRange(Address, Size);
    return STATUS_SUCCESS;
}

VOID WINAPI BTCpuNotifyUnmapViewOfSection(_In_ PVOID Address, _In_ BOOL After, _In_ NTSTATUS Status)
{
    if (After && NT_SUCCESS(Status))
        Wow64X86JitNotifyInvalidateAll();
}

VOID WINAPI BTCpuNotifyReadFile(_In_ HANDLE File, _In_ PVOID Address, _In_ SIZE_T Size, _In_ BOOL After, _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(File);
    if (After && NT_SUCCESS(Status))
        Wow64X86JitNotifyInvalidateRange(Address, Size);
}

VOID WINAPI BTCpuNotifyProcessExecuteFlagsChange(_In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
}
