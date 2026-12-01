/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_session.c
 * PURPOSE:     Session memory host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"
#include "ntsessionshim.h"
#include <unistd.h>

extern PVOID MmSessionBase;
extern SIZE_T MmSessionSize;

PMI_SYSTEM MiSessionTestSystem;
SESSION_TEST_UNLOAD MiSessionTestUnload;
_Thread_local PEPROCESS MiSessionTestCurrent;
volatile LONG MiSessionTestAllocations;
volatile LONG MiSessionTestFailAllocate;
LCID PsDefaultThreadLocaleId = 0x409, PsDefaultSystemLocaleId = 0x409;

static void
SessionProcessInitialize(PEPROCESS Process, PMI_PROCESS Native)
{
    RtlZeroMemory(Process, sizeof(*Process));
    RtlZeroMemory(Native, sizeof(*Native));
    Process->Pcb.Owner = Process;
    Process->References = 1;
    Process->AddressSpaceInitialized = 2;
    Process->Vm.VmWorkingSetList = Native;
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(MiSessionTestSystem, &Native->Space)));
    CHECK(Native->Space.RootFrame != MI_FRAME_INVALID && Native->Space.RootFrame != 0);
}

static void
SessionLifecycle(void)
{
    struct _EPROCESS_HOST Leader, Child, Outsider;
    MI_PROCESS Native[3];
    ULONG Id, NextId;
    PVOID Session;
    KAPC_STATE State;
    NTSTATUS Status;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Child, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    Status = MmSessionDelete(Id + 1);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    if (Status != STATUS_INVALID_PARAMETER)
        return;
    CHECK(MmSessionCreate(&NextId) == STATUS_ALREADY_COMMITTED);
    MiSessionAddProcess(&Child);
    CHECK(MmGetSessionId(&Child) == Id && Child.Session == Leader.Session);
    Session = MmGetSessionById(Id);
    CHECK(Session != NULL);
    MiSessionTestCurrent = &Outsider;
    Child.AddressSpaceInitialized = 1;
    CHECK(MmAttachSession(Session, &State) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1);
    Child.AddressSpaceInitialized = 2;
    CHECK(MmAttachSession(Session, &State) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1);
    MiSessionPublishProcess(&Child);
    CHECK(MmAttachSession(Session, &State) == STATUS_SUCCESS);
    CHECK(MiSessionTestCurrent == &Child);
    CHECK(Child.References == 2 && Child.RundownProtect.State == 2);
    MmSetSessionLocaleId(0x40C);
    CHECK(MmGetSessionLocaleId() == 0x40C);
    MmDetachSession(Session, &State);
    CHECK(MiSessionTestCurrent == &Outsider);
    CHECK(Child.References == 1 && Child.RundownProtect.State == 0);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    CHECK(Leader.Session == NULL && !(Leader.Flags & PSF_PROCESS_IN_SESSION_BIT));
    CHECK(Child.Session == Session && MmGetSessionId(&Child) == Id);
    CHECK(MmSessionDelete(Id) == STATUS_UNABLE_TO_FREE_VM);
    CHECK(MmSessionCreate(&NextId) == STATUS_SUCCESS && NextId != Id);
    CHECK(MmSessionDelete(NextId) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&Child);
    CHECK(Child.Session == NULL && !(Child.Flags & PSF_PROCESS_IN_SESSION_BIT));
    CHECK(MmGetSessionById(Id) == NULL);
    CHECK(MmAttachSession(Session, &State) == STATUS_PROCESS_IS_TERMINATING);
    MmQuitNextSession(Session);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionRemoveProcess(&Leader);
    CHECK(!Leader.Vm.Flags.SessionLeader);

    MiSessionTestCurrent = &Outsider;
    MiSessionTestFailAllocate = TRUE;
    CHECK(MmSessionCreate(&Id) == STATUS_NO_MEMORY);
    CHECK(Outsider.Session == NULL && !Outsider.Vm.Flags.SessionLeader);
    MiSessionTestFailAllocate = FALSE;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&Outsider);
    CHECK(Outsider.Session == NULL && MiSessionTestAllocations == 0);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

typedef struct _SESSION_THREAD
{
    struct _EPROCESS_HOST Process;
    MI_PROCESS Native;
    PVOID Session;
    PEPROCESS Target;
    volatile LONG *Progress;
    NTSTATUS Status;
    ULONG Id;
} SESSION_THREAD;

static void *
SessionCreateThread(void *Argument)
{
    SESSION_THREAD *Thread = Argument;

    MiSessionTestCurrent = &Thread->Process;
    Thread->Status = MmSessionCreate(&Thread->Id);
    return NULL;
}

static void
SessionCreateRace(void)
{
    SESSION_THREAD Args[4];
    pthread_t Threads[4];
    ULONG i, Winners = 0;

    for (i = 0; i < 4; i++)
    {
        SessionProcessInitialize(&Args[i].Process, &Args[i].Native);
        CHECK(pthread_create(&Threads[i], NULL, SessionCreateThread, &Args[i]) == 0);
    }
    for (i = 0; i < 4; i++)
        CHECK(pthread_join(Threads[i], NULL) == 0);
    for (i = 0; i < 4; i++)
    {
        CHECK(Args[i].Status == STATUS_SUCCESS || Args[i].Status == STATUS_INVALID_SYSTEM_SERVICE);
        if (Args[i].Status == STATUS_SUCCESS)
            Winners++;
        MiSessionRemoveProcess(&Args[i].Process);
    }
    CHECK(Winners == 1 && MiSessionTestAllocations == 0);
}

static void *
SessionAttachThread(void *Argument)
{
    SESSION_THREAD *Thread = Argument;
    KAPC_STATE State;
    ULONG i;

    MiSessionTestCurrent = &Thread->Process;
    for (i = 0; i < 256; i++)
    {
        NTSTATUS Status = MmAttachSession(Thread->Session, &State);

        CHECK(Status == STATUS_SUCCESS || Status == STATUS_PROCESS_IS_TERMINATING);
        if (NT_SUCCESS(Status))
        {
            CHECK(MiSessionTestCurrent == Thread->Target);
            CHECK(MmGetSessionId(MiSessionTestCurrent) == Thread->Id);
            MmDetachSession(Thread->Session, &State);
        }
        CHECK(MiSessionTestCurrent == &Thread->Process);
        InterlockedIncrement(Thread->Progress);
    }
    return NULL;
}

static void
SessionAttachRundown(void)
{
    struct _EPROCESS_HOST Leader, Child;
    MI_PROCESS Native[2];
    SESSION_THREAD Args[4];
    pthread_t Threads[4];
    volatile LONG Progress = 0;
    PVOID Session;
    ULONG Id, i;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Child, &Native[1]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Child);
    MiSessionAddProcess(&Child);
    MiSessionPublishProcess(&Child);
    Session = MmGetSessionById(Id);
    CHECK(Session != NULL);
    for (i = 0; i < 4; i++)
    {
        SessionProcessInitialize(&Args[i].Process, &Args[i].Native);
        Args[i].Session = Session;
        Args[i].Target = &Child;
        Args[i].Id = Id;
        Args[i].Progress = &Progress;
        CHECK(pthread_create(&Threads[i], NULL, SessionAttachThread, &Args[i]) == 0);
    }
    while (MI_ATOMIC_READ32(&Progress) < 16)
        MI_PAUSE();
    __atomic_fetch_or(&Child.RundownProtect.State, 1, __ATOMIC_SEQ_CST);
    while (MI_ATOMIC_READ32(&Child.RundownProtect.State) != 1)
        MI_PAUSE();
    MiSessionRemoveProcess(&Child);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    for (i = 0; i < 4; i++)
        CHECK(pthread_join(Threads[i], NULL) == 0);
    CHECK(Progress == 1024 && Child.References == 1 && Child.RundownProtect.State == 1);
    CHECK(MmGetSessionById(Id) == NULL);
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static VOID NTAPI
SessionTargetWoken(PVOID Context)
{
    InterlockedIncrement((volatile LONG *)Context);
}

