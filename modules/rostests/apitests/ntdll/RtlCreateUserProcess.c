/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what RtlCreateUserProcess hands to the new process and what it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CHILD_EXIT_CODE 0x123

static WCHAR NtPath[MAX_PATH + 4] = L"\\??\\";

static
PRTL_USER_PROCESS_PARAMETERS
CreateParameters(
    PCWSTR Arguments)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NULL;
    UNICODE_STRING Image, Command;
    WCHAR Line[MAX_PATH + 100];

    RtlInitUnicodeString(&Image, NtPath + 4);
    _snwprintf(Line, _countof(Line), L"\"%ls\" RtlCreateUserProcess %ls", NtPath + 4, Arguments);
    RtlInitUnicodeString(&Command, Line);
    ok_ntstatus(RtlCreateProcessParameters(&Parameters, &Image, NULL, NULL, &Command, NULL, NULL, NULL, NULL, NULL),
                STATUS_SUCCESS);
    return Parameters;
}

static
VOID
CloseChild(
    PRTL_USER_PROCESS_INFORMATION Information)
{
    TerminateProcess(Information->ProcessHandle, 0);
    WaitForSingleObject(Information->ProcessHandle, INFINITE);
    CloseHandle(Information->ProcessHandle);
    CloseHandle(Information->ThreadHandle);
}

static
VOID
CheckFailure(
    PCSTR What,
    NTSTATUS Status,
    NTSTATUS Expected,
    PRTL_USER_PROCESS_INFORMATION Information)
{
    ok(Status == Expected, "%s: status 0x%lx, expected 0x%lx\n", What, Status, Expected);
    if (NT_SUCCESS(Status))
    {
        CloseChild(Information);
        return;
    }

    ok(Information->Size == sizeof(*Information), "%s: size 0x%lx\n", What, Information->Size);
    ok(Information->ProcessHandle == NULL, "%s: process handle %p\n", What, Information->ProcessHandle);
    ok(Information->ThreadHandle == NULL, "%s: thread handle %p\n", What, Information->ThreadHandle);
    ok(Information->ImageInformation.TransferAddress == NULL, "%s: entry point %p\n",
       What, Information->ImageInformation.TransferAddress);
}

static
NTSTATUS
Start(
    PCWSTR Path,
    USHORT Length,
    ULONG Extended,
    ULONG Flags,
    HANDLE Input,
    HANDLE Parent,
    BOOLEAN Inherit,
    HANDLE Debug,
    HANDLE Token,
    PRTL_USER_PROCESS_INFORMATION Information)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = CreateParameters(L"child");
    UNICODE_STRING Image;
    NTSTATUS Status;

    RtlInitUnicodeString(&Image, Path);
    if (Length != MAXUSHORT) Image.Length = Length;
    Parameters->Flags |= Flags;
    Parameters->StandardInput = Input;

    FillMemory(Information, sizeof(*Information), 0xCC);
    Status = RtlCreateUserProcess(&Image, Extended, Parameters, NULL, NULL, Parent, Inherit, Debug, Token, Information);
    ok(Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED, "the parameters are not normalized\n");
    ok(!(Parameters->Flags & 0x80000000), "the secure process flag is kept\n");
    RtlDestroyProcessParameters(Parameters);
    return Status;
}

