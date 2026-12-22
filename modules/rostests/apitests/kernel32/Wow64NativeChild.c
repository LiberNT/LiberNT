/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the image path a 32-bit process gives a 64-bit child it starts through the redirected system directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

#ifndef _WIN64

typedef struct _BASIC_INFORMATION64
{
    NTSTATUS ExitStatus;
    ULONG Pad1;
    ULONG64 PebBaseAddress;
    ULONG64 AffinityMask;
    LONG BasePriority;
    ULONG Pad2;
    ULONG64 UniqueProcessId;
    ULONG64 InheritedFromUniqueProcessId;
} BASIC_INFORMATION64;

typedef struct _STRING64_VIEW
{
    USHORT Length;
    USHORT MaximumLength;
    ULONG Pad;
    ULONG64 Buffer;
} STRING64_VIEW;

C_ASSERT(FIELD_OFFSET(BASIC_INFORMATION64, PebBaseAddress) == 8);
C_ASSERT(sizeof(BASIC_INFORMATION64) == 48);
C_ASSERT(sizeof(STRING64_VIEW) == 16);

/* winternl.h laid out for x64: PEB.ProcessParameters, RTL_USER_PROCESS_PARAMETERS.ImagePathName and CommandLine */
#define PEB64_PROCESS_PARAMETERS 0x20
#define PARAMETERS64_FLAGS 0x08
#define PARAMETERS64_IMAGE_PATH 0x60
#define PARAMETERS64_COMMAND_LINE 0x70

typedef NTSTATUS (NTAPI *FN_ALLOCATE64)(HANDLE, PULONG64, ULONG64, PULONG64, ULONG, ULONG);
typedef NTSTATUS (NTAPI *FN_QUERY64)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);
typedef NTSTATUS (NTAPI *FN_READ64)(HANDLE, ULONG64, PVOID, ULONG64, PULONG64);
typedef NTSTATUS (NTAPI *FN_WRITE64)(HANDLE, ULONG64, const VOID *, ULONG64, PULONG64);

static FN_ALLOCATE64 pNtWow64AllocateVirtualMemory64;
static FN_QUERY64 pNtWow64QueryInformationProcess64;
static FN_READ64 pNtWow64ReadVirtualMemory64;
static FN_WRITE64 pNtWow64WriteVirtualMemory64;

static BOOL Read64(HANDLE Process, ULONG64 Address, PVOID Buffer, ULONG Size)
{
    ULONG64 Done = 0;
    NTSTATUS Status;

    Status = pNtWow64ReadVirtualMemory64(Process, Address, Buffer, Size, &Done);
    ok(Status == STATUS_SUCCESS, "NtWow64ReadVirtualMemory64(0x%I64x) returned 0x%lx\n", Address, Status);
    return Status == STATUS_SUCCESS && Done == Size;
}