static void
SessionTargetWake(void)
{
    struct _EPROCESS_HOST Leader, Child, Late, Outsider;
    MI_PROCESS Native[4];
    MM_SESSION_TARGET_WAIT Wait;
    volatile LONG Woken = 0;
    KAPC_STATE State;
    ULONG Id, Generation, Next;
    PVOID Session;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Child, &Native[1]);
    SessionProcessInitialize(&Late, &Native[2]);
    SessionProcessInitialize(&Outsider, &Native[3]);
    RtlZeroMemory(&Wait, sizeof(Wait));
    Wait.Routine = SessionTargetWoken;
    Wait.Context = (PVOID)&Woken;
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Child);
    MiSessionAddProcess(&Late);
    Session = MmGetSessionById(Id);
    CHECK(Session != NULL);
    MiSessionTestCurrent = &Outsider;

    CHECK(Child.AddressSpaceInitialized == 2 && Late.AddressSpaceInitialized == 2);
    CHECK(MmAttachSessionTarget(Session, &State, &Generation) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1 && Late.References == 1);

    MiSessionPublishProcess(&Late);
    CHECK(MmParkSessionTarget(Session, Generation, &Wait) == STATUS_RETRY);
    CHECK(!Wait.Parked && Woken == 0);
    CHECK(MmAttachSessionTarget(Session, &State, &Next) == STATUS_SUCCESS && Next != Generation);
    CHECK(MiSessionTestCurrent == &Late);
    MmDetachSession(Session, &State);
    CHECK(MiSessionTestCurrent == &Outsider);

    MiSessionProcessCleaned(&Late);
    CHECK(MmAttachSessionTarget(Session, &State, &Generation) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Generation == Next);
    CHECK(MmParkSessionTarget(Session, Generation, &Wait) == STATUS_PENDING && Wait.Parked);
    CHECK(MmCancelSessionTarget(Session, &Wait) && !Wait.Parked);
    CHECK(!MmCancelSessionTarget(Session, &Wait));
    CHECK(MmParkSessionTarget(Session, Generation, &Wait) == STATUS_PENDING && Wait.Parked);
    CHECK(Woken == 0);
    MiSessionPublishProcess(&Child);
    CHECK(Woken == 1 && !Wait.Parked);
    CHECK(!MmCancelSessionTarget(Session, &Wait));
    CHECK(MmAttachSessionTarget(Session, &State, &Generation) == STATUS_SUCCESS);
    CHECK(MiSessionTestCurrent == &Child);
    MmDetachSession(Session, &State);

    CHECK(MmParkSessionTarget(Session, Generation, &Wait) == STATUS_PENDING);
    MiSessionProcessCleaned(&Child);
    CHECK(Woken == 2 && !Wait.Parked);
    CHECK(MmAttachSessionTarget(Session, &State, &Generation) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MmParkSessionTarget(Session, Generation, &Wait) == STATUS_PROCESS_IS_TERMINATING && !Wait.Parked);
    CHECK(Woken == 2);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&Child);
    MiSessionRemoveProcess(&Late);
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionMovePublish(void)
{
    struct _EPROCESS_HOST Leader, Keeper0, Keeper1, Child, Outsider;
    MI_PROCESS Native[5];
    MM_SESSION_TARGET_WAIT Source, Destination;
    volatile LONG SourceWoken = 0, DestinationWoken = 0;
    KAPC_STATE State;
    ULONG Id0, Id1, Generation0, Generation1;
    PVOID Session0, Session1;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper0, &Native[1]);
    SessionProcessInitialize(&Keeper1, &Native[2]);
    SessionProcessInitialize(&Child, &Native[3]);
    SessionProcessInitialize(&Outsider, &Native[4]);
    RtlZeroMemory(&Source, sizeof(Source));
    RtlZeroMemory(&Destination, sizeof(Destination));
    Source.Routine = SessionTargetWoken;
    Source.Context = (PVOID)&SourceWoken;
    Destination.Routine = SessionTargetWoken;
    Destination.Context = (PVOID)&DestinationWoken;
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Keeper0);
    MiSessionAddProcess(&Child);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS && Id1 != Id0);
    MiSessionAddProcess(&Keeper1);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);
    Session0 = MmGetSessionById(Id0);
    Session1 = MmGetSessionById(Id1);
    CHECK(Session0 != NULL && Session1 != NULL && Session0 != Session1);
    MiSessionTestCurrent = &Outsider;

    CHECK(MmAttachSessionTarget(Session0, &State, &Generation0) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1);
    CHECK(MmParkSessionTarget(Session0, Generation0, &Source) == STATUS_PENDING);
    CHECK(MmAttachSessionTarget(Session1, &State, &Generation1) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MmParkSessionTarget(Session1, Generation1, &Destination) == STATUS_PENDING);

    CHECK(MmMoveProcessToSession(&Child, Id1) == STATUS_SUCCESS);
    CHECK(Child.Session == Session1 && !Native[3].SessionAttachable);
    CHECK(SourceWoken == 0 && DestinationWoken == 0 && Source.Parked && Destination.Parked);
    CHECK(MmAttachSessionTarget(Session0, &State, NULL) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MmAttachSessionTarget(Session1, &State, NULL) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1);

    MmPublishSessionProcess(&Child);
    CHECK(DestinationWoken == 1 && !Destination.Parked);
    CHECK(SourceWoken == 0 && Source.Parked);
    CHECK(MmAttachSessionTarget(Session1, &State, &Generation1) == STATUS_SUCCESS);
    CHECK(MiSessionTestCurrent == &Child && Child.References == 2);
    MmDetachSession(Session1, &State);
    CHECK(MiSessionTestCurrent == &Outsider && Child.References == 1 && Child.RundownProtect.State == 0);
    CHECK(MmAttachSessionTarget(Session0, &State, NULL) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(MmCancelSessionTarget(Session0, &Source) && SourceWoken == 0);

    MiSessionProcessCleaned(&Child);
    MiSessionProcessCleaned(&Keeper0);
    MiSessionProcessCleaned(&Keeper1);
    MiSessionRemoveProcess(&Child);
    MiSessionRemoveProcess(&Keeper0);
    MiSessionRemoveProcess(&Keeper1);
    MmQuitNextSession(Session0);
    MmQuitNextSession(Session1);
    MiSessionTestCurrent = &Leader;
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

typedef struct _SESSION_WAKE_RACE
{
    PVOID Session;
    struct _EPROCESS_HOST Outsider;
    MI_PROCESS OutsiderNative;
    PEPROCESS Target;
    volatile LONG Go;
    volatile LONG Attached;
    volatile LONG Parks;
    volatile LONG Retries;
} SESSION_WAKE_RACE;

static void *
SessionWakeWaiter(void *Argument)
{
    SESSION_WAKE_RACE *Race = Argument;
    MM_SESSION_TARGET_WAIT Wait;
    volatile LONG Woken = 0;
    KAPC_STATE State;
    ULONG Generation;
    ULONG64 Spins;
    NTSTATUS Status;

    MiSessionTestCurrent = &Race->Outsider;
    RtlZeroMemory(&Wait, sizeof(Wait));
    Wait.Routine = SessionTargetWoken;
    Wait.Context = (PVOID)&Woken;
    while (!MI_ATOMIC_READ32(&Race->Go))
        MI_PAUSE();
    for (;;)
    {
        if (MmAttachSessionTarget(Race->Session, &State, &Generation) == STATUS_SUCCESS)
        {
            CHECK(MiSessionTestCurrent == Race->Target);
            MmDetachSession(Race->Session, &State);
            InterlockedIncrement(&Race->Attached);
            break;
        }
        Status = MmParkSessionTarget(Race->Session, Generation, &Wait);
        CHECK(Status == STATUS_RETRY || Status == STATUS_PENDING);
        if (Status == STATUS_RETRY)
        {
            InterlockedIncrement(&Race->Retries);
            continue;
        }
        InterlockedIncrement(&Race->Parks);
        for (Spins = 0; MI_ATOMIC_READ32(&Woken) == 0; Spins++)
        {
            CHECK(Spins < 4000000000ULL);
            MI_PAUSE();
        }
        CHECK(!Wait.Parked);
        Woken = 0;
    }
    return NULL;
}

static void
SessionTargetWakeRace(void)
{
    struct _EPROCESS_HOST Leader, Anchor, Member;
    MI_PROCESS Native[3];
    SESSION_WAKE_RACE Race;
    pthread_t Waiter;
    ULONG Id, i, Delay;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Anchor, &Native[1]);
    RtlZeroMemory(&Race, sizeof(Race));
    SessionProcessInitialize(&Race.Outsider, &Race.OutsiderNative);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Anchor);
    Race.Session = MmGetSessionById(Id);
    CHECK(Race.Session != NULL);
    SessionProcessInitialize(&Member, &Native[2]);
    for (i = 0; i < 64; i++)
    {
        MiSessionTestCurrent = &Leader;
        MiSessionAddProcess(&Member);
        CHECK(Member.Session == Anchor.Session && !Native[2].SessionAttachable);
        Race.Target = &Member;
        Race.Go = 0;
        CHECK(pthread_create(&Waiter, NULL, SessionWakeWaiter, &Race) == 0);
        InterlockedExchange(&Race.Go, 1);
        for (Delay = 0; Delay < (i * 37) % 5000; Delay++)
            MI_PAUSE();
        MiSessionTestCurrent = &Member;
        MiSessionPublishProcess(&Member);
        CHECK(pthread_join(Waiter, NULL) == 0);
        MiSessionProcessCleaned(&Member);
        CHECK(!Native[2].SessionAttachable && !Native[2].SessionLive);
        MiSessionRemoveProcess(&Member);
        CHECK(Member.Session == NULL && Member.References == 1);
    }
    CHECK(Race.Attached == 64);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&Anchor);
    MmQuitNextSession(Race.Session);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
    printf("    target wake race: %ld parks, %ld retries over 64 publications\n", (long)Race.Parks, (long)Race.Retries);
}

