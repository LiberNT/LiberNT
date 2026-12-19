/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which pages leave memory first when it runs low
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>
#include <psapi.h>

#define PAGE 4096
#define VIEW_PAGES (40 * 256)
#define CHUNK_PAGES (2 * 256)
#define HELPER_ARGUMENT L"pressure-helper"

typedef struct _PRESSURE
{
    volatile LONG Stop;
    volatile LONG Rounds;
    DWORD Parent;
    PVOID View;
} PRESSURE;

static HANDLE CreateView(PCWSTR Name, BOOL Create, PBYTE *View)
{
    WCHAR Path[MAX_PATH];
    HANDLE File, Section;

    GetTempPathW(ARRAYSIZE(Path), Path);
    wcscat(Path, Name);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       Create ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    if (Create)
    {
        static BYTE Block[0x10000];
        DWORD Written;

        memset(Block, 0x5a, sizeof(Block));
        for (UINT i = 0; i < VIEW_PAGES * PAGE / sizeof(Block); i++)
            if (!WriteFile(File, Block, sizeof(Block), &Written, NULL) || Written != sizeof(Block))
                break;
        FlushFileBuffers(File);
    }
    Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(File);
    if (Section)
        *View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0);
    return Section;
}

static UINT ReadPages(const volatile BYTE *View)
{
    UINT Sum = 0;

    for (UINT i = 0; i < VIEW_PAGES; i++)
        Sum += View[i * PAGE];
    return Sum;
}

static UINT CountResident(HANDLE Process, PBYTE View)
{
    static PSAPI_WORKING_SET_EX_INFORMATION Pages[VIEW_PAGES];
    UINT Count = 0;

    for (UINT i = 0; i < VIEW_PAGES; i++)
        Pages[i].VirtualAddress = View + i * PAGE;
    if (!K32QueryWorkingSetEx(Process, Pages, sizeof(Pages)))
        return 0;
    for (UINT i = 0; i < VIEW_PAGES; i++)
        Count += Pages[i].VirtualAttributes.Valid;
    return Count;
}

static PRESSURE *OpenShared(HANDLE *Section)
{
    *Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(PRESSURE), L"Local\\LntWorkingSetPressure");
    return *Section ? MapViewOfFile(*Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
}

static void Helper(void)
{
    HANDLE Section, Shared, Parent;
    PRESSURE *State = OpenShared(&Shared);
    PBYTE View = NULL;

    Section = CreateView(L"lntwsp-hot.tmp", FALSE, &View);
    if (!State || !Section || !View)
        ExitProcess(1);
    Parent = OpenProcess(SYNCHRONIZE, FALSE, State->Parent);
    if (!Parent)
        ExitProcess(1);
    State->View = View;
    while (!State->Stop && WaitForSingleObject(Parent, 0) == WAIT_TIMEOUT)
    {
        ReadPages(View);
        InterlockedIncrement(&State->Rounds);
    }
    ExitProcess(0);
}

START_TEST(WorkingSetPressure)
{
    UINT Hot = 0, Cold = 0, Chunks = 0, ChunkLimit;
    WCHAR Command[MAX_PATH * 2], Path[MAX_PATH];
    PROCESS_INFORMATION Info = {0};
    STARTUPINFOW Startup = { sizeof(Startup) };
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    HANDLE HotSection, ColdSection, Shared;
    PBYTE HotView = NULL, ColdView = NULL;
    PBYTE *Blocks;
    PRESSURE *State;
    HWND Window;

    if (wcsstr(GetCommandLineW(), HELPER_ARGUMENT))
        Helper();

    State = OpenShared(&Shared);
    HotSection = CreateView(L"lntwsp-hot.tmp", TRUE, &HotView);
    ColdSection = CreateView(L"lntwsp-cold.tmp", TRUE, &ColdView);
    ok(State && HotView && ColdView, "setup: %lu\n", GetLastError());
    if (!State || !HotView || !ColdView)
        return;
    UnmapViewOfFile(HotView);
    CloseHandle(HotSection);
    State->Stop = State->Rounds = 0;
    State->Parent = GetCurrentProcessId();

    Window = CreateWindowExW(0, L"Static", L"pressure", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL, NULL, NULL);
    SetForegroundWindow(Window);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" WorkingSetPressure %s", Path, HELPER_ARGUMENT);
    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = SW_HIDE;
    ok(CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Info), "helper: %lu\n", GetLastError());
    if (!Info.hProcess)
        return;
    while (State->Rounds < 3 && WaitForSingleObject(Info.hProcess, 0) == WAIT_TIMEOUT)
        SwitchToThread();

    ReadPages(ColdView);
    Cold = CountResident(GetCurrentProcess(), ColdView);
    Hot = CountResident(Info.hProcess, State->View);
    ok(Cold == VIEW_PAGES, "unused view: %u of %u pages resident\n", Cold, VIEW_PAGES);
    ok(Hot == VIEW_PAGES, "used view: %u of %u pages resident\n", Hot, VIEW_PAGES);

    GlobalMemoryStatusEx(&Memory);
    ChunkLimit = (UINT)(Memory.ullTotalPhys / (CHUNK_PAGES * PAGE));
    Blocks = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ChunkLimit * sizeof(*Blocks));
    while (Chunks < ChunkLimit && Cold > VIEW_PAGES / 2 && Hot > VIEW_PAGES / 2)
    {
        Blocks[Chunks] = VirtualAlloc(NULL, CHUNK_PAGES * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!Blocks[Chunks])
            break;
        for (UINT i = 0; i < CHUNK_PAGES; i++)
            Blocks[Chunks][i * PAGE] = (BYTE)i;
        Chunks++;
        Cold = CountResident(GetCurrentProcess(), ColdView);
        Hot = CountResident(Info.hProcess, State->View);
    }
    trace("%u MB: unused %u, used %u of %u pages, %ld rounds\n", Chunks * CHUNK_PAGES / 256, Cold, Hot, VIEW_PAGES, State->Rounds);
    if (Cold > VIEW_PAGES / 2 && Hot > VIEW_PAGES / 2)
        skip("The commit limit was reached before any view lost its pages\n");
    else
        ok(Cold < Hot, "used pages left before unused ones: unused %u, used %u of %u pages resident\n", Cold, Hot, VIEW_PAGES);

    while (Chunks)
        VirtualFree(Blocks[--Chunks], 0, MEM_RELEASE);
    HeapFree(GetProcessHeap(), 0, Blocks);
    InterlockedExchange(&State->Stop, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    DestroyWindow(Window);
    UnmapViewOfFile(ColdView);
    CloseHandle(ColdSection);
    UnmapViewOfFile(State);
    CloseHandle(Shared);
    GetTempPathW(ARRAYSIZE(Path), Path);
    wcscat(Path, L"lntwsp-hot.tmp");
    DeleteFileW(Path);
    GetTempPathW(ARRAYSIZE(Path), Path);
    wcscat(Path, L"lntwsp-cold.tmp");
    DeleteFileW(Path);
}
