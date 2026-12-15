#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DxgkSyncWaitCorePublishBatch keeps validated progress monotonic across concurrent page updates
# COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
import argparse
import pathlib
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
dxgkrnl_dir = root / 'drivers/directx/dxgkrnl'

ntifs_stub = r'''
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef int32_t LONG, NTSTATUS;
typedef uint32_t ULONG;
typedef int64_t LONG64;
typedef uint64_t UINT64, *PUINT64;
typedef size_t SIZE_T, ULONG_PTR;

#define C_ASSERT(e) typedef char __C_ASSERT__[(e) ? 1 : -1]

#define FALSE 0
#define TRUE 1
#define NTAPI
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2

#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define _In_reads_(n)

#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(address, type, field) \
    ((type *)((char *)(address) - offsetof(type, field)))

#define STATUS_SUCCESS                ((NTSTATUS)0x00000000L)
#define STATUS_INVALID_PARAMETER      ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_REMOVED         ((NTSTATUS)0xC00002B6L)
#define STATUS_CANCELLED              ((NTSTATUS)0xC0000120L)
#define NT_SUCCESS(Status)            (((NTSTATUS)(Status)) >= 0)

typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct
{
    int Held;
    KIRQL SavedIrql;
} KSPIN_LOCK, *PKSPIN_LOCK;

static inline VOID InitializeListHead(PLIST_ENTRY Head)
{
    Head->Flink = Head->Blink = Head;
}

static inline BOOLEAN IsListEmpty(const LIST_ENTRY *Head)
{
    return Head->Flink == Head;
}

static inline VOID InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    PLIST_ENTRY Blink = Head->Blink;
    Entry->Flink = Head;
    Entry->Blink = Blink;
    Blink->Flink = Entry;
    Head->Blink = Entry;
}

static inline VOID InsertHeadList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    PLIST_ENTRY Flink = Head->Flink;
    Entry->Flink = Flink;
    Entry->Blink = Head;
    Flink->Blink = Entry;
    Head->Flink = Entry;
}

static inline VOID RemoveEntryList(PLIST_ENTRY Entry)
{
    PLIST_ENTRY Blink = Entry->Blink;
    PLIST_ENTRY Flink = Entry->Flink;
    Blink->Flink = Flink;
    Flink->Blink = Blink;
}

static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Flink = Head->Flink;
    RemoveEntryList(Flink);
    return Flink;
}

static inline VOID RtlZeroMemory(PVOID Destination, size_t Length)
{
    memset(Destination, 0, Length);
}

extern KIRQL g_CurrentIrql;
extern const char *g_Scenario;

static inline KIRQL KeGetCurrentIrql(void)
{
    return g_CurrentIrql;
}

static inline VOID KeInitializeSpinLock(PKSPIN_LOCK SpinLock)
{
    SpinLock->Held = 0;
    SpinLock->SavedIrql = PASSIVE_LEVEL;
}

static inline VOID KeAcquireSpinLock(PKSPIN_LOCK SpinLock, KIRQL *OldIrql)
{
    if (SpinLock->Held)
    {
        fprintf(stderr, "FAIL [%s]: recursive SpinLock acquire\n", g_Scenario);
        exit(1);
    }
    *OldIrql = g_CurrentIrql;
    SpinLock->SavedIrql = g_CurrentIrql;
    if (g_CurrentIrql < DISPATCH_LEVEL)
        g_CurrentIrql = DISPATCH_LEVEL;
    SpinLock->Held = 1;
}

static inline VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql)
{
    if (!SpinLock->Held)
    {
        fprintf(stderr, "FAIL [%s]: unmatched SpinLock release\n", g_Scenario);
        exit(1);
    }
    SpinLock->Held = 0;
    g_CurrentIrql = OldIrql;
}

static inline VOID KeMemoryBarrier(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

typedef LONG64 (*HOST_CAS64_HOOK)(volatile LONG64 *Destination, LONG64 Exchange, LONG64 Comperand);
extern HOST_CAS64_HOOK g_Cas64Hook;

static inline LONG64 InterlockedCompareExchange64(volatile LONG64 *Destination, LONG64 Exchange, LONG64 Comperand)
{
    if (g_Cas64Hook != NULL)
        return g_Cas64Hook(Destination, Exchange, Comperand);
    LONG64 Expected = Comperand;
    __atomic_compare_exchange_n(Destination, &Expected, Exchange, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}

static inline LONG64 InterlockedExchange64(volatile LONG64 *Destination, LONG64 Value)
{
    return __atomic_exchange_n(Destination, Value, __ATOMIC_SEQ_CST);
}

#define ASSERT(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s]: ASSERT(%s) at %s:%d\n", g_Scenario, #cond, __FILE__, __LINE__); \
        exit(1); \
    } \
} while (0)
'''