static void
SessionSetKeepsProcess(void)
{
    struct _EPROCESS_HOST Leader, Keeper0, Keeper1, Mover;
    MI_PROCESS Native[4];
    ULONG Id0, Id1;
    PVOID Session0;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper0, &Native[1]);
    SessionProcessInitialize(&Keeper1, &Native[2]);
    SessionProcessInitialize(&Mover, &Native[3]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Keeper0);
    MiSessionAddProcess(&Mover);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS && Id1 != Id0);
    MiSessionAddProcess(&Keeper1);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);
    Session0 = Mover.Session;

    CHECK(MmSetProcessSession(&Mover, Id0) == STATUS_SUCCESS && Mover.Session == Session0);
    CHECK(MmSetProcessSession(&Mover, Id1) == STATUS_ACCESS_DENIED);
    CHECK(MmGetSessionId(&Mover) == Id0 && Mover.Session == Session0);
    CHECK((Mover.Flags & PSF_PROCESS_IN_SESSION_BIT) && Keeper0.Session == Session0 && Keeper1.Session != Session0);
    CHECK(MmSetProcessSession(&Mover, Id1 + 1) == STATUS_ACCESS_DENIED);
    CHECK(MmGetSessionId(&Mover) == Id0);
    CHECK(MmSetProcessSession(&Leader, Id1) == STATUS_ACCESS_DENIED);
    CHECK(MmSetProcessSession(&Leader, MmGetSessionId(&Leader)) == STATUS_SUCCESS);
    CHECK(MmSetProcessSession(&Keeper1, Id1) == STATUS_SUCCESS && MmGetSessionId(&Keeper1) == Id1);

    MiSessionRemoveProcess(&Keeper0);
    CHECK(MmGetSessionId(&Mover) == Id0);
    MiSessionRemoveProcess(&Mover);
    CHECK(MmSetProcessSession(&Keeper1, Id0) == STATUS_ACCESS_DENIED);
    CHECK(MmGetSessionId(&Keeper1) == Id1);
    MiSessionRemoveProcess(&Keeper1);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionMoveProcess(void)
{
    struct _EPROCESS_HOST Leader, Keeper0, Keeper1, Mover;
    MI_PROCESS Native[4];
    ULONG Id0, Id1;
    PVOID Session0, Session1;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper0, &Native[1]);
    SessionProcessInitialize(&Keeper1, &Native[2]);
    SessionProcessInitialize(&Mover, &Native[3]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Keeper0);
    MiSessionAddProcess(&Mover);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS && Id1 != Id0);
    MiSessionAddProcess(&Keeper1);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);
    Session0 = Mover.Session;
    Session1 = Keeper1.Session;
    CHECK(Session0 != NULL && Session1 != NULL && Session0 != Session1);

    CHECK(MmMoveProcessToSession(&Mover, Id0) == STATUS_SUCCESS && Mover.Session == Session0);
    CHECK(MmMoveProcessToSession(&Mover, Id1) == STATUS_SUCCESS);
    CHECK(MmGetSessionId(&Mover) == Id1 && Mover.Session == Session1);
    CHECK((Mover.Flags & PSF_PROCESS_IN_SESSION_BIT) && Keeper0.Session == Session0 && Keeper1.Session == Session1);
    CHECK(MmSetProcessSession(&Mover, Id1) == STATUS_SUCCESS);
    CHECK(MmSetProcessSession(&Mover, Id0) == STATUS_ACCESS_DENIED && Mover.Session == Session1);
    CHECK(MmMoveProcessToSession(&Mover, Id1 + 1) == STATUS_INVALID_PARAMETER);
    CHECK(MmGetSessionId(&Mover) == Id1 && Mover.Session == Session1);
    CHECK(MmMoveProcessToSession(&Leader, Id1) == STATUS_INVALID_PARAMETER && Leader.Session == NULL);
    CHECK(MmMoveProcessToSession(&Mover, Id0) == STATUS_SUCCESS);
    CHECK(MmGetSessionId(&Mover) == Id0 && Mover.Session == Session0);

    MiSessionRemoveProcess(&Keeper0);
    CHECK(MmGetSessionId(&Mover) == Id0);
    CHECK(MmMoveProcessToSession(&Mover, Id1) == STATUS_SUCCESS);
    CHECK(MmGetSessionId(&Mover) == Id1 && Mover.Session == Session1);
    CHECK(MmGetSessionById(Id0) == NULL);
    CHECK(MmMoveProcessToSession(&Keeper1, Id0) == STATUS_INVALID_PARAMETER);
    CHECK(MmGetSessionId(&Keeper1) == Id1 && Keeper1.Session == Session1);
    MiSessionRemoveProcess(&Mover);
    CHECK(Mover.Session == NULL && !(Mover.Flags & PSF_PROCESS_IN_SESSION_BIT));
    MiSessionRemoveProcess(&Keeper1);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionDriverUnload(void)
{
    struct _EPROCESS_HOST Leader, First, Last, Outsider;
    MI_PROCESS Native[4];
    ULONG Driver1, Driver2;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&First, &Native[1]);
    SessionProcessInitialize(&Last, &Native[2]);
    SessionProcessInitialize(&Outsider, &Native[3]);
    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));

    MiSessionTestCurrent = &Outsider;
    CHECK(MmSessionAddDriver(&Driver1) == STATUS_NOT_FOUND);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmSessionAddDriver(&Driver2) == STATUS_SUCCESS);
    MiSessionAddProcess(&First);
    MiSessionAddProcess(&Last);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    CHECK(MiSessionTestUnload.Count == 0);
    MiSessionTestCurrent = &First;
    CHECK(MmSessionAddDriver(&Driver1) == STATUS_SUCCESS);
    MiSessionTestFailAllocate = TRUE;
    CHECK(MmSessionAddDriver(&Driver2) == STATUS_INSUFFICIENT_RESOURCES);
    MiSessionTestFailAllocate = FALSE;
    CHECK(MmSessionAddDriver(&Driver2) == STATUS_SUCCESS);

    MiSessionProcessCleaned(&First);
    CHECK(MiSessionTestUnload.Count == 0);
    MiSessionProcessCleaned(&First);
    CHECK(MiSessionTestUnload.Count == 0);
    CHECK(MmSessionAddDriver(&Driver1) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionProcessCleaned(&Last);
    CHECK(MiSessionTestUnload.Count == 4);
    CHECK(MiSessionTestUnload.LastDriver == &Driver1 && MiSessionTestUnload.LastProcess == &Last);
    CHECK(MiSessionTestCurrent == &Outsider);
    MiSessionTestCurrent = &Last;
    CHECK(MmSessionAddDriver(&Driver2) == STATUS_PROCESS_IS_TERMINATING);
    MiSessionProcessCleaned(&Last);
    CHECK(MiSessionTestUnload.Count == 4);
    CHECK(MmMoveProcessToSession(&Outsider, Id) == STATUS_INVALID_PARAMETER);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&First);
    MiSessionRemoveProcess(&Last);
    CHECK(MiSessionTestUnload.Count == 4 && MmGetSessionById(Id) == NULL);

    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmSessionAddDriver(&Driver1) == STATUS_SUCCESS);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastProcess == &Leader);
    CHECK(Leader.Session == NULL && MmGetSessionById(Id) == NULL);

    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    SessionProcessInitialize(&First, &Native[1]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&First);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &First;
    CHECK(MmSessionAddDriver(&Driver1) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&First);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastProcess == &First);
    CHECK(MiSessionTestCurrent == &Outsider && First.Session == NULL);

    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionSetBeforeAnySession(void)
{
    struct _EPROCESS_HOST Process;
    MI_PROCESS Native;

    SessionProcessInitialize(&Process, &Native);
    CHECK(MmGetSessionById(0) == NULL);
    CHECK(MmGetSessionId(&Process) == 0);
    CHECK(MmSetProcessSession(&Process, 0) == STATUS_SUCCESS);
    CHECK(Process.Session == NULL && MmGetSessionId(&Process) == 0);
    CHECK(MmSetProcessSession(&Process, 1) == STATUS_ACCESS_DENIED);
    CHECK(Process.Session == NULL);
    CHECK(MiSessionTestAllocations == 0);
}

