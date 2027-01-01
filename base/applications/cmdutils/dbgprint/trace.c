/*
 * PROJECT:     LiberNT Debug Output
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Relay launcher markers and command output to the system debugger
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <dpfilter.h>
#include <ndk/rtlfuncs.h>
#include <stdio.h>
#include <stdlib.h>
#include <io.h>

typedef struct _TRACE_STREAM
{
    HANDLE Output;
    /* Leave room for the terminator within the DbgPrintEx message limit. */
    CHAR Message[512];
    DWORD Used;
} TRACE_STREAM;

static VOID
FlushMessage(TRACE_STREAM *Stream)
{
    if (!Stream->Used)
        return;

    Stream->Message[Stream->Used] = '\0';
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "%s", Stream->Message);
    Stream->Used = 0;
}

static VOID
Relay(TRACE_STREAM *Stream, PCSTR Text, DWORD Length)
{
    DWORD Index, Written;

    for (Index = 0; Index < Length; ++Index)
    {
        CHAR Ch = Text[Index];

        /* The serial logger adds CR to LF. Keep the original bytes on stdout. */
        if (Ch == '\n' && Stream->Used && Stream->Message[Stream->Used - 1] == '\r')
            --Stream->Used;
        if (Stream->Used == sizeof(Stream->Message) - 1)
            FlushMessage(Stream);
        Stream->Message[Stream->Used++] = Ch ? Ch : ' ';
        if (Ch == '\n')
            FlushMessage(Stream);
    }

    /* A launcher with no stdout still needs the trace and the child's exit code. */
    while (Length && Stream->Output)
    {
        if (!WriteFile(Stream->Output, Text, Length, &Written, NULL) || !Written)
        {
            Stream->Output = NULL;
            break;
        }
        Text += Written;
        Length -= Written;
    }
}

static int
RunCommand(TRACE_STREAM *Stream, PCWSTR Command)
{
    FILE *Pipe;
    CHAR Block[4096];
    HANDLE Reader;
    DWORD Read;
    BOOL Success;
    int Result;

    /* Launchers pass shell expressions, including 2>&1. Let the CRT invoke CMD. */
    Pipe = _wpopen(Command, L"rb");
    if (!Pipe)
        return -1;

    Reader = (HANDLE)_get_osfhandle(_fileno(Pipe));
    for (;;)
    {
        if (!ReadFile(Reader, Block, sizeof(Block), &Read, NULL))
        {
            Success = GetLastError() == ERROR_BROKEN_PIPE;
            break;
        }
        if (!Read)
        {
            Success = TRUE;
            break;
        }
        Relay(Stream, Block, Read);
    }
    FlushMessage(Stream);
    Result = _pclose(Pipe);
    return Success ? Result : -1;
}

static int
WriteMarker(TRACE_STREAM *Stream, int Count, PWSTR *Words)
{
    UINT Page = GetConsoleOutputCP();
    int Index;

    if (!Page)
        Page = CP_ACP;
    for (Index = 1; Index < Count; ++Index)
    {
        int Size = WideCharToMultiByte(Page, 0, Words[Index], -1, NULL, 0, NULL, NULL);
        PSTR Part;

        if (!Size)
            return -1;
        Part = malloc(Size);
        if (!Part)
            return -1;
        if (!WideCharToMultiByte(Page, 0, Words[Index], -1, Part, Size, NULL, NULL))
        {
            free(Part);
            return -1;
        }
        if (Index != 1)
            Relay(Stream, " ", 1);
        Relay(Stream, Part, Size - 1);
        free(Part);
    }
    Relay(Stream, "\r\n\r\n", 4);
    return 0;
}

int
wmain(int Count, PWSTR *Arguments)
{
    TRACE_STREAM Stream = { GetStdHandle(STD_OUTPUT_HANDLE) };

    if (Count < 2)
        return -1;
    if (Count == 3 && !wcscmp(Arguments[1], L"--process"))
        return RunCommand(&Stream, Arguments[2]);
    return WriteMarker(&Stream, Count, Arguments);
}
