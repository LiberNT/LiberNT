/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise child capture without relying on process timing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "modules/rostests/apitests/cmdutils/run.c"
#include <hostapitest.h>
#include <hostkernel32.h>

/* Files are the streams the runner creates: its input, unless that is a pipe, and the tool's error output */
enum { InputFile = 1, Feed, PipeRead, PipeWrite, ErrorFile, Child, Thread };
enum { Exited, NoErrorFile, StopFailed, StopPending, Stopped, WaitFailed, Full, Empty, WriterOpen, PeekFailed, ShortWrite, WriteFailed,
       Diagnostic, SeekFailed, ReadFailed };
static int Case, Starts, Waits, Stops, Feeds, Writes, Seeks, Reads;
static BOOL ClosedOutput;
static unsigned Open;

static HANDLE
Acquire(ULONG_PTR Handle)
{
    HOST_CHECK(!(Open & (1u << Handle)));
    Open |= 1u << Handle;
    return (HANDLE)Handle;
}

BOOL WINAPI
CloseHandle(HANDLE Handle)
{
    ULONG_PTR Bit = (ULONG_PTR)Handle;

    HOST_CHECK(Bit && Bit <= Thread && (Open & (1u << Bit)));
    Open &= ~(1u << Bit);
    return TRUE;
}

DWORD WINAPI GetTempPathW(DWORD Size, LPWSTR Path) { lstrcpyW(Path, L"T:\\"); return 3; }
UINT WINAPI GetTempFileNameW(LPCWSTR Path, LPCWSTR Prefix, UINT Unique, LPWSTR Name) { lstrcpyW(Name, L"T:\\cmd1.tmp"); return 1; }
UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Size) { lstrcpyW(Path, L"S:"); return 2; }
LANGID WINAPI GetUserDefaultUILanguage(void) { return MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT); }
DWORD WINAPI GetLastError(void) { return Case == Empty ? ERROR_BROKEN_PIPE : ERROR_ACCESS_DENIED; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Sharing, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    HOST_CHECK(!lstrcmpW(Path, L"T:\\cmd1.tmp") && Security->bInheritHandle && (Flags & FILE_FLAG_DELETE_ON_CLOSE));
    if (Open && Case == NoErrorFile)
        return INVALID_HANDLE_VALUE;
    return Acquire(Open ? ErrorFile : InputFile);
}

BOOL WINAPI
CreatePipe(PHANDLE Read, PHANDLE Write, LPSECURITY_ATTRIBUTES Security, DWORD Size)
{
    HOST_CHECK(Security->bInheritHandle);
    if (!Open)
    {
        ++Feeds;
        *Read = Acquire(InputFile);
        *Write = Acquire(Feed);
        return TRUE;
    }
    HOST_CHECK(Size == (ClosedOutput ? 0 : sizeof(Output)));
    *Read = Acquire(PipeRead);
    *Write = Acquire(PipeWrite);
    return TRUE;
}

BOOL WINAPI
SetHandleInformation(HANDLE Handle, DWORD Mask, DWORD Flags)
{
    HOST_CHECK(Handle == (HANDLE)PipeRead && Mask == HANDLE_FLAG_INHERIT && !Flags);
    return TRUE;
}

BOOL WINAPI
CreateProcessW(LPCWSTR Name, LPWSTR Command, LPSECURITY_ATTRIBUTES ProcessSecurity, LPSECURITY_ATTRIBUTES ThreadSecurity,
               BOOL Inherit, DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Process)
{
    HOST_CHECK(!(Open & (1u << Feed)) && !!(Open & (1u << PipeRead)) == !ClosedOutput);
    HOST_CHECK(Case != NoErrorFile && Inherit && Flags == CREATE_NO_WINDOW && Startup->dwFlags == STARTF_USESTDHANDLES);
    HOST_CHECK(Startup->hStdInput == (HANDLE)InputFile && Startup->hStdOutput == (HANDLE)PipeWrite && Startup->hStdError == (HANDLE)ErrorFile);
    HOST_CHECK(!lstrcmpW(Command, L"\"S:\\reg.exe\" "));
    ++Starts;
    Process->hProcess = Acquire(Child);
    Process->hThread = Acquire(Thread);
    return TRUE;
}

DWORD WINAPI
WaitForSingleObject(HANDLE Handle, DWORD Bound)
{
    ++Waits;
    HOST_CHECK(Handle == (HANDLE)Child && Bound != INFINITE && Waits <= 2);
    if (Waits == 2)
    {
        HOST_CHECK(Stops == 1 && Case != StopFailed);
        return Case == StopPending ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    }
    if (Case == WaitFailed)
        return WAIT_FAILED;
    return Case == StopFailed || Case == StopPending || Case == Stopped ? WAIT_TIMEOUT : WAIT_OBJECT_0;
}

BOOL WINAPI
TerminateProcess(HANDLE Handle, UINT Code)
{
    ++Stops;
    HOST_CHECK(Handle == (HANDLE)Child && Stops == 1);
    return Case != StopFailed;
}

BOOL WINAPI
GetExitCodeProcess(HANDLE Handle, LPDWORD Result)
{
    HOST_CHECK(Handle == (HANDLE)Child);
    *Result = 7;
    return TRUE;
}