static void
SessionCreateOutOfFrames(void)
{
    PMI_SYSTEM System = MiSessionTestSystem;
    struct _EPROCESS_HOST Leader;
    MI_PROCESS Native;
    static ULONG Held[4096];
    ULONG Count, Free, Id, Frame, i;
    BOOLEAN Created = FALSE;

    SessionProcessInitialize(&Leader, &Native);
    MiSessionTestCurrent = &Leader;
    for (Free = 0; Free < 32 && !Created; Free++)
    {
        ULONG64 Available;
        NTSTATUS Status;

        Count = 0;
        while (Count < RTL_NUMBER_OF(Held) && (Frame = MiPfnAllocatePage(&System->Pfn, 0)) != MI_FRAME_INVALID)
            Held[Count++] = Frame;
        CHECK(Count > Free);
        for (i = 0; i < Free; i++)
            MiPfnShareDecrement(&System->Pfn, Held[--Count], TRUE);
        Available = MiPfnAvailablePages(&System->Pfn);
        Status = MmSessionCreate(&Id);
        if (NT_SUCCESS(Status))
        {
            Created = TRUE;
            CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
        }
        else
        {
            CHECK(Status == STATUS_NO_MEMORY);
            CHECK(Leader.Session == NULL && MiPfnAvailablePages(&System->Pfn) == Available);
        }
        while (Count != 0)
            MiPfnShareDecrement(&System->Pfn, Held[--Count], TRUE);
    }
    CHECK(Created);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionMoveLastProcess(void)
{
    struct _EPROCESS_HOST Leader, Keeper, Mover, Caller;
    MI_PROCESS Native[4];
    ULONG Driver;
    ULONG Id0, Id1;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper, &Native[1]);
    SessionProcessInitialize(&Mover, &Native[2]);
    SessionProcessInitialize(&Caller, &Native[3]);
    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Mover);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS);
    MiSessionAddProcess(&Keeper);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Mover;
    CHECK(MmSessionAddDriver(&Driver) == STATUS_SUCCESS);

    MiSessionTestCurrent = &Caller;
    CHECK(MmMoveProcessToSession(&Mover, Id1) == STATUS_SUCCESS);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastProcess == &Mover);
    CHECK(MiSessionTestCurrent == &Caller && MmGetSessionId(&Mover) == Id1);
    CHECK(MmGetSessionById(Id0) == NULL);
    CHECK(MmMoveProcessToSession(&Keeper, Id0) == STATUS_INVALID_PARAMETER);

    MiSessionProcessCleaned(&Keeper);
    CHECK(MiSessionTestUnload.Count == 1);
    MiSessionProcessCleaned(&Mover);
    CHECK(MiSessionTestUnload.Count == 1);
    MiSessionRemoveProcess(&Keeper);
    MiSessionRemoveProcess(&Mover);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Caller);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionMultipleMembers(void)
{
    struct _EPROCESS_HOST Leader, Members[12];
    MI_PROCESS LeaderNative, Native[12];
    ULONG Id, i;
    PVOID Session;

    SessionProcessInitialize(&Leader, &LeaderNative);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    Session = MmGetSessionById(Id);
    CHECK(Session != NULL);
    for (i = 0; i < RTL_NUMBER_OF(Members); i++)
    {
        SessionProcessInitialize(&Members[i], &Native[i]);
        MiSessionAddProcess(&Members[i]);
        CHECK(Members[i].Session == Session && MmGetSessionId(&Members[i]) == Id);
    }
    for (i = 1; i < RTL_NUMBER_OF(Members); i += 2)
    {
        MiSessionRemoveProcess(&Members[i]);
        CHECK(Members[i].Session == NULL && !(Members[i].Flags & PSF_PROCESS_IN_SESSION_BIT));
    }
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Members); i += 2)
    {
        CHECK(MmGetSessionId(&Members[i]) == Id);
        MiSessionRemoveProcess(&Members[i]);
    }
    CHECK(MmGetSessionById(Id) == NULL);
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionSpaceRange(void)
{
    PMI_SYSTEM System = MiSessionTestSystem;
    const MI_ARCH_DESCRIPTOR *Arch = System->Arch;
    ULONG64 Span = 1ULL << Arch->Level[Arch->PagingLevels - 1].Shift;
    MI_ADDRESS_SPACE Session, Process;

    CHECK(Arch->SessionTopLevelEntries != 0);
    CHECK(NT_SUCCESS(MiSystemReserveSessionRange(System)));
    CHECK(System->SessionEnd > System->SessionStart);
    if (System->SessionEnd <= System->SessionStart)
        return;
    CHECK((System->SessionStart & (Span - 1)) == 0);
    CHECK(System->SessionEnd - System->SessionStart + 1 == Span * Arch->SessionTopLevelEntries);
    CHECK(System->SessionStart >= Arch->SystemAddressStart && System->SessionEnd <= Arch->SystemAddressEnd);
    MmSessionBase = (PVOID)(ULONG_PTR)System->SessionStart;
    MmSessionSize = (SIZE_T)(System->SessionEnd - System->SessionStart + 1);

    CHECK(NT_SUCCESS(MiSessionSpaceCreate(System, &Session)));
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(System, &Process)));
    MiSessionSpaceLink(&Session, &Process, TRUE);
    MiSessionSpaceLink(&Session, &Process, FALSE);
    MiAddressSpaceDestroy(&Process);
    MiSessionSpaceDestroy(&Session);
}

static void
SessionSpaceRelease(PMI_SYSTEM System)
{
    PMI_VAD_ROOT Tree = &System->SystemSpace.VadRoot;
    PMI_VAD_NODE Node = MiVadFind(Tree, System->SessionStart >> PAGE_SHIFT);
    PMI_VAD Vad;

    CHECK(Node != NULL);
    if (Node == NULL)
        return;
    Vad = CONTAINING_RECORD(Node, MI_VAD, Node);
    CHECK(Vad->Type == MiVadSystem);
    CHECK(Node->StartingVpn == System->SessionStart >> PAGE_SHIFT);
    CHECK(Node->EndingVpn == System->SessionEnd >> PAGE_SHIFT);
    MiVadRemove(Tree, Node);
    MI_FREE(Vad);
    System->SessionStart = 0;
    System->SessionEnd = 0;
}

static ULONG
SessionEnumerate(ULONG *Ids, ULONG Capacity)
{
    PEPROCESS Outside = MiSessionTestCurrent;
    KAPC_STATE State;
    PVOID Session;
    ULONG Count = 0;

    for (Session = MmGetNextSession(NULL); Session != NULL; Session = MmGetNextSession(Session))
    {
        CHECK(MmAttachSession(Session, &State) == STATUS_SUCCESS);
        if (Count < Capacity)
            Ids[Count] = MmGetSessionId(MiSessionTestCurrent);
        Count++;
        MmDetachSession(Session, &State);
        CHECK(MiSessionTestCurrent == Outside);
    }
    return Count;
}

