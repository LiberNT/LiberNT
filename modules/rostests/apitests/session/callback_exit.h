/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Run a child that blocks inside a window manager callback and count what its end leaves behind
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

typedef struct _CALLBACK_CHILD_RESULT
{
    LONG ThreadReferences;
    DWORD ExitCode;
} CALLBACK_CHILD_RESULT;

static __inline LONG
PoolTagLive(const char Tag[4])
{
    ULONG Size = 1 << 20, Length = 0, Index;
    PSYSTEM_POOLTAG_INFORMATION Info = HeapAlloc(GetProcessHeap(), 0, Size);
    LONG Live = -1;

    if (!Info)
        return -1;
    if (NT_SUCCESS(NtQuerySystemInformation(SystemPoolTagInformation, Info, Size, &Length)))
    {
        Live = 0;
        for (Index = 0; Index < Info->Count; Index++)
        {
            if (!memcmp(Info->TagInfo[Index].Tag, Tag, 4))
            {
                Live = (LONG)(Info->TagInfo[Index].PagedAllocs - Info->TagInfo[Index].PagedFrees) +
                       (LONG)(Info->TagInfo[Index].NonPagedAllocs - Info->TagInfo[Index].NonPagedFrees);
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Info);
    return Live;
}

/* Waits until the live blocks of a tag are back to the expected count, as other threads allocate them only during a call */
static __inline LONG
SettledPoolTag(const char Tag[4], LONG Expected)
{
    DWORD Start = GetTickCount();
    LONG Live;

    do
    {
        Live = PoolTagLive(Tag);
        if (Live == Expected)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    return Live;
}

static HANDLE
CreateChildEvent(PCWSTR Mode, PCWSTR Suffix, PWSTR Name, SIZE_T NameLength)
{
    _snwprintf(Name, NameLength, L"LiberNTCallbackExit-%lu-%ls%ls", GetCurrentProcessId(), Mode, Suffix);
    Name[NameLength - 1] = 0;
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static BOOL
RunCallbackChild(PCWSTR Mode, BOOL End, CALLBACK_CHILD_RESULT *Result)
{
    WCHAR Path[MAX_PATH], *Slash, Command[MAX_PATH + 128], ReachedName[96], SeenName[96];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child = { 0 };
    OBJECT_BASIC_INFORMATION Basic;
    HANDLE Reached, Seen = NULL, Waits[2];
    INPUT Keys[2];
    ULONG Length = 0;
    NTSTATUS Status;
    DWORD Wait;
    BOOL Valid, Exited;

    Result->ThreadReferences = -1;
    Result->ExitCode = MAXDWORD;
    Reached = CreateChildEvent(Mode, L"", ReachedName, ARRAYSIZE(ReachedName));
    if (!wcscmp(Mode, L"ll"))
        Seen = CreateChildEvent(Mode, L"-seen", SeenName, ARRAYSIZE(SeenName));
    ok(Reached != NULL && (Seen != NULL || wcscmp(Mode, L"ll")), "the %ls events could not be created: %lu\n", Mode,
       GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Slash = wcsrchr(Path, L'\\');
    ok(Slash != NULL, "the test path has no directory\n");
    if (!Reached || !Slash)
        return FALSE;
    lstrcpyW(Slash + 1, L"session_hookchild.exe");
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" %ls %ls", Path, ReachedName, Mode);
    Command[ARRAYSIZE(Command) - 1] = 0;
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Child))
    {
        ok(0, "the %ls child could not be started: %lu\n", Mode, GetLastError());
        CloseHandle(Reached);
        return FALSE;
    }
    Waits[0] = Reached;
    Waits[1] = Child.hProcess;
    Wait = WaitForMultipleObjects(2, Waits, FALSE, 30000);
    Valid = Wait == WAIT_OBJECT_0;
    if (!Valid)
    {
        GetExitCodeProcess(Child.hProcess, &Result->ExitCode);
        ok(0, "the %ls child did not reach its hook (wait %lu, exit code %lu)\n", Mode, Wait, Result->ExitCode);
    }
    if (Seen)
    {
        ZeroMemory(Keys, sizeof(Keys));
        Keys[0].type = Keys[1].type = INPUT_KEYBOARD;
        Keys[0].ki.wVk = Keys[1].ki.wVk = VK_F24;
        Keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        ok(SendInput(2, Keys, sizeof(INPUT)) == 2, "the keystroke could not be injected: %lu\n", GetLastError());
        if (WaitForSingleObject(Seen, 10000) != WAIT_OBJECT_0)
        {
            ok(0, "the low-level keyboard hook did not see the keystroke\n");
            Valid = FALSE;
        }
    }
    if (End && Valid)
        ok(TerminateProcess(Child.hProcess, 7), "the %ls child could not be terminated: %lu\n", Mode, GetLastError());
    if (!Valid)
        TerminateProcess(Child.hProcess, 7);
    Exited = WaitForSingleObject(Child.hThread, 30000) == WAIT_OBJECT_0;
    ok(Exited, "the %ls child thread did not exit\n", Mode);
    if (WaitForSingleObject(Child.hProcess, 30000) != WAIT_OBJECT_0)
    {
        ok(0, "the %ls child did not exit\n", Mode);
        Exited = FALSE;
    }
    if (Valid)
        GetExitCodeProcess(Child.hProcess, &Result->ExitCode);
    CloseHandle(Child.hProcess);
    CloseHandle(Reached);
    if (Seen)
        CloseHandle(Seen);
    Sleep(2000);
    Status = NtQueryObject(Child.hThread, ObjectBasicInformation, &Basic, sizeof(Basic), &Length);
    ok(Status == STATUS_SUCCESS, "querying the %ls child thread returned 0x%lx\n", Mode, Status);
    ok(!NT_SUCCESS(Status) || Basic.HandleCount == 1, "the %ls child thread has %lu handles\n", Mode, Basic.HandleCount);
    if (NT_SUCCESS(Status) && Valid && Exited)
        Result->ThreadReferences = (LONG)Basic.PointerCount;
    CloseHandle(Child.hThread);
    return NT_SUCCESS(Status) && Valid && Exited;
}
