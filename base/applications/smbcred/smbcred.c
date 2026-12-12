/*
 * PROJECT:     LiberNT SMB client prompt helper
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Asks the user for the account of an SMB server and hands the answer to the
 *              smbc engine over a pipe (the engine runs as SYSTEM without a desktop)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine starts this program in the caller's session (creds.c: WTSQueryUserToken and
 * CreateProcessAsUser, winsta0\default) as:
 *     smbcred --pipe \\.\pipe\smbc-cred-<pid>-<n> --server <server> [--test <answer file>]
 * and reads one SMBC_CRED_ANSWER (creds.h) from the pipe. The dialog is what the tree's credui
 * offers: CredUIPromptForCredentialsW with the save box (CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX), which is
 * the "remember me" of this round (CredUIPromptForWindowsCredentialsW is a stub on this tree).
 *
 * A GUI-subsystem program: a console subsystem one showed a console window beside the dialog (the
 * owner's black cmd window). Diagnostics go to OutputDebugString; the engine's log keeps the
 * service's side (the pipe opening marks this program's startup, the answer its end).
 *
 * The test mode answers from a file instead of the dialog, so a proof boot needs no click: three
 * lines in UTF-8, the user name, the password, and one of remember | session | guest | cancel.
 * Without --pipe the program only reports what it would answer (a self-test of the file): to the
 * console of the process that started it when there is one, and to OutputDebugString.
 *
 * The command line is split here (SplitCommandLine) with the rules of CommandLineToArgvW: that
 * one lives in shell32, whose load is the larger part of this program's startup. The splitter is
 * plain C and is compiled on the host by hosttests/args_test.c (SMBCRED_HOST_TEST).
 */
#ifdef SMBCRED_HOST_TEST
#include <wchar.h>
typedef wchar_t WCHAR;
typedef WCHAR *LPWSTR;
typedef const WCHAR *LPCWSTR;
#else
#include <windows.h>
#include <wincred.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "creds.h"
#endif

#define SMBCRED_MAX_ARGS 16
#define SMBCRED_MAX_COMMAND 2048

/* CommandLineToArgvW's split of a command line, into Copy: a program name in quotes ends at the
 * next quote, one without at the first blank, backslashes plain in both; every other argument is
 * blank-delimited, a double quote toggles and is dropped, two quotes inside a quoted argument
 * are a literal quote, and before a quote 2n backslashes are n backslashes while 2n+1 are n
 * backslashes and a literal quote. The count, or 0 when the line has none. */
static int
SplitCommandLine(LPCWSTR Src, LPWSTR Copy, LPWSTR *Args, int Max)
{
    LPWSTR Dst = Copy;
    int Count = 0, Backslashes, InQuotes;

    while (*Src != 0)
    {
        while (*Src == L' ' || *Src == L'\t')
            Src++;
        if (*Src == 0 || Count >= Max)
            break;
        Args[Count++] = Dst;
        if (Count == 1)
        {
            if (*Src == L'"')
            {
                for (Src++; *Src != 0 && *Src != L'"'; Src++)
                    *Dst++ = *Src;
                if (*Src != 0)
                    Src++;
            }
            else
                while (*Src != 0 && *Src != L' ' && *Src != L'\t')
                    *Dst++ = *Src++;
            *Dst++ = 0;
            continue;
        }
        Backslashes = InQuotes = 0;
        for (;;)
        {
            if (*Src == 0)
                break;
            if (*Src == L'\\')
            {
                Backslashes++;
                Src++;
                continue;
            }
            if (*Src == L'"')
            {
                while (Backslashes > 1)
                {
                    *Dst++ = L'\\';
                    Backslashes -= 2;
                }
                Src++;
                if (Backslashes)
                {
                    *Dst++ = L'"';
                    Backslashes = 0;
                    continue;
                }
                if (InQuotes && *Src == L'"')
                {
                    *Dst++ = L'"';
                    Src++;
                    continue;
                }
                InQuotes = !InQuotes;
                continue;
            }
            if (!InQuotes && (*Src == L' ' || *Src == L'\t'))
                break;
            while (Backslashes > 0)
            {
                *Dst++ = L'\\';
                Backslashes--;
            }
            *Dst++ = *Src++;
        }
        while (Backslashes > 0)
        {
            *Dst++ = L'\\';
            Backslashes--;
        }
        *Dst++ = 0;
    }
    return Count;
}

#ifndef SMBCRED_HOST_TEST
/* one line to the debugger, with the tick: the engine's log lines are ticked the same way */
static void
Trace(const char *Format, ...)
{
    char Text[512];
    va_list Args;
    int Length;

    Length = _snprintf(Text, sizeof(Text) - 1, "smbcred: %lu ", (ULONG)GetTickCount());
    va_start(Args, Format);
    _vsnprintf(Text + Length, sizeof(Text) - 1 - Length, Format, Args);
    va_end(Args);
    Text[sizeof(Text) - 1] = 0;
    OutputDebugStringA(Text);
}