static void
SessionNext(void)
{
    struct _EPROCESS_HOST Leader, Keeper0, Keeper1, Outsider;
    MI_PROCESS Native[4];
    ULONG Id0, Id1, Ids[4];
    PVOID Held;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper0, &Native[1]);
    SessionProcessInitialize(&Keeper1, &Native[2]);
    SessionProcessInitialize(&Outsider, &Native[3]);
    MiSessionTestCurrent = &Outsider;
    CHECK(MmGetNextSession(NULL) == NULL);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Keeper0);
    MiSessionPublishProcess(&Keeper0);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS && Id1 != Id0);
    MiSessionAddProcess(&Keeper1);
    MiSessionPublishProcess(&Keeper1);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);

    MiSessionTestCurrent = &Outsider;
    CHECK(SessionEnumerate(Ids, 4) == 2);
    CHECK((Ids[0] == Id0 && Ids[1] == Id1) || (Ids[0] == Id1 && Ids[1] == Id0));
    Held = MmGetNextSession(NULL);
    CHECK(Held != NULL);
    MmQuitNextSession(Held);

    Held = MmGetSessionById(Id0);
    CHECK(Held != NULL);
    MiSessionRemoveProcess(&Keeper0);
    CHECK(MmGetSessionById(Id0) == NULL);
    CHECK(SessionEnumerate(Ids, 4) == 1 && Ids[0] == Id1);
    MmQuitNextSession(Held);
    CHECK(SessionEnumerate(Ids, 4) == 1 && Ids[0] == Id1);

    MiSessionRemoveProcess(&Keeper1);
    CHECK(MmGetNextSession(NULL) == NULL);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static PEPROCESS SessionEndingKeeper;

static void
SessionEndTargetHook(void)
{
    MiSessionTestUnload.Hook = NULL;
    MiSessionProcessCleaned(SessionEndingKeeper);
}

static void
SessionMoveWhileTargetEnds(void)
{
    struct _EPROCESS_HOST Leader, Keeper1, Mover;
    MI_PROCESS Native[3];
    ULONG Id0, Id1, Driver;
    PVOID Session1;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Keeper1, &Native[1]);
    SessionProcessInitialize(&Mover, &Native[2]);
    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id0) == STATUS_SUCCESS);
    MiSessionAddProcess(&Mover);
    CHECK(MmSessionDelete(Id0) == STATUS_SUCCESS);
    CHECK(MmSessionCreate(&Id1) == STATUS_SUCCESS && Id1 != Id0);
    MiSessionAddProcess(&Keeper1);
    CHECK(MmSessionDelete(Id1) == STATUS_SUCCESS);
    Session1 = Keeper1.Session;
    MiSessionTestCurrent = &Mover;
    CHECK(MmSessionAddDriver(&Driver) == STATUS_SUCCESS);

    SessionEndingKeeper = &Keeper1;
    MiSessionTestUnload.Hook = SessionEndTargetHook;
    CHECK(MmMoveProcessToSession(&Mover, Id1) == STATUS_SUCCESS);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.Hook == NULL);
    CHECK(MmGetSessionId(&Mover) == Id1 && Mover.Session == Session1);
    CHECK(MmGetSessionById(Id0) == NULL);
    MiSessionTestCurrent = &Mover;
    CHECK(MmSessionAddDriver(&Driver) == STATUS_SUCCESS);

    MiSessionTestCurrent = &Leader;
    MiSessionRemoveProcess(&Keeper1);
    MiSessionRemoveProcess(&Mover);
    CHECK(MiSessionTestUnload.Count == 2 && MmGetSessionById(Id1) == NULL);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static volatile LONG SessionTestRegistryFrees;

NTSTATUS NTAPI
ExClaimWin32Registry(PEX_WIN32_REGISTRY Registry, PVOID MmSession, ULONG SessionId)
{
    Registry->SessionId = SessionId;
    CHECK(MmSession != NULL);
    if (Registry->State != ExWin32RegistryNew)
        return STATUS_IMAGE_ALREADY_LOADED;
    Registry->State = ExWin32RegistryClaimed;
    Registry->MmSession = MmSession;
    InterlockedIncrement(&Registry->References);
    return STATUS_SUCCESS;
}

VOID NTAPI ExReferenceWin32Registry(PEX_WIN32_REGISTRY Registry) { CHECK(InterlockedIncrement(&Registry->References) > 1); }

VOID NTAPI
ExDereferenceWin32Registry(PEX_WIN32_REGISTRY Registry)
{
    LONG References = InterlockedDecrement(&Registry->References);
    CHECK(References >= 0);
    if (References == 0)
    {
        CHECK(Registry->State == ExWin32RegistryNew || Registry->State == ExWin32RegistryDetached);
        InterlockedIncrement(&SessionTestRegistryFrees);
    }
}

VOID NTAPI
ExPublishWin32Registry(PEX_WIN32_REGISTRY Registry)
{
    CHECK(Registry->State == ExWin32RegistryClaimed && Registry->ClaimConsumed);
    Registry->State = ExWin32RegistryPublished;
}

EX_WIN32_REGISTRY_STATE NTAPI ExQueryWin32RegistryState(PEX_WIN32_REGISTRY Registry) { return Registry->State; }
BOOLEAN NTAPI ExConsumeWin32Claim(PEX_WIN32_REGISTRY Registry) { return InterlockedExchange(&Registry->ClaimConsumed, 1) == 0; }

VOID NTAPI
ExCloseWin32Registry(PEX_WIN32_REGISTRY Registry)
{
    CHECK(Registry->State == ExWin32RegistryClaimed || Registry->State == ExWin32RegistryPublished);
    Registry->State = ExWin32RegistryClosing;
}

static volatile LONG SessionTestRetiring;

VOID NTAPI
ExBeginWin32Retirement(PEX_WIN32_REGISTRY Registry)
{
    CHECK(Registry->State == ExWin32RegistryClosing);
    CHECK(__atomic_add_fetch(&SessionTestRetiring, 1, __ATOMIC_SEQ_CST) > 0);
}

static BOOLEAN SessionTestEndResult = TRUE;

BOOLEAN NTAPI
ExEndWin32Retirement(PEX_WIN32_REGISTRY Registry)
{
    CHECK(Registry->State == ExWin32RegistryClosing);
    CHECK(__atomic_sub_fetch(&SessionTestRetiring, 1, __ATOMIC_SEQ_CST) >= 0);
    SessionTestTrace('E', Registry);
    return SessionTestEndResult;
}

static volatile LONG SessionTestDetachGate, SessionTestDetachWaiting;

VOID NTAPI
ExDetachWin32Registry(PEX_WIN32_REGISTRY Registry)
{
    PVOID Session;

    if (MI_ATOMIC_READ32(&SessionTestDetachGate))
    {
        __atomic_store_n(&SessionTestDetachWaiting, 1, __ATOMIC_SEQ_CST);
        while (MI_ATOMIC_READ32(&SessionTestDetachGate))
            sched_yield();
    }
    CHECK(Registry->State == ExWin32RegistryClosing && Registry->ClaimConsumed && Registry->MmSession != NULL);
    CHECK(MI_ATOMIC_READ32(&SessionTestRetiring) == 0);
    Session = Registry->MmSession;
    Registry->State = ExWin32RegistryDetached;
    Registry->MmSession = NULL;
    MmDereferenceSessionOfRegistry(Session);
    ExDereferenceWin32Registry(Registry);
}

static volatile LONG SessionTestPins, SessionTestWaitEntered, SessionTestWaitLockFree;
static volatile LONG SessionTestUnloadsAtWait;
static PEPROCESS volatile SessionTestWaitCurrent;

