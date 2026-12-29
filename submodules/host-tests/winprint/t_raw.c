/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RAW spool copy and document completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define _PRECOMP_H
#define ERR(...) ((void)0)
#define TRUE 1
#define FALSE 0
#define ERROR_SUCCESS 0
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_WRITE_FAULT 29
#define ERROR_READ_FAULT 30
#define ERROR_PRINT_CANCELLED 63
#define ERROR_DISK_FULL 112
#define ERROR_IO_DEVICE 1117

typedef int BOOL;
typedef uint32_t DWORD;
typedef unsigned char *PBYTE;
typedef void *HANDLE;
typedef wchar_t *PWSTR;
typedef struct { PWSTR pDocName, pOutputFile, pDatatype; } DOC_INFO_1W;
typedef struct
{
    PWSTR pwszPrinterPort, pwszDatatype, pwszDocumentName, pwszOutputFile;
} WINPRINT_HANDLE, *PWINPRINT_HANDLE;

enum SCENARIO { Complete, ReadError, WriteError, ShortWrite, Cancel, PauseResume, PauseCancel, NoBuffer, EndError };
static enum SCENARIO Scenario;
static PWINPRINT_HANDLE Processor;
static DWORD LastError, Reads, Writes, Ends, Closes;
static int Job, Port;
static unsigned OpenHandles;
static int Failures;

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "case %d line %d failed: %s\n", Scenario, __LINE__, #expr); \
    ++Failures; } } while (0)

static DWORD GetLastError(void) { return LastError; }

static unsigned char Buffer[262144];
static BOOL Allocated;

static PBYTE
DllAllocSplMem(DWORD size)
{
    if (Scenario == NoBuffer)
        return NULL;
    CHECK(!Allocated && size <= sizeof(Buffer));
    Allocated = TRUE;
    return Buffer;
}

static void
DllFreeSplMem(PBYTE buffer)
{
    CHECK(Allocated && buffer == Buffer);
    Allocated = FALSE;
}

typedef void VOID;
typedef int32_t LONG;
#define JOB_CONTROL_PAUSE 1
#define JOB_CONTROL_RESUME 2
#define JOB_CONTROL_CANCEL 3
#define JOB_CONTROL_DELETE 5
#define ERROR_INVALID_PARAMETER 87
#define INFINITE UINT32_MAX
static int Event, Waits;

static LONG InterlockedExchange(volatile LONG *slot, LONG value)
{
    LONG previous = *slot;
    *slot = value;
    return previous;
}

static LONG InterlockedCompareExchange(volatile LONG *slot, LONG value, LONG expected)
{
    return *slot == expected ? InterlockedExchange(slot, value) : *slot;
}

static DWORD WaitForSingleObject(HANDLE event, DWORD timeout);
#define SetLastError(value) (LastError = (value))
#define CreateEventW(a,b,c,d) (&Event)
#define CloseHandle(event) CHECK((event) == &Event)
#define SetEvent(event) CHECK((event) == &Event)
#define DllAllocSplMem(size) calloc(1, size)
#define DllFreeSplMem(ptr) free(ptr)
#include "jobstate.c"
#undef DllAllocSplMem
#undef DllFreeSplMem

static DWORD WaitForSingleObject(HANDLE event, DWORD timeout)
{
    CHECK(event == &Event && timeout == INFINITE);
    if (++Waits != 1)
        abort();
    CHECK(LntWinprintControlJob(Processor, Scenario == PauseResume ? JOB_CONTROL_RESUME : JOB_CONTROL_CANCEL));
    return 0;
}

static BOOL
OpenPrinterW(PWSTR name, HANDLE *handle, void *defaults)
{
    (void)defaults;
    *handle = name == Processor->pwszPrinterPort ? &Port : &Job;
    ++OpenHandles;
    return TRUE;
}

static BOOL
ClosePrinter(HANDLE handle)
{
    CHECK(handle == (Closes ? &Port : &Job));
    ++Closes;
    --OpenHandles;
    LastError = ERROR_SUCCESS;
    return TRUE;
}

static DWORD
StartDocPrinterW(HANDLE handle, DWORD level, PBYTE info)
{
    CHECK(handle == &Port && level == 1 && info);
    return 1;
}

static BOOL
ReadPrinter(HANDLE handle, PBYTE data, DWORD size, DWORD *count)
{
    CHECK(handle == &Job && size);
    ++Reads;
    if (Scenario == ReadError && Reads == 2)
    {
        LastError = ERROR_IO_DEVICE;
        return FALSE;
    }
    *count = Reads <= 2 ? 1 : 0;
    data[0] = (unsigned char)Reads;
    return TRUE;
}

static BOOL
WritePrinter(HANDLE handle, PBYTE data, DWORD size, DWORD *count)
{
    ++Writes;
    CHECK(handle == &Port && size == 1 && data[0] == Writes);
    *count = size;
    if (Writes == 1 && Scenario == Cancel)
        CHECK(LntWinprintControlJob(Processor, JOB_CONTROL_CANCEL));
    if (Writes == 2 && Scenario == ShortWrite)
    {
        LastError = ERROR_IO_DEVICE;
        *count = 0;
    }
    if (Writes == 2 && Scenario == WriteError)
    {
        LastError = ERROR_DISK_FULL;
        return FALSE;
    }
    return TRUE;
}

static BOOL
EndDocPrinter(HANDLE handle)
{
    CHECK(handle == &Port && OpenHandles == 1);
    ++Ends;
    LastError = Scenario == EndError ? ERROR_IO_DEVICE : ERROR_SUCCESS;
    return Scenario != EndError;
}

#include "raw.c"

static void
Run(enum SCENARIO scenario, DWORD expected, DWORD writes, DWORD ends)
{
    Scenario = scenario;
    Reads = Writes = Ends = Closes = LastError = 0;
    Waits = 0;
    Processor = LntWinprintAllocateJob();
    if (!Processor)
        abort();
    Processor->pwszPrinterPort = L"port";
    if (scenario == PauseResume || scenario == PauseCancel)
        CHECK(LntWinprintControlJob(Processor, JOB_CONTROL_PAUSE));
    CHECK(PrintRawJob(Processor, L"queue, Job 1") == expected);
    CHECK(Waits == (scenario == PauseResume || scenario == PauseCancel));
    LntWinprintFreeJob(Processor);
    CHECK(Writes == writes);
    CHECK(Ends == ends);
    CHECK(Closes == 2 && !OpenHandles && !Allocated);
}

int
main(void)
{
    Run(Complete, ERROR_SUCCESS, 2, 1);
    Run(ReadError, ERROR_IO_DEVICE, 1, 0);
    Run(WriteError, ERROR_DISK_FULL, 2, 0);
    Run(ShortWrite, ERROR_WRITE_FAULT, 2, 0);
    Run(Cancel, ERROR_PRINT_CANCELLED, 1, 0);
    Run(PauseResume, ERROR_SUCCESS, 2, 1);
    Run(PauseCancel, ERROR_PRINT_CANCELLED, 0, 0);
    Run(NoBuffer, ERROR_NOT_ENOUGH_MEMORY, 0, 0);
    Run(EndError, ERROR_IO_DEVICE, 2, 1);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
