/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stopping the machine for the debugger, and turning it on and off
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "kdpriv.h"
#ifdef KDBG
#include "../kdbg/kdb.h"
#include "../kdbg/kdbbreak.h"
#endif
#define NDEBUG
#include <debug.h>

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Stops the machine so that this processor can talk to the host: every other
 * processor is frozen and the debug link is taken. The value returned has to
 * be handed back to KdExitDebugger(), which is what lets the others run again.
 */
BOOLEAN
NTAPI
KdEnterDebugger(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ PKEXCEPTION_FRAME ExceptionFrame)
{
    BOOLEAN Enable;

    /* After a failed freeze nobody talks to the host: the owner of the stop goes on alone */
    if (KiHasFreezeFailure())
    {
        if (!KiIsBugCheckEntryOwner(KeGetCurrentPrcb()))
        {
            for (;;)
                HalHaltSystem();
        }
        return FALSE;
    }

    /* How long the machine is held is discounted from what it measures */
    KdTimerStart = KeQueryPerformanceCounter(NULL);

    /* Only one processor may be running while the host is being served */
    Enable = KeFreezeExecution(TrapFrame, ExceptionFrame);
    if (KiHasFreezeFailure())
        return Enable;

    KdpPortLock();
    KdEnteredDebugger = TRUE;
    if (KdpPrintDeferred && KdDebuggerEnabled)
        KdpShowPrintLog();

    return Enable;
}

/*
 * Lets the machine go again.
 */
VOID
NTAPI
KdExitDebugger(
    _In_ BOOLEAN Enable)
{
    if (KiHasFreezeFailure())
    {
        if (!KiIsBugCheckEntryOwner(KeGetCurrentPrcb()))
        {
            for (;;)
                HalHaltSystem();
        }
        return;
    }

    KdEnteredDebugger = FALSE;
    KdpPortUnlock();

    /* Add what this stop cost to what every later measurement discounts */
    KdTimerStop = KeQueryPerformanceCounter(NULL);
    if (KdTimerStop.QuadPart > KdTimerStart.QuadPart)
    {
        KdTimerDifference.QuadPart +=
            KdTimerStop.QuadPart - KdTimerStart.QuadPart;
    }

    KeThawExecution(Enable);
#ifdef KDBG
    KdbReleaseBreakPointPages();
#endif

    /* Only now: a frozen processor may hold a lock the display driver needs to get its picture back */
    InbvRestoreDriverDisplay();
}

/*
 * Turns the debugger back on. Enabling is counted, so a debugger disabled
 * twice has to be enabled twice.
 */
NTSTATUS
NTAPI
KdEnableDebuggerWithLock(
    _In_ BOOLEAN NeedLock)
{
    NTSTATUS Status = STATUS_SUCCESS;

    /* A debugger that was never set up has nothing to turn on */
    if (KdPitchDebugger || !KdpDebuggerStructuresInitialized)
        return STATUS_DEBUGGER_INACTIVE;

    /* Once the system has forbidden it, it stays forbidden */
    if (KdBlockEnable)
        return STATUS_ACCESS_DENIED;

    if (NeedLock)
        KdpPortLock();

    if (KdDisableCount == 0)
    {
        /* Nothing had turned it off */
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        KdDisableCount--;

        if (KdDisableCount == 0)
        {
            KdDebuggerEnabled = TRUE;
            KdPreviouslyEnabled = TRUE;
            KiDebugRoutine = KdpTrap;
            MmWriteableSharedUserData->KdDebuggerEnabled = TRUE;
        }
    }

    if (NeedLock)
        KdpPortUnlock();

    return Status;
}

/*
 * Turns the debugger off. Whether that is safe at all is the architecture's
 * to say: a breakpoint still written into memory would fire with nobody to
 * answer for it.
 */