static BOOL ReadString64(HANDLE Process, ULONG64 Parameters, ULONG Flags, ULONG Offset, PWSTR Text, ULONG Chars)
{
    STRING64_VIEW String;
    ULONG64 Buffer;

    if (!Read64(Process, Parameters + Offset, &String, sizeof(String)))
        return FALSE;
    ok(String.Length < Chars * sizeof(WCHAR), "The string at 0x%lx is %u bytes long\n", Offset, String.Length);
    if (String.Length >= Chars * sizeof(WCHAR))
        return FALSE;
    Buffer = String.Buffer;
    if (!(Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
        Buffer += Parameters;
    if (!Read64(Process, Buffer, Text, String.Length))
        return FALSE;
    Text[String.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

static void TestMemory64(HANDLE Process)
{
    static const BYTE Pattern[16] = { 0x57, 0x6f, 0x77, 0x36, 0x34, 0x20, 0x77, 0x72, 0x69, 0x74, 0x65, 0x20, 0x74, 0x65, 0x73, 0x74 };
    BYTE Back[sizeof(Pattern)] = { 0 };
    ULONG64 Address = 0, Size = 0x1000, Done = 0;
    NTSTATUS Status;

    Status = pNtWow64AllocateVirtualMemory64(Process, &Address, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Status == STATUS_SUCCESS, "NtWow64AllocateVirtualMemory64 returned 0x%lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;
    ok(Address != 0, "NtWow64AllocateVirtualMemory64 returned no address\n");
    ok(Size == 0x1000, "NtWow64AllocateVirtualMemory64 committed 0x%I64x bytes\n", Size);

    Status = pNtWow64WriteVirtualMemory64(Process, Address, Pattern, sizeof(Pattern), &Done);
    ok(Status == STATUS_SUCCESS, "NtWow64WriteVirtualMemory64 returned 0x%lx\n", Status);
    ok(Done == sizeof(Pattern), "NtWow64WriteVirtualMemory64 wrote %I64u bytes\n", Done);
    if (Read64(Process, Address, Back, sizeof(Back)))
        ok(!memcmp(Back, Pattern, sizeof(Pattern)), "The 64-bit child memory does not hold what was written\n");
}

static void TestNativeChild(PCWSTR Directory, PCWSTR Program, PCWSTR Expected)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH + 16], Text[MAX_PATH + 16];
    BASIC_INFORMATION64 Basic;
    ULONG64 Parameters = 0;
    ULONG Flags = 0, Size;
    BOOL Wow64 = TRUE;
    NTSTATUS Status;

    StringCchPrintfW(CommandLine, RTL_NUMBER_OF(CommandLine), L"\"%s\" /c exit 3", Program);
    if (!CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW(%ls) failed with %lu\n", Program, GetLastError());
        return;
    }

    ok(IsWow64Process(ProcessInfo.hProcess, &Wow64), "IsWow64Process failed with %lu\n", GetLastError());
    ok(Wow64 == FALSE, "The child of %ls runs under WoW64\n", Directory);

    Size = RTL_NUMBER_OF(Text);
    ok(QueryFullProcessImageNameW(ProcessInfo.hProcess, 0, Text, &Size), "QueryFullProcessImageNameW failed with %lu\n", GetLastError());
    ok(!_wcsicmp(Text, Expected), "The child image file is %ls, expected %ls\n", Text, Expected);

    Status = pNtWow64QueryInformationProcess64(ProcessInfo.hProcess, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(Status == STATUS_SUCCESS, "NtWow64QueryInformationProcess64 returned 0x%lx\n", Status);
    if (Status == STATUS_SUCCESS &&
        Read64(ProcessInfo.hProcess, Basic.PebBaseAddress + PEB64_PROCESS_PARAMETERS, &Parameters, sizeof(Parameters)) &&
        Read64(ProcessInfo.hProcess, Parameters + PARAMETERS64_FLAGS, &Flags, sizeof(Flags)))
    {
        if (ReadString64(ProcessInfo.hProcess, Parameters, Flags, PARAMETERS64_IMAGE_PATH, Text, RTL_NUMBER_OF(Text)))
            ok(!_wcsicmp(Text, Expected), "The child image path is %ls, expected %ls\n", Text, Expected);
        if (ReadString64(ProcessInfo.hProcess, Parameters, Flags, PARAMETERS64_COMMAND_LINE, Text, RTL_NUMBER_OF(Text)))
            ok(!wcscmp(Text, CommandLine), "The child command line is %ls, expected %ls\n", Text, CommandLine);
    }
    TestMemory64(ProcessInfo.hProcess);

    ok(TerminateProcess(ProcessInfo.hProcess, 1), "TerminateProcess failed with %lu\n", GetLastError());
    ok(WaitForSingleObject(ProcessInfo.hProcess, 30000) == WAIT_OBJECT_0, "the suspended child did not end\n");
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

static BOOL HasConsole(VOID)
{
    HANDLE Output;
    DWORD Mode;
    BOOL Result;

    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Output == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = GetConsoleMode(Output, &Mode);
    CloseHandle(Output);
    return Result;
}

static DWORD RunChild(PCWSTR Program, PCWSTR Arguments, DWORD CreationFlags, BOOL InheritHandles, STARTUPINFOW *StartupInfo, BOOL *Ended)
{
    STARTUPINFOW Default = { sizeof(Default) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH + 64];
    DWORD ExitCode = 0xdeadbeef;

    if (Ended)
        *Ended = FALSE;
    StringCchPrintfW(CommandLine, RTL_NUMBER_OF(CommandLine), L"\"%s\" %s", Program, Arguments);
    if (!CreateProcessW(Program, CommandLine, NULL, NULL, InheritHandles, CreationFlags, NULL, NULL,
                        StartupInfo ? StartupInfo : &Default, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW(%ls) failed with %lu\n", Program, GetLastError());
        return ExitCode;
    }
    if (WaitForSingleObject(ProcessInfo.hProcess, 30000) != WAIT_OBJECT_0)
    {
        ok(FALSE, "%ls %ls did not end\n", Program, Arguments);
        ok(TerminateProcess(ProcessInfo.hProcess, 1), "TerminateProcess failed with %lu\n", GetLastError());
        if (WaitForSingleObject(ProcessInfo.hProcess, 30000) == WAIT_OBJECT_0)
        {
            if (Ended)
                *Ended = TRUE;
        }
        else
        {
            ok(FALSE, "the terminated child did not end\n");
        }
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
        return ExitCode;
    }
    if (Ended)
        *Ended = TRUE;
    ok(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess failed with %lu\n", GetLastError());
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static void TestConsoleChild(PCWSTR Program, PCWSTR Kind)
{
    static const struct
    {
        DWORD Flags;
        DWORD ExitCode;
    } Cases[] =
    {
        { 0, 0 },
        { CREATE_NEW_CONSOLE, 0 },
        { CREATE_NO_WINDOW, 0 },
        { DETACHED_PROCESS, 1 },
    };
    ULONG Index;
    DWORD ExitCode;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ExitCode = RunChild(Program, L"/c \"type nul > CONOUT$\"", Cases[Index].Flags, FALSE, NULL, NULL);
        ok(ExitCode == Cases[Index].ExitCode, "The %ls child with flags 0x%lx opened its console output with exit code %lu, expected %lu\n",
           Kind, Cases[Index].Flags, ExitCode, Cases[Index].ExitCode);
    }
}

static void ReadPipe(HANDLE Pipe, char *Text, DWORD Size)
{
    DWORD Got, Total = 0;

    while (Total + 1 < Size && ReadFile(Pipe, Text + Total, Size - 1 - Total, &Got, NULL) && Got)
        Total += Got;
    Text[Total] = 0;
}

static void TestStdHandles(PCWSTR Program, PCWSTR Kind)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    HANDLE ReadEnd, WriteEnd, Saved;
    char Text[64];
    DWORD ExitCode;
    ULONG Pass;
    BOOL Ended;

    for (Pass = 0; Pass < 3; Pass++)
    {
        if (!CreatePipe(&ReadEnd, &WriteEnd, &Inherit, 0))
        {
            ok(FALSE, "CreatePipe failed with %lu\n", GetLastError());
            return;
        }
        SetHandleInformation(ReadEnd, HANDLE_FLAG_INHERIT, 0);
        Saved = GetStdHandle(STD_OUTPUT_HANDLE);
        if (Pass == 0)
        {
            StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            StartupInfo.hStdOutput = WriteEnd;
            StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
            ExitCode = RunChild(Program, L"/c echo hi", 0, TRUE, &StartupInfo, &Ended);
        }
        else
        {
            ok(SetStdHandle(STD_OUTPUT_HANDLE, WriteEnd), "SetStdHandle failed with %lu\n", GetLastError());
            ExitCode = RunChild(Program, L"/c echo hi", 0, Pass == 1, NULL, &Ended);
            SetStdHandle(STD_OUTPUT_HANDLE, Saved);
        }
        CloseHandle(WriteEnd);
        if (!Ended)
        {
            CloseHandle(ReadEnd);
            continue;
        }
        ReadPipe(ReadEnd, Text, sizeof(Text));
        CloseHandle(ReadEnd);
        ok(ExitCode == 0, "The %ls child of pass %lu exited with %lu\n", Kind, Pass, ExitCode);
        ok(!strcmp(Text, "hi\r\n"), "The %ls child of pass %lu wrote '%s' to the pipe\n", Kind, Pass, Text);
    }
}

#endif

START_TEST(Wow64NativeChild)
{
#ifndef _WIN64
    WCHAR Windows[MAX_PATH], System[MAX_PATH], Wow64Dir[MAX_PATH];
    WCHAR Native[MAX_PATH], Directory[MAX_PATH], Program[MAX_PATH], Expected[MAX_PATH];
    WCHAR Wow64Cmd[MAX_PATH];
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    BOOL Wow64 = FALSE;

    ok(IsWow64Process(GetCurrentProcess(), &Wow64), "IsWow64Process failed with %lu\n", GetLastError());
    if (!Wow64)
    {
        skip("Only a 32-bit process under WoW64 has a redirected system directory\n");
        return;
    }
    pNtWow64AllocateVirtualMemory64 = (FN_ALLOCATE64)GetProcAddress(Ntdll, "NtWow64AllocateVirtualMemory64");
    pNtWow64QueryInformationProcess64 = (FN_QUERY64)GetProcAddress(Ntdll, "NtWow64QueryInformationProcess64");
    pNtWow64ReadVirtualMemory64 = (FN_READ64)GetProcAddress(Ntdll, "NtWow64ReadVirtualMemory64");
    pNtWow64WriteVirtualMemory64 = (FN_WRITE64)GetProcAddress(Ntdll, "NtWow64WriteVirtualMemory64");
    ok(pNtWow64AllocateVirtualMemory64 != NULL, "ntdll has no NtWow64AllocateVirtualMemory64\n");
    ok(pNtWow64QueryInformationProcess64 != NULL, "ntdll has no NtWow64QueryInformationProcess64\n");
    ok(pNtWow64ReadVirtualMemory64 != NULL, "ntdll has no NtWow64ReadVirtualMemory64\n");
    ok(pNtWow64WriteVirtualMemory64 != NULL, "ntdll has no NtWow64WriteVirtualMemory64\n");
    if (!pNtWow64AllocateVirtualMemory64 || !pNtWow64QueryInformationProcess64 ||
        !pNtWow64ReadVirtualMemory64 || !pNtWow64WriteVirtualMemory64)
        return;

    ok(GetWindowsDirectoryW(Windows, RTL_NUMBER_OF(Windows)) != 0, "GetWindowsDirectoryW failed with %lu\n", GetLastError());
    ok(GetSystemDirectoryW(System, RTL_NUMBER_OF(System)) != 0, "GetSystemDirectoryW failed with %lu\n", GetLastError());
    ok(GetSystemWow64DirectoryW(Wow64Dir, RTL_NUMBER_OF(Wow64Dir)) != 0, "GetSystemWow64DirectoryW failed with %lu\n", GetLastError());
    StringCchPrintfW(Native, RTL_NUMBER_OF(Native), L"%s\\Sysnative\\cmd.exe", Windows);
    StringCchPrintfW(Directory, RTL_NUMBER_OF(Directory), L"%s\\Wow64NativeChild", System);
    StringCchPrintfW(Program, RTL_NUMBER_OF(Program), L"%s\\Wow64NativeChild\\cmd.exe", System);
    StringCchPrintfW(Expected, RTL_NUMBER_OF(Expected), L"%s\\Wow64NativeChild\\cmd.exe", Wow64Dir);

    StringCchPrintfW(Wow64Cmd, RTL_NUMBER_OF(Wow64Cmd), L"%s\\cmd.exe", System);
    if (HasConsole())
    {
        TestConsoleChild(Native, L"64-bit");
        TestConsoleChild(Wow64Cmd, L"32-bit");
    }
    else
    {
        skip("The test process has no console\n");
    }
    TestStdHandles(Native, L"64-bit");
    TestStdHandles(Wow64Cmd, L"32-bit");

    /* The directory and the copy of the native cmd.exe exist only under SysWOW64 */
    CreateDirectoryW(Directory, NULL);
    if (!CopyFileW(Native, Program, FALSE))
    {
        skip("Cannot copy %ls to %ls: %lu\n", Native, Program, GetLastError());
        RemoveDirectoryW(Directory);
        return;
    }

    TestNativeChild(Directory, Program, Expected);

    ok(DeleteFileW(Program), "DeleteFileW(%ls) failed with %lu\n", Program, GetLastError());
    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW(%ls) failed with %lu\n", Directory, GetLastError());
#else
    skip("Only a 32-bit process under WoW64 has a redirected system directory\n");
#endif
}
