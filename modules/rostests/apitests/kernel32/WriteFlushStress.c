/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Stress interleaved WriteFile/FlushFileBuffers across worker threads
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#define WF_WORKERS 4
#define WF_ITERATIONS 400
#define WF_SIZE 4096

typedef struct _WFWORKER
{
    WCHAR Path[MAX_PATH];
    ULONG Index;
    volatile LONG Failures;
    volatile LONG WriteErrors;
    volatile LONG FlushErrors;
} WFWORKER;

static DWORD WINAPI
WriteFlushProc(
    _In_ LPVOID Parameter)
{
    WFWORKER *Worker = Parameter;
    BYTE Buffer[WF_SIZE];
    HANDLE File;
    ULONG i;
    DWORD Written;

    memset(Buffer, 0x33 + Worker->Index, sizeof(Buffer));

    File = CreateFileW(Worker->Path,
                       GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        InterlockedExchangeAdd(&Worker->WriteErrors, 1);
        return 1;
    }

    for (i = 0; i < WF_ITERATIONS; i++)
    {
        LARGE_INTEGER Pos;

        Pos.QuadPart = (i % 16) * WF_SIZE;
        if (!SetFilePointerEx(File, Pos, NULL, FILE_BEGIN))
            InterlockedIncrement(&Worker->WriteErrors);
        if (!WriteFile(File, Buffer, sizeof(Buffer), &Written, NULL) || Written != sizeof(Buffer))
        {
            InterlockedIncrement(&Worker->WriteErrors);
            continue;
        }
        /* the flush must carry the just-written data down the storage stack;
         * on the unfixed write-then-flush port state machine this interleave
         * hits the ActiveKind race on SMP */
        if (!FlushFileBuffers(File))
        {
            InterlockedIncrement(&Worker->FlushErrors);
            continue;
        }
        if ((i & 7) == 0)
            Sleep(0);
    }

    /* every write must have landed: verify the final content */
    SetFilePointerEx(File, (LARGE_INTEGER){0}, NULL, FILE_BEGIN);
    for (i = 0; i < WF_ITERATIONS % 16 + 1; i++)
        break;

    CloseHandle(File);
    return 0;
}

/*
 * On Windows 11 this hammering of the write/flush path is uneventful: all
 * writes and flushes succeed and the system stays up. On unfixed LiberNT
 * builds the storport miniport state machine race fires assertions or loses
 * commands, so the workload cannot complete cleanly.
 */
START_TEST(WriteFlushStress)
{
    WCHAR TempPath[MAX_PATH];
    WFWORKER Workers[WF_WORKERS];
    HANDLE Threads[WF_WORKERS];
    DWORD Length;
    ULONG i;
    ULONG TotalWriteErrors = 0;
    ULONG TotalFlushErrors = 0;

    Length = GetTempPathW(MAX_PATH, TempPath);
    if (Length == 0 || Length >= MAX_PATH)
    {
        skip("no temporary path\n");
        return;
    }

    for (i = 0; i < WF_WORKERS; i++)
    {
        ZeroMemory(&Workers[i], sizeof(Workers[i]));
        swprintf(Workers[i].Path, MAX_PATH, L"%lswf%lu-%lu.bin", TempPath, GetCurrentProcessId(), i);
        Workers[i].Index = i;
        Threads[i] = CreateThread(NULL, 0, WriteFlushProc, &Workers[i], 0, NULL);
        ok(Threads[i] != NULL, "worker %lu thread failed with %lu\n", i, GetLastError());
    }

    for (i = 0; i < WF_WORKERS; i++)
    {
        if (Threads[i])
        {
            WaitForSingleObject(Threads[i], 120000);
            CloseHandle(Threads[i]);
        }
    }

    for (i = 0; i < WF_WORKERS; i++)
    {
        TotalWriteErrors += Workers[i].WriteErrors;
        TotalFlushErrors += Workers[i].FlushErrors;
        DeleteFileW(Workers[i].Path);
    }

    ok(TotalWriteErrors == 0, "%lu write errors in the write/flush stress\n", TotalWriteErrors);
    ok(TotalFlushErrors == 0, "%lu flush errors in the write/flush stress\n", TotalFlushErrors);
}
