/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the calls modules get when processes and threads start and end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ntdll/start.h"

static PFAKE_MODULE Program;
static CONTEXT FirstContext;

static void Start(void)
{
    ResetStart();
    Program = AddProgram();
}
/* A process that runs, with the loader lock free */
static void StartRunning(void)
{
    Start();
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrpInitializeTls() == STATUS_SUCCESS);
    LdrpInLdrInit = FALSE;
}
static NTSTATUS Run(PCONTEXT Context)
{
    NTSTATUS Status;

    RtlEnterCriticalSection(&LdrpLoaderLock);
    Status = LdrpRunInitializeRoutines(Context);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrpCurrentDllInitializer == NULL && World.ActiveContext == NULL);
    HOST_CHECK(LdrpTopLevelDllBeingLoadedTeb == NULL);
    return Status;
}
static void Finish(void)
{
    ULONG i;

    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0 && World.PebLock.RecursionCount == 0);
    CurrentTeb = NULL;
    LdrpFreeTls();
    for (i = 0; i < ModuleCount; i++) LdrpReleaseTlsData(Modules[i].Entry);
    FreeModules();
    HOST_CHECK_MSG(World.Blocks == 0, "%ld blocks are left", (long)World.Blocks);
}
static PFAKE_MODULE AddRunning(CHAR Letter)
{
    PFAKE_MODULE Module = AddModule(Letter);

    SetReady(Module);
    return Module;
}
static PFAKE_MODULE AddRunningWithTls(CHAR Letter)
{
    PFAKE_MODULE Module = AddRunning(Letter);

    AddTls(Module, 8, 8, 0);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrpHandleTlsData(Module->Entry) == STATUS_SUCCESS);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    return Module;
}

static void TestLoad(void)
{
    PFAKE_MODULE First, Second, Resources;

    StartRunning();
    First = AddModule('A');
    AddTls(First, 8, 0, 0);
    Resources = AddModule('R');
    Resources->Entry->Flags &= ~LDRP_IMAGE_DLL;
    Second = AddModule('B');
    HOST_CHECK(Run(NULL) == STATUS_SUCCESS);
    CHECK_LOG("a1 A1 B1 ");
    HOST_CHECK(First->Entry->Flags & LDRP_PROCESS_ATTACH_CALLED && Second->Entry->Flags & LDRP_PROCESS_ATTACH_CALLED);
    HOST_CHECK(!(Resources->Entry->Flags & LDRP_PROCESS_ATTACH_CALLED));
    HOST_CHECK(First->Entry->DdagNode->State == LdrModulesReadyToRun && Second->Entry->DdagNode->State == LdrModulesReadyToRun);
    HOST_CHECK(Resources->Entry->DdagNode->State == LdrModulesReadyToRun);
    HOST_CHECK(Run(NULL) == STATUS_SUCCESS);
    CHECK_LOG("");
    Finish();
}

static NTSTATUS PostImportStatus;
static NTSTATUS WINAPI PostImport(void)
{
    Note("post ");
    return PostImportStatus;
}

/* The modules the program imports get the context of the first thread; kernel32 is asked before all of them */
static void TestProcessStart(void)
{
    PFAKE_MODULE Import, Other;

    Start();
    AddTls(Program, 8, 0, 0);
    Import = AddModule('A');
    Import->Entry->ProcessStaticImport = 1;
    Other = AddModule('B');
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrpInitializeTls() == STATUS_SUCCESS);
    Kernel32ProcessInitPostImportFunction = PostImport;
    Program->Entry->EntryPoint = ModuleEntry;
    HOST_CHECK(Run(&FirstContext) == STATUS_SUCCESS);
    LdrpInLdrInit = FALSE;
    CHECK_LOG("post A1* B1* p1 ");
    HOST_CHECK(Kernel32ProcessInitPostImportFunction == NULL);
    HOST_CHECK(Program->Entry->DdagNode->State == LdrModulesReadyToRun && Other->Entry->DdagNode->State == LdrModulesReadyToRun);
    HOST_CHECK(!(Program->Entry->Flags & LDRP_PROCESS_ATTACH_CALLED));
    Finish();

    Start();
    AddModule('A');
    PostImportStatus = STATUS_DLL_NOT_FOUND;
    Kernel32ProcessInitPostImportFunction = PostImport;
    HOST_CHECK(Run(&FirstContext) == STATUS_DLL_NOT_FOUND);
    CHECK_LOG("post ");
    Finish();
}

