/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Order of the process list, process and trace locks of the Linux subsystem inside a PID namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/procfs.c"
#include "subsystems/linux/lxcore/ptrace.c"
#include <hostrt.h>

enum { ListClass, ProcessClass, TraceClass, OtherClass, ClassCount };

static LX_INSTANCE Instance;
static LX_NS RootNs, InnerNs, OtherNs, UserNs;
static LX_PROCESS Tracer, Tracee;
static LX_THREAD Thread;
static LX_CHILD Child;
static LX_MOUNT Mount;

static PFAST_MUTEX Held[8];
static ULONG HeldCount, OwnedAgain;
static BOOLEAN Nested[ClassCount][ClassCount];
static VOID (*Released)(PFAST_MUTEX Mutex);

static ULONG
LockClass(PFAST_MUTEX Mutex)
{
    if (Mutex == &LxProcessListLock)
        return ListClass;
    if (Mutex == &Tracer.Lock || Mutex == &Tracee.Lock)
        return ProcessClass;
    return (Mutex == &LxPtraceLock) ? TraceClass : OtherClass;
}

VOID
ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    ULONG Index;

    for (Index = 0; Index < HeldCount; Index++)
    {
        if (Held[Index] == Mutex)
            OwnedAgain++;
        else
            Nested[LockClass(Held[Index])][LockClass(Mutex)] = TRUE;
    }
    Held[HeldCount++] = Mutex;
}

VOID
ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    HOST_CHECK(HeldCount != 0 && Held[HeldCount - 1] == Mutex);
    HeldCount--;
    if (Released != NULL)
        Released(Mutex);
}

LONG
LxSignalSend(PLX_PROCESS Target, PLX_THREAD To, LONG Signal, PLX_SIGINFO Info)
{
    HOST_CHECK(HeldCount == 0);
    return 0;
}

static void
AddProcess(PLX_PROCESS Process, ULONG Pid, ULONG NsPid)
{
    Process->RefCount = 1;
    Process->Instance = &Instance;
    Process->Pid = Process->NsPid[0] = Pid;
    Process->NsPid[1] = NsPid;
    Process->PidNs = &InnerNs;
    Process->Ns[LxNsUser] = &UserNs;
    InitializeListHead(&Process->Children);
    InitializeListHead(&Process->Threads);
    InitializeListHead(&Process->Tracees);
    InsertTailList(&LxProcessList, &Process->GlobalLink);
}

static void
CheckChildren(PLX_NS View, PCSTR Expected)
{
    LX_SYNTH Synth = {0};
    LX_TEXT Text = {0};

    Mount.PidNs = View;
    Synth.Mount = &Mount;
    Synth.Pid = Synth.Tid = Tracer.Pid;
    OwnedAgain = 0;
    LxGenTaskChildren(&Tracer, &Synth, &Text);
    HOST_CHECK_MSG(OwnedAgain == 0, "a lock was taken %u times by its owner", (unsigned)OwnedAgain);
    HOST_CHECK(HeldCount == 0 && !Text.Failed && Tracer.RefCount == 1);
    HOST_CHECK_MSG(!strcmp(Text.Buffer != NULL ? Text.Buffer : "", Expected), "'%s'", Text.Buffer);
    LxFree(Text.Buffer);
}

static void
EndTracee(PFAST_MUTEX Mutex)
{
    if (Mutex != &LxPtraceLock)
        return;
    Released = NULL;
    Thread.Ptrace->Exited = TRUE;
}

static BOOLEAN
Wait(ULONG Options, PULONG Tid, PLONG Status, PULONG Uid, PBOOLEAN Trapped)
{
    BOOLEAN Any = FALSE, Found;

    Found = LxPtraceWaitFind(&Tracer, LX_P_PID, Tracee.Pid, NULL, Options, TRUE, Tid, Status, Uid, Trapped, &Any);
    HOST_CHECK(Any && HeldCount == 0);
    return Found;
}

