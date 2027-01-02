/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies while user32 frees cached clipboard data frees the rest of the cache list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/clipboard.c"
#include <hostrt.h>
#include <setjmp.h>

static LONG LockDepth;
static ULONG Callbacks;
static ULONG CacheFrees;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_CLIPBOARD)
        CacheFrees++;
    ExFreePool(P);
}

NTSTATUS
W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    const W32K_FREE_CACHED_DATA_PARAMS *Params = Arguments;

    HOST_CHECK(Callback == W32kCallbackFreeCachedClipboardData);
    HOST_CHECK(Length == sizeof(*Params));
    HOST_CHECK(Params->Format == CF_TEXT);
    HOST_CHECK(Result == NULL && ResultLength == NULL);
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    return STATUS_SUCCESS;
}

static VOID AddCache(PLIST_ENTRY List, ULONG_PTR Handle)
{
    PW32K_CLIP_CACHE Cache = ExAllocatePoolZero(PagedPool, sizeof(*Cache), W32K_TAG_CLIPBOARD);

    HOST_CHECK(Cache != NULL);
    Cache->Format = CF_TEXT;
    Cache->Handle = (HANDLE)Handle;
    InsertTailList(List, &Cache->Link);
}

static VOID TestFreeList(VOID)
{
    LIST_ENTRY List;

    InitializeListHead(&List);
    AddCache(&List, 0x100);
    AddCache(&List, 0x104);
    W32kEnterUserExclusive();
    W32kFreeCachedList(&List);
    W32kLeaveUser();
    HOST_CHECK(Callbacks == 2);
    HOST_CHECK(CacheFrees == 2);
    HOST_CHECK(IsListEmpty(&List));
    HOST_CHECK(Thread.PoolLocks == NULL);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID FreeBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];
    LIST_ENTRY List;

    Pad[0] = 0;
    InitializeListHead(&List);
    AddCache(&List, 0x108);
    AddCache(&List, 0x10C);
    W32kFreeCachedList(&List);
    HOST_CHECK_MSG(FALSE, "the cache free call returned from a dead thread");
}

static VOID TestThreadDeathInFree(VOID)
{
    Callbacks = 0;
    CacheFrees = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        FreeBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK(CacheFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK_MSG(Callbacks == 1, "the thread cleanup calls user mode %lu more times", (unsigned long)(Callbacks - 1));
    HOST_CHECK_MSG(CacheFrees == 2, "a thread that dies freeing cached clipboard data frees %lu of the 2 caches",
                   (unsigned long)CacheFrees);
}

int main(void)
{
    TestFreeList();
    TestThreadDeathInFree();
    return HOST_CHECK_DONE();
}
