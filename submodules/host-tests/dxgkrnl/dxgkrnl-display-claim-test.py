# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Display adapter session claims: provisional ownership, exact-attempt rollback, quota and teardown races
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
source = (root / 'drivers/directx/dxgkrnl/displayclaim.c').read_text()
source = source[source.index('#include "displayclaim.h"') + len('#include "displayclaim.h"'):]
header = (root / 'drivers/directx/dxgkrnl/displayclaim.h').read_text().replace('#pragma once', '')

fixture = r'''
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define VOID void
#define _In_
#define _Out_
#define _In_opt_
#define _Out_opt_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFu
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); fflush(stdout); _exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static const char *Scenario = "setup";
static void InitializeListHead(PLIST_ENTRY H) { H->Flink = H->Blink = H; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
static void RemoveEntryList(PLIST_ENTRY E) { E->Blink->Flink = E->Flink; E->Flink->Blink = E->Blink; }

@HEADER@
@SOURCE@

typedef struct { int Live; } OWNER;
typedef struct { volatile long Refs; volatile long Derefs; OWNER *Owner; } ATTEMPT;
static pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int Held;
static int SessionUp[16];
static volatile long LiveRefs;

static ULONG_PTR OpLock(PVOID C) { (void)C; CHECK(!Held); pthread_mutex_lock(&Lock); Held = 1; return 7; }
static VOID OpUnlock(PVOID C, ULONG_PTR T) { (void)C; CHECK(Held && T == 7); Held = 0; pthread_mutex_unlock(&Lock); }
static BOOLEAN OpOwnerLive(PVOID C, PVOID O) { (void)C; CHECK(Held); return ((OWNER *)O)->Live; }
static BOOLEAN OpSessionLive(PVOID C, ULONG S) { (void)C; CHECK(Held && S < 16); return SessionUp[S]; }
static VOID OpRef(PVOID C, PVOID A) { (void)C; CHECK(Held); __atomic_add_fetch(&((ATTEMPT *)A)->Refs, 1, __ATOMIC_SEQ_CST); __atomic_add_fetch(&LiveRefs, 1, __ATOMIC_SEQ_CST); }
static VOID OpDeref(PVOID C, PVOID A)
{
    (void)C;
    CHECK(!Held);
    CHECK(__atomic_sub_fetch(&((ATTEMPT *)A)->Refs, 1, __ATOMIC_SEQ_CST) >= 0);
    __atomic_add_fetch(&((ATTEMPT *)A)->Derefs, 1, __ATOMIC_SEQ_CST);
    __atomic_sub_fetch(&LiveRefs, 1, __ATOMIC_SEQ_CST);
}
static const DXGKP_CLAIM_OPS Ops = { OpLock, OpUnlock, OpOwnerLive, OpSessionLive, OpRef, OpDeref };

static DXGKP_CLAIM_TABLE Table;
static DXGKP_DISPLAY_CLAIM X, Y, Z;
static int PoolA, PoolB;
static OWNER OwnerA, OwnerB, OwnerC;
static ATTEMPT TA, TA2, TB, TC;

static void Reset(const char *Name)
{
    Scenario = Name;
    CHECK(LiveRefs == 0);
    memset(&X, 0, sizeof(X)); memset(&Y, 0, sizeof(Y)); memset(&Z, 0, sizeof(Z));
    X.SessionId = Y.SessionId = Z.SessionId = MAXULONG;
    DxgkpClaimTableInitialize(&Table, &Ops, NULL);
    DxgkpClaimLink(&Table, &X, &PoolA);
    DxgkpClaimLink(&Table, &Y, &PoolA);
    DxgkpClaimLink(&Table, &Z, &PoolB);
    OwnerA.Live = OwnerB.Live = OwnerC.Live = 1;
    memset(&TA, 0, sizeof(TA)); memset(&TA2, 0, sizeof(TA2)); memset(&TB, 0, sizeof(TB)); memset(&TC, 0, sizeof(TC));
    memset(SessionUp, 0, sizeof(SessionUp));
    SessionUp[5] = SessionUp[6] = SessionUp[7] = 1;
}

static void Finish(void)
{
    DxgkpClaimUnlink(&Table, &X);
    DxgkpClaimUnlink(&Table, &Y);
    DxgkpClaimUnlink(&Table, &Z);
    CHECK(LiveRefs == 0);
    CHECK(Table.Claims.Flink == &Table.Claims && Table.Claims.Blink == &Table.Claims);
}

static DXGKP_CLAIM_STATE State(PDXGKP_DISPLAY_CLAIM C, ULONG *S) { return DxgkpClaimQuery(&Table, C, S); }

static void Scenarios(void)
{
    ULONG S;

    Reset("rival-during-provisional");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(State(&X, &S) == DxgkpClaimProvisional && S == 5 && TA.Refs == 1);
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimRefused);
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, FALSE) == DxgkpClaimRefused);
    CHECK(State(&X, &S) == DxgkpClaimProvisional && S == 5 && TB.Refs == 0);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA, &OwnerA, TRUE) == DxgkpClaimRefused);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA) && TA.Refs == 0);
    CHECK(DxgkpClaimAcquire(&Table, &X, 7, &TC, &OwnerC, TRUE) == DxgkpClaimRefused);
    CHECK(State(&X, &S) == DxgkpClaimCommitted && S == 5);
    Finish();

    Reset("same-attempt-repeat-and-rollback");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimRepeat && TA.Refs == 1);
    CHECK(DxgkpClaimRollback(&Table, &X, &TA));
    CHECK(State(&X, NULL) == DxgkpClaimNone && TA.Refs == 0 && TA.Derefs == 1);
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("failed-repeat-while-provisional");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRefused);
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA2));
    CHECK(!DxgkpClaimCommit(&Table, &X, 5, &TA2));
    CHECK(State(&X, &S) == DxgkpClaimProvisional && S == 5 && TA.Refs == 1 && TA2.Refs == 0);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    Finish();

    Reset("failed-repeat-while-committed");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRepeat && TA2.Refs == 0);
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA2));
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA));
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA2) && TA2.Refs == 0);
    CHECK(!DxgkpClaimCommit(&Table, &X, 6, &TB));
    CHECK(State(&X, &S) == DxgkpClaimCommitted && S == 5);
    Finish();

    Reset("commit-needs-the-matching-attempt");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(!DxgkpClaimCommit(&Table, &X, 5, &TA2));
    CHECK(!DxgkpClaimCommit(&Table, &X, 6, &TA));
    CHECK(State(&X, &S) == DxgkpClaimProvisional && S == 5 && TA.Refs == 1);
    CHECK(!DxgkpClaimCommit(&Table, &Y, 5, &TA));
    CHECK(State(&Y, NULL) == DxgkpClaimNone);
    Finish();

    Reset("removing-refuses-all-new-use");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &Y, 6, &TB));
    DxgkpClaimSetRemoving(&Table, &X, TRUE);
    DxgkpClaimSetRemoving(&Table, &Y, TRUE);
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimRefused);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 6, &TB, &OwnerB, TRUE) == DxgkpClaimRefused);
    CHECK(!DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(!DxgkpClaimCommit(&Table, &Y, 6, &TB));
    CHECK(State(&X, NULL) == DxgkpClaimProvisional && State(&Y, NULL) == DxgkpClaimCommitted);
    Finish();

    Reset("same-session-disable");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(!DxgkpClaimDisable(&Table, &X, 6));
    CHECK(State(&X, &S) == DxgkpClaimCommitted && S == 5);
    CHECK(DxgkpClaimDisable(&Table, &X, 5));
    CHECK(State(&X, NULL) == DxgkpClaimNone && !DxgkpClaimDisable(&Table, &X, 5));
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimDisable(&Table, &X, 6) && TB.Refs == 0 && TB.Derefs == 1);
    CHECK(DxgkpClaimAcquire(&Table, &X, 7, &TC, &OwnerC, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("failed-repeat-then-disable-then-reuse");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRepeat);
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA2));
    CHECK(State(&X, &S) == DxgkpClaimCommitted && S == 5);
    CHECK(DxgkpClaimDisable(&Table, &X, 5));
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("claimant-exit-before-registration");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimAcquire(&Table, &Z, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    OwnerA.Live = 0;
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    CHECK(TA.Refs == 1 && TA.Derefs == 1);
    CHECK(DxgkpClaimOwnerExit(&Table, &OwnerA) == 1 && TA.Refs == 0);
    CHECK(State(&Z, NULL) == DxgkpClaimNone);
    CHECK(DxgkpClaimOwnerExit(&Table, &OwnerA) == 0);
    CHECK(!DxgkpClaimCommit(&Table, &Z, 5, &TA));
    Finish();

    Reset("committed-liveness-is-the-session");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    OwnerA.Live = 0;
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimRefused);
    CHECK(DxgkpClaimOwnerExit(&Table, &OwnerA) == 0);
    SessionUp[5] = 0;
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("explicit-then-automatic");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, FALSE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRefused);
    CHECK(DxgkpClaimAcquire(&Table, &Z, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("automatic-then-explicit");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA2, &OwnerA, FALSE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &Y, 5, &TA2));
    CHECK(State(&X, NULL) == DxgkpClaimCommitted && State(&Y, NULL) == DxgkpClaimCommitted);
    Finish();

    Reset("removing-sibling-not-counted");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
    DxgkpClaimSetRemoving(&Table, &X, TRUE);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimRollback(&Table, &Y, &TA2));
    DxgkpClaimSetRemoving(&Table, &X, FALSE);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRefused);
    DxgkpClaimSetRemoving(&Table, &Y, TRUE);
    CHECK(DxgkpClaimAcquire(&Table, &Y, 6, &TB, &OwnerB, TRUE) == DxgkpClaimRefused);
    Finish();

    Reset("removal-to-reuse");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    CHECK(DxgkpClaimUnlink(&Table, &X) && TA.Refs == 0 && TA.Derefs == 1);
    CHECK(!DxgkpClaimUnlink(&Table, &X) && TA.Derefs == 1);
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimRefused);
    CHECK(!DxgkpClaimCommit(&Table, &X, 5, &TA) && !DxgkpClaimRollback(&Table, &X, &TA));
    CHECK(DxgkpClaimAcquire(&Table, &Y, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimGranted);
    DxgkpClaimLink(&Table, &X, &PoolA);
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    Finish();

    Reset("stale-provisional-replaced");
    CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
    OwnerA.Live = 0;
    CHECK(DxgkpClaimAcquire(&Table, &X, 6, &TB, &OwnerB, TRUE) == DxgkpClaimGranted);
    CHECK(TA.Refs == 0 && TA.Derefs == 1 && TB.Refs == 1);
    CHECK(!DxgkpClaimRollback(&Table, &X, &TA) && !DxgkpClaimCommit(&Table, &X, 5, &TA));
    CHECK(DxgkpClaimOwnerExit(&Table, &OwnerA) == 0);
    Finish();
}

#define ROUNDS 2000
typedef struct { pthread_mutex_t M; pthread_cond_t C; int N, Seen; } BARRIER;
static BARRIER Start;
static void BarrierInit(BARRIER *B, int N) { pthread_mutex_init(&B->M, NULL); pthread_cond_init(&B->C, NULL); B->N = N; B->Seen = 0; }
static void BarrierWait(BARRIER *B)
{
    pthread_mutex_lock(&B->M);
    if (++B->Seen == B->N) pthread_cond_broadcast(&B->C);
    while (B->Seen < B->N) pthread_cond_wait(&B->C, &B->M);
    pthread_mutex_unlock(&B->M);
}
static void BarrierDestroy(BARRIER *B) { pthread_cond_destroy(&B->C); pthread_mutex_destroy(&B->M); }
typedef struct { int Kind; PDXGKP_DISPLAY_CLAIM Claim; ULONG Session; ATTEMPT *Attempt; OWNER *Owner; DXGKP_CLAIM_RESULT Result; ULONG Count; } RACER;

static void *Racer(void *P)
{
    RACER *R = P;
    BarrierWait(&Start);
    switch (R->Kind)
    {
        case 0: R->Result = DxgkpClaimAcquire(&Table, R->Claim, R->Session, R->Attempt, R->Owner, TRUE); break;
        case 1: R->Count = DxgkpClaimOwnerExit(&Table, R->Owner); break;
        case 2: R->Count = DxgkpClaimUnlink(&Table, R->Claim); break;
        case 3: R->Count = DxgkpClaimRollback(&Table, R->Claim, R->Attempt); break;
        case 4: R->Count = DxgkpClaimCommit(&Table, R->Claim, R->Session, R->Attempt); break;
        case 5: DxgkpClaimSetRemoving(&Table, R->Claim, TRUE); break;
    }
    return NULL;
}

static void Race(RACER *R, int N)
{
    pthread_t T[8];
    int I;
    BarrierInit(&Start, N);
    for (I = 0; I < N; I++) CHECK(pthread_create(&T[I], NULL, Racer, &R[I]) == 0);
    for (I = 0; I < N; I++) pthread_join(T[I], NULL);
    BarrierDestroy(&Start);
}

static void Races(void)
{
    int Round, I, Granted;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[3] = { { 0, &X, 5, &TA, &OwnerA }, { 0, &X, 6, &TB, &OwnerB }, { 0, &X, 7, &TC, &OwnerC } };
        Reset("rival-sessions-same-adapter");
        Race(R, 3);
        for (I = 0, Granted = 0; I < 3; I++) Granted += R[I].Result == DxgkpClaimGranted;
        CHECK(Granted == 1 && TA.Refs + TB.Refs + TC.Refs == 1);
        Finish();
    }
    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[2] = { { 0, &X, 5, &TA, &OwnerA }, { 0, &Y, 5, &TA2, &OwnerA } };
        Reset("one-session-two-adapters");
        Race(R, 2);
        CHECK((R[0].Result == DxgkpClaimGranted) + (R[1].Result == DxgkpClaimGranted) == 1);
        Finish();
    }
    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[2] = { { 1, &X, 5, &TA, &OwnerA }, { 2, &X, 5, &TA, &OwnerA } };
        Reset("exit-against-unlink");
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
        OwnerA.Live = 0;
        Race(R, 2);
        CHECK(TA.Derefs == 1 && TA.Refs == 0 && R[1].Count == 1);
        Finish();
    }
    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[3] = { { 4, &X, 5, &TA, &OwnerA }, { 3, &X, 5, &TA, &OwnerA }, { 1, &X, 5, &TA, &OwnerA } };
        Reset("commit-rollback-exit");
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
        Race(R, 3);
        CHECK(R[0].Count + R[1].Count + R[2].Count == 1 && TA.Derefs == 1 && TA.Refs == 0);
        CHECK(State(&X, NULL) == (R[0].Count ? DxgkpClaimCommitted : DxgkpClaimNone));
        Finish();
    }
}

static void RemovalRaces(void)
{
    int Round;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[2] = { { 4, &X, 5, &TA, &OwnerA }, { 5, &X, 5, &TA, &OwnerA } };
        Reset("commit-against-removal");
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
        Race(R, 2);
        CHECK(State(&X, NULL) == (R[0].Count ? DxgkpClaimCommitted : DxgkpClaimProvisional));
        CHECK(TA.Refs == (R[0].Count ? 0 : 1));
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimRefused);
        Finish();
    }
    for (Round = 0; Round < ROUNDS; Round++)
    {
        RACER R[2] = { { 0, &X, 5, &TA2, &OwnerA }, { 5, &X, 5, &TA, &OwnerA } };
        Reset("live-repeat-against-removal");
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA, &OwnerA, TRUE) == DxgkpClaimGranted);
        CHECK(DxgkpClaimCommit(&Table, &X, 5, &TA));
        Race(R, 2);
        CHECK(R[0].Result == DxgkpClaimRepeat || R[0].Result == DxgkpClaimRefused);
        CHECK(TA2.Refs == 0 && State(&X, NULL) == DxgkpClaimCommitted);
        CHECK(DxgkpClaimAcquire(&Table, &X, 5, &TA2, &OwnerA, TRUE) == DxgkpClaimRefused);
        Finish();
    }
}

static void Expect(void (*Body)(void), const char *Name)
{
    pid_t Child;
    int Status;
    fflush(stdout);
    Child = fork();
    if (Child == 0) { int Null = open("/dev/null", 1); dup2(Null, 1); Scenario = Name; Body(); _exit(0); }
    waitpid(Child, &Status, 0);
    if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 1) { printf("%s: expected an assertion\n", Name); exit(1); }
}

static void DoubleLink(void) { Reset("double-link"); DxgkpClaimLink(&Table, &X, &PoolA); }
static void SessionZero(void) { Reset("session-zero"); DxgkpClaimAcquire(&Table, &X, 0, &TA, &OwnerA, TRUE); }
static void TornState(void) { Reset("torn-state"); X.State = DxgkpClaimProvisional; DxgkpClaimQuery(&Table, &X, NULL); }

int main(void)
{
    Scenarios();
    Races();
    RemovalRaces();
    Expect(DoubleLink, "double-link");
    Expect(SessionZero, "session-zero");
    Expect(TornState, "torn-state");
    printf("dxgkrnl.display_claim: all scenarios passed\n");
    return 0;
}
'''