BOOL WINAPI
PeekNamedPipe(HANDLE Handle, LPVOID Buffer, DWORD Size, LPDWORD Read, LPDWORD Available, LPDWORD Left)
{
    HOST_CHECK(Waits == 1 && Stops == 0 && Handle == (HANDLE)PipeRead && Size < sizeof(Output));
    if (Case == Empty || Case == PeekFailed)
        return FALSE;
    *Read = Case == Full ? Size : (Case == WriterOpen ? 0 : 2);
    *Available = *Read;
    memset(Buffer, 'x', *Read);
    return TRUE;
}

BOOL WINAPI
WriteFile(HANDLE Handle, LPCVOID Text, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    *Written = Size;
    if (Handle == (HANDLE)InputFile)
        return TRUE;
    HOST_CHECK(Handle == (HANDLE)Feed && !Starts && Size <= 6 && Size == strlen(Text));
    ++Writes;
    *Written = Case == ShortWrite ? Size - 1 : Size;
    return Case != WriteFailed;
}

DWORD WINAPI
SetFilePointer(HANDLE File, LONG Distance, PLONG High, DWORD Origin)
{
    HOST_CHECK(!Distance && !High && Origin == FILE_BEGIN);
    if (File == (HANDLE)InputFile)
        return 0;
    HOST_CHECK(File == (HANDLE)ErrorFile && (Open & (1u << ErrorFile)));
    ++Seeks;
    return Case == SeekFailed ? INVALID_SET_FILE_POINTER : 0;
}

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Text, DWORD Size, LPDWORD Length, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(File == (HANDLE)ErrorFile && Text == Errors && Size == sizeof(Errors) - 1 && !Overlapped);
    ++Reads;
    *Length = Case == Diagnostic ? 1 : 0;
    ((PSTR)Text)[0] = 'x';
    return Case != ReadFailed;
}

static void
TestClosedOutput(int Outcome, PCSTR Expected, BOOL Pass)
{
    CLOSED_OUTPUT_TEST Test = { L"", 7, Expected };

    Case = Outcome;
    Starts = Waits = Stops = Seeks = Reads = winetest_failures = 0;
    memset(Errors, '!', sizeof(Errors));
    CheckClosedOutput(L"reg", &Test, 1);
    HOST_CHECK(!Open && Starts == 1 && Waits == 1);
    HOST_CHECK_MSG((winetest_failures == 0) == Pass, "outcome %d: %d failures", Outcome, (int)winetest_failures);
    if (Outcome != StopFailed)
    {
        HOST_CHECK(Seeks == 1 && Reads == (Outcome != SeekFailed));
        HOST_CHECK(!strcmp(Errors, Outcome == Diagnostic ? "x" : ""));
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
        HOST_CHECK(!Open && Starts == 1);
        HOST_CHECK(Success == (Case == Empty));
        HOST_CHECK(Stops == (Case <= WaitFailed));
        HOST_CHECK(Waits == (Case == StopPending || Case == Stopped || Case == WaitFailed ? 2 : 1));
        HOST_CHECK(Result == (Success ? 7 : MAXDWORD));
    }

    Case = NoErrorFile;
    Starts = Waits = Stops = 0;
    HOST_CHECK(!RunToolBounded(L"reg", L"", "", FALSE, &Result));
    HOST_CHECK(!Open && !Starts && !Waits && !Stops && Result == MAXDWORD);

    Case = Exited;
    HOST_CHECK(RunToolBounded(L"reg", L"", "", FALSE, &Result));
    HOST_CHECK(!Open && Starts == 1 && Waits == 1 && !Stops && Result == 7);
    HOST_CHECK(OutputLength == 2 && !strcmp(Output, "xx"));

    Starts = Waits = 0;
    HOST_CHECK(!RunToolBounded(L"reg", L"", "1234567", TRUE, &Result));
    HOST_CHECK(!Open && !Feeds && !Writes && !Starts && !Waits && Result == MAXDWORD);

    for (Case = ShortWrite; Case <= WriteFailed; ++Case)
    {
        Feeds = Writes = 0;
        HOST_CHECK(!RunToolBounded(L"reg", L"", "y\r\n", TRUE, &Result));
        HOST_CHECK(!Open && Feeds == 1 && Writes == 1 && !Starts && !Waits && Result == MAXDWORD);
    }

    Case = Exited;
    Feeds = Writes = 0;
    HOST_CHECK(RunToolBounded(L"reg", L"", "x\r\ny\r\n", TRUE, &Result));
    HOST_CHECK(!Open && Feeds == 1 && Writes == 1 && Starts == 1 && Waits == 1 && Result == 7);

    Starts = Waits = Feeds = Writes = 0;
    HOST_CHECK(RunToolBounded(L"reg", L"", "", TRUE, &Result));
    HOST_CHECK(!Open && Feeds == 1 && !Writes && Starts == 1 && Waits == 1 && Result == 7);

    ClosedOutput = TRUE;
    TestClosedOutput(Exited, "", TRUE);
    TestClosedOutput(Diagnostic, "x", TRUE);
    TestClosedOutput(Diagnostic, "", FALSE);
    TestClosedOutput(SeekFailed, "", FALSE);
    TestClosedOutput(ReadFailed, "", FALSE);
    TestClosedOutput(StopFailed, "", FALSE);
    return HOST_CHECK_DONE();
}