static void *
SessionLockProbeThread(void *Parameter)
{
    (void)Parameter;
    CHECK(MmGetSessionById(0xfffffff0) == NULL);
    __atomic_store_n(&SessionTestWaitLockFree, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

VOID NTAPI
ExWaitWin32RegistryRundown(PEX_WIN32_REGISTRY Registry)
{
    pthread_t Probe;
    int Wait;

    CHECK(Registry->State == ExWin32RegistryClosing);
    SessionTestWaitCurrent = MiSessionTestCurrent;
    __atomic_store_n(&SessionTestUnloadsAtWait, MI_ATOMIC_READ32(&MiSessionTestUnload.Count), __ATOMIC_SEQ_CST);
    __atomic_store_n(&SessionTestWaitLockFree, 0, __ATOMIC_SEQ_CST);
    CHECK(pthread_create(&Probe, NULL, SessionLockProbeThread, NULL) == 0);
    for (Wait = 0; Wait < 2000 && !MI_ATOMIC_READ32(&SessionTestWaitLockFree); Wait++)
        usleep(1000);
    CHECK(MI_ATOMIC_READ32(&SessionTestWaitLockFree));
    pthread_join(Probe, NULL);
    __atomic_store_n(&SessionTestWaitEntered, 1, __ATOMIC_SEQ_CST);
    while (MI_ATOMIC_READ32(&SessionTestPins) != 0)
        sched_yield();
}

static void
SessionRegistryInit(PEX_WIN32_REGISTRY Registry)
{
    RtlZeroMemory(Registry, sizeof(*Registry));
    Registry->References = 1;
    Registry->State = ExWin32RegistryNew;
}

typedef struct _SESSION_LOOKUP_RACE
{
    struct _EPROCESS_HOST *Member;
    PEX_WIN32_REGISTRY Expected;
    volatile LONG Stop;
    volatile LONG Hits, Misses;
} SESSION_LOOKUP_RACE;

static void *
SessionLookupRaceThread(void *Parameter)
{
    SESSION_LOOKUP_RACE *Race = Parameter;
    PEX_WIN32_REGISTRY Found;
    BOOLEAN Managed;
    NTSTATUS Status;

    while (!MI_ATOMIC_READ32(&Race->Stop))
    {
        Status = MmReferenceProcessWin32Registry(Race->Member, &Found, &Managed);
        CHECK(Managed);
        if (Found != NULL)
        {
            CHECK(Status == STATUS_SUCCESS && Found == Race->Expected);
            ExDereferenceWin32Registry(Found);
            InterlockedIncrement(&Race->Hits);
        }
        else
        {
            CHECK(Status == STATUS_RETRY);
            InterlockedIncrement(&Race->Misses);
        }
    }
    return NULL;
}

typedef struct _SESSION_DETACH_THREAD
{
    PEPROCESS Process;
    ULONG Id;
    NTSTATUS Status;
} SESSION_DETACH_THREAD;

static void *
SessionDetachThread(void *Parameter)
{
    SESSION_DETACH_THREAD *Detach = Parameter;

    MiSessionTestCurrent = Detach->Process;
    Detach->Status = MmSessionDelete(Detach->Id);
    MiSessionTestCurrent = NULL;
    return NULL;
}

static void
SessionWin32RegistryMembership(void)
{
    struct _EPROCESS_HOST Leader, Member, Outsider, MemberB;
    MI_PROCESS Native[4];
    EX_WIN32_REGISTRY RegistryA, RegistryB, RegistryC;
    MM_WIN32_LOAD LoadA, LoadB, Unused;
    PEX_WIN32_REGISTRY Found;
    SESSION_LOOKUP_RACE Race;
    SESSION_DETACH_THREAD Detach;
    pthread_t Thread;
    ULONG IdA, IdB;
    BOOLEAN Managed;
    PVOID SessionA, SessionB;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    SessionProcessInitialize(&MemberB, &Native[3]);
    SessionRegistryInit(&RegistryA);
    SessionRegistryInit(&RegistryB);
    SessionRegistryInit(&RegistryC);
    SessionTestRegistryFrees = 0;

    MiSessionTestCurrent = &Outsider;
    CHECK(MmClaimSessionWin32(&RegistryA, &LoadA) == STATUS_NOT_FOUND && RegistryA.State == ExWin32RegistryNew);
    CHECK(LoadA.Session == NULL);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&IdA) == STATUS_SUCCESS);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    SessionA = Leader.Session;
    CHECK(MmClaimSessionWin32(&RegistryA, &LoadA) == STATUS_SUCCESS);
    CHECK(LoadA.Session == SessionA && LoadA.Registry == &RegistryA && LoadA.Loader == &Leader);
    CHECK(RegistryA.State == ExWin32RegistryClaimed && RegistryA.MmSession == SessionA && RegistryA.References == 3);
    CHECK(MmClaimSessionWin32(&RegistryC, &Unused) == STATUS_IMAGE_ALREADY_LOADED && RegistryC.State == ExWin32RegistryNew);
    CHECK(MmSessionDelete(IdA) == STATUS_DEVICE_BUSY && Leader.Session == SessionA);
    RegistryA.State = ExWin32RegistryPublished;
    RegistryA.ClaimConsumed = 1;
    MmReleaseSessionWin32Load(&LoadA);
    CHECK(MmReferenceProcessWin32Registry(&Leader, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Member, &Found, &Managed) == STATUS_SUCCESS && Managed && Found == &RegistryA);
    ExDereferenceWin32Registry(Found);

    CHECK(MmSessionDelete(IdA) == STATUS_SUCCESS);
    CHECK(Leader.Session == NULL && Member.Session == SessionA);
    CHECK(MmSessionCreate(&IdB) == STATUS_SUCCESS && IdB != IdA && Leader.Session != SessionA);
    SessionB = Leader.Session;
    MiSessionAddProcess(&MemberB);
    MiSessionPublishProcess(&MemberB);

    CHECK(MmReferenceProcessWin32Registry(&Member, &Found, &Managed) == STATUS_SUCCESS);
    CHECK(Managed && Found == &RegistryA && RegistryA.References == 4);
    ExDereferenceWin32Registry(Found);
    CHECK(MmReferenceProcessWin32Registry(&MemberB, &Found, &Managed) == STATUS_RETRY);
    CHECK(Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Leader, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Outsider, &Found, &Managed) == STATUS_SUCCESS);
    CHECK(!Managed && Found == NULL);

    CHECK(MmClaimSessionWin32(&RegistryB, &LoadB) == STATUS_SUCCESS && RegistryB.MmSession == SessionB);
    CHECK(MmSessionDelete(IdB) == STATUS_DEVICE_BUSY && Leader.Session == SessionB);
    Detach.Process = &Leader;
    Detach.Id = IdB;
    Detach.Status = STATUS_SUCCESS;
    CHECK(pthread_create(&Thread, NULL, SessionDetachThread, &Detach) == 0);
    pthread_join(Thread, NULL);
    CHECK(Detach.Status == STATUS_DEVICE_BUSY && Leader.Session == SessionB);

    RtlZeroMemory(&Race, sizeof(Race));
    Race.Member = &MemberB;
    Race.Expected = &RegistryB;
    CHECK(pthread_create(&Thread, NULL, SessionLookupRaceThread, &Race) == 0);
    while (MI_ATOMIC_READ32(&Race.Hits) < 100)
        sched_yield();
    MmRollbackSessionWin32(&LoadB);
    while (MI_ATOMIC_READ32(&Race.Misses) < 100)
        sched_yield();
    __atomic_store_n(&Race.Stop, 1, __ATOMIC_SEQ_CST);
    pthread_join(Thread, NULL);
    CHECK(RegistryB.State == ExWin32RegistryDetached && RegistryB.MmSession == NULL && RegistryB.References == 1);
    CHECK(LoadB.Registry == NULL);
    CHECK(MmReferenceProcessWin32Registry(&MemberB, &Found, &Managed) == STATUS_RETRY && Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Leader, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING && Found == NULL);
    CHECK(MmSessionDelete(IdB) == STATUS_DEVICE_BUSY && Leader.Session == SessionB);
    CHECK(MmClaimSessionWin32(&RegistryC, &Unused) == STATUS_IMAGE_ALREADY_LOADED);
    CHECK(Unused.Session == NULL && Unused.Registry == NULL && RegistryC.State == ExWin32RegistryNew);
    CHECK(MmSessionDelete(IdB) == STATUS_DEVICE_BUSY && Leader.Session == SessionB);
    MmReleaseSessionWin32Load(&LoadB);
    CHECK(LoadB.Session == NULL);
    CHECK(MmClaimSessionWin32(&RegistryC, &Unused) == STATUS_SUCCESS && Unused.Registry == &RegistryC);
    MmRollbackSessionWin32(&Unused);
    MmReleaseSessionWin32Load(&Unused);
    CHECK(RegistryC.State == ExWin32RegistryDetached && RegistryC.References == 1);

    MiSessionRemoveProcess(&Member);
    CHECK(RegistryA.State == ExWin32RegistryDetached && RegistryA.MmSession == NULL && RegistryA.References == 1);

    ExDereferenceWin32Registry(&RegistryA);
    ExDereferenceWin32Registry(&RegistryB);
    ExDereferenceWin32Registry(&RegistryC);
    CHECK(SessionTestRegistryFrees == 3);

    CHECK(MmSessionDelete(IdB) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&MemberB);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionJoinWhileEnding(void)
{
    struct _EPROCESS_HOST Leader, Last, Late, Outsider;
    MI_PROCESS Native[4];
    KAPC_STATE State;
    PVOID Session;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Last, &Native[1]);
    SessionProcessInitialize(&Late, &Native[2]);
    SessionProcessInitialize(&Outsider, &Native[3]);
    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Last);
    CHECK(MmGetSessionId(&Last) == Id);
    MiSessionTestCurrent = &Outsider;
    MiSessionProcessCleaned(&Last);
    MiSessionTestCurrent = &Leader;
    CHECK(!MiSessionAddProcess(&Late));
    CHECK(Late.Session == NULL && MmGetSessionId(&Late) == 0);
    CHECK(MmMoveProcessToSession(&Late, Id) == STATUS_INVALID_PARAMETER && Late.Session == NULL);
    Session = MmGetSessionById(Id);
    CHECK(Session != NULL);
    CHECK(MmAttachSession(Session, &State) == STATUS_PROCESS_IS_TERMINATING);
    MmQuitNextSession(Session);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Last);
    MiSessionRemoveProcess(&Late);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MmGetSessionById(Id) == NULL && MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionWin32Admission(void)
{
    struct _EPROCESS_HOST Leader, Member, Unpublished, Retired, Outsider;
    MI_PROCESS Native[5];
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    PEX_WIN32_REGISTRY Found;
    BOOLEAN Managed;
    ULONG Id;
    int Driver;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionProcessInitialize(&Unpublished, &Native[2]);
    SessionProcessInitialize(&Retired, &Native[3]);
    SessionProcessInitialize(&Outsider, &Native[4]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    CHECK(MmSessionAddWin32Driver(&Driver, &Load) == STATUS_SUCCESS);
    MmReleaseSessionWin32Load(&Load);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    MiSessionAddProcess(&Unpublished);
    MiSessionAddProcess(&Retired);
    MiSessionPublishProcess(&Retired);

    CHECK(MmReferenceProcessWin32Registry(&Member, &Found, &Managed) == STATUS_SUCCESS && Managed && Found == &Registry);
    ExDereferenceWin32Registry(Found);
    CHECK(MmReferenceProcessWin32Registry(&Leader, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Unpublished, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Managed && Found == NULL);
    Native[0].SessionDeparting = TRUE;
    CHECK(MmReferenceProcessWin32Registry(&Leader, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING && Found == NULL);
    Native[0].SessionDeparting = FALSE;
    MiSessionTestCurrent = &Outsider;
    MiSessionProcessCleaned(&Retired);
    CHECK(MmReferenceProcessWin32Registry(&Retired, &Found, &Managed) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Managed && Found == NULL);
    CHECK(MmReferenceProcessWin32Registry(&Member, &Found, &Managed) == STATUS_SUCCESS && Found == &Registry);
    ExDereferenceWin32Registry(Found);
    CHECK(MmReferenceProcessWin32Registry(&Outsider, &Found, &Managed) == STATUS_SUCCESS && !Managed && Found == NULL);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Retired);
    MiSessionRemoveProcess(&Unpublished);
    MiSessionRemoveProcess(&Member);
    CHECK(Registry.State == ExWin32RegistryDetached && Registry.References == 1);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

typedef struct _SESSION_DEPART_THREAD
{
    PEPROCESS Process;
    ULONG Id;
    volatile LONG Done;
    NTSTATUS Status;
} SESSION_DEPART_THREAD;

static void *
SessionDepartThread(void *Parameter)
{
    SESSION_DEPART_THREAD *Depart = Parameter;

    MiSessionTestCurrent = Depart->Process;
    Depart->Status = MmSessionDelete(Depart->Id);
    __atomic_store_n(&Depart->Done, 1, __ATOMIC_SEQ_CST);
    MiSessionTestCurrent = NULL;
    return NULL;
}

static void
SessionDepartureSecondCaller(BOOLEAN RegistryInterval)
{
    struct _EPROCESS_HOST Leader;
    MI_PROCESS Native;
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    SESSION_DEPART_THREAD Winner, Second;
    pthread_t Thread;
    ULONG Id;
    PVOID Session;
    int Driver;

    SessionProcessInitialize(&Leader, &Native);
    SessionRegistryInit(&Registry);
    SessionTestRegistryFrees = 0;
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    Session = Leader.Session;
    if (RegistryInterval)
    {
        CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
        Registry.State = ExWin32RegistryPublished;
        Registry.ClaimConsumed = 1;
        MmReleaseSessionWin32Load(&Load);
        __atomic_store_n(&SessionTestDetachGate, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&SessionTestDetachWaiting, 0, __ATOMIC_SEQ_CST);
    }
    else
    {
        CHECK(MmSessionAddDriver(&Driver) == STATUS_SUCCESS);
        MiSessionTestUnload.Count = 0;
        __atomic_store_n(&MiSessionTestUnload.Gate, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&MiSessionTestUnload.Waiting, 0, __ATOMIC_SEQ_CST);
    }

    RtlZeroMemory(&Winner, sizeof(Winner));
    Winner.Process = &Leader;
    Winner.Id = Id;
    CHECK(pthread_create(&Thread, NULL, SessionDepartThread, &Winner) == 0);
    if (RegistryInterval)
        while (!MI_ATOMIC_READ32(&SessionTestDetachWaiting))
            sched_yield();
    else
        while (!MI_ATOMIC_READ32(&MiSessionTestUnload.Waiting))
            sched_yield();
    CHECK(!MI_ATOMIC_READ32(&Winner.Done) && Native.SessionDeparting);

    RtlZeroMemory(&Second, sizeof(Second));
    Second.Process = &Leader;
    Second.Id = Id;
    {
        EX_WIN32_REGISTRY Late;
        MM_WIN32_LOAD LateLoad;

        SessionRegistryInit(&Late);
        MiSessionTestCurrent = &Leader;
        CHECK(MmClaimSessionWin32(&Late, &LateLoad) == STATUS_PROCESS_IS_TERMINATING);
        CHECK(LateLoad.Session == NULL && Late.State == ExWin32RegistryNew && Late.References == 1);
        MiSessionTestCurrent = NULL;
    }
    SessionDepartThread(&Second);
    CHECK(Second.Status == STATUS_DEVICE_BUSY);
    CHECK(Leader.Session == Session && (Leader.Flags & PSF_PROCESS_IN_SESSION_BIT));
    CHECK(Native.SessionProcess == (PEPROCESS)&Leader && Native.SessionDeparting);

    if (RegistryInterval)
        __atomic_store_n(&SessionTestDetachGate, 0, __ATOMIC_SEQ_CST);
    else
        __atomic_store_n(&MiSessionTestUnload.Gate, 0, __ATOMIC_SEQ_CST);
    pthread_join(Thread, NULL);
    CHECK(Winner.Status == STATUS_SUCCESS && !Native.SessionDeparting);
    CHECK(Leader.Session == NULL && !(Leader.Flags & PSF_PROCESS_IN_SESSION_BIT));
    if (RegistryInterval)
        CHECK(Registry.State == ExWin32RegistryDetached && Registry.References == 1);
    else
        CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastDriver == &Driver);

    SessionDepartThread(&Second);
    CHECK(Second.Status == STATUS_UNABLE_TO_FREE_VM);
    ExDereferenceWin32Registry(&Registry);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionClaimWhileDeparting(void)
{
    struct _EPROCESS_HOST Leader, Member;
    MI_PROCESS Native[2];
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);

    Native[0].SessionDeparting = TRUE;
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Load.Session == NULL && Registry.State == ExWin32RegistryNew && Registry.References == 1);
    Native[0].SessionDeparting = FALSE;

    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    CHECK(MmSessionDelete(Id) == STATUS_DEVICE_BUSY && !Native[0].SessionDeparting);
    MmRollbackSessionWin32(&Load);
    MmReleaseSessionWin32Load(&Load);
    CHECK(Registry.State == ExWin32RegistryDetached && Registry.References == 1);

    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS && Leader.Session == NULL && Member.Session != NULL);
    MiSessionRemoveProcess(&Member);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionWin32Publication(void)
{
    struct _EPROCESS_HOST Leader, Member;
    MI_PROCESS Native[2];
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    ULONG Id;
    int Driver;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    MiSessionTestUnload.Count = 0;
    CHECK(MmSessionAddWin32Driver(&Driver, &Load) == STATUS_SUCCESS);
    CHECK(Registry.State == ExWin32RegistryPublished && Registry.ClaimConsumed);
    CHECK(MmSessionDelete(Id) == STATUS_DEVICE_BUSY);
    MmReleaseSessionWin32Load(&Load);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    {
        KAPC_STATE State;
        ULONG Generation;

        CHECK(MmAttachSessionTarget(Registry.MmSession, &State, &Generation) == STATUS_SUCCESS);
        CHECK(MiSessionTestCurrent == (PEPROCESS)&Member);
        MmDetachSession(Registry.MmSession, &State);
        CHECK(MiSessionTestCurrent == (PEPROCESS)&Leader);
    }
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS && MiSessionTestUnload.Count == 0);
    MiSessionRemoveProcess(&Member);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastDriver == &Driver);
    CHECK(MiSessionTestUnload.LastProcess == (PEPROCESS)&Member);
    CHECK(Registry.State == ExWin32RegistryDetached && Registry.MmSession == NULL && Registry.References == 1);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    MiSessionRemoveProcess(&Member);
    CHECK(Registry.State == ExWin32RegistryClosing && !Registry.ClaimConsumed && Registry.MmSession != NULL);
    MiSessionTestUnload.Count = 0;
    CHECK(MmSessionAddWin32Driver(&Driver, &Load) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(Registry.State == ExWin32RegistryDetached && Registry.ClaimConsumed && Registry.MmSession == NULL);
    CHECK(MiSessionTestUnload.Count == 0 && Leader.Session != NULL);
    CHECK(MmSessionDelete(Id) == STATUS_DEVICE_BUSY && Leader.Session != NULL);
    MmReleaseSessionWin32Load(&Load);
    CHECK(Registry.References == 1);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS && Leader.Session == NULL);
    MiSessionRemoveProcess(&Leader);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

