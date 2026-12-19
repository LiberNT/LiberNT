/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a command typed in the address bar of a folder window starts in that folder
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>
#include <tlhelp32.h>
#include <ndk/psfuncs.h>
#include <ndk/rtltypes.h>

#define FOLDER_NAME L"lntaddrcmd"
#define WAIT_TRIES 500
#define MAX_KNOWN 256

static WCHAR FolderPath[MAX_PATH];
static DWORD Known[MAX_KNOWN];
static ULONG KnownCount;

static BOOL CALLBACK FindFolderWindow(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32], Title[MAX_PATH];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass") &&
        GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && wcsstr(Title, FOLDER_NAME))
    {
        *(HWND *)Parameter = Window;
        return FALSE;
    }
    return TRUE;
}

static DWORD FindCommandProcess(BOOL Snapshot)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Found = 0;
    ULONG i;

    if (Processes == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Processes, &Entry))
    {
        do
        {
            if (_wcsicmp(Entry.szExeFile, L"cmd.exe"))
                continue;
            if (Snapshot)
            {
                if (KnownCount < MAX_KNOWN)
                    Known[KnownCount++] = Entry.th32ProcessID;
                continue;
            }
            for (i = 0; i < KnownCount && Known[i] != Entry.th32ProcessID; i++)
                ;
            if (i == KnownCount)
            {
                Found = Entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(Processes, &Entry));
    }
    CloseHandle(Processes);
    return Found;
}

static BOOL ReadCurrentDirectory(HANDLE Process, PWSTR Directory, SIZE_T Size)
{
    PROCESS_BASIC_INFORMATION Basic;
    PEB Peb;
    RTL_USER_PROCESS_PARAMETERS Parameters;
    SIZE_T Bytes;
    USHORT Length;

    if (!NT_SUCCESS(NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL)) ||
        !ReadProcessMemory(Process, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Bytes) ||
        !ReadProcessMemory(Process, Peb.ProcessParameters, &Parameters, sizeof(Parameters), &Bytes))
    {
        return FALSE;
    }
    Length = min(Parameters.CurrentDirectory.DosPath.Length, (USHORT)((Size - 1) * sizeof(WCHAR)));
    if (!ReadProcessMemory(Process, Parameters.CurrentDirectory.DosPath.Buffer, Directory, Length, &Bytes))
        return FALSE;
    Directory[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

static HWND FocusOf(HWND Window)
{
    GUITHREADINFO Info = { sizeof(Info) };

    if (!GetGUIThreadInfo(GetWindowThreadProcessId(Window, NULL), &Info))
        return NULL;
    return Info.hwndFocus;
}

static void Press(WORD Key, WORD Modifier)
{
    INPUT Input[4] = { 0 };
    UINT Count = 0, i;

    if (Modifier)
        Input[Count++].ki.wVk = Modifier;
    Input[Count++].ki.wVk = Key;
    Input[Count].ki.wVk = Key;
    Input[Count++].ki.dwFlags = KEYEVENTF_KEYUP;
    if (Modifier)
    {
        Input[Count].ki.wVk = Modifier;
        Input[Count++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    for (i = 0; i < Count; i++)
        Input[i].type = INPUT_KEYBOARD;
    SendInput(Count, Input, sizeof(INPUT));
}

static void TypeText(PCWSTR Text)
{
    INPUT Input[2] = { 0 };

    for (; *Text; Text++)
    {
        Input[0].type = Input[1].type = INPUT_KEYBOARD;
        Input[0].ki.wScan = Input[1].ki.wScan = *Text;
        Input[0].ki.dwFlags = KEYEVENTF_UNICODE;
        Input[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, Input, sizeof(INPUT));
    }
}

START_TEST(AddressCommand)
{
    WCHAR Path[MAX_PATH], Directory[MAX_PATH];
    HWND Window = NULL, ViewFocus, AddressFocus = NULL;
    HANDLE Process;
    DWORD ProcessId = 0;
    size_t Length;
    int Try;

    GetTempPathW(ARRAYSIZE(Path), Path);
    StringCchPrintfW(FolderPath, ARRAYSIZE(FolderPath), L"%s%s", Path, FOLDER_NAME);
    RemoveDirectoryW(FolderPath);
    ok(CreateDirectoryW(FolderPath, NULL), "CreateDirectoryW failed with error %lu\n", GetLastError());
    GetLongPathNameW(FolderPath, FolderPath, ARRAYSIZE(FolderPath));

    ok((INT_PTR)ShellExecuteW(NULL, L"open", FolderPath, NULL, NULL, SW_SHOWNORMAL) > 32, "ShellExecuteW failed\n");
    for (Try = 0; Try < WAIT_TRIES && !Window; Try++)
    {
        EnumWindows(FindFolderWindow, (LPARAM)&Window);
        if (!Window)
            Sleep(20);
    }
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
    {
        RemoveDirectoryW(FolderPath);
        return;
    }
    SetForegroundWindow(Window);
    for (Try = 0; Try < WAIT_TRIES && GetForegroundWindow() != Window; Try++)
        Sleep(20);
    if (GetForegroundWindow() != Window)
    {
        skip("The folder window has no keyboard focus\n");
        PostMessageW(Window, WM_CLOSE, 0, 0);
        RemoveDirectoryW(FolderPath);
        return;
    }

    FindCommandProcess(TRUE);
    for (Try = 0; Try < WAIT_TRIES && !IsChild(Window, ViewFocus = FocusOf(Window)); Try++)
        Sleep(20);
    ok(IsChild(Window, ViewFocus), "The folder window has no focused child\n");
    Press('D', VK_MENU);
    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        AddressFocus = FocusOf(Window);
        if (AddressFocus && AddressFocus != ViewFocus && IsChild(Window, AddressFocus))
            break;
        Sleep(20);
    }
    ok(AddressFocus && AddressFocus != ViewFocus && IsChild(Window, AddressFocus), "Alt+D did not move the focus into the address bar\n");
    TypeText(L"cmd");
    Press(VK_RETURN, 0);
    for (Try = 0; Try < WAIT_TRIES && !ProcessId; Try++)
    {
        ProcessId = FindCommandProcess(FALSE);
        if (!ProcessId)
            Sleep(20);
    }
    ok(ProcessId != 0, "No new cmd.exe started\n");

    if (ProcessId)
    {
        Process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_TERMINATE, FALSE, ProcessId);
        ok(Process != NULL, "OpenProcess failed with error %lu\n", GetLastError());
        if (Process)
        {
            Directory[0] = UNICODE_NULL;
            for (Try = 0; Try < WAIT_TRIES && !ReadCurrentDirectory(Process, Directory, ARRAYSIZE(Directory)); Try++)
                Sleep(20);
            Length = wcslen(Directory);
            if (Length > 3 && Directory[Length - 1] == L'\\')
                Directory[Length - 1] = UNICODE_NULL;
            ok(!_wcsicmp(Directory, FolderPath), "cmd.exe started in \"%S\", expected \"%S\"\n", Directory, FolderPath);
            TerminateProcess(Process, 0);
            CloseHandle(Process);
        }
    }

    PostMessageW(Window, WM_CLOSE, 0, 0);
    for (Try = 0; Try < 100 && IsWindow(Window); Try++)
        Sleep(20);
    RemoveDirectoryW(FolderPath);
}