/* a line for the user who ran the self-test from a console: attached to the console of the
 * process that started this one when it has one (a GUI program owns no console of its own) */
static void
Report(const char *Text)
{
    HANDLE Console;

    OutputDebugStringA(Text);
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Console != INVALID_HANDLE_VALUE)
    {
        DWORD Written;

        WriteFile(Console, Text, (DWORD)strlen(Text), &Written, NULL);
        CloseHandle(Console);
    }
    FreeConsole();
}

static int
WriteAnswer(HANDLE Pipe, const SMBC_CRED_ANSWER *Answer)
{
    unsigned char Message[SMBC_CRED_ANSWER_SIZE + SMBC_CRED_MAX_USER + SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_PASSWORD];
    DWORD Written;
    size_t Size;
    int Rc = 0;

    Size = SmbcCredAnswerEncode(Answer, Message, sizeof(Message));
    if (Size == 0)
    {
        Trace("the answer does not fit\n");
        return 1;
    }
    if (!WriteFile(Pipe, Message, (DWORD)Size, &Written, NULL) || Written != Size)
    {
        Trace("cannot write the answer, error %lu\n", GetLastError());
        Rc = 1;
    }
    RtlZeroMemory(Message, sizeof(Message));
    return Rc;
}

/* the engine's end of the pipe, opened as soon as the program runs: the engine logs the moment
 * as the end of this program's startup */
