/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the destination size and chunks CopyFileEx reports to its progress routine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define COPY_CHUNK (1024 * 1024)
#define COPY_CHUNKS 4

typedef struct _COPY_PROGRESS
{
    ULONG Calls;
    LONGLONG Previous;
    LONGLONG FirstDestinationSize;
    ULONG WrongSteps;
    ULONG WrongStreams;
} COPY_PROGRESS, *PCOPY_PROGRESS;

static
DWORD
CALLBACK
Progress(
    LARGE_INTEGER TotalFileSize,
    LARGE_INTEGER TotalBytesTransferred,
    LARGE_INTEGER StreamSize,
    LARGE_INTEGER StreamBytesTransferred,
    DWORD StreamNumber,
    DWORD CallbackReason,
    HANDLE SourceFile,
    HANDLE DestinationFile,
    LPVOID Data)
{
    PCOPY_PROGRESS State = Data;
    LARGE_INTEGER Size;

    if (StreamNumber != 1)
        State->WrongStreams++;
    if (State->Calls == 0)
    {
        ok(CallbackReason == CALLBACK_STREAM_SWITCH, "First callback reason %lu\n", CallbackReason);
        State->FirstDestinationSize = GetFileSizeEx(DestinationFile, &Size) ? Size.QuadPart : -1;
    }
    else if (TotalBytesTransferred.QuadPart - State->Previous != COPY_CHUNK)
    {
        State->WrongSteps++;
    }
    State->Previous = TotalBytesTransferred.QuadPart;
    State->Calls++;
    return PROGRESS_CONTINUE;
}

START_TEST(CopyFileProgress)
{
    WCHAR Directory[MAX_PATH], Source[MAX_PATH], Destination[MAX_PATH];
    COPY_PROGRESS State = { 0 };
    PUCHAR Buffer;
    HANDLE File;
    DWORD Done;
    ULONG Chunk;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%scopyprogress_src.dat", Directory);
    StringCchPrintfW(Destination, ARRAYSIZE(Destination), L"%scopyprogress_dst.dat", Directory);

    Buffer = HeapAlloc(GetProcessHeap(), 0, COPY_CHUNK);
    ok(Buffer != NULL, "HeapAlloc failed\n");
    if (!Buffer)
        return;
    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", Source, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        return;
    }
    for (Chunk = 0; Chunk < COPY_CHUNKS; Chunk++)
    {
        memset(Buffer, (int)Chunk, COPY_CHUNK);
        ok(WriteFile(File, Buffer, COPY_CHUNK, &Done, NULL) && Done == COPY_CHUNK, "Writing chunk %lu failed\n", Chunk);
    }
    CloseHandle(File);

    ok(CopyFileExW(Source, Destination, Progress, &State, NULL, 0), "CopyFileExW failed: %lu\n", GetLastError());
    ok(State.FirstDestinationSize == (LONGLONG)COPY_CHUNK * COPY_CHUNKS,
       "The destination is %I64d bytes when the copy starts\n", State.FirstDestinationSize);
    ok(State.Calls == COPY_CHUNKS + 1, "The progress routine was called %lu times\n", State.Calls);
    ok(State.WrongSteps == 0, "%lu progress steps were not one chunk\n", State.WrongSteps);
    ok(State.WrongStreams == 0, "%lu progress calls did not report stream 1\n", State.WrongStreams);
    ok(State.Previous == (LONGLONG)COPY_CHUNK * COPY_CHUNKS, "The last step reported %I64d bytes\n", State.Previous);

    DeleteFileW(Destination);
    DeleteFileW(Source);
    HeapFree(GetProcessHeap(), 0, Buffer);
}