static void TestRefusal(void)
{
    PFAKE_MODULE Module, Next;

    Start();
    AddModule('A');
    Module = AddModule('B');
    Next = AddModule('C');
    Module->Refuses = TRUE;
    HOST_CHECK(Run(NULL) == STATUS_DLL_INIT_FAILED);
    CHECK_LOG("A1 B1 ");
    HOST_CHECK((Module->Entry->Flags & (LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED)) ==
               (LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED));
    HOST_CHECK(Module->Entry->DdagNode->State == LdrModulesInitError);
    HOST_CHECK(!(Next->Entry->Flags & (LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED)));
    Finish();

    /* A module that raised gets no detach call */
    Start();
    Module = AddModule('B');
    Module->Raises = TRUE;
    HOST_CHECK(Run(NULL) == STATUS_DLL_INIT_FAILED);
    CHECK_LOG("B1 ");
    HOST_CHECK((Module->Entry->Flags & (LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED)) == LDRP_PROCESS_ATTACH_FAILED);
    Finish();
}

static void TestMany(void)
{
    ULONG i;

    Start();
    for (i = 0; i < 20; i++) AddModule('A' + i % 15);
    World.NoMemory = TRUE;
    HOST_CHECK(Run(NULL) == STATUS_NO_MEMORY);
    CHECK_LOG("");
    World.NoMemory = FALSE;
    HOST_CHECK(Run(NULL) == STATUS_SUCCESS);
    CHECK_LOG("A1 B1 C1 D1 E1 F1 G1 H1 I1 J1 K1 L1 M1 N1 O1 A1 B1 C1 D1 E1 ");
    Finish();
}

/* A module that is loaded from an entry point runs before the ones that wait, but after those it imports */
static PFAKE_MODULE Pending;
static NTSTATUS NestedStatus;

static void LoadFromEntry(ULONG Reason)
{
    PFAKE_MODULE Nested = AddModule('N');

    HOST_CHECK(LdrpCurrentDllInitializer == Modules[1].Entry);
    if (Pending)
        HOST_CHECK(LdrpAddDependency(Nested->Entry, Pending->Entry, LoadReasonStaticDependency) == STATUS_SUCCESS);
    World.ActiveContext = NULL;
    NestedStatus = LdrpRunInitializeRoutines(NULL);
    HOST_CHECK(LdrpCurrentDllInitializer == Modules[1].Entry && LdrpTopLevelDllBeingLoadedTeb == NtCurrentTeb());
}
static void TestNested(void)
{
    PFAKE_MODULE First;

    Start();
    First = AddModule('A');
    First->OnCall = LoadFromEntry;
    AddModule('B');
    AddModule('C');
    HOST_CHECK(Run(NULL) == STATUS_SUCCESS && NestedStatus == STATUS_SUCCESS);
    CHECK_LOG("A1 N1 B1 C1 ");
    Finish();
}
static void TestNestedImport(void)
{
    PFAKE_MODULE First;

    Start();
    First = AddModule('A');
    First->OnCall = LoadFromEntry;
    AddModule('B');
    Pending = AddModule('C');
    HOST_CHECK(Run(NULL) == STATUS_SUCCESS && NestedStatus == STATUS_SUCCESS);
    CHECK_LOG("A1 C1 N1 B1 ");
}
static void TestNestedImportFails(void)
{
    PFAKE_MODULE First;

    Start();
    First = AddModule('A');
    First->OnCall = LoadFromEntry;
    AddModule('B');
    Pending = AddModule('C');
    Pending->Refuses = TRUE;
    HOST_CHECK(Run(NULL) == STATUS_DLL_INIT_FAILED && NestedStatus == STATUS_DLL_INIT_FAILED);
    CHECK_LOG("A1 C1 B1 ");
}

