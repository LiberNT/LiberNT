/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the thread local storage of modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ntdll/start.h"

static PUCHAR BlockIn(PTEB Teb, PFAKE_MODULE Module)
{
    PVOID *Blocks = (PVOID *)Teb->ThreadLocalStoragePointer;

    HOST_CHECK_MSG(Blocks != NULL, "thread without a vector for module %c", Module->Letter);
    return Blocks ? Blocks[*IndexOf(Module)] : NULL;
}

/* The thread has a block of its own with the data of the module */
static void CheckBlock(PTEB Teb, PFAKE_MODULE Module)
{
    PIMAGE_TLS_DIRECTORY64 Tls = TlsOf(Module);
    ULONG Raw = (ULONG)(Tls->EndAddressOfRawData - Tls->StartAddressOfRawData), i, Wrong = 0;
    PUCHAR Block = BlockIn(Teb, Module);

    HOST_CHECK_MSG(Block != NULL, "thread without a block of module %c", Module->Letter);
    if (!Block)
        return;
    for (i = 0; i < Raw + Tls->SizeOfZeroFill; i++) Wrong += Block[i] != (i < Raw ? Module->Letter : 0);
    HOST_CHECK_MSG(Wrong == 0, "%lu wrong bytes in the block of module %c", (unsigned long)Wrong, Module->Letter);
}

static void AllocateFor(PTEB Teb)
{
    CurrentTeb = Teb;
    HOST_CHECK(LdrpAllocateTls() == STATUS_SUCCESS);
    CurrentTeb = NULL;
}
static void FreeFor(PTEB Teb)
{
    CurrentTeb = Teb;
    LdrpFreeTls();
    HOST_CHECK(NtCurrentTeb()->ThreadLocalStoragePointer == NULL);
    CurrentTeb = NULL;
}
static void Finish(void)
{
    ULONG i;

    for (i = 0; i < ModuleCount; i++) LdrpReleaseTlsData(Modules[i].Entry);
    FreeModules();
    HOST_CHECK_MSG(World.Blocks == 0, "%ld blocks are left", (long)World.Blocks);
    HOST_CHECK(System.OpenThreads == 0 && System.OpenObjects == 0);
}
static PFAKE_MODULE LoadTls(CHAR Letter, ULONG RawSize, ULONG ZeroSize, ULONG AlignmentCode)
{
    PFAKE_MODULE Module = AddModule(Letter);

    AddTls(Module, RawSize, ZeroSize, AlignmentCode);
    HOST_CHECK(LdrpHandleTlsData(Module->Entry) == STATUS_SUCCESS);
    return Module;
}
static void Start(void)
{
    ResetStart();
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrpInitializeTls() == STATUS_SUCCESS);
    LdrpInLdrInit = FALSE;
    RtlEnterCriticalSection(&LdrpLoaderLock);
}

/* The modules that are there when the process starts get their indices in load order */
static void TestStart(void)
{
    PFAKE_MODULE Program, Plain, First, Second;

    ResetStart();
    Program = AddProgram();
    AddTls(Program, 0x20, 0x10, 0);
    Plain = AddModule('N');
    First = AddModule('A');
    AddTls(First, 5, 0, 0);
    Second = AddModule('B');
    AddTls(Second, 0, 0x40, 0);
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrpInitializeTls() == STATUS_SUCCESS);
    LdrpInLdrInit = FALSE;

    CHECK_VALUE(*IndexOf(Program), 0);
    CHECK_VALUE(*IndexOf(First), 1);
    CHECK_VALUE(*IndexOf(Second), 2);
    HOST_CHECK(Plain->Entry->TlsIndex == 0);
    HOST_CHECK(Program->Entry->TlsIndex == 0xFFFF && First->Entry->TlsIndex == 0xFFFF && Second->Entry->TlsIndex == 0xFFFF);
    CheckBlock(&World.Teb, Program);
    CheckBlock(&World.Teb, First);
    CheckBlock(&World.Teb, Second);
    FreeFor(&World.Teb);
    Finish();
}

