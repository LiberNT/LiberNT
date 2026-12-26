/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that windows hear of the drive letters their logon gains and loses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <dbt.h>

/* only a test that fails waits this long, and only once */
#define WAIT_LIMIT 60000
#define RECORDS 16
#define MESSAGE_NAME L"LiberNT drive letter broadcast"

typedef struct _RECORD
{
    WPARAM Event;
    DWORD Flags;
} RECORD;

static RECORD s_Records[RECORDS];
static ULONG s_Count, s_Marks;
static DWORD s_Mask;
static UINT s_Mark;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const DEV_BROADCAST_VOLUME *Volume = (const DEV_BROADCAST_VOLUME *)lParam;

    if (Message == s_Mark && s_Mark)
        s_Marks++;
    if (Message == WM_DEVICECHANGE && (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) && Volume &&
        Volume->dbcv_devicetype == DBT_DEVTYP_VOLUME && Volume->dbcv_unitmask == s_Mask && s_Count < RECORDS)
    {
        s_Records[s_Count].Event = wParam;
        s_Records[s_Count].Flags = Volume->dbcv_flags;
        s_Count++;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL AwaitRecords(ULONG Count, ULONGLONG End)
{
    MSG Message;

    for (;;)
    {
        ULONGLONG Now;

        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (s_Count >= Count)
            return TRUE;
        Now = GetTickCount64();
        if (Now >= End)
            return FALSE;
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(End - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static BOOL OwnLogon(PLUID Logon)
{
    TOKEN_STATISTICS Statistics;
    DWORD Size;
    HANDLE Token;
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    Result = GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size);
    CloseHandle(Token);
    if (Result)
        *Logon = Statistics.AuthenticationId;
    return Result;
}

static void TestLogon(DWORD Flags, LUID Logon, ULONG Expected, const char *Name)
{
    BSMINFO Info = { sizeof(Info) };
    DWORD Recipients = BSM_APPLICATIONS;
    LONG Result;

    Info.luid = Logon;
    s_Marks = 0;
    Result = BroadcastSystemMessageExW(Flags | BSF_FORCEIFHUNG | BSF_NOHANG, &Recipients, s_Mark, 0, 0, &Info);
    ok(Result > 0, "%s: result %ld, error %lu\n", Name, Result, GetLastError());
    ok(s_Marks == Expected, "%s: the window got %lu messages instead of %lu\n", Name, s_Marks, Expected);
}

static void Announced(ULONG Index, WPARAM Event, ULONGLONG End, const char *Step)
{
    BOOL Came = AwaitRecords(Index + 1, End);

    ok(Came, "%s: no message came\n", Step);
    ok(Came && s_Records[Index].Event == Event, "%s: event 0x%Ix instead of 0x%Ix\n", Step, s_Records[Index].Event, Event);
    ok(Came && s_Records[Index].Flags == DBTF_NET, "%s: flags 0x%lx\n", Step, s_Records[Index].Flags);
}

static void TestLetter(WCHAR Letter)
{
    static const WCHAR Target[] = L"\\Device\\Null";
    const DWORD Remove = DDD_REMOVE_DEFINITION | DDD_RAW_TARGET_PATH | DDD_EXACT_MATCH_ON_REMOVE;
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    WCHAR Name[] = L"A:";
    BOOL Made;

    Name[0] = Letter;
    s_Mask = 1 << (Letter - L'A');
    s_Count = 0;

    /* made and removed without a word, but announced as a network provider does; Windows 11 does not keep the
     * order of two announcements, so each one is awaited */
    Made = DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Name, Target);
    ok(Made, "making the letter: error %lu\n", GetLastError());
    if (!Made)
        return;
    ok(DefineDosDeviceW(DDD_LUID_BROADCAST_DRIVE, Name, NULL), "announcing it: error %lu\n", GetLastError());
    Announced(0, DBT_DEVICEARRIVAL, End, "a letter that was announced");
    ok(DefineDosDeviceW(Remove | DDD_NO_BROADCAST_SYSTEM, Name, Target), "removing it: error %lu\n", GetLastError());
    ok(DefineDosDeviceW(DDD_LUID_BROADCAST_DRIVE | DDD_REMOVE_DEFINITION, Name, NULL), "announcing that: error %lu\n",
       GetLastError());
    Announced(1, DBT_DEVICEREMOVECOMPLETE, End, "a removal that was announced");

    /* the calls announce it themselves */
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH, Name, Target), "making it again: error %lu\n", GetLastError());
    Announced(2, DBT_DEVICEARRIVAL, End, "a new letter");
    ok(DefineDosDeviceW(Remove, Name, Target), "removing it again: error %lu\n", GetLastError());
    Announced(3, DBT_DEVICEREMOVECOMPLETE, End, "a letter that was removed");
    ok(s_Count == 4, "%lu messages\n", s_Count);
}

START_TEST(DriveLetterBroadcast)
{
    WNDCLASSW Class = { 0 };
    LUID Logon, Other;
    DWORD Drives;
    WCHAR Letter;
    HWND Window;
    BOOL Known;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DriveLetterBroadcast";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW: error %lu\n", GetLastError());
    s_Mark = RegisterWindowMessageW(MESSAGE_NAME);
    ok(s_Mark != 0, "RegisterWindowMessageW: error %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW: error %lu\n", GetLastError());
    Known = OwnLogon(&Logon);
    ok(Known, "The logon could not be read: error %lu\n", GetLastError());
    if (!Window || !s_Mark || !Known)
        goto Done;

    Other = Logon;
    Other.HighPart ^= 0x40000000;
    TestLogon(0, Logon, 1, "everybody");
    TestLogon(BSF_LUID, Logon, 1, "this logon");
    TestLogon(BSF_LUID, Other, 0, "another logon");
    TestLogon(BSF_LUID, Logon, 1, "this logon again");

    Drives = GetLogicalDrives();
    for (Letter = L'Y'; Letter > L'C' && (Drives & (1 << (Letter - L'A'))); Letter--)
        ;
    ok(Letter > L'C', "There is no free drive letter\n");
    if (Letter > L'C')
        TestLetter(Letter);

Done:
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
