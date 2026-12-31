/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What ws2_32 leaves behind when it is unloaded, and that a process with busy threads or lookups can end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define ROUNDS      20
#define FREE_SLOTS  4
#define MAX_SLOTS   1200
#define CHILDREN    10
#define SPINNERS    4
#define CHILD_ENDED 77
#define LOOKUPS     100
#define UDP_NUMBER  17
#define NO_WINDOW   ((HWND)(ULONG_PTR)0x1234)

/* This program must not import ws2_32: the library has to come and go with LoadLibrary and FreeLibrary */
static HMODULE Library;
static int (WSAAPI *Startup)(WORD Version, WSADATA *Data);
static int (WSAAPI *Cleanup)(void);
static SOCKET (WSAAPI *OpenSocket)(int Family, int Type, int Protocol);
static int (WSAAPI *ToNetwork)(SOCKET Socket, USHORT Value, USHORT *Result);
static HANDLE (WSAAPI *AskForProtocol)(HWND Window, unsigned int Message, int Number, char *Buffer, int Length);
static int (WSAAPI *SetPostRoutine)(PVOID Routine);

static DWORD Slots[MAX_SLOTS];
static SOCKET Shared;
static HANDLE Posting, GoOn;

static BOOL
Load(void)
{
    Library = LoadLibraryW(L"ws2_32.dll");
    if (!Library)
        return FALSE;

    Startup = (PVOID)GetProcAddress(Library, "WSAStartup");
    Cleanup = (PVOID)GetProcAddress(Library, "WSACleanup");
    OpenSocket = (PVOID)GetProcAddress(Library, "socket");
    ToNetwork = (PVOID)GetProcAddress(Library, "WSAHtons");
    AskForProtocol = (PVOID)GetProcAddress(Library, "WSAAsyncGetProtoByNumber");
    SetPostRoutine = (PVOID)GetProcAddress(Library, "WSApSetPostRoutine");
    return Startup && Cleanup && OpenSocket && ToNetwork && AskForProtocol && SetPostRoutine;
}

static ULONG
TakeSlots(void)
{
    ULONG Count = 0;

    while (Count < MAX_SLOTS && (Slots[Count] = TlsAlloc()) != TLS_OUT_OF_INDEXES)
        Count++;

    return Count;
}

static void
GiveSlots(ULONG Count)
{
    while (Count--)
        TlsFree(Slots[Count]);
}

static ULONG
CountFreeSlots(void)
{
    ULONG Count = TakeSlots();

    GiveSlots(Count);
    return Count;
}

static ULONG
CountHandles(void)
{
    DWORD Count = 0;

    ok(GetProcessHandleCount(GetCurrentProcess(), &Count), "No handle count, error %lu\n", GetLastError());
    return Count;
}

static void
UseLibrary(BOOL Start, BOOL Clean)
{
    WSADATA Data;

    if (!Load())
    {
        ok(FALSE, "Not loaded, error %lu\n", GetLastError());
        return;
    }

    if (Start)
        ok_int(Startup(MAKEWORD(2, 2), &Data), 0);
    if (Clean)
        ok_int(Cleanup(), 0);

    ok(FreeLibrary(Library), "Not freed, error %lu\n", GetLastError());
}

static void
TestRounds(const char *What, BOOL Start, BOOL Clean)
{
    ULONG Round, SlotsBefore, HandlesBefore, SlotsAfter, HandlesAfter;

    for (Round = 0; Round < 3; Round++)
        UseLibrary(Start, Clean);

    ok(!GetModuleHandleW(L"ws2_32.dll"), "%s: the library is still loaded\n", What);
    SlotsBefore = CountFreeSlots();
    HandlesBefore = CountHandles();

    for (Round = 0; Round < ROUNDS; Round++)
        UseLibrary(Start, Clean);

    SlotsAfter = CountFreeSlots();
    HandlesAfter = CountHandles();
    ok(SlotsAfter == SlotsBefore, "%s: %lu TLS slots before, %lu after\n", What, SlotsBefore, SlotsAfter);
    ok(HandlesAfter < HandlesBefore + ROUNDS, "%s: %lu handles before, %lu after\n", What, HandlesBefore, HandlesAfter);
}

