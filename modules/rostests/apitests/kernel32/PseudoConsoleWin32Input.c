/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the win32-input-mode key records a terminal sends to a pseudo console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

#define HANG_GUARD_MS 120000
#define BURST_KEYS 300

static HANDLE OutputPipe;
static HANDLE ClassicEvent, VtEvent, BurstEvent;
static CHAR Output[16384];
static DWORD OutputLength;

static VOID
AppendLine(HANDLE File, PCSTR Label, const WCHAR *Values, DWORD Count)
{
    CHAR Line[1024];
    DWORD Index, Written;
    size_t Used;

    StringCchPrintfA(Line, ARRAYSIZE(Line), "%s:", Label);
    for (Index = 0; Index < Count; Index++)
    {
        Used = strlen(Line);
        StringCchPrintfA(Line + Used, ARRAYSIZE(Line) - Used, " %02x", Values[Index]);
    }
    StringCchCatA(Line, ARRAYSIZE(Line), "\n");
    WriteFile(File, Line, (DWORD)strlen(Line), &Written, NULL);
}

/* Read key records until the key-down of q; Fields gets six values per key record, Chars the key-down characters. */
static BOOL
ReadKeys(HANDLE Input, WCHAR *Fields, DWORD FieldSize, DWORD *FieldCount, WCHAR *Chars, DWORD CharSize,
         DWORD *CharCount, DWORD *Repeats)
{
    *FieldCount = *CharCount = *Repeats = 0;
    while (WaitForSingleObject(Input, HANG_GUARD_MS) == WAIT_OBJECT_0)
    {
        INPUT_RECORD Records[64];
        DWORD Count, Index;

        if (!ReadConsoleInputW(Input, Records, ARRAYSIZE(Records), &Count))
            return FALSE;
        for (Index = 0; Index < Count; Index++)
        {
            KEY_EVENT_RECORD *Key = &Records[Index].Event.KeyEvent;

            if (Records[Index].EventType != KEY_EVENT)
                continue;
            if (*FieldCount + 6 <= FieldSize)
            {
                Fields[(*FieldCount)++] = Key->bKeyDown != FALSE;
                Fields[(*FieldCount)++] = Key->wRepeatCount;
                Fields[(*FieldCount)++] = Key->wVirtualKeyCode;
                Fields[(*FieldCount)++] = Key->wVirtualScanCode;
                Fields[(*FieldCount)++] = Key->uChar.UnicodeChar;
                Fields[(*FieldCount)++] = LOWORD(Key->dwControlKeyState);
            }
            if (!Key->bKeyDown || !Key->uChar.UnicodeChar)
                continue;
            if (Key->uChar.UnicodeChar == L'q')
                return TRUE;
            if (Key->uChar.UnicodeChar == L'a')
                *Repeats += Key->wRepeatCount;
            if (*CharCount < CharSize)
                Chars[(*CharCount)++] = Key->uChar.UnicodeChar;
        }
    }
    return FALSE;
}

static BOOL
Print(HANDLE Out, PCSTR Text)
{
    DWORD Count;

    return WriteFile(Out, Text, (DWORD)strlen(Text), &Count, NULL) && Count == strlen(Text);
}

static VOID
RunChild(PCSTR Path)
{
    HANDLE Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, 0, NULL);
    HANDLE Out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    WCHAR Fields[96], Chars[64], Summary[2];
    DWORD FieldCount, CharCount, Repeats, Mode;

    if (File == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    if (!SetConsoleMode(Input, ENABLE_WINDOW_INPUT) || !GetConsoleMode(Out, &Mode) ||
        !SetConsoleMode(Out, Mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) ||
        !Print(Out, "w32-classic\r\n") ||
        !ReadKeys(Input, Fields, ARRAYSIZE(Fields), &FieldCount, Chars, ARRAYSIZE(Chars), &CharCount, &Repeats))
        ExitProcess(2);
    AppendLine(File, "classic", Fields, FieldCount);

    if (!SetConsoleMode(Input, ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_WINDOW_INPUT) || !Print(Out, "w32-vt\r\n") ||
        !ReadKeys(Input, Fields, ARRAYSIZE(Fields), &FieldCount, Chars, ARRAYSIZE(Chars), &CharCount, &Repeats))
        ExitProcess(3);
    AppendLine(File, "vt", Chars, CharCount);

    if (!SetConsoleMode(Input, ENABLE_WINDOW_INPUT) || !Print(Out, "w32-burst\r\n") ||
        !ReadKeys(Input, Fields, ARRAYSIZE(Fields), &FieldCount, Chars, ARRAYSIZE(Chars), &CharCount, &Repeats))
        ExitProcess(4);
    Summary[0] = (WCHAR)Repeats;
    Summary[1] = (WCHAR)(CharCount - min(CharCount, Repeats));
    AppendLine(File, "burst", Summary, ARRAYSIZE(Summary));

    if (!Print(Out, "w32-reset\r\n\x1b" "c") || !Print(Out, "w32-after\r\n"))
        ExitProcess(5);
    CloseHandle(File);
    ExitProcess(45);
}