typedef struct _SESSION_RETIRE_THREAD
{
    PEPROCESS Retiring;
    PEPROCESS Current;
    PEPROCESS After;
} SESSION_RETIRE_THREAD;

static void *
SessionRetireMemberThread(void *Parameter)
{
    SESSION_RETIRE_THREAD *Retire = Parameter;

    MiSessionTestCurrent = Retire->Current;
    MiSessionProcessCleaned(Retire->Retiring);
    Retire->After = MiSessionTestCurrent;
    return NULL;
}

static void
SessionCreationPinWait(void)
{
    struct _EPROCESS_HOST Leader, Member, Outsider;
    MI_PROCESS Native[3];
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    SESSION_RETIRE_THREAD RetireArgs;
    pthread_t Retire;
    ULONG Id;
    int Driver, Wait;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    CHECK(MmSessionAddWin32Driver(&Driver, &Load) == STATUS_SUCCESS);
    MmReleaseSessionWin32Load(&Load);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS && Leader.Session == NULL);

    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    __atomic_store_n(&SessionTestWaitEntered, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&SessionTestPins, 1, __ATOMIC_SEQ_CST);
    MiSessionTestCurrent = &Outsider;
    RetireArgs.Retiring = &Member;
    RetireArgs.Current = &Outsider;
    RetireArgs.After = NULL;
    CHECK(pthread_create(&Retire, NULL, SessionRetireMemberThread, &RetireArgs) == 0);
    for (Wait = 0; Wait < 5000 && !MI_ATOMIC_READ32(&SessionTestWaitEntered); Wait++)
        usleep(1000);
    CHECK(MI_ATOMIC_READ32(&SessionTestWaitEntered));
    usleep(50000);
    CHECK(MI_ATOMIC_READ32(&MiSessionTestUnload.Count) == 0 && SessionTestUnloadsAtWait == 0);
    CHECK(Registry.State == ExWin32RegistryClosing && Registry.MmSession != NULL);
    CHECK(SessionTestWaitCurrent == (PEPROCESS)&Outsider);
    __atomic_store_n(&SessionTestPins, 0, __ATOMIC_SEQ_CST);
    pthread_join(Retire, NULL);
    CHECK(MiSessionTestUnload.Count == 1 && MiSessionTestUnload.LastDriver == &Driver);
    CHECK(MiSessionTestUnload.LastProcess == (PEPROCESS)&Member && RetireArgs.After == (PEPROCESS)&Outsider);
    CHECK(Registry.State == ExWin32RegistryDetached && Registry.MmSession == NULL && Registry.References == 1);
    MiSessionRemoveProcess(&Member);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
