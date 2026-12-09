/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that terminal key sequences reach a pseudo console client reading in virtual terminal
 *              and classic input modes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

static HANDLE OutputPipe;
static HANDLE ModeBeginEvent;
static HANDLE ClassicLetterEvent;
static HANDLE ReadyEvent;
static HANDLE Win32InputEvent;
static HANDLE ModeResetEvent;
static HANDLE AlternateEvent;
static HANDLE NextEvent;

#define HANG_GUARD_MS 120000
static CHAR Output[16384];
static DWORD OutputLength;

/* Collect the characters of the key-down records until Stop arrives or input stays idle. */
static DWORD
ReadKeyChars(HANDLE Input, WCHAR Stop, WCHAR *Chars, DWORD Size, WCHAR Record, WCHAR *ReturnKeys, DWORD ReturnSize)
{
    DWORD Length = 0, ReturnLength = 0;

    while (Length < Size && WaitForSingleObject(Input, HANG_GUARD_MS) == WAIT_OBJECT_0)
    {
        INPUT_RECORD Records[32];
        DWORD Count, Index;

        if (!ReadConsoleInputW(Input, Records, ARRAYSIZE(Records), &Count))
            break;
        for (Index = 0; Index < Count && Length < Size; Index++)
        {
            KEY_EVENT_RECORD *Key = &Records[Index].Event.KeyEvent;

            if (Records[Index].EventType != KEY_EVENT)
                continue;
            if (Key->uChar.UnicodeChar == Record && ReturnLength + 7 <= ReturnSize)
            {
                ReturnKeys[ReturnLength++] = Key->bKeyDown != FALSE;
                ReturnKeys[ReturnLength++] = Key->wRepeatCount;
                ReturnKeys[ReturnLength++] = Key->wVirtualKeyCode;
                ReturnKeys[ReturnLength++] = Key->wVirtualScanCode;
                ReturnKeys[ReturnLength++] = Key->uChar.UnicodeChar;
                ReturnKeys[ReturnLength++] = LOWORD(Key->dwControlKeyState);
                ReturnKeys[ReturnLength++] = HIWORD(Key->dwControlKeyState);
            }
            if (!Key->bKeyDown || !Key->uChar.UnicodeChar)
                continue;
            Chars[Length++] = Key->uChar.UnicodeChar;
            if (Key->uChar.UnicodeChar == Stop)
                return Length;
        }
        if (Stop == 0 && Length != 0)
            break;
    }
    return Length;
}

static VOID
WriteChars(HANDLE File, PCSTR Label, const WCHAR *Chars, DWORD Length)
{
    CHAR Line[512];
    DWORD Index, Written;
    size_t Used;

    StringCchPrintfA(Line, ARRAYSIZE(Line), "%s:", Label);
    for (Index = 0; Index < Length; Index++)
    {
        Used = strlen(Line);
        StringCchPrintfA(Line + Used, ARRAYSIZE(Line) - Used, " %02x", Chars[Index]);
    }
    StringCchCatA(Line, ARRAYSIZE(Line), "\n");
    WriteFile(File, Line, (DWORD)strlen(Line), &Written, NULL);
}

