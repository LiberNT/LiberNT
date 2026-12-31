/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What ws2_32 leaves behind when it is unloaded, and that a process with busy threads can end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define ROUNDS      20
#define FREE_SLOTS  4
#define MAX_SLOTS   1200
#define CHILDREN    10
#define SPINNERS    4
#define CHILD_ENDED 77

/* This program must not import ws2_32: the library has to come and go with LoadLibrary and FreeLibrary */
static HMODULE Library;
static int (WSAAPI *Startup)(WORD Version, WSADATA *Data);
static int (WSAAPI *Cleanup)(void);
static SOCKET (WSAAPI *OpenSocket)(int Family, int Type, int Protocol);
static int (WSAAPI *ToNetwork)(SOCKET Socket, USHORT Value, USHORT *Result);

static DWORD Slots[MAX_SLOTS];
static SOCKET Shared;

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
    return Startup && Cleanup && OpenSocket && ToNetwork;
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

static void
TestProcessEnd(const char *Program)
{
    char Command[MAX_PATH + 32];
    STARTUPINFOA Info = { sizeof(Info) };
    PROCESS_INFORMATION Child;
    DWORD Wait, Code;
    ULONG Round;

    snprintf(Command, sizeof(Command), "\"%s\" LibraryUnload child", Program);
    for (Round = 0; Round < CHILDREN; Round++)
    {
        if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Info, &Child))
        {
            ok(FALSE, "No process, error %lu\n", GetLastError());
            return;
        }

        Code = 0;
        Wait = WaitForSingleObject(Child.hProcess, 15000);
        ok(Wait == WAIT_OBJECT_0, "Process %lu does not end\n", Round);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Child.hProcess, 0);
        else if (GetExitCodeProcess(Child.hProcess, &Code))
            ok_long(Code, CHILD_ENDED);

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
    TestProcessEnd(Arguments[0]);
}