mutations = [
    ('rollback-session-only', 'Claim->State == DxgkpClaimProvisional && Claim->Attempt == Attempt)\n    {\n        Released = DxgkpClaimClearLocked(Claim);\n        RolledBack',
     'Claim->State == DxgkpClaimProvisional)\n    {\n        Released = DxgkpClaimClearLocked(Claim);\n        RolledBack'),
    ('commit-any-attempt', 'if (Claim->State != DxgkpClaimProvisional || Claim->Attempt != Attempt)', 'if (Claim->State != DxgkpClaimProvisional)'),
    ('repeat-any-attempt', '(Claim->State == DxgkpClaimCommitted || Claim->Attempt == Attempt)', 'TRUE'),
    ('no-provisional-liveness', 'return Table->Ops->OwnerLive(Table->Context, Claim->Owner);', 'return FALSE;'),
    ('committed-by-owner', 'return Table->Ops->SessionLive(Table->Context, Claim->SessionId);', 'return FALSE;'),
    ('no-quota', '    if (Automatic)\n    {\n        for', '    if (FALSE)\n    {\n        for'),
    ('quota-counts-removing', 'Other->Pool == Claim->Pool && !Other->Removing &&', 'Other->Pool == Claim->Pool &&'),
    ('quota-across-pools', 'Other != Claim && Other->Pool == Claim->Pool &&', 'Other != Claim &&'),
    ('removing-target-granted', 'if (!Claim->Linked || Claim->Removing)', 'if (!Claim->Linked)'),
    ('exit-keeps-provisional', 'if (Claim->State == DxgkpClaimProvisional && Claim->Owner == Owner)', 'if (FALSE)'),
    ('unlink-twice', '    if (Claim->Linked)\n    {\n        Released', '    if (TRUE)\n    {\n        Released'),
    ('repeat-before-removing', '''    if (!Claim->Linked || Claim->Removing)
        goto Done;
    if (DxgkpClaimLiveLocked(Table, Claim))
    {
        if (Claim->SessionId == SessionId &&
            (Claim->State == DxgkpClaimCommitted || Claim->Attempt == Attempt))
        {
            Result = DxgkpClaimRepeat;
        }
        goto Done;
    }
''', '''    if (DxgkpClaimLiveLocked(Table, Claim))
    {
        if (Claim->SessionId == SessionId &&
            (Claim->State == DxgkpClaimCommitted || Claim->Attempt == Attempt))
        {
            Result = DxgkpClaimRepeat;
        }
        goto Done;
    }
    if (!Claim->Linked || Claim->Removing)
        goto Done;
'''),
    ('commit-while-removing', 'if (!Claim->Linked || Claim->Removing || Claim->SessionId != SessionId)', 'if (!Claim->Linked || Claim->SessionId != SessionId)'),
    ('commit-any-session', 'if (!Claim->Linked || Claim->Removing || Claim->SessionId != SessionId)', 'if (!Claim->Linked || Claim->Removing)'),
    ('committed-repeat-refused', '    if (Claim->State == DxgkpClaimCommitted)\n        return TRUE;', '    if (Claim->State == DxgkpClaimCommitted)\n        return FALSE;'),
    ('disable-any-session', 'if (Claim->State != DxgkpClaimNone && Claim->SessionId == SessionId)', 'if (Claim->State != DxgkpClaimNone)'),
    ('disable-provisional-only', 'if (Claim->State != DxgkpClaimNone && Claim->SessionId == SessionId)', 'if (Claim->State == DxgkpClaimProvisional && Claim->SessionId == SessionId)'),
    ('stale-reference-kept', '    Released = DxgkpClaimClearLocked(Claim);\n    Table->Ops->ReferenceAttempt',
     '    DxgkpClaimClearLocked(Claim);\n    Table->Ops->ReferenceAttempt'),
]

def build_and_run(path, text, name, flags=()):
    (path / f'{name}.c').write_text(fixture.replace('@HEADER@', header).replace('@SOURCE@', text))
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-but-set-variable',
                    '-pthread', *flags, '-include', 'fcntl.h', str(path / f'{name}.c'), '-o', str(path / name)], check=True)
    return subprocess.run([str(path / name)], capture_output=True, text=True, timeout=300)

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    for flags in ([], ['-fsanitize=thread', '-g']):
        result = build_and_run(path, source, 'test', flags)
        print(result.stdout + result.stderr, end='')
        if result.returncode != 0:
            raise SystemExit(result.returncode)
    for name, old, new in mutations:
        assert source.count(old) == 1, name
        mutant = build_and_run(path, source.replace(old, new), 'mutant')
        if mutant.returncode == 0:
            raise SystemExit(f'mutation {name} survived')
        print(f'mutation {name} killed: {mutant.stdout.strip().splitlines()[-1] if mutant.stdout.strip() else mutant.returncode}')
