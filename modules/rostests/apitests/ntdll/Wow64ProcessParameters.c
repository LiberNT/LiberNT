/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the 32-bit process parameters a WoW64 process gets when its strings share storage
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define LONG_TEXT_CHARS 12000

static WCHAR CmdPath[MAX_PATH + 16];

typedef struct _PARAMS32_HEAD
{
    ULONG MaximumLength;
    ULONG Length;
    ULONG Flags;
    ULONG DebugFlags;
    ULONG ConsoleHandle;
    ULONG ConsoleFlags;
    ULONG StandardInput;
    ULONG StandardOutput;
    ULONG StandardError;
    UNICODE_STRING32 CurrentDirectoryDosPath;
    ULONG CurrentDirectoryHandle;
    UNICODE_STRING32 DllPath;
    UNICODE_STRING32 ImagePathName;
    UNICODE_STRING32 CommandLine;
    ULONG Environment;
    ULONG Misc[9];
    UNICODE_STRING32 WindowTitle;
    UNICODE_STRING32 DesktopInfo;
    UNICODE_STRING32 ShellInfo;
    UNICODE_STRING32 RuntimeData;
} PARAMS32_HEAD;

C_ASSERT(FIELD_OFFSET(PARAMS32_HEAD, CommandLine) == 0x40);
C_ASSERT(FIELD_OFFSET(PARAMS32_HEAD, WindowTitle) == 0x70);

static
BOOLEAN
ReadChildString(
    _In_ HANDLE Process,
    _In_ PUNICODE_STRING32 String,
    _In_ PCWSTR Expected,
    _In_ PCSTR What)
{
    PWSTR Buffer;
    SIZE_T Read = 0;
    NTSTATUS Status;
    BOOLEAN Same;

    ok(String->Length == wcslen(Expected) * sizeof(WCHAR), "%s: length %u\n", What, String->Length);
    if (String->Length != wcslen(Expected) * sizeof(WCHAR) || String->Buffer == 0) return FALSE;

    Buffer = HeapAlloc(GetProcessHeap(), 0, String->Length);
    if (Buffer == NULL) return FALSE;
    Status = NtReadVirtualMemory(Process, ULongToPtr(String->Buffer), Buffer, String->Length, &Read);
    ok(Status == STATUS_SUCCESS, "%s: NtReadVirtualMemory returned 0x%lx\n", What, Status);
    Same = NT_SUCCESS(Status) && RtlEqualMemory(Buffer, Expected, String->Length);
    ok(Same, "%s: the text differs\n", What);
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Same;
}