static void
Trace(void)
{
    LX_CALL Call = {0};
    PLX_PTRACE Ptrace;
    ULONG Tid, Uid;
    LONG Status;
    BOOLEAN Trapped;

    Call.Process = &Tracer;
    HOST_CHECK(LxPtraceAttach(&Call, &Thread, &Tracee, TRUE, 0, 0) == 0);
    Ptrace = Thread.Ptrace;
    HOST_CHECK(Ptrace != NULL && Ptrace->RefCount == 2 && UserNs.RefCount == 1);

    LxPtraceSetMessage(&Thread, 0x12345678ABCDULL, FALSE);
    HOST_CHECK(Ptrace->Message == 0x12345678ABCDULL);
    LxPtraceSetMessage(&Thread, Tracee.Pid, TRUE);
    HOST_CHECK(Ptrace->Message == 2);
    HOST_CHECK(Ptrace->RefCount == 2);

    Ptrace->Stopped = TRUE;
    Ptrace->Report = LX_SIGTRAP;
    HOST_CHECK(Wait(LX_WEXITED | LX_WNOWAIT, &Tid, &Status, &Uid, &Trapped));
    HOST_CHECK(Tid == 2 && Status == ((LX_SIGTRAP << 8) | 0x7F) && Uid == 1000 && Trapped);
    HOST_CHECK(Ptrace->RefCount == 2 && Ptrace->Report == LX_SIGTRAP);

    Released = EndTracee;
    HOST_CHECK(Wait(LX_WEXITED, &Tid, &Status, &Uid, &Trapped));
    HOST_CHECK(Tid == 2 && Trapped && Released == NULL);
    HOST_CHECK_MSG(Ptrace->RefCount == 2, "%d references are left of a tracee that is still listed", (int)Ptrace->RefCount);
    HOST_CHECK(!IsListEmpty(&Tracer.Tracees));

    LxPtraceReference(Ptrace);
    Ptrace->ExitStatus = 0x700;
    HOST_CHECK(Wait(LX_WEXITED, &Tid, &Status, &Uid, &Trapped));
    HOST_CHECK(Tid == 2 && Status == 0x700 && Uid == 1000 && !Trapped);
    HOST_CHECK(Ptrace->RefCount == 2 && IsListEmpty(&Tracer.Tracees));

    LxPtraceSetMessage(&Thread, Tracee.Pid, TRUE);
    Thread.Ptrace = NULL;
    LxPtraceSetMessage(&Thread, Tracee.Pid, TRUE);
    HOST_CHECK(HeldCount == 0);
}

int
main(void)
{
    ULONG Outer, Inner;
    static const char *const Names[] = { "process list", "process", "trace" };

    InitializeListHead(&LxProcessList);
    LxNsInitialize();
    LxPtraceInitialize();
    Instance.RootNs[LxNsPid] = &RootNs;
    RootNs.Instance = InnerNs.Instance = OtherNs.Instance = &Instance;
    RootNs.Kind = InnerNs.Kind = OtherNs.Kind = LxNsPid;
    InnerNs.Parent = OtherNs.Parent = &RootNs;
    InnerNs.Level = OtherNs.Level = 1;
    UserNs.Instance = &Instance;
    UserNs.Kind = LxNsUser;
    UserNs.RefCount = 1;
    Tracer.Cred.CapEffective = 1ULL << LX_CAP_SYS_PTRACE;
    AddProcess(&Tracer, 10, 1);
    AddProcess(&Tracee, 11, 2);
    Tracee.Cred.Uid[0] = 1000;
    Thread.Process = &Tracee;
    Thread.Tid = Thread.NsTid[0] = 11;
    Thread.NsTid[1] = 2;
    InsertTailList(&Tracee.Threads, &Thread.Link);
    Child.Pid = Tracee.Pid;
    Child.Lx = &Tracee;
    InsertTailList(&Tracer.Children, &Child.Link);

    CheckChildren(&RootNs, "11 ");
    CheckChildren(NULL, "11 ");
    CheckChildren(&InnerNs, "2 ");
    CheckChildren(&OtherNs, "");
    Trace();
    HOST_CHECK(LxGlobalToNrIn(&InnerNs, 11) == 2);

    HOST_CHECK(Nested[ListClass][ProcessClass] && Nested[ProcessClass][TraceClass]);
    for (Outer = 0; Outer < OtherClass; Outer++)
    {
        for (Inner = 0; Inner < Outer; Inner++)
            HOST_CHECK_MSG(!Nested[Outer][Inner], "the %s lock is taken inside the %s lock", Names[Inner], Names[Outer]);
    }
    return HOST_CHECK_DONE();
}
