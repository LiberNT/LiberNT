/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     An alert by thread ID sent while the thread changes another of its flags is kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/thrdctrl.c"
#include "ntos/ps/psw32callout.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x4000
#define THREAD_BYTES (4 * PAGE)
#define FLAGS_END ((FIELD_OFFSET(KTHREAD, ThreadFlags) + sizeof(LONG) + 15) & ~15)
#define OTHER_FLAGS 0x4000

KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = 1;
ULONG KiCyclesPerClockQuantum;
PKNODE KeNodeBlock[KI_MAX_NUMA_NODES];
UCHAR KeNumberNodes = 1;

static ULONG64 Pcr[0x2000];
static PUCHAR Pages;
static PETHREAD Thread;
static EPROCESS Process;
static ULONG Alerts;

VOID FASTCALL KiExitDispatcher(KIRQL OldIrql)
{
    HostIrql = OldIrql;
}

/* Only the start of the thread, up to its flags, is read-only: another processor alerts the thread just before the store */
static BOOLEAN AlertBeforeStore(PVOID Address)
{
    KIRQL Irql = HostIrql;

    if (Address != (PVOID)&Thread->Tcb.ThreadFlags || Alerts != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Alerts++;
    HOST_CHECK(KeAlertThreadByThreadId(&Thread->Tcb) == FALSE);
    HostIrql = Irql;
    return TRUE;
}

static VOID Arm(VOID)
{
    HostFaultHook = AlertBeforeStore;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
}

static VOID Reset(LONG Flags)
{
    HostFaultHook = NULL;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) == 0);
    Thread->Tcb.ThreadFlags = Flags;
    Alerts = 0;
    HostIrql = PASSIVE_LEVEL;
}

static VOID CheckAlertKept(const char *What)
{
    HOST_CHECK_MSG(Alerts == 1, "%s: %u alerts sent", What, Alerts);
    HOST_CHECK_MSG(Thread->Tcb.AlertedByThreadId == 1, "%s: the alert was lost, flags %#x", What, Thread->Tcb.ThreadFlags);
    HOST_CHECK_MSG((Thread->Tcb.ThreadFlags & OTHER_FLAGS) == OTHER_FLAGS, "%s: flags %#x", What, Thread->Tcb.ThreadFlags);
}

/* The callout for the thread: it arms the page once the window manager has taken the thread */
static NTSTATUS NTAPI Win32Callout(PVOID Context, PVOID Operation, PVOID Parameters)
{
    PW32_THREAD_CALLOUT Starting = Parameters;

    HOST_CHECK((ULONG_PTR)Operation == W32CalloutThread && Starting->Thread == Thread && Starting->Event == W32_THREAD_STARTING);
    Arm();
    return STATUS_SUCCESS;
}

static UCHAR CalloutBlock[16] __attribute__((aligned(16)));
PEX_CALLBACK_ROUTINE_BLOCK NTAPI ExReferenceCallBackBlock(PEX_CALLBACK Callback) { return (PVOID)CalloutBlock; }
VOID NTAPI ExDereferenceCallBackBlock(PEX_CALLBACK Callback, PEX_CALLBACK_ROUTINE_BLOCK Block) { HOST_CHECK(Block == (PVOID)CalloutBlock); }
PEX_CALLBACK_FUNCTION NTAPI ExGetCallBackBlockRoutine(PEX_CALLBACK_ROUTINE_BLOCK Block) { return Win32Callout; }
PVOID NTAPI ExGetCallBackBlockContext(PEX_CALLBACK_ROUTINE_BLOCK Block) { return NULL; }

int main(void)
{
    BOOLEAN Enable;

    Pages = mmap(NULL, THREAD_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED && sizeof(*Thread) <= THREAD_BYTES - PAGE);
    Thread = (PETHREAD)(Pages + PAGE - FLAGS_END);
    ((PKIPCR)Pcr)->Self = (PVOID)Pcr;
    ((PKIPCR)Pcr)->CurrentPrcb = &((PKIPCR)Pcr)->Prcb;
    ((PKIPCR)Pcr)->Prcb.CurrentThread = &Thread->Tcb;
    HostUseProcessorBlock(Pcr);
    Thread->Tcb.Header.Type = ThreadObject;
    Thread->Tcb.State = Running;
    Thread->Tcb.ApcState.Process = &Process.Pcb;
#ifdef KTHREAD_AFFINITY_EX
    KiAttachThreadAffinity(&Thread->Tcb, calloc(1, sizeof(KI_THREAD_AFFINITY)));
#endif
#ifdef KPROCESS_AFFINITY_EX
    KiAttachProcessAffinity(&Process.Pcb, calloc(1, sizeof(KI_PROCESS_AFFINITY)));
#endif

    for (Enable = FALSE; Enable <= TRUE; Enable++)
    {
        Reset(OTHER_FLAGS);
        Thread->Tcb.EnableStackSwap = !Enable;
        Arm();
        HOST_CHECK(KeSetKernelStackSwapEnable(Enable) == !Enable);
        CheckAlertKept(Enable ? "stack swap on" : "stack swap off");
        HOST_CHECK(Thread->Tcb.EnableStackSwap == Enable);
    }

    Reset(OTHER_FLAGS);
    Thread->Tcb.Teb = (PVOID)Pcr;
    Thread->Tcb.LargeStack = TRUE;
    Process.Win32Process = (PVOID)Pcr;
    PspWin32Callout.RoutineBlock.Object = CalloutBlock;
    HOST_CHECK(PsConvertToGuiThread() == STATUS_SUCCESS);
    CheckAlertKept("GUI thread");
    HOST_CHECK(Thread->Tcb.GuiThread == 1);

    Reset(OTHER_FLAGS);
    InitializeListHead(&Process.Pcb.ThreadListHead);
    Process.Pcb.DisableBoost = -1;
    Process.Pcb.AutoAlignment = -1;
    Process.Pcb.DisableQuantum = -1;
    Thread->Tcb.State = Initialized;
    Arm();
    KeStartThread(&Thread->Tcb);
    CheckAlertKept("thread start");
    HOST_CHECK(Thread->Tcb.DisableBoost == 1 && Thread->Tcb.AutoAlignment == 1 && Thread->Tcb.DisableQuantum == 1);
    HOST_CHECK(Process.Pcb.StackCount == 1);

    Reset(0);
    InitializeListHead(&Process.Pcb.ThreadListHead);
    Process.Pcb.DisableBoost = 0;
    Process.Pcb.AutoAlignment = 0;
    Process.Pcb.DisableQuantum = 0;
    KeStartThread(&Thread->Tcb);
    HOST_CHECK(Thread->Tcb.ThreadFlags == 0);

    return HOST_CHECK_DONE();
}