static VOID
RunChild(PCSTR Path)
{
    HANDLE Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, 0, NULL);
    HANDLE Out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    WCHAR Chars[64], ReturnKeys[21] = {0}, ClassicReturn[14] = {0}, ClassicLetter[14] = {0}, Win32Return[14] = {0};
    DWORD Count, Length, Mode;

    if (File == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    static const CHAR EnableMarker[] = "vt-mode-on\r\n";
    static const CHAR ModesOn[] = "\x1b[?1h\x1b[?1000h\x1b[?1006h";
    static const CHAR MouseTransitions[] = "vt-before-mouse\r\n\x1b[?9h\x1b[?1002h\x1b[?1003h\x1b[?1003l";
    if (!SetConsoleMode(Input, ENABLE_WINDOW_INPUT) || !GetConsoleMode(Out, &Mode) ||
        !SetConsoleMode(Out, Mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) ||
        !WriteFile(Out, ModesOn, sizeof(ModesOn) - 1, &Count, NULL) || Count != sizeof(ModesOn) - 1 ||
        !WriteFile(Out, EnableMarker, sizeof(EnableMarker) - 1, &Count, NULL) || Count != sizeof(EnableMarker) - 1)
        ExitProcess(2);
    Length = ReadKeyChars(Input, L'e', Chars, ARRAYSIZE(Chars), L'\r', ClassicReturn, ARRAYSIZE(ClassicReturn));
    if (Length != 2 || Chars[0] != L'\r' || Chars[1] != L'e')
        ExitProcess(2);
    WriteChars(File, "classic-return-key", ClassicReturn, ARRAYSIZE(ClassicReturn));
    if (!WriteFile(Out, "classic-letter\r\n", 16, &Count, NULL) ||
        ReadKeyChars(Input, L'e', Chars, ARRAYSIZE(Chars), L'e', ClassicLetter, ARRAYSIZE(ClassicLetter)) != 1)
        ExitProcess(2);
    WriteChars(File, "classic-letter-key", ClassicLetter, ARRAYSIZE(ClassicLetter));
    if (!SetConsoleMode(Input, ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_WINDOW_INPUT) ||
        !WriteFile(Out, MouseTransitions, sizeof(MouseTransitions) - 1, &Count, NULL) ||
        Count != sizeof(MouseTransitions) - 1 ||
        !WriteFile(Out, ModesOn, sizeof(ModesOn) - 1, &Count, NULL) || Count != sizeof(ModesOn) - 1)
        ExitProcess(3);
    WriteFile(Out, "vt-ready\r\n", 10, &Count, NULL);
    Length = ReadKeyChars(Input, L'q', Chars, ARRAYSIZE(Chars), L'\r', ReturnKeys, ARRAYSIZE(ReturnKeys));
    WriteChars(File, "keys", Chars, Length);
    WriteChars(File, "return-key", ReturnKeys, ARRAYSIZE(ReturnKeys));
    if (!WriteFile(Out, "vt-win32\r\n", 10, &Count, NULL))
        ExitProcess(7);
    Length = ReadKeyChars(Input, L'x', Chars, ARRAYSIZE(Chars), L'\r', Win32Return, ARRAYSIZE(Win32Return));
    WriteChars(File, "win32-keys", Chars, Length);
    WriteChars(File, "win32-return-key", Win32Return, ARRAYSIZE(Win32Return));
    static const CHAR ResetMarker[] = "vt-mode-off\r\n";
    static const CHAR ModesOff[] = "\x1b[?1l\x1b[?1000l\x1b[?1006l";
    if (!WriteFile(Out, ResetMarker, sizeof(ResetMarker) - 1, &Count, NULL) || Count != sizeof(ResetMarker) - 1 ||
        ReadKeyChars(Input, L'r', Chars, ARRAYSIZE(Chars), 0, NULL, 0) != 1 || Chars[0] != L'r' ||
        !WriteFile(Out, ModesOff, sizeof(ModesOff) - 1, &Count, NULL) || Count != sizeof(ModesOff) - 1)
        ExitProcess(4);
    static const CHAR AlternateOn[] = "vt-main-before\r\n\x1b[?1049hvt-alternate\r\n";
    static const CHAR AlternateOff[] = "vt-alt-before\r\n\x1b[?1049l";
    if (!WriteFile(Out, AlternateOn, sizeof(AlternateOn) - 1, &Count, NULL) || Count != sizeof(AlternateOn) - 1 ||
        ReadKeyChars(Input, L'l', Chars, ARRAYSIZE(Chars), 0, NULL, 0) != 1 || Chars[0] != L'l' ||
        !WriteFile(Out, AlternateOff, sizeof(AlternateOff) - 1, &Count, NULL) || Count != sizeof(AlternateOff) - 1)
        ExitProcess(6);
    WriteFile(Out, "vt-next\r\n", 9, &Count, NULL);
    Length = ReadKeyChars(Input, 0, Chars, ARRAYSIZE(Chars), 0, NULL, 0);
    WriteChars(File, "escape", Chars, Length);
    static const CHAR Resets[] = "vt-before-soft\r\n\x1b[!pvt-before-hard\r\n\x1b[?1049hvt-final-alt\r\n\x1b" "c";
    if (!SetConsoleMode(Input, ENABLE_WINDOW_INPUT) ||
        !WriteFile(Out, Resets, sizeof(Resets) - 1, &Count, NULL) || Count != sizeof(Resets) - 1)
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
        if (strstr(Output, "vt-mode-on"))
            SetEvent(ModeBeginEvent);
        if (strstr(Output, "classic-letter"))
            SetEvent(ClassicLetterEvent);
        if (strstr(Output, "vt-ready"))
            SetEvent(ReadyEvent);
        if (strstr(Output, "vt-win32"))
            SetEvent(Win32InputEvent);
        if (strstr(Output, "vt-mode-off"))
            SetEvent(ModeResetEvent);
        if (strstr(Output, "vt-alternate"))
            SetEvent(AlternateEvent);
        if (strstr(Output, "vt-next"))
            SetEvent(NextEvent);
    }
    return 0;
}

