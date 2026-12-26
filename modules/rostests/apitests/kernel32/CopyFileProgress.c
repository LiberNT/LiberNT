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

typedef struct _UNBUFFERED_PROGRESS
{
    ULONG Calls;
    ULONG CancelAt;
    LONGLONG Transferred;
    HANDLE Writer;
    LONG NewSize;
} UNBUFFERED_PROGRESS, *PUNBUFFERED_PROGRESS;

static
DWORD
CALLBACK
UnbufferedProgress(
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
    PUNBUFFERED_PROGRESS State = Data;

    State->Transferred = TotalBytesTransferred.QuadPart;
    if (State->Calls == 0 && State->Writer)
    {
        SetFilePointer(State->Writer, State->NewSize, NULL, FILE_BEGIN);
        ok(SetEndOfFile(State->Writer), "Resizing the source failed: %lu\n", GetLastError());
    }
    return ++State->Calls == State->CancelAt ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

static
BOOL
WriteBytes(
    PCWSTR Path,
    PUCHAR Bytes,
    ULONG Size)
{
    HANDLE File;
    DWORD Done;
    BOOL Written;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Written = WriteFile(File, Bytes, Size, &Done, NULL) && Done == Size;
    CloseHandle(File);
    return Written;
}

static
BOOL
HasBytes(
    PCWSTR Path,
    PUCHAR Bytes,
    PUCHAR Room,
    ULONG Size)
{
    HANDLE File;
    DWORD Done;
    BOOL Same;

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Same = ReadFile(File, Room, Size + 1, &Done, NULL) && Done == Size && memcmp(Room, Bytes, Size) == 0;
    CloseHandle(File);
    return Same;
}

static
VOID
TestLockedSource(
    PCWSTR Source,
    PCWSTR Destination,
    PUCHAR Bytes,
    PUCHAR Room,
    ULONG Size,
    ULONG LockedByte,
    DWORD Flags,
    DWORD Expected)
{
    HANDLE Reader;
    DWORD Error;
    BOOL Copied;

    ok(WriteBytes(Source, Bytes, Size), "Writing the source failed: %lu\n", GetLastError());
    ok(WriteBytes(Destination, Bytes + 1, 7), "Writing the destination failed: %lu\n", GetLastError());
    Reader = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Reader != INVALID_HANDLE_VALUE, "Opening the source failed: %lu\n", GetLastError());
    ok(LockFile(Reader, LockedByte, 0, 1, 0), "Locking byte %lu failed: %lu\n", LockedByte, GetLastError());
    SetLastError(ERROR_SUCCESS);
    Copied = CopyFileExW(Source, Destination, NULL, NULL, NULL, Flags);
    Error = GetLastError();
    CloseHandle(Reader);
    ok(Copied == (Expected == ERROR_SUCCESS) && Error == Expected, "%lu bytes, byte %lu locked, flags %lx: copied %d, error %lu\n",
       Size, LockedByte, Flags, Copied, Error);
    if (Expected == ERROR_SUCCESS)
        ok(HasBytes(Destination, Bytes, Room, Size), "%lu bytes, byte %lu locked: wrong destination\n", Size, LockedByte);
    else
        ok(GetFileAttributesW(Destination) == INVALID_FILE_ATTRIBUTES, "%lu bytes, byte %lu locked: destination left\n", Size, LockedByte);
}