static DWORD WINAPI
ReaderThread(PVOID Parameter)
{
    CHAR Buffer[1024];
    DWORD Count;

    UNREFERENCED_PARAMETER(Parameter);
    while (ReadFile(OutputPipe, Buffer, sizeof(Buffer), &Count, NULL) && Count)
    {
        if (OutputLength + Count < sizeof(Output))
        {
            memcpy(Output + OutputLength, Buffer, Count);
            OutputLength += Count;
            Output[OutputLength] = '\0';
        }
        if (strstr(Output, "w32-classic"))
            SetEvent(ClassicEvent);
        if (strstr(Output, "w32-vt"))
            SetEvent(VtEvent);
        if (strstr(Output, "w32-burst"))
            SetEvent(BurstEvent);
    }
    return 0;
}

static VOID
ReadResult(PCSTR Path, PCSTR Label, PSTR Line, DWORD Size)
{
    CHAR Text[4096], *Start, *End;
    HANDLE File;
    DWORD Count = 0;
    size_t Length = strlen(Label);

    Line[0] = '\0';
    File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Text, sizeof(Text) - 1, &Count, NULL);
    CloseHandle(File);
    Text[Count] = '\0';
    for (Start = Text; Start && *Start; Start = End ? End + 1 : NULL)
    {
        End = strchr(Start, '\n');
        if (End)
            *End = '\0';
        if (!strncmp(Start, Label, Length) && Start[Length] == ':')
        {
            StringCchCopyA(Line, Size, Start + Length + 1);
            return;
        }
    }
}

static BOOL
WaitForChild(HANDLE Event, HANDLE Process)
{
    HANDLE Handles[2] = { Event, Process };

    return WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, HANG_GUARD_MS) == WAIT_OBJECT_0;
}