static
VOID
TestRun(
    BOOLEAN Inherit)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    HANDLE Event = CreateEventW(&Attributes, TRUE, FALSE, NULL);
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    RTL_USER_PROCESS_INFORMATION Information;
    UNICODE_STRING Image;
    WCHAR Arguments[40];
    DWORD Code = 0;
    ULONG Count;

    _snwprintf(Arguments, _countof(Arguments), L"child %Ix", (ULONG_PTR)Event);
    Parameters = CreateParameters(Arguments);
    RtlInitUnicodeString(&Image, NtPath);

    FillMemory(&Information, sizeof(Information), 0xCC);
    ok_ntstatus(RtlCreateUserProcess(&Image, OBJ_CASE_INSENSITIVE, Parameters, NULL, NULL, NULL, Inherit, NULL, NULL,
                                     &Information), STATUS_SUCCESS);
    ok_long(Information.Size, sizeof(Information));
    ok_long((ULONG)(ULONG_PTR)Information.ClientId.UniqueProcess, GetProcessId(Information.ProcessHandle));
    ok_long((ULONG)(ULONG_PTR)Information.ClientId.UniqueThread, GetThreadId(Information.ThreadHandle));
    ok(Information.ImageInformation.TransferAddress != NULL, "no entry point\n");
    ok_long(Information.ImageInformation.SubSystemType, IMAGE_SUBSYSTEM_WINDOWS_CUI);

    Count = ResumeThread(Information.ThreadHandle);
    ok_long(Count, 1);
    ok_long(WaitForSingleObject(Information.ProcessHandle, INFINITE), WAIT_OBJECT_0);
    ok(GetExitCodeProcess(Information.ProcessHandle, &Code), "GetExitCodeProcess failed\n");
    ok_long(Code, CHILD_EXIT_CODE);
    ok_long(WaitForSingleObject(Event, 0), Inherit ? WAIT_OBJECT_0 : WAIT_TIMEOUT);

    RtlDestroyProcessParameters(Parameters);
    CloseHandle(Information.ProcessHandle);
    CloseHandle(Information.ThreadHandle);
    CloseHandle(Event);
}

static
VOID
TestStandardHandle(
    BOOLEAN Inherit)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL), Copy = NULL, Remote = NULL;
    RTL_USER_PROCESS_INFORMATION Information;
    PROCESS_BASIC_INFORMATION Basic;
    PRTL_USER_PROCESS_PARAMETERS Block = NULL;
    SIZE_T Done;

    ok_ntstatus(Start(NtPath, MAXUSHORT, 0, 0, Event, NULL, Inherit, NULL, NULL, &Information), STATUS_SUCCESS);
    if (Information.ProcessHandle == NULL) return;

    ok_ntstatus(NtQueryInformationProcess(Information.ProcessHandle, ProcessBasicInformation, &Basic, sizeof(Basic),
                                          NULL), STATUS_SUCCESS);
    ok(ReadProcessMemory(Information.ProcessHandle, &Basic.PebBaseAddress->ProcessParameters, &Block, sizeof(Block),
                         &Done), "no parameters\n");
    ok(ReadProcessMemory(Information.ProcessHandle, &Block->StandardInput, &Remote, sizeof(Remote), &Done),
       "no standard input\n");
    ok(DuplicateHandle(Information.ProcessHandle, Remote, GetCurrentProcess(), &Copy, 0, FALSE,
                       DUPLICATE_SAME_ACCESS), "the new process has no handle %p\n", Remote);
    if (Copy != NULL)
    {
        ok_long(WaitForSingleObject(Copy, 0), WAIT_TIMEOUT);
        SetEvent(Event);
        ok_long(WaitForSingleObject(Copy, 0), WAIT_OBJECT_0);
        CloseHandle(Copy);
    }

    CloseChild(&Information);
    CloseHandle(Event);
}