/* Every module that is ready is told, in memory order, the program last and only through its callbacks */
static void TestThreadStart(void)
{
    PFAKE_MODULE Module;
    PTEB Teb;

    StartRunning();
    AddRunningWithTls('A');
    AddRunning('B')->Entry->Flags |= LDRP_DONT_CALL_FOR_THREADS;
    AddRunning('C')->Entry->EntryPoint = NULL;
    AddRunning('D')->Entry->Flags &= ~LDRP_PROCESS_ATTACH_CALLED;
    AddRunning('E')->Entry->Flags &= ~LDRP_IMAGE_DLL;
    AddRunning('F')->Entry->DdagNode->State = LdrModulesInitializing;
    AddRunning('G')->Raises = TRUE;
    Module = AddRunning('H');
    AddTls(Program, 8, 0, 0);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrpHandleTlsData(Program->Entry) == STATUS_SUCCESS);
    RtlLeaveCriticalSection(&LdrpLoaderLock);

    CurrentTeb = Teb = StartThread();
    LdrpInitializeThread(NULL);
    CHECK_LOG("fls+ a2 A2 G2 H2 p2 ");
    HOST_CHECK(Teb->FlsData != NULL && Teb->ActivationContextStackPointer != NULL && Teb->ThreadLocalStoragePointer != NULL);
    HOST_CHECK(Module->Entry->Flags & LDRP_PROCESS_ATTACH_CALLED);

    Teb->TlsExpansionSlots = RtlAllocateHeap(World.Peb.ProcessHeap, 0, 64);
    HOST_CHECK(LdrShutdownThread() == STATUS_SUCCESS);
    CHECK_LOG("fls1 H3 G3 a3 A3 p3 fls2 languages- actctx- arch- ");
    HOST_CHECK(Teb->ThreadLocalStoragePointer == NULL && Teb->FlsData == NULL && Teb->TlsExpansionSlots == NULL);
    HOST_CHECK(Teb->ActivationContextStackPointer == NULL && System.ActivationStacks == 0);
    Finish();
}

static void TestFiber(void)
{
    PTEB Teb;

    StartRunning();
    CurrentTeb = Teb = StartThread();
    LdrpInitializeThread(NULL);
    Teb->HasFiberData = TRUE;
    Teb->NtTib.FiberData = RtlAllocateHeap(World.Peb.ProcessHeap, 0, 64);
    HOST_CHECK(LdrShutdownThread() == STATUS_SUCCESS);
    HOST_CHECK(Teb->NtTib.FiberData == NULL);
    Finish();

    /* The version of the TIB shares the field and is nobody's memory */
    StartRunning();
    CurrentTeb = Teb = StartThread();
    LdrpInitializeThread(NULL);
    Teb->NtTib.FiberData = BAD;
    HOST_CHECK(LdrShutdownThread() == STATUS_SUCCESS);
    HOST_CHECK(Teb->NtTib.FiberData == BAD);
    Finish();
}

/* THREAD_CREATE_FLAGS_SKIP_THREAD_ATTACH: the modules do not see the thread, neither at its start nor at its end */
static void TestHiddenThread(void)
{
    PTEB Teb;

    StartRunning();
    AddRunningWithTls('A');
    CurrentTeb = Teb = StartThread();
    Teb->SkipThreadAttach = 1;
    LdrpInitializeThread(NULL);
    CHECK_LOG("fls+ ");
    HOST_CHECK(Teb->FlsData != NULL && Teb->ActivationContextStackPointer != NULL && Teb->ThreadLocalStoragePointer == NULL);
    HOST_CHECK(LdrShutdownThread() == STATUS_SUCCESS);
    CHECK_LOG("fls1 fls2 languages- actctx- arch- ");
    Finish();
}