NTSTATUS
NTAPI
KdDisableDebuggerWithLock(
    _In_ BOOLEAN NeedLock)
{
    NTSTATUS Status;

    if (KdPitchDebugger || !KdpDebuggerStructuresInitialized)
        return STATUS_DEBUGGER_INACTIVE;

    if (KdBlockEnable)
        return STATUS_ACCESS_DENIED;

    Status = KdpAllowDisable();
    if (!NT_SUCCESS(Status))
        return Status;

    if (NeedLock)
        KdpPortLock();

    if (KdDisableCount == 0)
    {
        KdDebuggerEnabled = FALSE;
        KiDebugRoutine = KdpStub;
        MmWriteableSharedUserData->KdDebuggerEnabled = FALSE;
    }

    KdDisableCount++;

    if (NeedLock)
        KdpPortUnlock();

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdEnableDebugger(VOID)
{
    return KdEnableDebuggerWithLock(TRUE);
}

NTSTATUS
NTAPI
KdDisableDebugger(VOID)
{
    DPRINT1("Debugger turned off by the caller at %p\n", _ReturnAddress());
    return KdDisableDebuggerWithLock(TRUE);
}

/*
 * Re-reads whether a host is on the other end. The answer is kept up to date
 * by every exchange, so this only looks for news: a host that answers a poll
 * is certainly there, while silence is not proof that it has gone.
 */
BOOLEAN
NTAPI
KdRefreshDebuggerNotPresent(VOID)
{
    BOOLEAN Enable;

    if (!KdDebuggerEnabled || !KdpDebuggerStructuresInitialized)
    {
        KdDebuggerNotPresent = TRUE;
        return TRUE;
    }

    Enable = KdEnterDebugger(NULL, NULL);
    if (KiHasFreezeFailure())
        return TRUE;

    if (KdpPollBreakInWithPortLock())
        KdDebuggerNotPresent = FALSE;

    KdExitDebugger(Enable);

    return KdDebuggerNotPresent;
}

/*
 * The only option the published interface has. The block is whatever the
 * caller last set, unless its high bit is set: that one is never taken back.
 */
NTSTATUS
NTAPI
KdChangeOption(
    _In_ KD_OPTION Option,
    _In_opt_ ULONG InBufferBytes,
    _In_ PVOID InBuffer,
    _In_opt_ ULONG OutBufferBytes,
    _Out_ PVOID OutBuffer,
    _Out_opt_ PULONG OutBufferNeeded)
{
    if (KdPitchDebugger)
        return STATUS_DEBUGGER_INACTIVE;

    if (Option != KD_OPTION_SET_BLOCK_ENABLE)
        return STATUS_INVALID_INFO_CLASS;

    if ((InBufferBytes != sizeof(BOOLEAN)) ||
        (InBuffer == NULL) ||
        (OutBufferBytes != 0) ||
        (OutBuffer != NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (OutBufferNeeded != NULL)
        *OutBufferNeeded = 0;

    if ((KdBlockEnable & KDP_BLOCK_ENABLE_PERMANENT) != 0)
        return STATUS_ACCESS_DENIED;

    KdBlockEnable = *(PBOOLEAN)InBuffer;
    return STATUS_SUCCESS;
}

typedef struct _KDP_POWER_HANDLER
{
    LIST_ENTRY Link;
    PVOID Handler;
    PVOID Context;
} KDP_POWER_HANDLER, *PKDP_POWER_HANDLER;

static LIST_ENTRY KdpPowerHandlers = { &KdpPowerHandlers, &KdpPowerHandlers };
static KSPIN_LOCK KdpPowerHandlerLock;

/* TODO: the registered handlers are not called on a power transition of the debug hardware */
NTSTATUS
NTAPI
KdRegisterPowerHandler(
    _In_ PVOID Handler,
    _In_opt_ PVOID Context,
    _Out_ PVOID *Registration)
{
    PKDP_POWER_HANDLER Entry;
    KIRQL OldIrql;

    Entry = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Entry), 'oIdK');
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Entry->Handler = Handler;
    Entry->Context = Context;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&KdpPowerHandlerLock);
    InsertTailList(&KdpPowerHandlers, &Entry->Link);
    KeReleaseSpinLock(&KdpPowerHandlerLock, OldIrql);

    *Registration = Entry;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdDeregisterPowerHandler(
    _In_ PVOID Registration)
{
    PKDP_POWER_HANDLER Found = NULL;
    PLIST_ENTRY Link;
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&KdpPowerHandlerLock);
    for (Link = KdpPowerHandlers.Flink; Link != &KdpPowerHandlers; Link = Link->Flink)
    {
        if (Link == Registration)
        {
            Found = CONTAINING_RECORD(Link, KDP_POWER_HANDLER, Link);
            RemoveEntryList(Link);
            break;
        }
    }
    KeReleaseSpinLock(&KdpPowerHandlerLock, OldIrql);

    if (Found == NULL)
        return STATUS_NOT_FOUND;

    ExFreePoolWithTag(Found, 'oIdK');
    return STATUS_SUCCESS;
}