static BOOL
Send(HANDLE Pipe, PCSTR Text)
{
    DWORD Written;

    return WriteFile(Pipe, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
}

static VOID
CheckOutput(VOID)
{
    PCSTR Request = strstr(Output, "\x1b[?9001h");
    PCSTR Classic = strstr(Output, "w32-classic");
    PCSTR Reset = strstr(Output, "w32-reset");
    PCSTR After = strstr(Output, "w32-after");
    PCSTR Again = Reset ? strstr(Reset, "\x1b[?9001h") : NULL;

    ok(Request && Classic && Request < Classic, "The pseudo console did not request win32-input-mode at startup\n");
    ok(Reset && After && Reset < After, "The reset markers did not arrive in order\n");
    ok(Again && After && Again < After, "The pseudo console did not request win32-input-mode again after a reset\n");
}

START_TEST(PseudoConsoleWin32Input)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    PCREATE_PSEUDO_CONSOLE Create;
    PCLOSE_PSEUDO_CONSOLE Close;
    HANDLE InputRead, InputWrite, OutputWrite, Reader;
    WCHAR Module[MAX_PATH], CommandLine[2 * MAX_PATH + 64];
    CHAR TempDir[MAX_PATH], Path[MAX_PATH], Line[1024], *Burst;
    COORD Size = { 80, 25 };
    SIZE_T AttributeSize = 0;
    DWORD ExitCode = 0, Index;
    HPCON Console;
    HRESULT Result;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "child"))
    {
        RunChild(Arguments[3]);
        return;
    }

    Create = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreatePseudoConsole");
    Close = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "ClosePseudoConsole");
    if (!Create || !Close)
    {
        skip("The pseudo console functions are not available\n");
        return;
    }

    GetTempPathA(ARRAYSIZE(TempDir), TempDir);
    GetTempFileNameA(TempDir, "w32", 0, Path);
    ClassicEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    VtEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    BurstEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(CreatePipe(&InputRead, &InputWrite, NULL, 0), "CreatePipe failed with %lu\n", GetLastError());
    ok(CreatePipe(&OutputPipe, &OutputWrite, NULL, 0), "CreatePipe failed with %lu\n", GetLastError());
    Result = Create(Size, InputRead, OutputWrite, 0, &Console);
    ok_hex(Result, S_OK);
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
    if (FAILED(Result))
        return;
    Reader = CreateThread(NULL, 0, ReaderThread, NULL, 0, NULL);

    InitializeProcThreadAttributeList(NULL, 1, 0, &AttributeSize);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, AttributeSize);
    ok(Startup.lpAttributeList && InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &AttributeSize),
       "attribute list failed\n");
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, Console,
                                 sizeof(Console), NULL, NULL), "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Module, MAX_PATH);
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" PseudoConsoleWin32Input child \"%S\"", Module, Path);
    if (CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                       &Startup.StartupInfo, &Process))
    {
        ok(WaitForChild(ClassicEvent, Process.hProcess), "The child did not reach the classic phase\n");
        /* Enter with NumLock on, w with its last fields left out, Shift+A, z repeated three times, a character
           with no key, then q. */
        ok(Send(InputWrite, "\x1b[13;28;13;1;32;1_\x1b[13;28;13;0;32;1_\x1b[87;17;119;1_"
                            "\x1b[16;42;0;1;16;1_\x1b[65;30;65;1;16;1_\x1b[65;30;65;0;16;1_\x1b[16;42;0;0;0;1_"
                            "\x1b[90;44;122;1;0;3_\x1b[0;0;8364;1;0;1_\x1b[81;16;113;1;0;1_"),
           "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(VtEvent, Process.hProcess), "The child did not reach the virtual terminal phase\n");
        /* Up down and up, b down and up, F5, Ctrl+Right, Enter down and up, then q. */
        ok(Send(InputWrite, "\x1b[38;72;0;1;256;1_\x1b[38;72;0;0;256;1_\x1b[66;48;98;1;0;1_\x1b[66;48;98;0;0;1_"
                            "\x1b[116;63;0;1;0;1_\x1b[39;77;0;1;264;1_\x1b[13;28;13;1;0;1_\x1b[13;28;13;0;0;1_"
                            "\x1b[81;16;113;1;0;1_"),
           "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(BurstEvent, Process.hProcess), "The child did not reach the burst phase\n");
        Burst = HeapAlloc(GetProcessHeap(), 0, BURST_KEYS * 17 + 32);
        if (Burst)
        {
            Burst[0] = '\0';
            for (Index = 0; Index < BURST_KEYS; Index++)
                StringCchCatA(Burst, BURST_KEYS * 17 + 32, "\x1b[65;30;97;1;0;1_");
            StringCchCatA(Burst, BURST_KEYS * 17 + 32, "\x1b[81;16;113;1;0;1_");
            ok(Send(InputWrite, Burst), "WriteFile failed with %lu\n", GetLastError());
            HeapFree(GetProcessHeap(), 0, Burst);
        }
        if (WaitForSingleObject(Process.hProcess, HANG_GUARD_MS) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The child did not exit\n");
            TerminateProcess(Process.hProcess, 99);
            WaitForSingleObject(Process.hProcess, 5000);
        }
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok_long(ExitCode, 45);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);

        ReadResult(Path, "classic", Line, sizeof(Line));
        ok(!strcmp(Line, " 01 01 0d 1c 0d 20 00 01 0d 1c 0d 20 01 01 57 11 77 00 01 01 10 2a 00 10"
                         " 01 01 41 1e 41 10 00 01 41 1e 41 10 00 01 10 2a 00 00 01 03 5a 2c 7a 00"
                         " 01 01 00 00 20ac 00 01 01 51 10 71 00"),
           "Classic key records were '%s'\n", Line);
        ReadResult(Path, "vt", Line, sizeof(Line));
        ok(!strcmp(Line, " 1b 5b 41 62 1b 5b 31 35 7e 1b 5b 31 3b 35 43 0d"),
           "Virtual terminal input was '%s'\n", Line);
        ReadResult(Path, "burst", Line, sizeof(Line));
        ok(!strcmp(Line, " 12c 00"), "The burst gave '%s'\n", Line);
    }
    else
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    Close(Console);
    WaitForSingleObject(Reader, HANG_GUARD_MS);
    CloseHandle(Reader);
    CloseHandle(OutputPipe);
    CloseHandle(InputWrite);
    CheckOutput();
    CloseHandle(ClassicEvent);
    CloseHandle(VtEvent);
    CloseHandle(BurstEvent);
    DeleteFileA(Path);
}