static
NTSTATUS
RunCase(
    _In_ ULONG Alias,
    _In_ ULONG TextChars)
{
    struct
    {
        SIZE_T TotalLength;
        PS_ATTRIBUTE Attributes[1];
    } List;
    WCHAR Path[MAX_PATH + 4];
    UNICODE_STRING Image, Text;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PS_CREATE_INFO Info;
    HANDLE Process = NULL, Thread = NULL;
    ULONG_PTR Peb32 = 0;
    ULONG Parameters32 = 0;
    PARAMS32_HEAD Head;
    PWSTR Long;
    ULONG Index;
    NTSTATUS Status, Result;

    wcscpy(Path, CmdPath);

    Long = HeapAlloc(GetProcessHeap(), 0, (TextChars + 1) * sizeof(WCHAR));
    if (Long == NULL) return STATUS_NO_MEMORY;
    for (Index = 0; Index < TextChars; Index++) Long[Index] = L'a' + (Index % 26);
    Long[TextChars] = UNICODE_NULL;

    RtlInitUnicodeString(&Image, Path);
    RtlInitUnicodeString(&Text, Long);
    Status = RtlCreateProcessParametersEx(&Parameters, &Image, NULL, NULL, &Text, NULL, NULL, NULL, NULL, NULL,
                                          RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok(Status == STATUS_SUCCESS, "RtlCreateProcessParametersEx returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, Long);
        return Status;
    }

    if (Alias & 1) Parameters->WindowTitle = Parameters->CommandLine;
    if (Alias & 2) Parameters->DesktopInfo = Parameters->CommandLine;
    if (Alias & 4) Parameters->ShellInfo = Parameters->CommandLine;
    if (Alias & 8) Parameters->DllPath = Parameters->CommandLine;
    if (Alias & 16) Parameters->CurrentDirectory.DosPath = Parameters->CommandLine;

    RtlZeroMemory(&List, sizeof(List));
    List.TotalLength = sizeof(List);
    List.Attributes[0].Attribute = PS_ATTRIBUTE_IMAGE_NAME;
    List.Attributes[0].Size = Image.Length;
    List.Attributes[0].ValuePtr = Path;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = sizeof(Info);

    Status = NtCreateUserProcess(&Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &Info,
                                 (PPS_ATTRIBUTE_LIST)&List);
    ok(Status == STATUS_SUCCESS, "alias 0x%lx chars %lu: NtCreateUserProcess returned 0x%lx\n",
       Alias, TextChars, Status);
    RtlDestroyProcessParameters(Parameters);
    Result = Status;

    if (NT_SUCCESS(Status))
    {
        if (Info.State == PsCreateSuccess)
        {
            if (Info.SuccessState.FileHandle != NULL) NtClose(Info.SuccessState.FileHandle);
            if (Info.SuccessState.SectionHandle != NULL) NtClose(Info.SuccessState.SectionHandle);
        }

        Status = NtQueryInformationProcess(Process, ProcessWow64Information, &Peb32, sizeof(Peb32), NULL);
        ok(Status == STATUS_SUCCESS && Peb32 != 0, "ProcessWow64Information returned 0x%lx, %p\n", Status, (PVOID)Peb32);
        if (NT_SUCCESS(Status) && Peb32 != 0)
        {
            Status = NtReadVirtualMemory(Process, (PVOID)(Peb32 + 0x10), &Parameters32, sizeof(Parameters32), NULL);
            ok(Status == STATUS_SUCCESS && Parameters32 != 0, "reading the PEB returned 0x%lx, %lx\n",
               Status, Parameters32);
        }
        if (Parameters32 != 0)
        {
            Status = NtReadVirtualMemory(Process, ULongToPtr(Parameters32), &Head, sizeof(Head), NULL);
            ok(Status == STATUS_SUCCESS, "reading the parameters returned 0x%lx\n", Status);
            if (NT_SUCCESS(Status))
            {
                ok(Head.Length <= Head.MaximumLength, "alias 0x%lx: Length %lu, MaximumLength %lu\n",
                   Alias, Head.Length, Head.MaximumLength);
                ok(Head.CommandLine.Buffer >= Parameters32 &&
                   Head.CommandLine.Buffer - Parameters32 + Head.CommandLine.MaximumLength <= Head.Length,
                   "alias 0x%lx: the command line lies outside the block\n", Alias);
                ReadChildString(Process, &Head.CommandLine, Long, "CommandLine");
                if (Alias & 1) ReadChildString(Process, &Head.WindowTitle, Long, "WindowTitle");
                if (Alias & 2) ReadChildString(Process, &Head.DesktopInfo, Long, "DesktopInfo");
                if (Alias & 4) ReadChildString(Process, &Head.ShellInfo, Long, "ShellInfo");
                if (Alias & 8) ReadChildString(Process, &Head.DllPath, Long, "DllPath");
                if (Alias & 16) ReadChildString(Process, &Head.CurrentDirectoryDosPath, Long, "CurrentDirectory");
            }
        }

        NtTerminateProcess(Process, 0);
        NtWaitForSingleObject(Process, FALSE, NULL);
    }

    if (Process != NULL) NtClose(Process);
    if (Thread != NULL) NtClose(Thread);
    HeapFree(GetProcessHeap(), 0, Long);
    return Result;
}

START_TEST(Wow64ProcessParameters)
{
    static const ULONG Aliases[] = { 0, 1, 2, 4, 8, 3, 15 };
    ULONG Index;

    if (sizeof(PVOID) != 8)
    {
        skip("Only a 64-bit process builds parameters for a WoW64 child\n");
        return;
    }

    wcscpy(CmdPath, L"\\??\\");
    if (!GetSystemWow64DirectoryW(CmdPath + 4, MAX_PATH))
    {
        skip("No WoW64 system directory, error %lu\n", GetLastError());
        return;
    }
    wcscat(CmdPath, L"\\cmd.exe");

    for (Index = 0; Index < ARRAYSIZE(Aliases); Index++)
    {
        RunCase(Aliases[Index], 100);
        RunCase(Aliases[Index], LONG_TEXT_CHARS);
    }
    RunCase(16, 100);
}
