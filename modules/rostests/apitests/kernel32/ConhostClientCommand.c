/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a headless conhost starts the client command line given after --
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include <string.h>

#define MARKER "LNT-CONHOST-CLIENT-OK"

static HANDLE OutputPipe;
static DWORD Used;
static CHAR Output[16384];

static DWORD WINAPI
ReadOutput(void *Unused)
{
    CHAR buffer[512];
    DWORD size;

    UNREFERENCED_PARAMETER(Unused);
    while (ReadFile(OutputPipe, buffer, sizeof(buffer), &size, NULL) && size)
    {
        if (size > sizeof(Output) - 1 - Used)
            size = sizeof(Output) - 1 - Used;
        CopyMemory(Output + Used, buffer, size);
        Used += size;
    }
    return 0;
}

static DWORD
RunChild(void)
{
    HANDLE input, output;
    DWORD mode, written;
    DWORD result = 0;

    input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
    output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    if (input == INVALID_HANDLE_VALUE || !GetConsoleMode(input, &mode))
        result |= 1;
    if (output == INVALID_HANDLE_VALUE || !GetConsoleMode(output, &mode))
        result |= 2;
    if (!GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode))
        result |= 4;
    if (!(result & 2) && !WriteConsoleA(output, MARKER "\r\n", sizeof(MARKER "\r\n") - 1, &written, NULL))
        result |= 8;
    if (input != INVALID_HANDLE_VALUE)
        CloseHandle(input);
    if (output != INVALID_HANDLE_VALUE)
        CloseHandle(output);
    return result ? result : 42;
}

static void
TestConsoleReferenceAttribute(void)
{
    LPPROC_THREAD_ATTRIBUTE_LIST list;
    HANDLE reference = (HANDLE)(ULONG_PTR)0x1234;
    SIZE_T length = 0;
    BOOL ret;

    InitializeProcThreadAttributeList(NULL, 1, 0, &length);
    list = HeapAlloc(GetProcessHeap(), 0, length);
    ok(list != NULL, "HeapAlloc failed\n");
    if (!list)
        return;
    ok(InitializeProcThreadAttributeList(list, 1, 0, &length), "InitializeProcThreadAttributeList failed %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ret = UpdateProcThreadAttribute(list, 0, 10 | PROC_THREAD_ATTRIBUTE_INPUT, &reference, sizeof(reference), NULL, NULL);
    ok(ret, "The console reference attribute was rejected, error %lu\n", GetLastError());
    DeleteProcThreadAttributeList(list);
    HeapFree(GetProcessHeap(), 0, list);
}

START_TEST(ConhostClientCommand)
{
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
    HANDLE inputRead = NULL, inputWrite = NULL, outputWrite = NULL, reader = NULL;
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process = { 0 };
    WCHAR module[MAX_PATH], system[MAX_PATH], command[3 * MAX_PATH];
    DWORD exitCode = 0xdeadbeef, wait;
    char **args;

    if (winetest_get_mainargs(&args) >= 3 && !strcmp(args[2], "child"))
        ExitProcess(RunChild());

    TestConsoleReferenceAttribute();

    if (!GetModuleFileNameW(NULL, module, ARRAYSIZE(module)) ||
        !GetSystemDirectoryW(system, ARRAYSIZE(system)) ||
        FAILED(StringCchPrintfW(command, ARRAYSIZE(command),
                                L"\"%s\\conhost.exe\" --headless --width 0 --height 0 -- \"%s\" ConhostClientCommand child",
                                system, module)))
    {
        skip("Cannot build the conhost command line\n");
        return;
    }

    ok(CreatePipe(&inputRead, &inputWrite, &inherit, 0), "CreatePipe failed %lu\n", GetLastError());
    ok(CreatePipe(&OutputPipe, &outputWrite, &inherit, 0), "CreatePipe failed %lu\n", GetLastError());
    if (!inputRead || !OutputPipe)
        goto cleanup;
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(OutputPipe, HANDLE_FLAG_INHERIT, 0);

    reader = CreateThread(NULL, 0, ReadOutput, NULL, 0, NULL);
    ok(reader != NULL, "CreateThread failed %lu\n", GetLastError());
    if (!reader)
        goto cleanup;

    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = inputRead;
    startup.hStdOutput = outputWrite;
    startup.hStdError = outputWrite;
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process))
    {
        ok(0, "Starting conhost failed %lu\n", GetLastError());
        goto cleanup;
    }
    CloseHandle(inputRead);
    inputRead = NULL;
    CloseHandle(outputWrite);
    outputWrite = NULL;

    wait = WaitForSingleObject(process.hProcess, 20000);
    ok(wait == WAIT_OBJECT_0, "conhost did not exit after its client, wait %lu\n", wait);
    if (wait != WAIT_OBJECT_0)
    {
        TerminateProcess(process.hProcess, 99);
        WaitForSingleObject(process.hProcess, 2000);
    }
    GetExitCodeProcess(process.hProcess, &exitCode);
    trace("conhost exit code %lu\n", exitCode);

cleanup:
    if (inputRead)
        CloseHandle(inputRead);
    if (inputWrite)
        CloseHandle(inputWrite);
    if (outputWrite)
        CloseHandle(outputWrite);
    if (reader)
    {
        ok(WaitForSingleObject(reader, 10000) == WAIT_OBJECT_0, "The output pipe was not closed\n");
        CloseHandle(reader);
    }
    if (OutputPipe)
        CloseHandle(OutputPipe);
    if (process.hThread)
        CloseHandle(process.hThread);
    if (process.hProcess)
        CloseHandle(process.hProcess);

    Output[Used] = '\0';
    ok(strstr(Output, MARKER) != NULL, "The client output did not reach the pipe (%lu bytes)\n", Used);
}
