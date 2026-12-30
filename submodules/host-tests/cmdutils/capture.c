/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise child capture without relying on process timing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define TRUE 1
#define FALSE 0
#define MAXDWORD UINT32_MAX
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define WAIT_FAILED MAXDWORD
#define ERROR_BROKEN_PIPE 109
#define INVALID_HANDLE_VALUE (-1)
#define CREATE_NO_WINDOW 0
#define HANDLE_FLAG_INHERIT 1
#define INVALID_SET_FILE_POINTER MAXDWORD
#define FILE_BEGIN 0
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))

typedef int BOOL, HANDLE;
typedef void VOID;
typedef char CHAR, *PSTR;
typedef uint32_t DWORD, *PDWORD, ULONG;
typedef const char *PCSTR;
typedef const wchar_t *PCWSTR;
typedef struct { PCWSTR Arguments; DWORD Result; PCSTR Errors; } CLOSED_OUTPUT_TEST;
typedef struct { DWORD Size; void *Descriptor; BOOL Inherit; } SECURITY_ATTRIBUTES;
typedef struct { HANDLE hProcess, hThread; } PROCESS_INFORMATION;

enum { InputFile = 1, Feed, PipeRead, PipeWrite, ErrorFile, Child, Thread };
enum { Exited, NoErrorFile, StopFailed, StopPending, Stopped, WaitFailed, Full, Empty, WriterOpen, PeekFailed, ShortWrite, WriteFailed,
       Diagnostic, SeekFailed, ReadFailed };
static int Case, Starts, Waits, Stops, Feeds, Writes;
static BOOL ClosedOutput;
static int Failures, Seeks, Reads, Comparisons;
static unsigned Open;
static char Output[16], Errors[16];
static DWORD OutputLength;

static HANDLE
Acquire(HANDLE Handle)
{
    CHECK(!(Open & (1u << Handle)));
    Open |= 1u << Handle;
    return Handle;
}

static void
CloseHandle(HANDLE Handle)
{
    CHECK(Handle > 0 && Handle <= Thread && (Open & (1u << Handle)));
    Open &= ~(1u << Handle);
}

static HANDLE
CreateStream(PCSTR Text)
{
    if (!Text && Case == NoErrorFile)
        return INVALID_HANDLE_VALUE;
    return Acquire(Text || (ClosedOutput && !Open) ? InputFile : ErrorFile);
}

static BOOL
CreatePipe(HANDLE *Read, HANDLE *Write, SECURITY_ATTRIBUTES *Security, DWORD Size)
{
    CHECK(Security->Inherit);
    if (!Open)
    {
        ++Feeds;
        *Read = Acquire(InputFile);
        *Write = Acquire(Feed);
        return TRUE;
    }
    CHECK(Size == (ClosedOutput ? 0 : sizeof(Output)));
    *Read = Acquire(PipeRead);
    *Write = Acquire(PipeWrite);
    return TRUE;
}

static BOOL
StartTool(PCWSTR Tool, PCWSTR Arguments, HANDLE In, HANDLE Out, HANDLE Error, DWORD Flags, PROCESS_INFORMATION *Process)
{
    CHECK(!(Open & (1u << Feed)));
    CHECK(!!(Open & (1u << PipeRead)) == !ClosedOutput);
    ++Starts;
    CHECK(Case != NoErrorFile && In == InputFile && Out == PipeWrite && Error == ErrorFile);
    Process->hProcess = Acquire(Child);
    Process->hThread = Acquire(Thread);
    return TRUE;
}

static DWORD
WaitForSingleObject(HANDLE Handle, DWORD Bound)
{
    ++Waits;
    CHECK(Handle == Child && Bound != MAXDWORD && Waits <= 2);
    if (Waits == 2)
    {
        CHECK(Stops == 1 && Case != StopFailed);
        return Case == StopPending ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    }
    if (Case == WaitFailed)
        return WAIT_FAILED;
    return Case == StopFailed || Case == StopPending || Case == Stopped ? WAIT_TIMEOUT : WAIT_OBJECT_0;
}

static BOOL
TerminateProcess(HANDLE Handle, DWORD Code)
{
    ++Stops;
    CHECK(Handle == Child && Stops == 1);
    return Case != StopFailed;
}

static BOOL
PeekNamedPipe(HANDLE Handle, char *Buffer, DWORD Size, PDWORD Read, PDWORD Available, PDWORD Left)
{
    CHECK(Waits == 1 && Stops == 0 && Handle == PipeRead && Size < sizeof(Output));
    if (Case == Empty || Case == PeekFailed)
        return FALSE;
    *Read = Case == Full ? Size : (Case == WriterOpen ? 0 : 2);
    *Available = *Read;
    memset(Buffer, 'x', *Read);
    return TRUE;
}

#define ok(test, ...) do { if (!(test)) ++Failures; } while (0)
#define GetLastError() (Case == Empty ? ERROR_BROKEN_PIPE : 5)
#define SetHandleInformation(h, mask, flags) TRUE

