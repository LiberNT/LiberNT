/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The running calls of hook procedures are forgotten when their thread ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/hook.c"
#include <hostrt.h>

static THREADINFO Threads[2];
static PTHREADINFO Current;
static DESKTOP Desktop;
static DESKTOPINFO DesktopInfo;
static HOOK Hooks[3];
static LONG References;

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return Current;
}

BOOL FASTCALL UserIsEntered(VOID)
{
    return TRUE;
}

BOOL FASTCALL UserIsEnteredExclusive(VOID)
{
    return TRUE;
}

BOOLEAN FASTCALL UserDomainLockExclusive(USER_DOMAIN_LOCK_TYPE Type)
{
    UNREFERENCED_PARAMETER(Type);
    return TRUE;
}

VOID FASTCALL UserDomainUnlockExclusive(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Locked)
{
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Locked);
}

VOID FASTCALL UserReferenceObject(PVOID Object)
{
    UNREFERENCED_PARAMETER(Object);
    References++;
}

BOOL FASTCALL UserDereferenceObject(PVOID Object)
{
    UNREFERENCED_PARAMETER(Object);
    References--;
    return FALSE;
}

static ULONG CountCalls(PTHREADINFO pti)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = gHookCalls.Flink; Entry != &gHookCalls; Entry = Entry->Flink)
        Count += CONTAINING_RECORD(Entry, HOOK_CALL, Entry)->pti == pti;
    return Count;
}

static void Begin(ULONG Thread, PHOOK_CALL Call, ULONG Hook)
{
    Current = &Threads[Thread];
    IntBeginHookCall(Call, &Hooks[Hook]);
}

/* Order: the threads that begin a call of hook 0, 1 and so on, oldest first */
static void EndThreadInCalls(ULONG First, ULONG Second, ULONG Third)
{
    HOOK_CALL Calls[3];
    ULONG Order[3] = { First, Second, Third }, Depth[2] = { 0, 0 }, i;

    for (i = 0; i < RTL_NUMBER_OF(Order); i++)
        Begin(Order[i], &Calls[i], Depth[Order[i]]++);
    HOST_CHECK(CountCalls(&Threads[0]) == Depth[0] && CountCalls(&Threads[1]) == Depth[1]);
    HOST_CHECK(Threads[0].sphkCurrent != NULL);

    IntForgetHookCalls(&Threads[0]);
    HOST_CHECK_MSG(CountCalls(&Threads[0]) == 0, "%u calls of the ended thread are left", CountCalls(&Threads[0]));
    HOST_CHECK(Threads[0].sphkCurrent == NULL);
    HOST_CHECK(IntGetNextHookToCall(&Threads[0]) == NULL);
    HOST_CHECK(CountCalls(&Threads[1]) == Depth[1]);
    for (i = 0; i < RTL_NUMBER_OF(Hooks); i++)
    {
        PHOOK Expected = i < Depth[1] && i + 1 < RTL_NUMBER_OF(Hooks) ? &Hooks[i + 1] : NULL;

        HOST_CHECK_MSG(Hooks[i].phkNext == Expected, "hook %u: next %p, expected %p", i, Hooks[i].phkNext, Expected);
    }

    /* The references go with the list of the thread */
    References -= Depth[0];
    Threads[0].ReferencesList.Next = NULL;

    Current = &Threads[1];
    for (i = RTL_NUMBER_OF(Order); i-- > 0;)
    {
        if (Order[i] == 1)
        {
            HOST_CHECK(Threads[1].sphkCurrent == Calls[i].Hook);
            IntEndHookCall(&Calls[i]);
        }
    }
    HOST_CHECK(IsListEmpty(&gHookCalls));
    HOST_CHECK(Threads[1].sphkCurrent == NULL);
    HOST_CHECK_MSG(References == 0, "%d references are left", References);
}

int main(void)
{
    PLIST_ENTRY Chain = &DesktopInfo.aphkStart[HOOKID_TO_INDEX(WH_CBT)];
    ULONG i;

    Desktop.pDeskInfo = &DesktopInfo;
    Threads[0].rpdesk = Threads[1].rpdesk = &Desktop;
    InitializeListHead(Chain);
    for (i = 0; i < RTL_NUMBER_OF(Hooks); i++)
    {
        Hooks[i].HookId = WH_CBT;
        InsertTailList(Chain, &Hooks[i].Chain);
    }

    EndThreadInCalls(0, 0, 0);
    EndThreadInCalls(0, 0, 1);
    EndThreadInCalls(0, 1, 0);
    EndThreadInCalls(1, 0, 0);
    EndThreadInCalls(1, 0, 1);
    EndThreadInCalls(0, 1, 1);
    EndThreadInCalls(1, 1, 0);
    return HOST_CHECK_DONE();
}
