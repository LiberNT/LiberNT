/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deliver a CHOICE pipe answer after the file wait would have expired
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>

typedef uint32_t DWORD, ULONG;
typedef uint64_t ULONGLONG;
typedef int HANDLE;
enum { FALSE, TRUE };
enum { FILE_TYPE_DISK = 1, FILE_TYPE_PIPE = 3 };
enum { WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258 };
#define INFINITE UINT32_MAX
#define _In_
#define GetStdHandle(id) InputType
#define GetFileType(input) (input)
#define GetConsoleMode(input, mode) FALSE
#define SetConsoleCtrlHandler(handler, add) ((void)0)
#define SetConsoleMode(input, mode) ((void)0)
#define ReadConsoleKey(input, timeout) 0
#define GetTickCount64() 0
#define CreateThread(sa, size, proc, arg, flags, id) (Pending = (arg), 1)
#define WaitForSingleObject(thread, timeout) WaitForReader(timeout)
#define CloseHandle(thread) ((void)0)
#define Sleep(time) ((void)(time))
#define FindKey(key) 2

static HANDLE InputType;
static void *Pending;
static unsigned Answers;
static DWORD ReadFileKeys(void *Parameter);
static DWORD WaitForReader(DWORD Timeout);

#include "choice_pipe.h"

static DWORD
ReadFileKeys(void *Parameter)
{
    PKEY_READER Reader = Parameter;

    ++Answers;
    Reader->Choice = 1;
    return 0;
}

static DWORD
WaitForReader(DWORD Timeout)
{
    if (Timeout != INFINITE)
        return WAIT_TIMEOUT;
    ReadFileKeys(Pending);
    return WAIT_OBJECT_0;
}

static int
CheckAnswer(HANDLE Type, DWORD Timeout, ULONG Expected, unsigned Count)
{
    ULONG Choice;

    InputType = Type;
    Answers = 0;
    Choice = ReadKey(Timeout);
    if (Choice == Expected && Answers == Count)
        return 0;
    fprintf(stderr, "Input %d, timeout %u: choice %u, answers %u, expected %u and %u\n",
            Type, Timeout, Choice, Answers, Expected, Count);
    return 1;
}

int main(void)
{
    int Failures = 0;

    Failures += CheckAnswer(FILE_TYPE_PIPE, 1000, 1, 1);
    Failures += CheckAnswer(FILE_TYPE_PIPE, 0, 2, 0);
    Failures += CheckAnswer(FILE_TYPE_DISK, 1000, 2, 0);
    Failures += CheckAnswer(FILE_TYPE_PIPE, INFINITE, 1, 1);
    return Failures != 0;
}
