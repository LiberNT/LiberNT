/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a desktop's name stays retired while its final delete is pending
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define RETIRE_ROUNDS 5

typedef struct
{
    PCWSTR Name;
    BOOL Found;
} FIND_DESKTOP;

static BOOL CALLBACK
FindDesktopProc(LPWSTR Name, LPARAM Param)
{
    FIND_DESKTOP *Find = (FIND_DESKTOP *)Param;

    if (!lstrcmpiW(Name, Find->Name))
        Find->Found = TRUE;
    return TRUE;
}

static BOOL
DesktopListed(PCWSTR Name)
{
    FIND_DESKTOP Find = { Name, FALSE };

    ok(EnumDesktopsW(GetProcessWindowStation(), FindDesktopProc, (LPARAM)&Find),
       "EnumDesktopsW failed: %lu\n", GetLastError());
    return Find.Found;
}

static DWORD WINAPI
CloseThread(PVOID Param)
{
    return CloseHandle((HANDLE)Param) ? ERROR_SUCCESS : GetLastError();
}

static HANDLE
RoundEvent(PCWSTR Kind, DWORD Session, PCWSTR DesktopName, BOOL ManualReset)
{
    WCHAR Name[128];

    wsprintfW(Name, L"Global\\LiberNTDesktopDelete%ls-%lu-%ls", Kind, Session, DesktopName);
    return CreateEventW(NULL, ManualReset, FALSE, Name);
}

static BOOL
RetireRound(DWORD Session, ULONG Round)
{
    WCHAR DesktopName[40];
    HANDLE Thread, Arrived, Release, Done;
    HDESK Desktop, Reopened, Recreated;
    DWORD Result = 0;
    WCHAR Found[80];
    DWORD Length;
    BOOL Paused = FALSE;

    wsprintfW(DesktopName, L"LntRetirePause%lu", Round);
    Arrived = RoundEvent(L"Arrived", Session, DesktopName, FALSE);
    Release = RoundEvent(L"Release", Session, DesktopName, TRUE);
    Done = RoundEvent(L"Done", Session, DesktopName, TRUE);
    if (!Arrived || !Release || !Done)
    {
        skip("Creating the pause events needs the global namespace: %lu\n", GetLastError());
        goto cleanup;
    }

    Desktop = CreateDesktopW(DesktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (!Desktop)
        goto cleanup;
    ok(DesktopListed(DesktopName), "the new desktop is not enumerated\n");
    ok(SetHandleInformation(Desktop, HANDLE_FLAG_PROTECT_FROM_CLOSE, 0),
       "SetHandleInformation failed: %lu\n", GetLastError());

    Thread = CreateThread(NULL, 0, CloseThread, Desktop, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
    {
        CloseDesktop(Desktop);
        goto cleanup;
    }

    if (WaitForSingleObject(Arrived, 5000) != WAIT_OBJECT_0)
    {
        SetEvent(Release);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        skip("This build has no desktop deletion pause hook\n");
        goto cleanup;
    }
    Paused = TRUE;
    ok(WaitForSingleObject(Done, 0) == WAIT_TIMEOUT, "the final delete completed while it was paused\n");

    SetLastError(0xdeadbeef);
    Reopened = OpenDesktopW(DesktopName, 0, FALSE, GENERIC_READ);
    ok(Reopened == NULL, "a desktop past its last reference was opened again\n");
    if (Reopened)
        CloseDesktop(Reopened);

    ok(!DesktopListed(DesktopName), "a desktop past its last reference is still enumerated\n");

    ok(BroadcastSystemMessageW(BSF_POSTMESSAGE, NULL, WM_NULL, 0, 0) > 0 ||
       GetLastError() == ERROR_SUCCESS,
       "BroadcastSystemMessageW failed while a desktop retires: %lu\n", GetLastError());

    Recreated = CreateDesktopW(DesktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Recreated != NULL, "CreateDesktopW with the retiring desktop's name failed: %lu\n", GetLastError());

    SetEvent(Release);
    ok(WaitForSingleObject(Done, 10000) == WAIT_OBJECT_0, "the final delete did not complete\n");
    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "the closing thread did not finish\n");
    GetExitCodeThread(Thread, &Result);
    ok(Result == ERROR_SUCCESS, "closing the retiring desktop failed: %lu\n", Result);
    CloseHandle(Thread);

    CloseHandle(Done);
    CloseHandle(Release);
    CloseHandle(Arrived);
    Done = Release = Arrived = NULL;

    if (Recreated)
    {
        Length = 0;
        ok(GetUserObjectInformationW(Recreated, UOI_NAME, Found, sizeof(Found), &Length),
           "GetUserObjectInformationW failed: %lu\n", GetLastError());
        ok(!lstrcmpiW(Found, DesktopName), "the recreated desktop is named %ls\n", Found);
        ok(DesktopListed(DesktopName), "the recreated desktop vanished with the old one\n");

        Reopened = OpenDesktopW(DesktopName, 0, FALSE, GENERIC_READ);
        ok(Reopened != NULL, "the recreated desktop cannot be opened: %lu\n", GetLastError());
        if (Reopened)
            CloseDesktop(Reopened);
        ok(CloseDesktop(Recreated), "CloseDesktop failed: %lu\n", GetLastError());
    }
    ok(!DesktopListed(DesktopName), "a closed desktop is still enumerated\n");

cleanup:
    if (Done)
        CloseHandle(Done);
    if (Release)
        CloseHandle(Release);
    if (Arrived)
        CloseHandle(Arrived);
    return Paused;
}

START_TEST(DesktopRetireVisibility)
{
    DWORD Session = 0;
    ULONG Round;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    for (Round = 0; Round < RETIRE_ROUNDS; Round++)
    {
        if (!RetireRound(Session, Round))
            break;
    }
}