/*
 * The debug hardware is going to sleep or has just woken up.
 */
NTSTATUS
NTAPI
KdPowerTransition(
    _In_ DEVICE_POWER_STATE NewState)
{
    if (NewState == PowerDeviceD0)
        return KdpDebugLink->D0();

    if (NewState == PowerDeviceD3)
        return KdpDebugLink->D3();

    return STATUS_INVALID_PARAMETER;
}

VOID
NTAPI
KdAcquireDebuggerLock(
    _Out_ PKIRQL OldIrql)
{
    KeRaiseIrql(DISPATCH_LEVEL, OldIrql);
    KeAcquireSpinLockAtDpcLevel(&KdpDebuggerLock);
}

VOID
NTAPI
KdReleaseDebuggerLock(
    _In_ KIRQL OldIrql)
{
    KeReleaseSpinLockFromDpcLevel(&KdpDebuggerLock);
    KeLowerIrql(OldIrql);
}

#define KDP_POWER_TRANSITION_FORCE 0x40000000
#define KDP_POWER_TRANSITION_FLAGS 0xE0000000

NTSTATUS
NTAPI
KdPowerTransitionEx(
    _In_ DEVICE_POWER_STATE NewState,
    _In_ BOOLEAN AcquireLock)
{
    ULONG State = (ULONG)NewState & ~KDP_POWER_TRANSITION_FLAGS;
    KIRQL OldIrql = PASSIVE_LEVEL;
    BOOLEAN Lowered = FALSE;
    NTSTATUS Status;

    if (KdPitchDebugger)
        return STATUS_SUCCESS;

    if (!KdDebuggerEnabled && !((ULONG)NewState & KDP_POWER_TRANSITION_FORCE))
        return STATUS_SUCCESS;

    if (AcquireLock)
    {
        if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        {
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            Lowered = TRUE;
        }

        KeAcquireSpinLockAtDpcLevel(&KdpDebuggerLock);
    }

    /* TODO: the flags above the state are not told to the debug link */
    if (State == PowerDeviceD0)
        Status = KdpDebugLink->D0();
    else if (State >= PowerDeviceD1 && State <= PowerDeviceD3)
        Status = KdpDebugLink->D3();
    else
        Status = STATUS_INVALID_PARAMETER;

    if (AcquireLock)
    {
        KeReleaseSpinLockFromDpcLevel(&KdpDebuggerLock);
        if (Lowered) KeLowerIrql(OldIrql);
    }

    return Status;
}

BOOLEAN KdEventLoggingPresent;

VOID
NTAPI
KdSetEventLoggingPresent(
    _In_ BOOLEAN Present)
{
    /* TODO: nothing reads whether event logging is present */
    KdEventLoggingPresent = Present;
}

/*
 * The host asked the machine to crash. It is told nothing further, because
 * there is nothing further to tell.
 */