static
VOID
TestResizedSource(
    PCWSTR Source,
    PCWSTR Destination,
    PUCHAR Bytes,
    PUCHAR Room,
    ULONG Size,
    ULONG NewSize)
{
    UNBUFFERED_PROGRESS State = { 0 };
    PUCHAR Expected;
    BOOL Copied;

    Expected = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    ok(Expected != NULL, "HeapAlloc failed\n");
    if (!Expected)
        return;
    CopyMemory(Expected, Bytes, min(Size, NewSize));
    ok(WriteBytes(Source, Bytes, Size), "Writing the source failed: %lu\n", GetLastError());
    State.NewSize = NewSize;
    State.Writer = CreateFileW(Source, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(State.Writer != INVALID_HANDLE_VALUE, "Opening the source failed: %lu\n", GetLastError());
    SetLastError(ERROR_SUCCESS);
    Copied = CopyFileExW(Source, Destination, UnbufferedProgress, &State, NULL, COPY_FILE_NO_BUFFERING);
    ok(Copied, "%lu bytes, now %lu: error %lu\n", Size, NewSize, GetLastError());
    CloseHandle(State.Writer);
    ok(State.Transferred == min(Size, NewSize), "%lu bytes, now %lu: %I64d bytes reported\n", Size, NewSize, State.Transferred);
    ok(HasBytes(Destination, Expected, Room, Size), "%lu bytes, now %lu: wrong destination\n", Size, NewSize);
    HeapFree(GetProcessHeap(), 0, Expected);
}

static
VOID
TestUnbuffered(
    PCWSTR Source,
    PCWSTR Destination)
{
    static const ULONG Sizes[] =
    {
        0, 1, 511, 512, 513, 4095, 4096, 4097, COPY_CHUNK - 1, COPY_CHUNK, COPY_CHUNK + 1, COPY_CHUNK + 512,
        2 * COPY_CHUNK + 1
    };
    HRESULT (WINAPI *pCopyFile2)(PCWSTR, PCWSTR, COPYFILE2_EXTENDED_PARAMETERS *);
    COPYFILE2_EXTENDED_PARAMETERS Parameters = { sizeof(Parameters), COPY_FILE_NO_BUFFERING };
    UNBUFFERED_PROGRESS State;
    PUCHAR Bytes, Room;
    HRESULT Result;
    ULONG i, Existing;
    BOOL Copied;

    pCopyFile2 = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CopyFile2");
    Bytes = HeapAlloc(GetProcessHeap(), 0, 4 * COPY_CHUNK);
    Room = HeapAlloc(GetProcessHeap(), 0, 4 * COPY_CHUNK);
    ok(Bytes != NULL && Room != NULL, "HeapAlloc failed\n");
    if (!Bytes || !Room)
        goto Done;
    for (i = 0; i < 4 * COPY_CHUNK; i++)
        Bytes[i] = (UCHAR)(1 + (i * 7 + (i >> 9)) % 251);

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        ok(WriteBytes(Source, Bytes, Sizes[i]), "%lu bytes: writing the source failed: %lu\n", Sizes[i], GetLastError());
        for (Existing = 0; Existing < 2; Existing++)
        {
            DeleteFileW(Destination);
            if (Existing)
                ok(WriteBytes(Destination, Bytes + 1, 3 * COPY_CHUNK), "Writing the destination failed: %lu\n", GetLastError());
            ZeroMemory(&State, sizeof(State));
            SetLastError(ERROR_SUCCESS);
            Copied = CopyFileExW(Source, Destination, UnbufferedProgress, &State, NULL, COPY_FILE_NO_BUFFERING);
            ok(Copied, "%lu bytes, existing %lu: error %lu\n", Sizes[i], Existing, GetLastError());
            ok(HasBytes(Destination, Bytes, Room, Sizes[i]), "%lu bytes, existing %lu: wrong destination\n", Sizes[i], Existing);
            ok(State.Calls == (Sizes[i] + COPY_CHUNK - 1) / COPY_CHUNK + 1, "%lu bytes, existing %lu: %lu calls\n",
               Sizes[i], Existing, State.Calls);
            ok(State.Transferred == Sizes[i], "%lu bytes, existing %lu: %I64d bytes reported\n",
               Sizes[i], Existing, State.Transferred);
        }
        if (pCopyFile2)
        {
            Result = pCopyFile2(Source, Destination, &Parameters);
            ok(Result == S_OK, "%lu bytes: CopyFile2 returned %08lx\n", Sizes[i], Result);
            ok(HasBytes(Destination, Bytes, Room, Sizes[i]), "%lu bytes: wrong destination after CopyFile2\n", Sizes[i]);
        }
    }

    ok(WriteBytes(Source, Bytes, COPY_CHUNK + 1), "Writing the source failed: %lu\n", GetLastError());
    ZeroMemory(&State, sizeof(State));
    State.CancelAt = 3;
    SetLastError(ERROR_SUCCESS);
    Copied = CopyFileExW(Source, Destination, UnbufferedProgress, &State, NULL, COPY_FILE_NO_BUFFERING);
    ok(!Copied && GetLastError() == ERROR_REQUEST_ABORTED, "Canceled: copied %d, error %lu\n", Copied, GetLastError());
    ok(State.Calls == 3, "Canceled after %lu calls\n", State.Calls);
    ok(GetFileAttributesW(Destination) == INVALID_FILE_ATTRIBUTES, "The canceled copy left its destination\n");

    TestLockedSource(Source, Destination, Bytes, Room, COPY_CHUNK + 1, COPY_CHUNK, COPY_FILE_NO_BUFFERING, ERROR_LOCK_VIOLATION);
    TestLockedSource(Source, Destination, Bytes, Room, 513, 600, COPY_FILE_NO_BUFFERING, ERROR_LOCK_VIOLATION);
    TestLockedSource(Source, Destination, Bytes, Room, 513, 8192, COPY_FILE_NO_BUFFERING, ERROR_SUCCESS);
    TestLockedSource(Source, Destination, Bytes, Room, 513, 600, 0, ERROR_SUCCESS);
    TestResizedSource(Source, Destination, Bytes, Room, 3 * COPY_CHUNK, COPY_CHUNK + 1);
    TestResizedSource(Source, Destination, Bytes, Room, 5000, 100);
    TestResizedSource(Source, Destination, Bytes, Room, 513, 5000);

Done:
    DeleteFileW(Destination);
    DeleteFileW(Source);
    HeapFree(GetProcessHeap(), 0, Room);
    HeapFree(GetProcessHeap(), 0, Bytes);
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

    TestUnbuffered(Source, Destination);
}
