/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Allocation-failure ownership tests for the tcpsvcs logging path
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>

/*
 * The production source is compiled into this binary with its external
 * dependencies interposed, so the allocation-failure path can be driven
 * deterministically. All harness functions are defined before the
 * interposition macros so their own bodies bind to the real APIs.
 */

#include "tcpsvcs.h"

static int HeapAllocCalls;
static int HeapAllocOutstanding;
static int HeapAllocFailAt = -1;
static int WcslenNullCalls;
static int WriteFileCalls;
static int RaiseExceptionCalls;
static WCHAR WrittenWide[1024];
static SIZE_T WrittenBytes;

static HANDLE WINAPI TestGetProcessHeap(void)
{
    return GetProcessHeap();
}

static LPVOID WINAPI TestHeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    LPVOID mem;
    (void)heap;
    HeapAllocCalls++;
    if (HeapAllocFailAt >= 0 && HeapAllocCalls > HeapAllocFailAt)
        return NULL;
    mem = HeapAlloc(GetProcessHeap(), flags, size);
    if (mem != NULL)
        HeapAllocOutstanding++;
    return mem;
}

static BOOL WINAPI TestHeapFree(HANDLE heap, DWORD flags, LPVOID mem)
{
    (void)heap;
    if (mem != NULL)
        HeapAllocOutstanding--;
    return HeapFree(GetProcessHeap(), flags, mem);
}

static size_t TestWcslen(const wchar_t *str)
{
    if (str == NULL)
    {
        WcslenNullCalls++;
        return 0;
    }
    return wcslen(str);
}

static DWORD WINAPI TestFormatMessageW(DWORD flags, LPCVOID source, DWORD messageId,
                                       DWORD languageId, LPWSTR buffer,
                                       DWORD size, va_list *arguments)
{
    static const WCHAR sysmsg[] = L"system message text";
    LPWSTR out;
    (void)source;
    (void)languageId;
    (void)size;
    (void)arguments;

    if (!(flags & FORMAT_MESSAGE_ALLOCATE_BUFFER))
        return 0;

    out = LocalAlloc(LMEM_FIXED, sizeof(sysmsg));
    if (out == NULL)
        return 0;
    memcpy(out, sysmsg, sizeof(sysmsg));
    *(LPWSTR *)buffer = out;
    return (DWORD)(sizeof(sysmsg) / sizeof(WCHAR) - 1);
}

static BOOL WINAPI TestWriteFile(HANDLE file, LPCVOID data, DWORD size,
                                 LPDWORD written, LPOVERLAPPED overlapped)
{
    (void)file;
    (void)overlapped;
    WriteFileCalls++;
    if (WrittenBytes + size <= sizeof(WrittenWide))
    {
        memcpy((char *)WrittenWide + WrittenBytes, data, size);
        WrittenBytes += size;
    }
    if (written)
        *written = size;
    return TRUE;
}

static DWORD WINAPI TestWaitForSingleObject(HANDLE handle, DWORD ms)
{
    (void)handle;
    (void)ms;
    return WAIT_OBJECT_0;
}

static BOOL WINAPI TestGetOverlappedResult(HANDLE file, LPOVERLAPPED overlapped,
                                           LPDWORD transferred, BOOL wait)
{
    (void)file;
    (void)overlapped;
    (void)wait;
    if (transferred)
        *transferred = 0;
    return TRUE;
}

static VOID TestRaiseException(DWORD code, DWORD flags, DWORD count, const ULONG_PTR *args)
{
    (void)code;
    (void)flags;
    (void)count;
    (void)args;
    RaiseExceptionCalls++;
}

static HANDLE WINAPI TestRegisterEventSourceW(LPCWSTR server, LPCWSTR source)
{
    (void)server;
    (void)source;
    return (HANDLE)0x2;
}

static BOOL WINAPI TestReportEventW(HANDLE log, WORD type, WORD category, DWORD eventId,
                                    PSID sid, WORD strings, DWORD data,
                                    LPCWSTR *array, LPVOID raw)
{
    (void)log;
    (void)type;
    (void)category;
    (void)eventId;
    (void)sid;
    (void)strings;
    (void)data;
    (void)array;
    (void)raw;
    return TRUE;
}

static BOOL WINAPI TestCloseEventLog(HANDLE log)
{
    (void)log;
    return TRUE;
}

#define GetProcessHeap TestGetProcessHeap
#define HeapAlloc TestHeapAlloc
#define HeapFree TestHeapFree
#define wcslen TestWcslen
#define FormatMessageW TestFormatMessageW
#define WriteFile TestWriteFile
#define WaitForSingleObject TestWaitForSingleObject
#define GetOverlappedResult TestGetOverlappedResult
#define RaiseException TestRaiseException
#define RegisterEventSourceW TestRegisterEventSourceW
#define ReportEventW TestReportEventW
#define CloseEventLog TestCloseEventLog