static BOOL
WriteFile(HANDLE Handle, PCSTR Text, DWORD Size, PDWORD Written, void *Overlapped)
{
    CHECK(Handle == Feed && !Starts && Size <= 6 && Size == strlen(Text));
    ++Writes;
    *Written = Case == ShortWrite ? Size - 1 : Size;
    return Case != WriteFailed;
}

#define GetExitCodeProcess(h, result) (*(result) = 7, TRUE)

static DWORD
SetFilePointer(HANDLE File, int Distance, void *High, DWORD Origin)
{
    CHECK(File == ErrorFile && (Open & (1u << File)));
    CHECK(!Distance && !High && Origin == FILE_BEGIN);
    ++Seeks;
    return Case == SeekFailed ? INVALID_SET_FILE_POINTER : 0;
}

static BOOL
ReadFile(HANDLE File, PSTR Text, DWORD Size, PDWORD Length, void *Overlapped)
{
    CHECK(File == ErrorFile && Text == Errors && Size == sizeof(Errors) - 1 && !Overlapped);
    ++Reads;
    *Length = Case == Diagnostic ? 1 : 0;
    Text[0] = 'x';
    return Case != ReadFailed;
}

static int
CompareErrors(PCSTR Actual, PCSTR Expected)
{
    CHECK(Actual == Errors);
    ++Comparisons;
    return strcmp(Actual, Expected);
}

#define IsEnglish() TRUE
#define strcmp CompareErrors
#include "runner.h"
#undef strcmp

static void
TestClosedOutput(int Outcome, PCSTR Expected, BOOL Pass, BOOL Compare)
{
    CLOSED_OUTPUT_TEST Test = { L"", 7, Expected };

    Case = Outcome;
    Starts = Waits = Stops = Failures = Seeks = Reads = Comparisons = 0;
    memset(Errors, '!', sizeof(Errors));
    CheckClosedOutput(L"find", &Test, 1);
    CHECK(!Open && Starts == 1 && Waits == 1);
    CHECK((Failures == 0) == Pass);
    CHECK(Comparisons == Compare);
    if (Outcome != StopFailed)
    {
        CHECK(Seeks == 1 && Reads == (Outcome != SeekFailed));
        CHECK(!strcmp(Errors, Outcome == Diagnostic ? "x" : ""));
    }
}

int
main(void)
{
    DWORD Result;
    BOOL Success;

    for (Case = StopFailed; Case <= PeekFailed; ++Case)
    {
        Starts = Waits = Stops = 0;
        Success = RunToolBounded(L"reg", L"", "", FALSE, &Result);
        CHECK(!Open && Starts == 1);
        CHECK(Success == (Case == Empty));
        CHECK(Stops == (Case <= WaitFailed));
        CHECK(Waits == (Case == StopPending || Case == Stopped || Case == WaitFailed ? 2 : 1));
        CHECK(Result == (Success ? 7 : MAXDWORD));
    }

    Case = NoErrorFile;
    Starts = Waits = Stops = 0;
    CHECK(!RunToolBounded(L"reg", L"", "", FALSE, &Result));
    CHECK(!Open && !Starts && !Waits && !Stops && Result == MAXDWORD);

    Case = Exited;
    CHECK(RunToolBounded(L"reg", L"", "", FALSE, &Result));
    CHECK(!Open && Starts == 1 && Waits == 1 && !Stops && Result == 7);
    CHECK(OutputLength == 2 && !strcmp(Output, "xx"));

    Starts = Waits = 0;
    CHECK(!RunToolBounded(L"reg", L"", "1234567", TRUE, &Result));
    CHECK(!Open && !Feeds && !Writes && !Starts && !Waits && Result == MAXDWORD);

    for (Case = ShortWrite; Case <= WriteFailed; ++Case)
    {
        Feeds = Writes = 0;
        CHECK(!RunToolBounded(L"reg", L"", "y\r\n", TRUE, &Result));
        CHECK(!Open && Feeds == 1 && Writes == 1 && !Starts && !Waits && Result == MAXDWORD);
    }

    Case = Exited;
    Feeds = Writes = 0;
    CHECK(RunToolBounded(L"reg", L"", "x\r\ny\r\n", TRUE, &Result));
    CHECK(!Open && Feeds == 1 && Writes == 1 && Starts == 1 && Waits == 1 && Result == 7);

    Starts = Waits = Feeds = Writes = 0;
    CHECK(RunToolBounded(L"reg", L"", "", TRUE, &Result));
    CHECK(!Open && Feeds == 1 && !Writes && Starts == 1 && Waits == 1 && Result == 7);

    ClosedOutput = TRUE;
    TestClosedOutput(Exited, "", TRUE, TRUE);
    TestClosedOutput(Diagnostic, "x", TRUE, TRUE);
    TestClosedOutput(Diagnostic, "", FALSE, TRUE);
    TestClosedOutput(SeekFailed, "", FALSE, FALSE);
    TestClosedOutput(ReadFailed, "", FALSE, FALSE);
    TestClosedOutput(StopFailed, "", FALSE, FALSE);
    return 0;
}
