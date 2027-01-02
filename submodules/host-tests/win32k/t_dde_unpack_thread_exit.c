/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies while user32 unpacks a posted DDE message leaves the message freeable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/message.c"
#include <hostrt.h>
#include <setjmp.h>

static LONG LockDepth;
static ULONG Callbacks;
static ULONG ParamsFrees;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_QUEUE Queue;
static W32K_POSTED_MESSAGE Posted;
static UCHAR DdeData[16];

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
    HOST_CHECK_MSG(P != &Posted, "the posted message is freed by the unpack call");
    if (Tag == W32K_TAG_MESSAGE)
        ParamsFrees++;
    ExFreePool(P);
}

NTSTATUS
W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    HOST_CHECK(Callback == W32kCallbackUnpackDDEMessage);
    HOST_CHECK(Arguments != NULL && Length == FIELD_OFFSET(W32K_UNPACK_DDE_PARAMS, Data) + sizeof(DdeData));
    HOST_CHECK_MSG(Posted.Busy, "the posted message is not busy during the unpack call");
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    if (Result != NULL)
        *Result = NULL;
    if (ResultLength != NULL)
        *ResultLength = 0;
    return STATUS_UNSUCCESSFUL;
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID UnpackBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kUnpackPostedDde(&Queue, &Posted);
    HOST_CHECK_MSG(FALSE, "the unpack call returned from a dead thread");
}

static VOID TestThreadDeathInUnpack(VOID)
{
    InitializeListHead(&Queue.Posted);
    Posted.Message.message = WM_DDE_DATA;
    Posted.DdeData = DdeData;
    Posted.DdeSize = sizeof(DdeData);
    Posted.DdePacked = TRUE;

    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    W32kLinkPosted(&Queue, &Posted);
    if (!setjmp(ThreadDeath))
        UnpackBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK(ParamsFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK_MSG(ParamsFrees == 1, "the thread cleanup frees %lu unpack parameter blocks", (unsigned long)ParamsFrees);
    HOST_CHECK_MSG(!Posted.Busy, "a thread that dies in the DDE unpack call leaves its posted message busy");
    HOST_CHECK(Posted.DdePacked);
    HOST_CHECK(Queue.Posted.Flink == &Posted.Link);
    HOST_CHECK(Queue.PostedCount == 1);
}

int main(void)
{
    TestThreadDeathInUnpack();
    return HOST_CHECK_DONE();
}