/* Without a TLS module no thread has a vector. The first one that is loaded gives all of them one. */
static void TestFirstModule(void)
{
    PTEB Running, Fresh;
    PFAKE_MODULE Module;

    Start();
    HOST_CHECK(World.Teb.ThreadLocalStoragePointer == NULL);
    Running = StartThread();
    AllocateFor(Running);
    HOST_CHECK(Running->ThreadLocalStoragePointer == NULL);
    Fresh = StartThread();
    Module = LoadTls('A', 0x18, 8, 0);
    CheckBlock(&World.Teb, Module);
    CheckBlock(Running, Module);
    AllocateFor(Fresh);
    CheckBlock(Fresh, Module);
    HOST_CHECK(BlockIn(Running, Module) != BlockIn(&World.Teb, Module) && BlockIn(Running, Module) != BlockIn(Fresh, Module));
    FreeFor(&World.Teb);
    FreeFor(Running);
    FreeFor(Fresh);
    Finish();
}

/* Loading goes on while other threads read, so what a thread took from its vector stays valid until it ends */
static void TestGrowth(void)
{
    PTEB Running;
    PFAKE_MODULE First, Later[16];
    PVOID *Vector, Block;
    ULONG i;

    Start();
    Running = StartThread();
    First = LoadTls('A', 0x10, 0, 0);
    AllocateFor(Running);
    Vector = (PVOID *)Running->ThreadLocalStoragePointer;
    Block = BlockIn(Running, First);
    *(PUCHAR)Block = 0x55;
    for (i = 0; i < RTL_NUMBER_OF(Later); i++)
    {
        Later[i] = LoadTls('B' + i, 0x10 + i, i, 0);
        CHECK_VALUE(*IndexOf(Later[i]), i + 1);
        CheckBlock(&World.Teb, Later[i]);
        CheckBlock(Running, Later[i]);
        HOST_CHECK(BlockIn(Running, First) == Block && *(PUCHAR)Block == 0x55);
        HOST_CHECK(Vector[*IndexOf(First)] == Block);
    }
    FreeFor(Running);
    FreeFor(&World.Teb);
    Finish();
}

/* A thread that started but did not get to its own allocation must not lose blocks */
static void TestThreadInBetween(void)
{
    PFAKE_MODULE First, Second;
    PTEB Fresh;

    Start();
    First = LoadTls('A', 0x10, 0, 0);
    Fresh = StartThread();
    Second = LoadTls('B', 0x10, 0, 0);
    AllocateFor(Fresh);
    CheckBlock(Fresh, First);
    CheckBlock(Fresh, Second);
    FreeFor(Fresh);
    FreeFor(&World.Teb);
    Finish();
}

/* The alignment is a section alignment code in the characteristics of the directory, and at least 16 bytes */
static void TestAlignment(void)
{
    PFAKE_MODULE Module;
    PTEB Threads[4];
    ULONG Code, i;

    for (Code = 0; Code <= 14; Code++)
    {
        SIZE_T Alignment = max(Code ? 1 << (Code - 1) : 1, 16);

        Start();
        Module = LoadTls('A', 0x30, 0x21, Code);
        for (i = 0; i < RTL_NUMBER_OF(Threads); i++) AllocateFor(Threads[i] = StartThread());
        HOST_CHECK_MSG((ULONG_PTR)BlockIn(&World.Teb, Module) % Alignment == 0, "code %lu", (unsigned long)Code);
        CheckBlock(&World.Teb, Module);
        for (i = 0; i < RTL_NUMBER_OF(Threads); i++)
        {
            HOST_CHECK_MSG((ULONG_PTR)BlockIn(Threads[i], Module) % Alignment == 0, "code %lu, thread %lu", (unsigned long)Code,
                           (unsigned long)i);
            CheckBlock(Threads[i], Module);
            FreeFor(Threads[i]);
        }
        FreeFor(&World.Teb);
        Finish();
    }
}