test_driver = r'''
#include "sync_wait_core.h"

KIRQL g_CurrentIrql = PASSIVE_LEVEL;
const char *g_Scenario = "init";
HOST_CAS64_HOOK g_Cas64Hook = NULL;

static int Failures = 0;
#define CHECK(cond, fmt, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s]: " fmt " (%s:%d)\n", g_Scenario, ##__VA_ARGS__, __FILE__, __LINE__); \
        Failures++; \
    } \
} while (0)

typedef struct
{
    LONG CompletionCount;
    NTSTATUS LastStatus;
} TEST_WAITER_CTX;

static VOID NTAPI TestComplete(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request,
    _In_ NTSTATUS Status,
    _In_opt_ PVOID Context)
{
    TEST_WAITER_CTX *Ctx = (TEST_WAITER_CTX *)Context;
    (void)Request;
    Ctx->CompletionCount++;
    Ctx->LastStatus = Status;
}

static LONG64 RawCas64(volatile LONG64 *Destination, LONG64 Exchange, LONG64 Comperand)
{
    LONG64 Expected = Comperand;
    __atomic_compare_exchange_n(Destination, &Expected, Exchange, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}

static volatile UINT64 *g_WatchedPage = NULL;
static LONG g_PageReadCount = 0;
static LONG g_PageWriteCount = 0;
static UINT64 g_InjectOnFirstRead = 0;
static BOOLEAN g_InjectValid = FALSE;

static LONG64 HookedCas64(volatile LONG64 *Destination, LONG64 Exchange, LONG64 Comperand)
{
    LONG64 Observed = RawCas64(Destination, Exchange, Comperand);
    if ((volatile UINT64 *)Destination == g_WatchedPage)
    {
        if (Exchange == 0 && Comperand == 0)
        {
            g_PageReadCount++;
            if (g_InjectValid && g_PageReadCount == 1)
            {
                __atomic_store_n((volatile LONG64 *)Destination, (LONG64)g_InjectOnFirstRead, __ATOMIC_SEQ_CST);
            }
        }
        else if (Exchange != Comperand && Observed == Comperand)
        {
            g_PageWriteCount++;
        }
    }
    return Observed;
}

static void SetupHook(volatile UINT64 *Page, BOOLEAN Inject, UINT64 NextValue)
{
    g_WatchedPage = Page;
    g_PageReadCount = 0;
    g_PageWriteCount = 0;
    g_InjectValid = Inject;
    g_InjectOnFirstRead = NextValue;
    g_Cas64Hook = HookedCas64;
}

static void ClearHook(void)
{
    g_Cas64Hook = NULL;
    g_WatchedPage = NULL;
    g_InjectValid = FALSE;
}

int main(void)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    ULONG Obj = 1;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);

    /*
     * 1. Interleaving: validation sees Page=10 (Cached=7, NewValue=5), then an out-of-order
     *    GPU engine overwrites PublishedValue down to 6 before publication reads the page.
     *    FenceValue must not regress 7 -> 6, PublishedValue must be restored to 10, and
     *    the parked waiter for 10 must complete identically to a stable page.
     */
    {
        volatile LONG64 FenceValue = 7;
        volatile UINT64 PublishedValue = 10;
        DXGK_SYNC_WAIT_CORE_TARGET Target = { &Obj, &FenceValue, 10 };
        DXGK_SYNC_WAIT_CORE_REQUEST Req;
        TEST_WAITER_CTX Ctx = { 0, -1 };
        DXGK_SYNC_WAIT_CORE_UPDATE Update = { &Obj, &FenceValue, &PublishedValue, 5 };
        NTSTATUS Status;

        g_Scenario = "gpu_page_rewinds_10_to_6_between_validate_and_publish";
        DxgkSyncWaitCoreInitializeRequest(&Req, &Target, 1, FALSE, NULL, TestComplete, &Ctx);
        CHECK(DxgkSyncWaitCoreRegister(&Registry, &Req) == STATUS_SUCCESS, "register failed");
        CHECK(Ctx.CompletionCount == 0, "waiter completed prematurely");

        SetupHook(&PublishedValue, TRUE, 6);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
        ClearHook();

        CHECK(Status == STATUS_SUCCESS, "publish status 0x%x", Status);
        CHECK(FenceValue == 10, "FenceValue=%lld expected 10 (must not drop 7->6)", (long long)FenceValue);
        CHECK(PublishedValue == 10, "PublishedValue=%llu expected 10", (unsigned long long)PublishedValue);
        CHECK(Ctx.CompletionCount == 1 && Ctx.LastStatus == STATUS_SUCCESS,
              "waiter for 10 stayed pending (count=%d)", Ctx.CompletionCount);
        CHECK(DxgkSyncWaitCoreIsEmpty(&Registry), "registry not empty");
        if (Ctx.CompletionCount == 0)
            DxgkSyncWaitCoreCancelObject(&Registry, &Obj, STATUS_CANCELLED);
    }

    /*
     * 2. Same setup with NewValue=8 (> Cached=7) while GPU page drops 10 -> 6 between passes.
     */
    {
        volatile LONG64 FenceValue = 7;
        volatile UINT64 PublishedValue = 10;
        DXGK_SYNC_WAIT_CORE_TARGET Target = { &Obj, &FenceValue, 10 };
        DXGK_SYNC_WAIT_CORE_REQUEST Req;
        TEST_WAITER_CTX Ctx = { 0, -1 };
        DXGK_SYNC_WAIT_CORE_UPDATE Update = { &Obj, &FenceValue, &PublishedValue, 8 };
        NTSTATUS Status;

        g_Scenario = "gpu_page_rewinds_10_to_6_with_new_8";
        DxgkSyncWaitCoreInitializeRequest(&Req, &Target, 1, FALSE, NULL, TestComplete, &Ctx);
        CHECK(DxgkSyncWaitCoreRegister(&Registry, &Req) == STATUS_SUCCESS, "register failed");

        SetupHook(&PublishedValue, TRUE, 6);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
        ClearHook();

        CHECK(Status == STATUS_SUCCESS, "publish status 0x%x", Status);
        CHECK(FenceValue == 10, "FenceValue=%lld expected 10", (long long)FenceValue);
        CHECK(PublishedValue == 10, "PublishedValue=%llu expected 10", (unsigned long long)PublishedValue);
        CHECK(Ctx.CompletionCount == 1, "waiter for 10 did not wake");
        CHECK(DxgkSyncWaitCoreIsEmpty(&Registry), "registry not empty");
        if (Ctx.CompletionCount == 0)
            DxgkSyncWaitCoreCancelObject(&Registry, &Obj, STATUS_CANCELLED);
    }

    /*
     * 3. Forward progress race: validation sees 10, GPU advances page to 12 before publish.
     *    Both FenceValue and PublishedValue must reach 12 and satisfy waiter for 12.
     */
    {
        volatile LONG64 FenceValue = 7;
        volatile UINT64 PublishedValue = 10;
        DXGK_SYNC_WAIT_CORE_TARGET Target10 = { &Obj, &FenceValue, 10 };
        DXGK_SYNC_WAIT_CORE_TARGET Target12 = { &Obj, &FenceValue, 12 };
        DXGK_SYNC_WAIT_CORE_REQUEST Req10, Req12;
        TEST_WAITER_CTX Ctx10 = { 0, -1 }, Ctx12 = { 0, -1 };
        DXGK_SYNC_WAIT_CORE_UPDATE Update = { &Obj, &FenceValue, &PublishedValue, 5 };
        NTSTATUS Status;

        g_Scenario = "gpu_page_advances_10_to_12_between_validate_and_publish";
        DxgkSyncWaitCoreInitializeRequest(&Req10, &Target10, 1, FALSE, NULL, TestComplete, &Ctx10);
        DxgkSyncWaitCoreInitializeRequest(&Req12, &Target12, 1, FALSE, NULL, TestComplete, &Ctx12);
        CHECK(DxgkSyncWaitCoreRegister(&Registry, &Req10) == STATUS_SUCCESS, "reg10 failed");
        CHECK(DxgkSyncWaitCoreRegister(&Registry, &Req12) == STATUS_SUCCESS, "reg12 failed");

        SetupHook(&PublishedValue, TRUE, 12);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
        ClearHook();

        CHECK(Status == STATUS_SUCCESS, "publish status 0x%x", Status);
        CHECK(FenceValue == 12, "FenceValue=%lld expected 12", (long long)FenceValue);
        CHECK(PublishedValue == 12, "PublishedValue=%llu expected 12", (unsigned long long)PublishedValue);
        CHECK(Ctx10.CompletionCount == 1 && Ctx12.CompletionCount == 1,
              "waiters count %d/%d expected 1/1", Ctx10.CompletionCount, Ctx12.CompletionCount);
        CHECK(DxgkSyncWaitCoreIsEmpty(&Registry), "registry not empty");
        if (!DxgkSyncWaitCoreIsEmpty(&Registry))
            DxgkSyncWaitCoreCancelObject(&Registry, &Obj, STATUS_CANCELLED);
    }

    /*
     * 4. Descending duplicate updates targeting the same fence inside one batch must stay monotonic,
     *    including when PublishedValue is NULL, and a mixed batch must still refuse atomically.
     */
    {
        volatile LONG64 FenceValue = 4;
        volatile UINT64 PublishedValue = 4;
        DXGK_SYNC_WAIT_CORE_UPDATE SameObjBatch[2] = {
            { &Obj, &FenceValue, &PublishedValue, 10 },
            { &Obj, &FenceValue, &PublishedValue, 5 },
        };
        DXGK_SYNC_WAIT_CORE_UPDATE NoPageBatch[2] = {
            { &Obj, &FenceValue, NULL, 20 },
            { &Obj, &FenceValue, NULL, 12 },
        };
        NTSTATUS Status;

        g_Scenario = "descending_duplicate_entries_in_batch";
        Status = DxgkSyncWaitCorePublishBatch(&Registry, SameObjBatch, 2, FALSE, NULL, NULL);
        CHECK(Status == STATUS_SUCCESS, "batch status 0x%x", Status);
        CHECK(FenceValue == 10, "FenceValue=%lld expected 10", (long long)FenceValue);
        CHECK(PublishedValue == 10, "PublishedValue=%llu expected 10", (unsigned long long)PublishedValue);

        Status = DxgkSyncWaitCorePublishBatch(&Registry, NoPageBatch, 2, FALSE, NULL, NULL);
        CHECK(Status == STATUS_SUCCESS, "no-page batch status 0x%x", Status);
        CHECK(FenceValue == 20, "FenceValue=%lld expected 20", (long long)FenceValue);
    }

    {
        volatile LONG64 FenceA = 7, FenceB = 20;
        volatile UINT64 PageA = 10, PageB = 20;
        ULONG ObjB = 2;
        DXGK_SYNC_WAIT_CORE_UPDATE Mixed[2] = {
            { &Obj, &FenceA, &PageA, 5 },
            { &ObjB, &FenceB, &PageB, 15 },
        };
        NTSTATUS Status;

        g_Scenario = "mixed_batch_atomic_reject_preserves_dropped_page";
        SetupHook(&PageA, TRUE, 6);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, Mixed, 2, FALSE, NULL, NULL);
        ClearHook();
        CHECK(Status == STATUS_INVALID_PARAMETER, "status 0x%x expected STATUS_INVALID_PARAMETER", Status);
        CHECK(FenceA == 7, "FenceA mutated to %lld", (long long)FenceA);
        CHECK(FenceB == 20 && PageB == 20, "second entry mutated");
    }

    /*
     * 5. Steady GPU page (10) with older retirement (5) must avoid redundant store writes
     *    to the GPU-mapped monitored page.
     */
    {
        volatile LONG64 FenceValue = 7;
        volatile UINT64 PublishedValue = 10;
        DXGK_SYNC_WAIT_CORE_UPDATE Update = { &Obj, &FenceValue, &PublishedValue, 5 };
        NTSTATUS Status;

        g_Scenario = "steady_page_no_redundant_write";
        SetupHook(&PublishedValue, FALSE, 0);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
        ClearHook();

        CHECK(Status == STATUS_SUCCESS, "status 0x%x", Status);
        CHECK(FenceValue == 10 && PublishedValue == 10, "values %lld/%llu", (long long)FenceValue, (unsigned long long)PublishedValue);
        CHECK(g_PageWriteCount == 0, "unexpected write count %d on steady page", g_PageWriteCount);
    }

    /*
     * 6. Batch size is bounded at DXGK_SYNC_WAIT_CORE_MAX_BATCH (32): max batch succeeds
     *    without heap allocation, and over-limit batches fail cleanly without mutating state.
     */
    {
        enum { OVER_LIMIT_COUNT = DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1 };
        volatile LONG64 Fences[OVER_LIMIT_COUNT];
        volatile UINT64 Pages[OVER_LIMIT_COUNT];
        ULONG Objs[OVER_LIMIT_COUNT];
        DXGK_SYNC_WAIT_CORE_UPDATE Batch[OVER_LIMIT_COUNT];
        NTSTATUS Status;
        int i;

        g_Scenario = "batch_limit_enforced_without_pool";
        for (i = 0; i < OVER_LIMIT_COUNT; ++i)
        {
            Objs[i] = (ULONG)(100 + i);
            Fences[i] = 7;
            Pages[i] = 10;
            Batch[i].Object = &Objs[i];
            Batch[i].FenceValue = &Fences[i];
            Batch[i].PublishedValue = &Pages[i];
            Batch[i].NewValue = 5;
        }
        Status = DxgkSyncWaitCorePublishBatch(&Registry, Batch, OVER_LIMIT_COUNT, FALSE, NULL, NULL);
        CHECK(Status == STATUS_INVALID_PARAMETER, "over-limit status 0x%x expected STATUS_INVALID_PARAMETER", Status);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, Batch, OVER_LIMIT_COUNT, TRUE, NULL, NULL);
        CHECK(Status == STATUS_INVALID_PARAMETER, "over-limit rewind status 0x%x expected STATUS_INVALID_PARAMETER", Status);
        CHECK(Fences[0] == 7 && Fences[OVER_LIMIT_COUNT - 1] == 7 &&
              Pages[0] == 10 && Pages[OVER_LIMIT_COUNT - 1] == 10,
              "over-limit batch mutated state");

        Status = DxgkSyncWaitCorePublishBatch(&Registry, Batch, DXGK_SYNC_WAIT_CORE_MAX_BATCH, FALSE, NULL, NULL);
        CHECK(Status == STATUS_SUCCESS, "max batch failed 0x%x", Status);
        CHECK(Fences[0] == 10 && Fences[DXGK_SYNC_WAIT_CORE_MAX_BATCH - 1] == 10 &&
              Fences[OVER_LIMIT_COUNT - 1] == 7,
              "endpoints %lld/%lld/%lld",
              (long long)Fences[0],
              (long long)Fences[DXGK_SYNC_WAIT_CORE_MAX_BATCH - 1],
              (long long)Fences[OVER_LIMIT_COUNT - 1]);
    }

    if (Failures == 0)
        puts("dxgkrnl sync wait publish: PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory(prefix='dxgkrnl-sync-wait-publish-') as tmp:
    d = pathlib.Path(tmp)
    (d / 'ntifs.h').write_text(ntifs_stub)
    (d / 'test_driver.c').write_text(test_driver)
    exe = d / 'sync_wait_publish_test'
    build = subprocess.run(
        [
            args.cc,
            '-std=gnu11',
            '-fsanitize=address,undefined',
            '-Wall',
            '-Wextra',
            '-Werror',
            '-Wno-unused-parameter',
            '-I', str(d),
            '-I', str(dxgkrnl_dir),
            str(dxgkrnl_dir / 'sync_wait_core.c'),
            str(d / 'test_driver.c'),
            '-o', str(exe),
        ],
        capture_output=True,
        text=True,
    )
    if build.returncode != 0:
        sys.stdout.write(build.stdout)
        sys.stderr.write(build.stderr)
        print('FAIL fixture build failed')
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    sys.exit(run.returncode)