SessionWin32RetentionRun(BOOLEAN Complete)
{
    struct _EPROCESS_HOST Leader;
    MI_PROCESS Native[1];
    EX_WIN32_REGISTRY Registry;
    MM_WIN32_LOAD Load;
    ULONG Id;
    LONG Allocations;
    int Earlier, Win32, Later;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionRegistryInit(&Registry);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    CHECK(MmSessionAddDriver(&Earlier) == STATUS_SUCCESS);
    CHECK(MmClaimSessionWin32(&Registry, &Load) == STATUS_SUCCESS);
    CHECK(MmSessionAddWin32Driver(&Win32, &Load) == STATUS_SUCCESS);
    MmReleaseSessionWin32Load(&Load);
    CHECK(MmSessionAddDriver(&Later) == STATUS_SUCCESS);
    RtlZeroMemory(&MiSessionTestUnload, sizeof(MiSessionTestUnload));
    SessionTestEndResult = Complete;
    Allocations = MiSessionTestAllocations;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    CHECK(MiSessionTestUnload.TraceKind[0] == 'U' && MiSessionTestUnload.TraceDriver[0] == &Earlier);
    CHECK(MiSessionTestUnload.TraceKind[1] == 'D' && MiSessionTestUnload.TraceDriver[1] == &Earlier);
    CHECK(MiSessionTestUnload.TraceKind[2] == 'U' && MiSessionTestUnload.TraceDriver[2] == &Win32);
    CHECK(MiSessionTestUnload.TraceKind[3] == 'E' && MiSessionTestUnload.TraceDriver[3] == &Registry);
    if (Complete)
    {
        CHECK(MiSessionTestUnload.TraceCount == 7 && MiSessionTestUnload.Count == 3 && MiSessionTestUnload.Deletes == 3);
        CHECK(MiSessionTestUnload.TraceKind[4] == 'D' && MiSessionTestUnload.TraceDriver[4] == &Win32);
        CHECK(MiSessionTestUnload.TraceKind[5] == 'U' && MiSessionTestUnload.TraceDriver[5] == &Later);
        CHECK(MiSessionTestUnload.TraceKind[6] == 'D' && MiSessionTestUnload.TraceDriver[6] == &Later);
        CHECK(Registry.State == ExWin32RegistryDetached && Registry.MmSession == NULL && Registry.References == 1);
    }
    else
    {
        CHECK(MiSessionTestUnload.TraceCount == 4 && MiSessionTestUnload.Count == 2 && MiSessionTestUnload.Deletes == 1);
        CHECK(Registry.State == ExWin32RegistryClosing && Registry.MmSession != NULL && Registry.References == 3);
        CHECK(MiSessionTestAllocations == Allocations - 1);
    }
    for (LONG Index = 0; Index < MiSessionTestUnload.TraceCount && Index < 16; Index++)
        CHECK(MiSessionTestUnload.TraceProcess[Index] == (PEPROCESS)&Leader);
    SessionTestEndResult = TRUE;
    if (Complete)
        MiSessionRemoveProcess(&Leader);
    MiSessionTestCurrent = NULL;
}

static void
SessionWin32Retention(void)
{
    pid_t Child;
    int Status;

    SessionWin32RetentionRun(TRUE);
    CHECK(MiSessionTestAllocations == 0);
    fflush(stdout);
    Child = fork();
    if (Child == 0)
    {
        LONG Failures = TestFailures;

        SessionWin32RetentionRun(FALSE);
        _exit(TestFailures == Failures ? 0 : 1);
    }
    CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
    CHECK(WIFEXITED(Status) && WEXITSTATUS(Status) == 0);
}

void
TestSession(void)
{
    TEST_WORLD World;

    WorldCreate(&World, 256, 1, 1024);
    MiSessionTestSystem = &World.System;
    SessionSpaceRange();
    SessionSetBeforeAnySession();
    SessionMultipleMembers();
    SessionCreateRace();
    SessionLifecycle();
    SessionWin32RegistryMembership();
    SessionWin32Admission();
    SessionDepartureSecondCaller(FALSE);
    SessionDepartureSecondCaller(TRUE);
    SessionClaimWhileDeparting();
    SessionWin32Publication();
    SessionCreationPinWait();
    SessionAttachRundown();
    SessionTargetWake();
    SessionTargetWakeRace();
    SessionMovePublish();
    SessionSetKeepsProcess();
    SessionMoveProcess();
    SessionDriverUnload();
    SessionJoinWhileEnding();
    SessionMoveWhileTargetEnds();
    SessionWin32Retention();
    SessionCreateOutOfFrames();
    SessionMoveLastProcess();
    SessionNext();
    SessionSpaceRelease(&World.System);
    MiSessionTestSystem = NULL;
    WorldDestroy(&World);
}