static VOID
ReadResult(PCSTR Path, PCSTR Label, PSTR Line, DWORD Size)
{
    CHAR Text[1024], *Start, *End;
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
WaitForChild(
    _In_ HANDLE Event,
    _In_ HANDLE Process)
{
    HANDLE Handles[2] = { Event, Process };

    return WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, HANG_GUARD_MS) == WAIT_OBJECT_0;
}

START_TEST(PseudoConsoleVtInput)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    PCREATE_PSEUDO_CONSOLE Create;
    PCLOSE_PSEUDO_CONSOLE Close;
    HANDLE InputRead, InputWrite, OutputWrite, Reader;
    WCHAR Module[MAX_PATH], CommandLine[2 * MAX_PATH + 64];
    CHAR TempDir[MAX_PATH], Path[MAX_PATH], Line[512];
    COORD Size = { 80, 25 };
    SIZE_T AttributeSize = 0;
    DWORD Written, ExitCode = 0;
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
    GetTempFileNameA(TempDir, "vti", 0, Path);
    ModeBeginEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ClassicLetterEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ReadyEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Win32InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ModeResetEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    AlternateEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    NextEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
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
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" PseudoConsoleVtInput child \"%S\"", Module, Path);
    if (CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                       &Startup.StartupInfo, &Process))
    {
        ok(WaitForChild(ModeBeginEvent, Process.hProcess), "The child did not reach the enable phase\n");
        ok(WriteFile(InputWrite, "\re", 2, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(ClassicLetterEvent, Process.hProcess), "The child did not reach the classic letter phase\n");
        ok(WriteFile(InputWrite, "e", 1, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(ReadyEvent, Process.hProcess), "The child did not enable its modes\n");
        /* Up, Up in application cursor mode, Delete, Ctrl+Right and Backspace as a terminal sends them. */
        static const CHAR Keys[] = "\x1b[A\x1bOA\x1b[3~\x1b[1;5C\x7f\rq";
        ok(WriteFile(InputWrite, Keys, sizeof(Keys) - 1, &Written, NULL),
           "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(Win32InputEvent, Process.hProcess), "The child did not reach the win32 input phase\n");
        /* Enter down and up with NumLock on, then 'w' down with the trailing parameters left to their defaults, then a plain x. */
        static const CHAR Win32Keys[] = "\x1b[13;28;13;1;32;1_\x1b[13;28;13;0;32;1_\x1b[87;17;119;1_x";
        ok(WriteFile(InputWrite, Win32Keys, sizeof(Win32Keys) - 1, &Written, NULL),
           "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(ModeResetEvent, Process.hProcess), "The child did not reach the reset phase\n");
        ok(WriteFile(InputWrite, "r", 1, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(AlternateEvent, Process.hProcess), "The child did not reach the alternate phase\n");
        ok(WriteFile(InputWrite, "l", 1, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
        ok(WaitForChild(NextEvent, Process.hProcess), "The child did not return to the main buffer\n");
        ok(WriteFile(InputWrite, "\x1b", 1, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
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

        ReadResult(Path, "keys", Line, sizeof(Line));
        ok(!strcmp(Line, " 1b 5b 41 1b 4f 41 1b 5b 33 7e 1b 5b 31 3b 35 43 7f 0d 71"),
           "The key sequences reached the client as '%s'\n", Line);
        ReadResult(Path, "classic-return-key", Line, sizeof(Line));
        /* Windows 11 26100 queues the classic carriage return as a VK_RETURN key-down/key-up pair (LiberNT PR 1865). */
        ok(!strcmp(Line, " 01 01 0d 1c 0d 00 00 00 01 0d 1c 0d 00 00"),
           "Classic carriage return input records were '%s'\n", Line);
        ReadResult(Path, "classic-letter-key", Line, sizeof(Line));
        trace("Classic letter input records were '%s'\n", Line);
        ReadResult(Path, "return-key", Line, sizeof(Line));
        ok(!strcmp(Line, " 01 01 00 00 0d 00 00 00 01 0d 1c 0d 00 00 00 00 00 00 00 00 00"),
           "VT carriage return input records were '%s'\n", Line);
        ReadResult(Path, "win32-keys", Line, sizeof(Line));
        ok(!strcmp(Line, " 0d 77 78"), "The win32-input-mode keys reached the client as '%s'\n", Line);
        ReadResult(Path, "win32-return-key", Line, sizeof(Line));
        ok(!strcmp(Line, " 01 01 0d 1c 0d 20 00 00 01 0d 1c 0d 20 00"),
           "win32-input-mode carriage return input records were '%s'\n", Line);
        ReadResult(Path, "escape", Line, sizeof(Line));
        ok(!strcmp(Line, " 1b"), "Escape reached the client as '%s'\n", Line);
    }
    else
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);

    Close(Console);
    CloseHandle(InputWrite);
    if (WaitForSingleObject(Reader, HANG_GUARD_MS) == WAIT_OBJECT_0)
    {
        static const struct
        {
            PCSTR Enable;
            PCSTR Disable;
        } Controls[] =
        {
            { "\x1b[?1h", "\x1b[?1l" },
            { "\x1b[?1000h", "\x1b[?1000l" },
            { "\x1b[?1006h", "\x1b[?1006l" },
        };
        PCSTR Begin = strstr(Output, "vt-mode-on");
        PCSTR Win32Mode = strstr(Output, "\x1b[?9001h");
        PCSTR Ready = strstr(Output, "vt-ready");
        PCSTR Reset = strstr(Output, "vt-mode-off");
        PCSTR Next = strstr(Output, "vt-next");
        BOOL Ordered = Begin && Ready && Reset && Next && Begin < Ready && Ready < Reset && Reset < Next;

        ok(Ordered, "The output markers did not arrive in order\n");
        ok(Win32Mode && Begin && Win32Mode < Begin, "The pseudo console did not request win32-input-mode at startup\n");
        if (Ordered)
        {
            static const PCSTR MouseTransitions[] = { "\x1b[?9h", "\x1b[?1002h", "\x1b[?1003h", "\x1b[?1003l" };
            /* Mode changes pass through ahead of text still waiting to be painted, so only their own order counts */
            PCSTR Previous = Begin;
            for (DWORD Index = 0; Index < ARRAYSIZE(MouseTransitions); Index++)
            {
                PCSTR Mode = Previous ? strstr(Previous, MouseTransitions[Index]) : NULL;
                ok(Mode && Mode < Ready, "Mouse mode %s was missing or out of order\n", MouseTransitions[Index] + 3);
                Previous = Mode;
            }
            for (DWORD Index = 0; Index < ARRAYSIZE(Controls); Index++)
            {
                PCSTR FirstEnable = strstr(Output, Controls[Index].Enable);
                PCSTR Enable = strstr(Begin, Controls[Index].Enable);
                PCSTR Disable = strstr(Reset, Controls[Index].Disable);

                ok(!FirstEnable || FirstEnable >= Begin, "Private mode %s was sent in classic input mode\n",
                   Controls[Index].Enable + 3);
                ok(Enable && Enable < Ready, "Private mode %s was not enabled before input\n", Controls[Index].Enable + 3);
                ok(Disable && Disable < Next, "Private mode %s was not reset after input\n", Controls[Index].Disable + 3);
            }

            PCSTR Alternate = strstr(Reset, "vt-alternate");
            PCSTR EnterAlternate = strstr(Reset, "\x1b[?1049h");
            PCSTR LeaveAlternate = Alternate ? strstr(Alternate, "\x1b[?1049l") : NULL;
            PCSTR MainText = strstr(Reset, "vt-main-before");
            PCSTR AlternateText = Alternate ? strstr(Alternate, "vt-alt-before") : NULL;
            ok(MainText && EnterAlternate && MainText < EnterAlternate,
               "Main buffer text was lost or delayed past the alternate screen switch\n");
            ok(AlternateText && LeaveAlternate && AlternateText < LeaveAlternate,
               "Alternate buffer text was lost or delayed past the main screen switch\n");
            ok(EnterAlternate && Alternate && EnterAlternate < Alternate && Alternate < Next,
               "The alternate screen was not established before the marker\n");
            ok(LeaveAlternate && LeaveAlternate < Next, "The main screen was not restored before the next input\n");

            PCSTR SoftReset = strstr(Next, "\x1b[!p");
            PCSTR HardReset = strstr(Next, "\x1b" "c");
            PCSTR BeforeSoft = strstr(Next, "vt-before-soft");
            PCSTR BeforeHard = strstr(Next, "vt-before-hard");
            PCSTR FinalAlt = strstr(Next, "vt-final-alt");
            PCSTR Replay = HardReset ? strstr(HardReset, "vt-before-hard") : NULL;

            ok(SoftReset != NULL, "The soft reset did not reach the terminal\n");
            ok(HardReset && SoftReset && SoftReset < HardReset, "The hard reset did not follow the soft reset\n");
            ok(BeforeSoft && HardReset && BeforeSoft < HardReset, "Text preceding the soft reset was lost\n");
            ok(BeforeHard && SoftReset && HardReset && SoftReset < BeforeHard && BeforeHard < HardReset,
               "Text between soft and hard reset was lost or delayed\n");
            ok(FinalAlt && HardReset && FinalAlt < HardReset, "Alternate text preceding the hard reset was lost\n");
            ok(!Replay, "The hard reset replayed discarded main buffer text\n");
        }
    }
    else
    {
        ok(FALSE, "The terminal output reader did not finish\n");
        CancelSynchronousIo(Reader);
        if (WaitForSingleObject(Reader, HANG_GUARD_MS) != WAIT_OBJECT_0)
        {
            DeleteFileA(Path);
            ExitProcess(1);
        }
    }
    CloseHandle(Reader);
    CloseHandle(OutputPipe);
    CloseHandle(ModeBeginEvent);
    CloseHandle(ClassicLetterEvent);
    CloseHandle(ReadyEvent);
    CloseHandle(Win32InputEvent);
    CloseHandle(ModeResetEvent);
    CloseHandle(AlternateEvent);
    CloseHandle(NextEvent);
    DeleteFileA(Path);
}