static HANDLE
OpenPipe(PCWSTR PipeName)
{
    HANDLE Pipe = INVALID_HANDLE_VALUE;
    int Try;

    for (Try = 0; Try < 20; Try++)
    {
        Pipe = CreateFileW(PipeName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (Pipe != INVALID_HANDLE_VALUE)
            break;
        if (GetLastError() != ERROR_PIPE_BUSY)
            break;
        Sleep(50);
    }
    if (Pipe == INVALID_HANDLE_VALUE)
        Trace("cannot open %S, error %lu\n", PipeName, GetLastError());
    return Pipe;
}

/* a line of the answer file: the end of line dropped, at most Size - 1 characters */
static BOOL
ReadLine(FILE *File, char *Text, size_t Size)
{
    size_t Length;

    if (fgets(Text, (int)Size, File) == NULL)
        return FALSE;
    Length = strlen(Text);
    while (Length > 0 && (Text[Length - 1] == '\r' || Text[Length - 1] == '\n'))
        Text[--Length] = 0;
    return TRUE;
}

/* the test mode: the answer from the file; a missing file is a cancelled prompt */
static VOID
AnswerFromFile(PCWSTR Path, SMBC_CRED_ANSWER *Answer)
{
    FILE *File;
    char Choice[32];

    RtlZeroMemory(Answer, sizeof(*Answer));
    Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
    File = _wfopen(Path, L"rb");
    if (File == NULL)
    {
        Trace("no answer file %S: cancelled\n", Path);
        return;
    }
    if (!ReadLine(File, Answer->User, sizeof(Answer->User)) ||
        !ReadLine(File, (char *)Answer->Password, sizeof(Answer->Password)))
    {
        fclose(File);
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Answer->PasswordLength = (unsigned long)strlen((const char *)Answer->Password);
    Choice[0] = 0;
    ReadLine(File, Choice, sizeof(Choice));
    fclose(File);
    if (strcmp(Choice, "guest") == 0)
    {
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_GUEST;
        return;
    }
    if (strcmp(Choice, "cancel") == 0)
    {
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Answer->Result = SMBC_CRED_ANSWER_ANSWERED;
    Answer->Remember = strcmp(Choice, "remember") == 0;
}

/* the dialog of the tree's credui: the user name, the password, the "remember me" box */
static VOID
AnswerFromDialog(PCWSTR Server, SMBC_CRED_ANSWER *Answer)
{
    CREDUI_INFOW Info;
    WCHAR User[CREDUI_MAX_USERNAME_LENGTH + 1], Password[CREDUI_MAX_PASSWORD_LENGTH + 1], Target[CREDUI_MAX_DOMAIN_TARGET_LENGTH + 1];
    BOOL Save = FALSE;
    DWORD Rc;
    int Length;

    RtlZeroMemory(Answer, sizeof(*Answer));
    Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.pszCaptionText = L"LiberNT SMB client";
    _snwprintf(Target, ARRAYSIZE(Target) - 1, L"\\\\%s", Server);
    Target[ARRAYSIZE(Target) - 1] = 0;
    Info.pszMessageText = Target;
    User[0] = 0;
    Password[0] = 0;
    Trace("asking for \\\\%S\n", Server);
    Rc = CredUIPromptForCredentialsW(&Info, Target, NULL, 0, User, ARRAYSIZE(User) - 1, Password,
                                     ARRAYSIZE(Password) - 1, &Save,
                                     CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX | CREDUI_FLAGS_DO_NOT_PERSIST);
    RtlZeroMemory(&Info, sizeof(Info));
    Trace("the credentials dialog ended with %lu\n", Rc);
    if (Rc != ERROR_SUCCESS)
        return;
    Length = WideCharToMultiByte(CP_UTF8, 0, User, -1, Answer->User, sizeof(Answer->User) - 1, NULL, NULL);
    if (Length <= 0 || Answer->User[0] == 0)
    {
        RtlZeroMemory(Password, sizeof(Password));
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Length = WideCharToMultiByte(CP_UTF8, 0, Password, -1, (char *)Answer->Password, sizeof(Answer->Password) - 1, NULL, NULL);
    RtlZeroMemory(Password, sizeof(Password));
    Answer->PasswordLength = Length > 0 ? (unsigned long)Length - 1 : 0;
    Answer->Remember = Save;
    Answer->Result = SMBC_CRED_ANSWER_ANSWERED;
}

/* what the program would answer from a file, as a line */
static void
ReportAnswer(const SMBC_CRED_ANSWER *Answer)
{
    char Text[SMBC_CRED_MAX_USER + SMBC_CRED_MAX_DOMAIN + 64];

    switch (Answer->Result)
    {
    case SMBC_CRED_ANSWER_ANSWERED:
        _snprintf(Text, sizeof(Text) - 1, "smbcred: would answer %s as %s%s%s\n", Answer->Remember ? "remember" : "session",
                  Answer->User, Answer->Domain[0] ? "@" : "", Answer->Domain);
        break;
    case SMBC_CRED_ANSWER_GUEST:
        _snprintf(Text, sizeof(Text) - 1, "smbcred: would answer guest\n");
        break;
    default:
        _snprintf(Text, sizeof(Text) - 1, "smbcred: would answer cancelled\n");
        break;
    }
    Text[sizeof(Text) - 1] = 0;
    Report(Text);
}

int WINAPI
WinMain(HINSTANCE Instance, HINSTANCE Previous, LPSTR CommandLine, int Show)
{
    SMBC_CRED_ANSWER Answer;
    WCHAR Copy[SMBCRED_MAX_COMMAND], *Args[SMBCRED_MAX_ARGS];
    PCWSTR PipeName = NULL, Server = NULL, AnswerFile = NULL;
    WCHAR ServerBuffer[SMBC_CRED_MAX_SERVER + 1];
    int Count, i, Rc;
    HANDLE Pipe = INVALID_HANDLE_VALUE;

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(CommandLine);
    UNREFERENCED_PARAMETER(Show);
    Trace("started\n");
    Count = SplitCommandLine(GetCommandLineW(), Copy, Args, ARRAYSIZE(Args));
    for (i = 1; i + 1 < Count; i++)
    {
        if (wcscmp(Args[i], L"--pipe") == 0)
            PipeName = Args[++i];
        else if (wcscmp(Args[i], L"--server") == 0)
            Server = Args[++i];
        else if (wcscmp(Args[i], L"--test") == 0)
            AnswerFile = Args[++i];
    }
    if (Server == NULL)
    {
        Server = ServerBuffer;
        ServerBuffer[0] = 0;
    }
    RtlZeroMemory(&Answer, sizeof(Answer));
    if (PipeName == NULL)
    {
        if (AnswerFile == NULL)
        {
            Report("smbcred: usage: --pipe \\\\.\\pipe\\<name> --server <server> [--test <answer file>]\n"
                   "           --test <answer file>  (reports the answer the file gives)\n");
            return 2;
        }
        AnswerFromFile(AnswerFile, &Answer);
        ReportAnswer(&Answer);
        RtlZeroMemory(&Answer, sizeof(Answer));
        return 0;
    }
    Pipe = OpenPipe(PipeName);
    if (Pipe == INVALID_HANDLE_VALUE)
        return 1;
    Trace("the pipe is open\n");
    if (AnswerFile != NULL)
        AnswerFromFile(AnswerFile, &Answer);
    else
        AnswerFromDialog(Server, &Answer);
    Rc = WriteAnswer(Pipe, &Answer);
    CloseHandle(Pipe);
    RtlZeroMemory(&Answer, sizeof(Answer));
    return Rc;
}
#endif /* !SMBCRED_HOST_TEST */