static void
TestFewSlots(void)
{
    ULONG Taken = TakeSlots(), Round, Failed = 0;

    ok(Taken > FREE_SLOTS, "Only %lu slots\n", Taken);
    if (Taken > FREE_SLOTS)
    {
        for (Round = 0; Round < FREE_SLOTS; Round++)
            TlsFree(Slots[--Taken]);

        for (Round = 0; Round < ROUNDS; Round++)
        {
            if (Load())
                FreeLibrary(Library);
            else
                Failed++;
        }
    }

    GiveSlots(Taken);
    ok(!Failed, "%lu of %u loads failed with %u free slots\n", Failed, ROUNDS, FREE_SLOTS);
}

static DWORD WINAPI
StartAndClean(PVOID Argument)
{
    WSADATA Data;

    return Startup(MAKEWORD(2, 2), &Data) || Cleanup();
}

static void
RunThreads(ULONG Count)
{
    HANDLE Thread;
    DWORD Failed;

    while (Count--)
    {
        Thread = CreateThread(NULL, 0, StartAndClean, NULL, 0, NULL);
        ok(Thread != NULL, "No thread, error %lu\n", GetLastError());
        if (!Thread)
            return;

        ok_long(WaitForSingleObject(Thread, 30000), WAIT_OBJECT_0);
        ok(GetExitCodeThread(Thread, &Failed) && !Failed, "The calls of the thread failed\n");
        CloseHandle(Thread);
    }
}

static void
TestThreads(void)
{
    WSADATA Data;
    ULONG Before, After;

    if (!Load())
    {
        ok(FALSE, "Not loaded, error %lu\n", GetLastError());
        return;
    }

    ok_int(Startup(MAKEWORD(2, 2), &Data), 0);
    RunThreads(3);
    Before = CountHandles();
    RunThreads(ROUNDS);
    After = CountHandles();
    ok(After < Before + ROUNDS, "The process stays started: %lu handles before, %lu after %u threads\n", Before, After, ROUNDS);
    ok_int(Cleanup(), 0);

    RunThreads(3);
    Before = CountHandles();
    RunThreads(ROUNDS);
    After = CountHandles();
    ok(After < Before + ROUNDS, "Every thread starts anew: %lu handles before, %lu after %u threads\n", Before, After, ROUNDS);
    FreeLibrary(Library);
}

static DWORD WINAPI
Spin(PVOID Argument)
{
    USHORT Result;

    for (;;)
        ToNetwork(Shared, 1, &Result);

    return 0;
}

/* Every call looks the socket up, so some thread is likely in the middle of that when the process ends */
static void
RunChild(void)
{
    WSADATA Data;
    ULONG Index;

    if (!Load() || Startup(MAKEWORD(2, 2), &Data))
        ExitProcess(1);

    Shared = OpenSocket(AF_INET, SOCK_STREAM, 0);
    if (Shared == INVALID_SOCKET)
        ExitProcess(2);

    for (Index = 0; Index < SPINNERS; Index++)
    {
        if (!CreateThread(NULL, 0, Spin, NULL, 0, NULL))
            ExitProcess(3);
    }

    Sleep(50);
    ExitProcess(CHILD_ENDED);
}

/* The thread that does the lookups may still run in the library when the program lets it go */
static void
RunLookup(void)
{
    static char Buffer[256];
    WSADATA Data;
    ULONG Round;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        if (!Load() || Startup(MAKEWORD(2, 2), &Data))
            ExitProcess(1);

        if (!AskForProtocol(NO_WINDOW, 0x400, UDP_NUMBER, Buffer, sizeof(Buffer)))
            ExitProcess(2);

        Sleep(Round);
        if (Cleanup() || !FreeLibrary(Library))
            ExitProcess(3);
    }

    Sleep(200);
    ExitProcess(CHILD_ENDED);
}

