/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deliver a CHOICE pipe answer after the file wait would have expired
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/applications/cmdutils/choice/choice.c"
#include <hostcheck.h>

#define INPUT ((HANDLE)(ULONG_PTR)7)
#define THREAD ((HANDLE)(ULONG_PTR)8)

static DWORD InputType;
static LPTHREAD_START_ROUTINE Routine;
static PVOID Pending;
static unsigned Reads, Threads;

HANDLE WINAPI GetStdHandle(DWORD Id) { HOST_CHECK(Id == STD_INPUT_HANDLE); return INPUT; }
DWORD WINAPI GetFileType(HANDLE File) { HOST_CHECK(File == INPUT); return InputType; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return FALSE; }
ULONGLONG WINAPI GetTickCount64(void) { return 0; }
VOID WINAPI Sleep(DWORD Time) { }
UINT WINAPI GetOEMCP(void) { return 437; }
BOOL WINAPI IsDBCSLeadByteEx(UINT Page, BYTE Byte) { return FALSE; }

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    static const CHAR Answer[] = "?y";

    HOST_CHECK(File == INPUT && Size == 1 && Reads < 2);
    *(CHAR *)Buffer = Answer[Reads++];
    *Read = 1;
    return TRUE;
}

INT WINAPI
MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Buffer, INT Capacity)
{
    HOST_CHECK(Page == CP_OEMCP && Length == 1 && Capacity == 1);
    *Buffer = (UCHAR)*Text;
    return 1;
}

HANDLE WINAPI
CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter, DWORD Flags, LPDWORD Id)
{
    ++Threads;
    Routine = Start;
    Pending = Parameter;
    return THREAD;
}

DWORD WINAPI
WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    HOST_CHECK(Object == THREAD);
    if (Timeout != INFINITE)
        return WAIT_TIMEOUT;
    Routine(Pending);
    return WAIT_OBJECT_0;
}

BOOL WINAPI
CloseHandle(HANDLE Object)
{
    HOST_CHECK(Object == THREAD && Threads);
    --Threads;
    return TRUE;
}

static void
CheckAnswer(DWORD Type, DWORD Timeout, ULONG Expected, unsigned Count)
{
    ULONG Choice;

    InputType = Type;
    Reads = 0;
    Choice = ReadKey(Timeout);
    HOST_CHECK_MSG(Choice == Expected && Reads == Count && !Threads, "input %u, timeout %u: choice %u after %u reads, %u threads",
                   (unsigned)Type, (unsigned)Timeout, (unsigned)Choice, Reads, Threads);
}

int main(void)
{
    Options[OptionDefault].Value = L"N";
    CheckAnswer(FILE_TYPE_PIPE, 1000, 1, 2);
    CheckAnswer(FILE_TYPE_PIPE, 0, 2, 0);
    CheckAnswer(FILE_TYPE_DISK, 1000, 2, 0);
    CheckAnswer(FILE_TYPE_PIPE, INFINITE, 1, 2);
    CheckAnswer(FILE_TYPE_DISK, INFINITE, 1, 2);
    return HOST_CHECK_DONE();
}