#include "log.c"

#undef CloseEventLog
#undef ReportEventW
#undef RegisterEventSourceW
#undef RaiseException
#undef GetOverlappedResult
#undef WaitForSingleObject
#undef WriteFile
#undef FormatMessageW
#undef wcslen
#undef HeapFree
#undef HeapAlloc
#undef GetProcessHeap

static void ResetHarness(void)
{
    HeapAllocCalls = 0;
    HeapAllocOutstanding = 0;
    HeapAllocFailAt = -1;
    WcslenNullCalls = 0;
    WriteFileCalls = 0;
    RaiseExceptionCalls = 0;
    WrittenBytes = 0;
    memset(WrittenWide, 0, sizeof(WrittenWide));
}

static SIZE_T WrittenChars(void)
{
    return WrittenBytes / sizeof(WCHAR);
}

/*
 * Allocation failure on the error-logging path: nothing may be passed to
 * wcslen, nothing may be written, and the function must return normally.
 * Before the fix wcslen was entered with the NULL allocation result.
 */
static void TestOomErrorPath(void)
{
    ResetHarness();
    HeapAllocFailAt = 0;

    LogEvent(L"Test: simulated service error", 5, 0, LOG_ERROR);

    ok(WcslenNullCalls == 0,
       "wcslen must not be called with a NULL message buffer, got %d calls\n",
       WcslenNullCalls);
    ok(WriteFileCalls == 0,
       "nothing may be written when the allocation failed, got %d writes\n",
       WriteFileCalls);
    ok(RaiseExceptionCalls == 0,
       "no exception expected on the allocation failure path, got %d\n",
       RaiseExceptionCalls);
    ok(HeapAllocOutstanding == 0,
       "successful heap allocations must all be released, %d outstanding\n",
       HeapAllocOutstanding);
}

static void TestOomFilePath(void)
{
    ResetHarness();
    HeapAllocFailAt = 0;

    LogEvent(L"Test: informational message", 0, 0, LOG_FILE);

    ok(WcslenNullCalls == 0,
       "wcslen must not be called with a NULL message buffer, got %d calls\n",
       WcslenNullCalls);
    ok(WriteFileCalls == 0,
       "nothing may be written when the allocation failed, got %d writes\n",
       WriteFileCalls);
    ok(HeapAllocOutstanding == 0,
       "successful heap allocations must all be released, %d outstanding\n",
       HeapAllocOutstanding);
}

/*
 * Successful logging must keep its exact output contract: the error format
 * carries the message, the system text, both codes and a CRLF; the plain
 * format is the message and a CRLF.
 */
static void TestSuccessErrorPath(void)
{
    static const WCHAR expectW[] =
        L"Test: disk full : system message text\tErrNum = 5 ExitCode = 0\r\n";

    ResetHarness();

    LogEvent(L"Test: disk full", 5, 0, LOG_ERROR);

    ok(WriteFileCalls == 1,
       "exactly one write expected, got %d\n", WriteFileCalls);
    ok(WcslenNullCalls == 0,
       "wcslen must not see NULL on the success path, got %d\n", WcslenNullCalls);
    ok(WrittenChars() == wcslen(expectW),
       "written character count %lu must be the formatted record %lu\n",
       (unsigned long)WrittenChars(), (unsigned long)wcslen(expectW));
    ok(wcscmp(WrittenWide, expectW) == 0,
       "error record content mismatch\n");
    ok(HeapAllocOutstanding == 0,
       "successful heap allocations must all be released, %d outstanding\n",
       HeapAllocOutstanding);
}

static void TestSuccessFilePath(void)
{
    static const WCHAR expectW[] = L"Test: service started\r\n";

    ResetHarness();

    LogEvent(L"Test: service started", 0, 0, LOG_FILE);

    ok(WriteFileCalls == 1,
       "exactly one write expected, got %d\n", WriteFileCalls);
    ok(WrittenChars() == wcslen(expectW),
       "written character count %lu must be the message plus CRLF (%lu)\n",
       (unsigned long)WrittenChars(), (unsigned long)wcslen(expectW));
    ok(wcscmp(WrittenWide, expectW) == 0,
       "plain record content mismatch\n");
    ok(HeapAllocOutstanding == 0,
       "successful heap allocations must all be released, %d outstanding\n",
       HeapAllocOutstanding);
}

START_TEST(LogToFileOOM)
{
    hLogFile = (HANDLE)0x1000;

    TestOomErrorPath();
    TestOomFilePath();
    TestSuccessErrorPath();
    TestSuccessFilePath();
}
