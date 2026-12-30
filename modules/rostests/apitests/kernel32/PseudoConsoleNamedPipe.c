/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check a pseudoconsole whose pipe clients connect after its creation
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include <string.h>

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef void (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

static const CHAR Marker[] = "named-pipe-pty-marker";
static const CHAR Line[] = "pty-input-line";

static HANDLE OutputClient;
static DWORD Used;
static CHAR Output[8192];

static DWORD WINAPI
ReadOutput(void *Unused)
{
    CHAR Buffer[512];
    DWORD Size;

    UNREFERENCED_PARAMETER(Unused);
    while (ReadFile(OutputClient, Buffer, sizeof(Buffer), &Size, NULL) && Size)
    {
        if (Size > sizeof(Output) - 1 - Used)
            Size = sizeof(Output) - 1 - Used;
        CopyMemory(Output + Used, Buffer, Size);
        Used += Size;
    }
    return 0;
}

static HANDLE
CreateServer(PCWSTR Name)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };

    return CreateNamedPipeW(Name,
                            PIPE_ACCESS_INBOUND | PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                            1,
                            128 * 1024,
                            128 * 1024,
                            30000,
                            &Attributes);
}

static void
RunPseudoConsole(void)
{
    PCREATE_PSEUDO_CONSOLE Create;
    PCLOSE_PSEUDO_CONSOLE Close;
    HANDLE InputServer, OutputServer, InputClient = INVALID_HANDLE_VALUE, Reader = NULL;
    WCHAR InputName[64], OutputName[64], Module[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process = { 0 };
    COORD Size = { 80, 25 };
    HPCON Console = NULL;
    SIZE_T Length = 0;
    DWORD ExitCode = 255;
    HRESULT Result;

    Create = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreatePseudoConsole");
    Close = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "ClosePseudoConsole");
    if (!Create || !Close)
    {
        skip("Pseudoconsole is unavailable\n");
        return;
    }

    StringCchPrintfW(InputName, ARRAYSIZE(InputName), L"\\\\.\\pipe\\conpty-%lu.9318237174-in", GetCurrentProcessId());
    StringCchPrintfW(OutputName, ARRAYSIZE(OutputName), L"\\\\.\\pipe\\conpty-%lu.9318237174-out", GetCurrentProcessId());

    InputServer = CreateServer(InputName);
    ok(InputServer != INVALID_HANDLE_VALUE, "Input pipe creation failed with %lu\n", GetLastError());
    OutputServer = CreateServer(OutputName);
    ok(OutputServer != INVALID_HANDLE_VALUE, "Output pipe creation failed with %lu\n", GetLastError());
    if (InputServer == INVALID_HANDLE_VALUE || OutputServer == INVALID_HANDLE_VALUE)
        goto cleanup;

    SetLastError(0xdeadbeef);
    Result = Create(Size, InputServer, OutputServer, 0, &Console);
    ok(Result == S_OK, "CreatePseudoConsole returned 0x%08lx, last error %lu\n", Result, GetLastError());
    if (FAILED(Result))
    {
        Console = NULL;
        goto cleanup;
    }
    Sleep(1000);

    InputClient = CreateFileW(InputName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(InputClient != INVALID_HANDLE_VALUE, "Input client open failed with %lu\n", GetLastError());
    OutputClient = CreateFileW(OutputName, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(OutputClient != INVALID_HANDLE_VALUE, "Output client open failed with %lu\n", GetLastError());
    if (InputClient == INVALID_HANDLE_VALUE || OutputClient == INVALID_HANDLE_VALUE)
        goto cleanup;
    CloseHandle(InputServer);
    InputServer = INVALID_HANDLE_VALUE;
    CloseHandle(OutputServer);
    OutputServer = INVALID_HANDLE_VALUE;

    Reader = CreateThread(NULL, 0, ReadOutput, NULL, 0, NULL);
    ok(Reader != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Reader)
        goto cleanup;

    InitializeProcThreadAttributeList(NULL, 1, 0, &Length);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Length);
    ok(Startup.lpAttributeList != NULL, "HeapAlloc failed\n");
    if (!Startup.lpAttributeList)
        goto cleanup;
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Length),
       "InitializeProcThreadAttributeList failed with %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                 Console, sizeof(Console), NULL, NULL),
       "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" PseudoConsoleNamedPipe child", Module);
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;

    ok(CreateProcessW(Module, Command, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT,
                      NULL, NULL, &Startup.StartupInfo, &Process),
       "CreateProcessW failed with %lu\n", GetLastError());
    if (Process.hProcess)
    {
        DWORD Written = 0;
        ok(WriteFile(InputClient, Line, sizeof(Line) - 1, &Written, NULL) && Written == sizeof(Line) - 1,
           "Input write failed with %lu\n", GetLastError());
        ok(WriteFile(InputClient, "\r", 1, &Written, NULL), "Enter write failed with %lu\n", GetLastError());
        ok(WaitForSingleObject(Process.hProcess, 12000) == WAIT_OBJECT_0, "Child did not exit\n");
        ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "GetExitCodeProcess failed\n");
        ok(ExitCode == 0, "Child exit code %lu\n", ExitCode);
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);

cleanup:
    if (Console)
        Close(Console);
    if (Reader)
    {
        ok(WaitForSingleObject(Reader, 10000) == WAIT_OBJECT_0, "Output reader did not finish\n");
        CloseHandle(Reader);
        Output[Used] = '\0';
        ok(strstr(Output, Marker) != NULL, "Marker missing from %lu bytes of output\n", Used);
    }
    if (Process.hThread)
        CloseHandle(Process.hThread);
    if (Process.hProcess)
        CloseHandle(Process.hProcess);
    if (Startup.lpAttributeList)
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    if (InputClient != INVALID_HANDLE_VALUE)
        CloseHandle(InputClient);
    if (OutputClient && OutputClient != INVALID_HANDLE_VALUE)
        CloseHandle(OutputClient);
    if (InputServer != INVALID_HANDLE_VALUE)
        CloseHandle(InputServer);
    if (OutputServer != INVALID_HANDLE_VALUE)
        CloseHandle(OutputServer);
}

START_TEST(PseudoConsoleNamedPipe)
{
    char **Args;
    int Count = winetest_get_mainargs(&Args);

    if (Count >= 3 && !strcmp(Args[2], "child"))
    {
        CHAR Input[64];
        DWORD Read = 0, Written = 0;
        BOOL Success = ReadFile(GetStdHandle(STD_INPUT_HANDLE), Input, sizeof(Input), &Read, NULL) &&
                       Read >= sizeof(Line) - 1 && !memcmp(Input, Line, sizeof(Line) - 1) &&
                       WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), Marker, sizeof(Marker) - 1, &Written, NULL) &&
                       Written == sizeof(Marker) - 1;
        Sleep(500);
        ExitProcess(!Success);
    }

    RunPseudoConsole();
}