static void MemoryComesBack(void)
{
    if (System.Delays == 3)
        World.NoMemory = FALSE;
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
}
static void TestThreadWithoutMemory(void)
{
    StartRunning();
    AddRunningWithTls('A');
    CurrentTeb = StartThread();
    World.NoMemory = TRUE;
    System.OnDelay = MemoryComesBack;
    LdrpInitializeThread(NULL);
    CHECK_LOG("fls+ a2 A2 ");
    CHECK_VALUE(System.Delays, 3);
    HOST_CHECK(System.LastDelay == -3000000);
    LdrShutdownThread();
    Finish();
}

static void EndProcess(ULONG Reason) { LdrpShutdownInProgress = TRUE; }

/* The end of the process overtakes the start of a thread */
static void TestThreadTooLate(void)
{
    StartRunning();
    AddRunningWithTls('A')->OnCall = EndProcess;
    AddRunning('B');
    CurrentTeb = StartThread();
    LdrpInitializeThread(NULL);
    CHECK_LOG("fls+ a2 A2 ");
    LdrShutdownThread();
    CHECK_LOG("fls1 fls2 languages- actctx- arch- ");
    CurrentTeb = StartThread();
    LdrpInitializeThread(NULL);
    CHECK_LOG("fls+ ");
    HOST_CHECK(CurrentTeb->ThreadLocalStoragePointer == NULL);
    LdrShutdownThread();
    Finish();
}

static VOID NTAPI ProcessDying(void)
{
    HOST_CHECK(LdrpShutdownInProgress && LdrpShutdownThreadId == World.Teb.RealClientId.UniqueThread);
    Note("dying ");
}

/* Backwards, also the modules that want no thread calls, and none that did not get its process attach */
static void TestShutdown(void)
{
    StartRunning();
    AddRunningWithTls('A');
    AddRunning('B')->Entry->Flags |= LDRP_DONT_CALL_FOR_THREADS;
    AddRunning('C')->Entry->Flags &= ~LDRP_PROCESS_ATTACH_CALLED;
    AddRunning('D')->Raises = TRUE;
    AddTls(Program, 8, 0, 0);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrpHandleTlsData(Program->Entry) == STATUS_SUCCESS);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    g_ShimsEnabled = TRUE;
    g_pfnSE_ProcessDying = RtlEncodeSystemPointer(ProcessDying);
    World.Teb.FlsData = RtlpAllocateFlsData();
    HOST_CHECK(LdrShutdownProcess() == STATUS_SUCCESS);
    CHECK_LOG("fls+ dying fls1 D0! B0! a0 A0! p0 ");
    HOST_CHECK(World.Peb.Ldr->ShutdownInProgress && World.Peb.Ldr->ShutdownThreadId == LdrpShutdownThreadId);
    HOST_CHECK(LdrShutdownProcess() == STATUS_SUCCESS);
    CHECK_LOG("");
    Finish();
}

/* A callback would read the storage the thread does not have */
static void TestShutdownWithoutTls(void)
{
    StartRunning();
    AddRunningWithTls('A');
    CurrentTeb = StartThread();
    HOST_CHECK(LdrShutdownProcess() == STATUS_SUCCESS);
    CHECK_LOG("fls1(null) A0! ");
    Finish();
}

int main(void)
{
    RUN(TestLoad);
    RUN(TestProcessStart);
    RUN(TestRefusal);
    RUN(TestMany);
    RUN(TestNested);
    RUN(TestNestedImport);
    RUN(TestNestedImportFails);
    RUN(TestThreadStart);
    RUN(TestFiber);
    RUN(TestHiddenThread);
    RUN(TestThreadWithoutMemory);
    RUN(TestThreadTooLate);
    RUN(TestShutdown);
    RUN(TestShutdownWithoutTls);
    return HOST_CHECK_DONE();
}