VOID
NTAPI
KdpCauseBugCheck(
    _In_ PDBGKD_MANIPULATE_STATE64 State)
{
    UNREFERENCED_PARAMETER(State);

    KeBugCheckEx(MANUALLY_INITIATED_CRASH, 0, 0, 0, 0);
}

/* SYSTEM DEBUG CONTROL *******************************************************/

static
NTSTATUS
KdpSysDebugCopyVirtual(
    _In_ PSYSDBG_VIRTUAL Request,
    _In_ BOOLEAN Write,
    _Out_ PULONG Length)
{
    /* The request names the machine's address and the caller's own buffer */
    return KdpCopyMemoryChunks((ULONG64)(ULONG_PTR)Request->Address,
                               Request->Buffer,
                               Request->Request,
                               0,
                               Write ? MMDBG_COPY_WRITE : 0,
                               Length);
}

static
NTSTATUS
KdpSysDebugCopyPhysical(
    _In_ PSYSDBG_PHYSICAL Request,
    _In_ BOOLEAN Write,
    _Out_ PULONG Length)
{
    ULONG Flags = MMDBG_COPY_PHYSICAL | MMDBG_COPY_CACHED;

    if (Write)
        Flags |= MMDBG_COPY_WRITE;

    return KdpCopyMemoryChunks((ULONG64)Request->Address.QuadPart,
                               Request->Buffer,
                               Request->Request,
                               0,
                               Flags,
                               Length);
}

/*
 * The parts of the system debug interface that only the debugger can answer.
 * Everything here reads or writes the machine itself, which is why the caller
 * must already be in the kernel: a user-mode caller is refused, as it is by
 * the system call that leads here.
 */