/* After an unload new threads have no block for the module, and another module can come */
static void TestUnload(void)
{
    PFAKE_MODULE First, Second, Third;
    PTEB Before, After;

    Start();
    First = LoadTls('A', 0x10, 0, 0);
    Second = LoadTls('B', 0x20, 0, 0);
    Before = StartThread();
    AllocateFor(Before);
    LdrpReleaseTlsData(First->Entry);
    HOST_CHECK(First->Entry->TlsIndex == 0);
    memset((PUCHAR)First->Image + 0x2400, 0xEE, 0x10);
    After = StartThread();
    AllocateFor(After);
    CheckBlock(After, Second);
    HOST_CHECK(((PVOID *)After->ThreadLocalStoragePointer)[0] == NULL);
    Third = LoadTls('C', 0x30, 4, 0);
    CheckBlock(&World.Teb, Third);
    CheckBlock(Before, Third);
    CheckBlock(After, Third);
    CheckBlock(Before, Second);
    CheckBlock(After, Second);
    HOST_CHECK(*IndexOf(Third) != *IndexOf(Second));
    FreeFor(Before);
    FreeFor(After);
    FreeFor(&World.Teb);
    Finish();
}

/* The threads belong to the process, not to the user the caller impersonates; some of them are gone already */
static void TestOtherThreads(void)
{
    PFAKE_MODULE Module;
    PTEB Running, Hidden, Ended, Gone, Last;

    Start();
    LoadTls('A', 0x10, 0, 0);
    AllocateFor(Running = StartThread());
    Hidden = StartThread();
    System.Threads[1].OpenStatus = STATUS_ACCESS_DENIED;
    AllocateFor(Ended = StartThread());
    System.Threads[2].ExitStatus = STATUS_SUCCESS;
    AllocateFor(Gone = StartThread());
    System.Threads[3].TebIsGone = TRUE;
    AllocateFor(Last = StartThread());
    System.Impersonating = TRUE;
    Module = LoadTls('B', 0x10, 0, 0);
    HOST_CHECK(System.Impersonating);
    CheckBlock(Running, Module);
    CheckBlock(Last, Module);
    HOST_CHECK(Hidden->ThreadLocalStoragePointer == NULL);
    FreeFor(Running);
    FreeFor(Ended);
    FreeFor(Gone);
    FreeFor(Last);
    FreeFor(&World.Teb);
    Finish();
}

/* The module must not run when a thread has no block for it, and must be loadable later. The allocations are the module,
   then a block and a vector for each of the two threads. */
static ULONG FailAt;

