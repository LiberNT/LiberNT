/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that concurrent first calls to WSAAsyncSelect start one async select thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <winuser.h>
#include <tlhelp32.h>
#include <ndk/pstypes.h>

#define RACERS 16
#define ROUNDS 8
#define SETUP_FAILED 100
#define SELECT_FAILED 101

static SOCKET Sockets[RACERS];
static HWND Window;
static HANDLE Start, AllWaiting;
static LONG Failures, WaitingCount;
static NTSTATUS (NTAPI *pNtQueryInformationThread)(HANDLE, THREADINFOCLASS, PVOID, ULONG, PULONG);

static
DWORD
WINAPI
Racer(
    _In_ PVOID Parameter)
{
    ULONG Index = (ULONG)(ULONG_PTR)Parameter;

    if (InterlockedIncrement(&WaitingCount) == RACERS)
        SetEvent(AllWaiting);
    WaitForSingleObject(Start, INFINITE);
    if (WSAAsyncSelect(Sockets[Index], Window, WM_USER, FD_READ | FD_CLOSE) == SOCKET_ERROR)
        InterlockedIncrement(&Failures);
    return 0;
}

static
BOOL
InModule(
    _In_ PCWSTR Name,
    _In_ ULONG_PTR Address)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)GetModuleHandleW(Name);
    PIMAGE_NT_HEADERS Nt;

    if (!Dos)
        return FALSE;
    Nt = (PIMAGE_NT_HEADERS)((PUCHAR)Dos + Dos->e_lfanew);
    return Address >= (ULONG_PTR)Dos && Address - (ULONG_PTR)Dos < Nt->OptionalHeader.SizeOfImage;
}

static
LONG
ProviderThreads(VOID)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 Entry;
    LONG Count = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return -1;
    Entry.dwSize = sizeof(Entry);
    if (Thread32First(Snapshot, &Entry))
    {
        do
        {
            HANDLE Thread;
            PVOID Address = NULL;

            if (Entry.th32OwnerProcessID != GetCurrentProcessId())
                continue;
            Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, Entry.th32ThreadID);
            if (!Thread)
                continue;
            if (NT_SUCCESS(pNtQueryInformationThread(Thread, ThreadQuerySetWin32StartAddress, &Address, sizeof(Address), NULL)) &&
                (InModule(L"mswsock.dll", (ULONG_PTR)Address) || InModule(L"msafd.dll", (ULONG_PTR)Address)))
            {
                Count++;
            }
            CloseHandle(Thread);
            Entry.dwSize = sizeof(Entry);
        } while (Thread32Next(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
}

static
DWORD
Child(VOID)
{
    HANDLE Threads[RACERS];
    WSADATA Data;
    LONG Before, After;
    ULONG i;

    pNtQueryInformationThread = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread");
    if (!pNtQueryInformationThread || WSAStartup(MAKEWORD(2, 2), &Data))
        return SETUP_FAILED;
    Window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    AllWaiting = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Window || !Start || !AllWaiting)
        return SETUP_FAILED;
    for (i = 0; i < RACERS; i++)
    {
        Sockets[i] = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (Sockets[i] == INVALID_SOCKET)
            return SETUP_FAILED;
    }
    Before = ProviderThreads();
    if (Before < 0)
        return SETUP_FAILED;
    for (i = 0; i < RACERS; i++)
    {
        Threads[i] = CreateThread(NULL, 0, Racer, (PVOID)(ULONG_PTR)i, 0, NULL);
        if (!Threads[i])
            return SETUP_FAILED;
    }
    WaitForSingleObject(AllWaiting, INFINITE);
    SetEvent(Start);
    WaitForMultipleObjects(RACERS, Threads, TRUE, INFINITE);
    if (Failures)
        return SELECT_FAILED;
    After = ProviderThreads();
    if (After < 0)
        return SETUP_FAILED;
    return (DWORD)(After - Before);
}

START_TEST(AsyncSelectThreads)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    char **Argv;
    ULONG Round;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "child"))
        ExitProcess(Child());

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    for (Round = 0; Round < ROUNDS; Round++)
    {
        STARTUPINFOW Startup = { sizeof(Startup) };
        PROCESS_INFORMATION Process;
        DWORD Code = MAXDWORD;

        _snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" AsyncSelectThreads child", Path);
        if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        {
            ok(0, "Round %lu: CreateProcessW failed %lu\n", Round, GetLastError());
            continue;
        }
        WaitForSingleObject(Process.hProcess, 60000);
        GetExitCodeProcess(Process.hProcess, &Code);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        trace("Round %lu: child exit code %lu\n", Round, Code);
        ok(Code != SETUP_FAILED && Code != SELECT_FAILED && Code != STILL_ACTIVE,
           "Round %lu: child failed with %lu\n", Round, Code);
        ok(Code == 1, "Round %lu: %lu async select threads started for %u concurrent WSAAsyncSelect calls\n",
           Round, Code, RACERS);
    }
}