NTSTATUS
NTAPI
KdSystemDebugControl(
    _In_ SYSDBG_COMMAND Command,
    _In_reads_bytes_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_opt_ PULONG ReturnLength,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    NTSTATUS Status;
    ULONG Length = 0;

    if (!KdDebuggerEnabled || KdPitchDebugger || KdDebuggerNotPresent)
    {
        return STATUS_DEBUGGER_INACTIVE;
    }

    switch ((ULONG)Command)
    {
        case SysDbgQueryVersion:

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (OutputBufferLength < sizeof(DBGKD_GET_VERSION64))
            {
                if (ReturnLength != NULL)
                    *ReturnLength = sizeof(DBGKD_GET_VERSION64);

                return STATUS_BUFFER_TOO_SMALL;
            }

            KdpSysGetVersion((PDBGKD_GET_VERSION64)OutputBuffer);
            Length = sizeof(DBGKD_GET_VERSION64);
            Status = STATUS_SUCCESS;
            break;

        case SysDbgReadVirtual:
        case SysDbgWriteVirtual:

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_VIRTUAL))
                return STATUS_INFO_LENGTH_MISMATCH;

            Status = KdpSysDebugCopyVirtual((PSYSDBG_VIRTUAL)InputBuffer,
                                            (Command == SysDbgWriteVirtual),
                                            &Length);
            break;

        case SysDbgReadPhysical:
        case SysDbgWritePhysical:

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_PHYSICAL))
                return STATUS_INFO_LENGTH_MISMATCH;

            Status = KdpSysDebugCopyPhysical((PSYSDBG_PHYSICAL)InputBuffer,
                                             (Command == SysDbgWritePhysical),
                                             &Length);
            break;

        case SysDbgReadControlSpace:
        case SysDbgWriteControlSpace:
        {
            PSYSDBG_CONTROL_SPACE Request = (PSYSDBG_CONTROL_SPACE)InputBuffer;

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_CONTROL_SPACE))
                return STATUS_INFO_LENGTH_MISMATCH;

            if (Command == SysDbgReadControlSpace)
            {
                Status = KdpSysReadControlSpace(Request->Processor,
                                                Request->Address,
                                                Request->Buffer,
                                                Request->Request,
                                                &Length);
            }
            else
            {
                Status = KdpSysWriteControlSpace(Request->Processor,
                                                 Request->Address,
                                                 Request->Buffer,
                                                 Request->Request,
                                                 &Length);
            }
            break;
        }

        case SysDbgReadIoSpace:
        case SysDbgWriteIoSpace:
        {
            PSYSDBG_IO_SPACE Request = (PSYSDBG_IO_SPACE)InputBuffer;

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_IO_SPACE))
                return STATUS_INFO_LENGTH_MISMATCH;

            if (Command == SysDbgReadIoSpace)
            {
                Status = KdpSysReadIoSpace(Request->InterfaceType,
                                           Request->BusNumber,
                                           Request->AddressSpace,
                                           Request->Address,
                                           Request->Buffer,
                                           Request->Request,
                                           &Length);
            }
            else
            {
                Status = KdpSysWriteIoSpace(Request->InterfaceType,
                                            Request->BusNumber,
                                            Request->AddressSpace,
                                            Request->Address,
                                            Request->Buffer,
                                            Request->Request,
                                            &Length);
            }
            break;
        }

        case SysDbgReadMsr:
        case SysDbgWriteMsr:
        {
            PSYSDBG_MSR Request = (PSYSDBG_MSR)InputBuffer;

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_MSR))
                return STATUS_INFO_LENGTH_MISMATCH;

            if (Command == SysDbgReadMsr)
                Status = KdpSysReadMsr(Request->Address, &Request->Data);
            else
                Status = KdpSysWriteMsr(Request->Address, &Request->Data);

            break;
        }

        case SysDbgReadBusData:
        case SysDbgWriteBusData:
        {
            PSYSDBG_BUS_DATA Request = (PSYSDBG_BUS_DATA)InputBuffer;

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            if (InputBufferLength != sizeof(SYSDBG_BUS_DATA))
                return STATUS_INFO_LENGTH_MISMATCH;

            if (Command == SysDbgReadBusData)
            {
                Status = KdpSysReadBusData(Request->BusDataType,
                                           Request->BusNumber,
                                           Request->SlotNumber,
                                           Request->Address,
                                           Request->Buffer,
                                           Request->Request,
                                           &Length);
            }
            else
            {
                Status = KdpSysWriteBusData(Request->BusDataType,
                                            Request->BusNumber,
                                            Request->SlotNumber,
                                            Request->Address,
                                            Request->Buffer,
                                            Request->Request,
                                            &Length);
            }
            break;
        }

        case SysDbgCheckLowMemory:

            if (PreviousMode != KernelMode)
                return STATUS_NOT_IMPLEMENTED;

            Status = KdpSysCheckLowMemory(0);
            break;

#ifdef KDBG
        case 'RbdK':

            /*
             * A component adds a command of its own to the interactive
             * debugger. The length carries whether it is being removed.
             */
            Status = KdbRegisterCliCallback(InputBuffer,
                                            (BOOLEAN)InputBufferLength)
                     ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
            break;

        case 'DsoR':
        {
            /* A component hands over a stack it has already walked */
            PULONG_PTR Frames = (PULONG_PTR)InputBuffer;
            ULONG Count = InputBufferLength;
            ULONG Index;

            for (Index = 0; Index < Count; Index++)
            {
                if (Frames[Index] == 0)
                    break;

                if (!KdbSymPrintAddress((PVOID)Frames[Index], NULL))
                    KdbPrintf("<%p>\n", (PVOID)Frames[Index]);
                else
                    KdbPuts("\n");
            }

            Status = STATUS_SUCCESS;
            break;
        }
#endif

        default:
            /* TODO: 'CsoR', the system-call hook registration, has no
             * architecture-neutral home and is not served */
            Status = STATUS_INVALID_INFO_CLASS;
            break;
    }

    if (ReturnLength != NULL)
        *ReturnLength = Length;

    return Status;
}

/* EOF */