static void TestNoMemory(void)
{
    PTEB Running;
    PFAKE_MODULE First, Second;
    NTSTATUS Status;

    Start();
    AllocateFor(Running = StartThread());
    First = AddModule('A');
    AddTls(First, 0x10, 0, 0);
    World.FailAfter = FailAt;
    Status = LdrpHandleTlsData(First->Entry);
    World.FailAfter = 0;
    CHECK_VALUE(Status, FailAt <= 5 ? STATUS_NO_MEMORY : STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
    {
        HOST_CHECK(First->Entry->TlsIndex == 0 && *IndexOf(First) == 0x7777);
        HOST_CHECK(LdrpHandleTlsData(First->Entry) == STATUS_SUCCESS);
    }
    CheckBlock(&World.Teb, First);
    CheckBlock(Running, First);
    Second = LoadTls('B', 0x10, 0, 0);
    CheckBlock(&World.Teb, Second);
    CheckBlock(Running, Second);
    FreeFor(Running);
    FreeFor(&World.Teb);
    Finish();
}

/* A new thread gets all of its blocks or none */
static void TestNoMemoryForThread(void)
{
    ULONG Fail;

    Start();
    LoadTls('A', 0x10, 0, 0);
    LoadTls('B', 0x10, 0, 0);
    CurrentTeb = StartThread();
    for (Fail = 1; Fail <= 3; Fail++)
    {
        World.FailAfter = Fail;
        HOST_CHECK(LdrpAllocateTls() == STATUS_NO_MEMORY && NtCurrentTeb()->ThreadLocalStoragePointer == NULL);
    }
    CurrentTeb = NULL;
    FreeFor(&World.Teb);
    Finish();
}

/* What the directory says has to lie in the image */
static void TestBadDirectory(void)
{
    static const struct { LONGLONG Start, End, Index; ULONG ZeroFill; BOOLEAN Good; } Cases[] =
    {
        { 0x2400, 0x2410, 0x2200, 0, TRUE },
        { 0x2400, 0x2400, 0x2200, 0x10, TRUE },
        { 0, 0, 0x2200, 0x10, TRUE },
        { 0x4F00, IMAGE_SIZE, IMAGE_SIZE - 4, 0, TRUE },
        { 0x2410, 0x2400, 0x2200, 0, FALSE },
        { 0x4F00, IMAGE_SIZE + 1, 0x2200, 0, FALSE },
        { -0x10, 0x10, 0x2200, 0, FALSE },
        { 0x2400, 0x2410, IMAGE_SIZE - 3, 0, FALSE },
        { 0x2400, 0x2410, -4, 0, FALSE },
        { 0x2400, 0x2410, 0x2200, 0x80000000, FALSE },
    };
    PFAKE_MODULE Module;
    PIMAGE_TLS_DIRECTORY64 Tls;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start();
        Module = AddModule('A');
        AddTls(Module, 0x10, 0, 0);
        Tls = TlsOf(Module);
        Tls->StartAddressOfRawData = (ULONG_PTR)Module->Image + Cases[i].Start;
        Tls->EndAddressOfRawData = (ULONG_PTR)Module->Image + Cases[i].End;
        Tls->AddressOfIndex = (ULONG_PTR)Module->Image + Cases[i].Index;
        Tls->SizeOfZeroFill = Cases[i].ZeroFill;
        Status = LdrpHandleTlsData(Module->Entry);
        HOST_CHECK_MSG(Status == (Cases[i].Good ? STATUS_SUCCESS : STATUS_INVALID_IMAGE_FORMAT), "case %lu: %#lx", (unsigned long)i,
                       (unsigned long)(ULONG)Status);
        HOST_CHECK(Module->Entry->TlsIndex == (Cases[i].Good ? 0xFFFF : 0));
        FreeFor(&World.Teb);
        Finish();
    }
}

/* A module that has storage keeps it, whoever asks again */
static void TestTwice(void)
{
    PFAKE_MODULE Module;
    PUCHAR Block;

    Start();
    Module = LoadTls('A', 0x10, 0, 0);
    Block = BlockIn(&World.Teb, Module);
    HOST_CHECK(LdrpHandleTlsData(Module->Entry) == STATUS_SUCCESS);
    HOST_CHECK(BlockIn(&World.Teb, Module) == Block && *IndexOf(Module) == 0);
    LdrpReleaseTlsData(Module->Entry);
    LdrpReleaseTlsData(Module->Entry);
    FreeFor(&World.Teb);
    FreeFor(&World.Teb);
    Finish();
}

int main(void)
{
    RUN(TestStart);
    RUN(TestFirstModule);
    RUN(TestGrowth);
    RUN(TestThreadInBetween);
    RUN(TestAlignment);
    RUN(TestUnload);
    RUN(TestOtherThreads);
    for (FailAt = 1; FailAt <= 6; FailAt++) RUN(TestNoMemory);
    RUN(TestNoMemoryForThread);
    RUN(TestBadDirectory);
    RUN(TestTwice);
    return HOST_CHECK_DONE();
}
