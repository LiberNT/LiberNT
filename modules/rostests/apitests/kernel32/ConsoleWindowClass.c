/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window class of console windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, PVOID *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(PVOID);

#define CLASS_NONE   1
#define CLASS_PSEUDO 2
#define CLASS_OTHER  3

static void TestPseudoConsole(void)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PCREATE_PSEUDO_CONSOLE pCreatePseudoConsole;
    PCLOSE_PSEUDO_CONSOLE pClosePseudoConsole;
    HANDLE InputRead, InputWrite, OutputRead, OutputWrite;
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 64], Path[MAX_PATH];
    SIZE_T Size = 0;
    PVOID Console;
    COORD Dimensions = { 80, 25 };
    DWORD ExitCode = 0;
    BOOL Ret;

    pCreatePseudoConsole = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "CreatePseudoConsole");
    pClosePseudoConsole = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "ClosePseudoConsole");
    if (!pCreatePseudoConsole || !pClosePseudoConsole)
    {
        skip("No pseudo console\n");
        return;
    }

    ok(CreatePipe(&InputRead, &InputWrite, NULL, 0), "CreatePipe failed with error %lu\n", GetLastError());
    ok(CreatePipe(&OutputRead, &OutputWrite, NULL, 0x10000), "CreatePipe failed with error %lu\n", GetLastError());
    if (FAILED(pCreatePseudoConsole(Dimensions, InputRead, OutputWrite, 0, &Console)))
    {
        ok(FALSE, "CreatePseudoConsole failed\n");
        return;
    }

    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size),
       "InitializeProcThreadAttributeList failed with error %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                 Console, sizeof(Console), NULL, NULL),
       "UpdateProcThreadAttribute failed with error %lu\n", GetLastError());

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(Command, ARRAYSIZE(Command), L"\"%s\" ConsoleWindowClass child", Path);
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                         &Startup.StartupInfo, &Process);
    ok(Ret, "CreateProcessW failed with error %lu\n", GetLastError());
    if (Ret)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "GetExitCodeProcess failed\n");
        ok(ExitCode == CLASS_PSEUDO, "pseudo console window class code %lu\n", ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    CloseHandle(InputWrite);
    CloseHandle(OutputRead);
    pClosePseudoConsole(Console);
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
}

START_TEST(ConsoleWindowClass)
{
    HWND Window = GetConsoleWindow();
    WCHAR Class[64] = { 0 };
    char **argv;
    int argc;

    if (Window)
        GetClassNameW(Window, Class, ARRAYSIZE(Class));

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3)
    {
        ExitProcess(!Window ? CLASS_NONE :
                    !wcscmp(Class, L"PseudoConsoleWindow") ? CLASS_PSEUDO : CLASS_OTHER);
    }

    if (!Window)
        skip("No console window\n");
    else
        ok(!wcscmp(Class, L"ConsoleWindowClass"), "console window class is %s\n", wine_dbgstr_w(Class));

    TestPseudoConsole();
}