static BOOL WINAPI
HoldThread(HWND Window, UINT Message, WPARAM Task, LPARAM Reply)
{
    SetEvent(Posting);
    WaitForSingleObject(GoOn, INFINITE);
    return TRUE;
}

/* The thread certainly runs in the library and has more to do when the program lets it go */
static void
RunHeldLookups(void)
{
    static char Buffer[256];
    WSADATA Data;
    ULONG Round, Index;

    Posting = CreateEventW(NULL, FALSE, FALSE, NULL);
    GoOn = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Posting || !GoOn)
        ExitProcess(1);

    for (Round = 0; Round < ROUNDS; Round++)
    {
        if (!Load() || Startup(MAKEWORD(2, 2), &Data))
            ExitProcess(2);

        SetPostRoutine(HoldThread);
        for (Index = 0; Index < LOOKUPS; Index++)
        {
            if (!AskForProtocol(NO_WINDOW, 0x400, UDP_NUMBER, Buffer, sizeof(Buffer)))
                ExitProcess(4);
        }

        if (WaitForSingleObject(Posting, 10000) != WAIT_OBJECT_0)
            ExitProcess(5);

        if (Cleanup() || !FreeLibrary(Library))
            ExitProcess(6);

        /* The requests that waited are dropped, and the thread lets the library go */
        SetEvent(GoOn);
        for (Index = 0; Index < 500 && GetModuleHandleW(L"ws2_32.dll"); Index++)
            Sleep(10);

        if (GetModuleHandleW(L"ws2_32.dll"))
            ExitProcess(7);
        if (WaitForSingleObject(Posting, 0) == WAIT_OBJECT_0)
            ExitProcess(8);
    }

    ExitProcess(CHILD_ENDED);
}

static void
TestChildren(const char *Program, const char *Argument, ULONG Rounds)
{
    char Command[MAX_PATH + 32];
    STARTUPINFOA Info = { sizeof(Info) };
    PROCESS_INFORMATION Child;
    DWORD Wait, Code;
    ULONG Round;

    snprintf(Command, sizeof(Command), "\"%s\" LibraryUnload %s", Program, Argument);
    for (Round = 0; Round < Rounds; Round++)
    {
        if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Info, &Child))
        {
            ok(FALSE, "%s: no process, error %lu\n", Argument, GetLastError());
            return;
        }

        Code = 0;
        Wait = WaitForSingleObject(Child.hProcess, 15000);
        ok(Wait == WAIT_OBJECT_0, "%s: process %lu does not end\n", Argument, Round);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Child.hProcess, 0);
        else if (GetExitCodeProcess(Child.hProcess, &Code))
            ok(Code == CHILD_ENDED, "%s: process %lu ends with 0x%lx\n", Argument, Round, Code);

        CloseHandle(Child.hThread);
        CloseHandle(Child.hProcess);
        if (Wait != WAIT_OBJECT_0)
            return;
    }
}

START_TEST(LibraryUnload)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count > 2 && !strcmp(Arguments[2], "child"))
        RunChild();
    if (Count > 2 && !strcmp(Arguments[2], "lookup"))
        RunLookup();
    if (Count > 2 && !strcmp(Arguments[2], "lookups"))
        RunHeldLookups();

    if (GetModuleHandleW(L"ws2_32.dll"))
    {
        skip("Something else holds the library\n");
        return;
    }

    TestRounds("Loaded only", FALSE, FALSE);
    TestRounds("Started and cleaned up", TRUE, TRUE);
    TestRounds("Started", TRUE, FALSE);
    TestFewSlots();
    TestThreads();
    TestChildren(Arguments[0], "child", CHILDREN);
    TestChildren(Arguments[0], "lookup", 3);
    TestChildren(Arguments[0], "lookups", 3);
}