static
VOID
TestRefusals(VOID)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    RTL_USER_PROCESS_INFORMATION Information;
    BOOL (WINAPI *GetHighestNode)(PULONG);
    ULONG HighestNode = 0;
    NTSTATUS Status;

    Status = Start(L"\\??\\C:\\no such directory\\x.exe", MAXUSHORT, 0, 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("missing file", Status, STATUS_OBJECT_PATH_NOT_FOUND, &Information);
    Status = Start(NtPath + 4, MAXUSHORT, 0, 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("DOS path", Status, STATUS_OBJECT_PATH_SYNTAX_BAD, &Information);
    Status = Start(L"", MAXUSHORT, 0, 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("empty name", Status, STATUS_INVALID_PARAMETER, &Information);
    Status = Start(NtPath, 3, 0, 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("odd length", Status, STATUS_INVALID_PARAMETER, &Information);

    Status = Start(NtPath, MAXUSHORT, 0, 0, NULL, (HANDLE)0x5550, FALSE, NULL, NULL, &Information);
    CheckFailure("bad parent", Status, STATUS_INVALID_HANDLE, &Information);
    Status = Start(NtPath, MAXUSHORT, 0, 0, NULL, NULL, FALSE, Event, NULL, &Information);
    CheckFailure("event as debug port", Status, STATUS_OBJECT_TYPE_MISMATCH, &Information);
    Status = Start(NtPath, MAXUSHORT, 0, 0, NULL, NULL, FALSE, NULL, Event, &Information);
    CheckFailure("event as token", Status, STATUS_OBJECT_TYPE_MISMATCH, &Information);

    Status = Start(NtPath, MAXUSHORT, 0, 0, (HANDLE)0x5550, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("bad standard handle", Status, STATUS_INVALID_HANDLE, &Information);
    Status = Start(NtPath, MAXUSHORT, 0, 0, NtCurrentProcess(), NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("pseudo handle", Status, STATUS_INVALID_HANDLE, &Information);

    GetHighestNode = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetNumaHighestNodeNumber");
    ok(GetHighestNode != NULL && GetHighestNode(&HighestNode), "no highest node\n");
    Status = Start(NtPath, MAXUSHORT, MAKELONG(0xFFFF, HighestNode + 2), 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    CheckFailure("node after the last one", Status, STATUS_INVALID_PARAMETER, &Information);
    Status = Start(NtPath, MAXUSHORT, MAKELONG(0xFFFF, HighestNode + 1), 0, NULL, NULL, FALSE, NULL, NULL, &Information);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CloseChild(&Information);

    FillMemory(&Information, sizeof(Information), 0xCC);
    Status = 0x7777;
    StartSeh()
        Status = RtlCreateUserProcess(NULL, 0, NULL, NULL, NULL, NULL, FALSE, NULL, NULL, &Information);
    EndSeh(STATUS_SUCCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    ok_long(Information.Size, 0xCCCCCCCC);

    CloseHandle(Event);
}

static
VOID
TestHandles(VOID)
{
    RTL_USER_PROCESS_INFORMATION Information;
    ULONG Before = 0, After = 0, Run;
    NTSTATUS Status;

    for (Run = 0; Run < 5; Run++)
    {
        Status = Start(NtPath, MAXUSHORT, 0, 0, NULL, NULL, FALSE, NULL, NULL, &Information);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status)) CloseChild(&Information);
        if (Run == 0) ok(GetProcessHandleCount(NtCurrentProcess(), &Before), "GetProcessHandleCount failed\n");
    }
    ok(GetProcessHandleCount(NtCurrentProcess(), &After), "GetProcessHandleCount failed\n");
    ok(After == Before, "%lu handles before four processes, %lu after\n", Before, After);

    for (Run = 0; Run < 4; Run++)
    {
        Status = Start(NtPath, MAXUSHORT, 0, 0, (HANDLE)0x5550, NULL, FALSE, NULL, NULL, &Information);
        CheckFailure("bad standard handle", Status, STATUS_INVALID_HANDLE, &Information);
    }
    ok(GetProcessHandleCount(NtCurrentProcess(), &Before), "GetProcessHandleCount failed\n");
    ok(After == Before, "%lu handles before four refused processes, %lu after\n", After, Before);
}

START_TEST(RtlCreateUserProcess)
{
    PWSTR Child = wcsstr(GetCommandLineW(), L" child");
    HANDLE Event;

    if (Child != NULL)
    {
        Event = (HANDLE)(ULONG_PTR)_wcstoui64(Child + 6, NULL, 16);
        if (Event != NULL) SetEvent(Event);
        ExitProcess(CHILD_EXIT_CODE);
    }

    GetModuleFileNameW(NULL, NtPath + 4, MAX_PATH);
    TestRun(FALSE);
    TestRun(TRUE);
    TestStandardHandle(FALSE);
    TestStandardHandle(TRUE);
    TestRefusals();
    TestHandles();
}
