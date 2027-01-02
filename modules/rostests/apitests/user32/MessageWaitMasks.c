/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Which wake masks and flags the waits for messages and the queue status accept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define UNTOUCHED 0xdeadbeef
#define WAIT_FLAGS 0x1f
#define STATUS_BITS (QS_ALLINPUT | QS_ALLPOSTMESSAGE | 0x4000)

typedef DWORD (NTAPI *QUEUE_STATUS)(UINT Flags);

static void
CheckMasks(HANDLE Event)
{
    static const DWORD Masks[] = { 0, 0x2407, 0x3cff, 0x7fff, 0xffff, 0xffff0000, 0xffffffff };
    static const DWORD Flags[] = { 0, MWMO_ALERTABLE, MWMO_INPUTAVAILABLE, MWMO_INPUTAVAILABLE | MWMO_ALERTABLE };
    DWORD Result, Mask;
    UINT Index, Kind;

    for (Index = 0; Index < 32 + ARRAYSIZE(Masks); Index++)
    {
        Mask = Index < 32 ? 1u << Index : Masks[Index - 32];
        for (Kind = 0; Kind < ARRAYSIZE(Flags); Kind++)
        {
            SetLastError(UNTOUCHED);
            Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, Mask, Flags[Kind]);
            ok(Result == WAIT_TIMEOUT, "mask %08lx flags %lx: result %lx\n", Mask, Flags[Kind], Result);
            ok(GetLastError() == UNTOUCHED, "mask %08lx flags %lx: error %lu\n", Mask, Flags[Kind], GetLastError());

            SetLastError(UNTOUCHED);
            Result = MsgWaitForMultipleObjectsEx(1, &Event, 0, Mask, Flags[Kind]);
            ok(Result == WAIT_TIMEOUT, "mask %08lx flags %lx with an event: result %lx\n", Mask, Flags[Kind], Result);
            ok(GetLastError() == UNTOUCHED, "mask %08lx flags %lx with an event: error %lu\n", Mask, Flags[Kind], GetLastError());
        }

        SetLastError(UNTOUCHED);
        Result = MsgWaitForMultipleObjects(1, &Event, FALSE, 0, Mask);
        ok(Result == WAIT_TIMEOUT, "mask %08lx: result %lx\n", Mask, Result);
        ok(GetLastError() == UNTOUCHED, "mask %08lx: error %lu\n", Mask, GetLastError());
    }
}

static void
CheckFlags(HANDLE Event)
{
    DWORD Result, Expected;
    UINT Index;

    for (Index = 0; Index < 32; Index++)
    {
        Expected = ((1u << Index) & WAIT_FLAGS) ? WAIT_TIMEOUT : WAIT_FAILED;
        SetLastError(UNTOUCHED);
        Result = MsgWaitForMultipleObjectsEx(1, &Event, 0, QS_ALLINPUT, 1u << Index);
        ok(Result == Expected, "flag %08x: result %lx, expected %lx\n", 1u << Index, Result, Expected);
        ok(GetLastError() == (Expected == WAIT_FAILED ? ERROR_INVALID_PARAMETER : UNTOUCHED),
           "flag %08x: error %lu\n", 1u << Index, GetLastError());
    }
}

static void
CheckStatus(QUEUE_STATUS Status, const char *Name, DWORD Accepted)
{
    DWORD Result, Error;
    UINT Index;

    for (Index = 0; Index < 32; Index++)
    {
        SetLastError(UNTOUCHED);
        Result = Status(1u << Index);
        Error = GetLastError();
        ok(Result == 0, "%s bit %08x: result %lx\n", Name, 1u << Index, Result);
        ok(Error == (((1u << Index) & Accepted) ? UNTOUCHED : ERROR_INVALID_FLAGS),
           "%s bit %08x: error %lu\n", Name, 1u << Index, Error);
    }
}

static void
CheckPosted(void)
{
    DWORD Result, Expected, Mask;
    UINT Index;
    MSG Msg;

    ok(PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0), "posting failed with %lu\n", GetLastError());
    for (Index = 0; Index < 32; Index++)
    {
        Mask = 1u << Index;
        Expected = (Mask & (QS_POSTMESSAGE | QS_ALLPOSTMESSAGE)) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
        Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, Mask, MWMO_INPUTAVAILABLE);
        ok(Result == Expected, "posted, mask %08lx: result %lx, expected %lx\n", Mask, Result, Expected);
        Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, ~(DWORD)(QS_POSTMESSAGE | QS_ALLPOSTMESSAGE) & ~Mask, MWMO_INPUTAVAILABLE);
        ok(Result == WAIT_TIMEOUT, "posted, all other bits but %08lx: result %lx\n", Mask, Result);
    }
    Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, 0x2407 | QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
    ok(Result == WAIT_OBJECT_0, "posted, input, events and posted messages: result %lx\n", Result);
    ok(PeekMessageW(&Msg, NULL, WM_USER, WM_USER, PM_REMOVE), "the posted message is gone\n");
    Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, 0x2407 | QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
    ok(Result == WAIT_TIMEOUT, "read, input, events and posted messages: result %lx\n", Result);
}

static DWORD WINAPI
MaskThread(PVOID Parameter)
{
    QUEUE_STATUS Readonly = (QUEUE_STATUS)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserGetQueueStatusReadonly");
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    MSG Msg;

    ok(Event != NULL, "CreateEventW failed with %lu\n", GetLastError());
    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    CheckMasks(Event);
    CheckFlags(Event);
    CheckStatus((QUEUE_STATUS)GetQueueStatus, "GetQueueStatus", STATUS_BITS);
    ok(Readonly != NULL, "win32u has no NtUserGetQueueStatusReadonly\n");
    if (Readonly)
        CheckStatus(Readonly, "NtUserGetQueueStatusReadonly", 0xffffffff);
    CheckPosted();
    CloseHandle(Event);
    return 0;
}

START_TEST(MessageWaitMasks)
{
    HANDLE Thread = CreateThread(NULL, 0, MaskThread, NULL, 0, NULL);

    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}
