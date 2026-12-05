/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test NtCopyFileChunk on real files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PCOPY_FILE_CHUNK)(HANDLE, HANDLE, HANDLE, PIO_STATUS_BLOCK, ULONG, PLARGE_INTEGER,
                                           PLARGE_INTEGER, PULONG, PULONG, ULONG);

static HANDLE
OpenTestFile(PCWSTR Name)
{
    return CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}

START_TEST(NtCopyFileChunk)
{
    static const char Data[] = "LiberNT copy chunk data";
    PCOPY_FILE_CHUNK CopyChunk;
    WCHAR Dir[MAX_PATH], SourceName[MAX_PATH], DestName[MAX_PATH];
    LARGE_INTEGER Zero, Four;
    IO_STATUS_BLOCK Iosb;
    HANDLE Source, Dest, Event;
    char Buffer[64];
    DWORD Bytes;
    NTSTATUS Status;

    Zero.QuadPart = 0;
    CopyChunk = (PCOPY_FILE_CHUNK)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCopyFileChunk");
    ok(CopyChunk != NULL, "ntdll does not export NtCopyFileChunk\n");
    if (!CopyChunk)
        return;
    ok(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "ZwCopyFileChunk") != NULL, "ntdll does not export ZwCopyFileChunk\n");

    GetModuleFileNameW(NULL, Dir, ARRAYSIZE(Dir));
    *wcsrchr(Dir, L'\\') = UNICODE_NULL;
    swprintf(SourceName, ARRAYSIZE(SourceName), L"%s\\chunk_src.bin", Dir);
    swprintf(DestName, ARRAYSIZE(DestName), L"%s\\chunk_dst.bin", Dir);
    Source = OpenTestFile(SourceName);
    Dest = OpenTestFile(DestName);
    ok(Source != INVALID_HANDLE_VALUE && Dest != INVALID_HANDLE_VALUE, "creating the files failed: %lu\n", GetLastError());
    if (Source == INVALID_HANDLE_VALUE || Dest == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(Source, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data), "writing the source failed\n");

    memset(&Iosb, 0xcc, sizeof(Iosb));
    Status = CopyChunk(Source, Dest, NULL, &Iosb, sizeof(Data), &Zero, &Zero, NULL, NULL, 0);
    ok(Status == STATUS_SUCCESS, "copy: 0x%lx\n", Status);
    ok(Iosb.Status == STATUS_SUCCESS && Iosb.Information == sizeof(Data), "copy: iosb 0x%lx %lu\n", Iosb.Status, (ULONG)Iosb.Information);
    SetFilePointer(Dest, 0, NULL, FILE_BEGIN);
    memset(Buffer, 0, sizeof(Buffer));
    ok(ReadFile(Dest, Buffer, sizeof(Buffer), &Bytes, NULL) && Bytes == sizeof(Data) && !memcmp(Buffer, Data, sizeof(Data)),
       "the destination holds %lu bytes: %s\n", Bytes, Buffer);

    Four.QuadPart = 4;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Status = CopyChunk(Source, Dest, Event, &Iosb, 8, &Four, &Zero, NULL, NULL, 0);
    ok(Status == STATUS_SUCCESS && Iosb.Information == 8, "copy at an offset: 0x%lx %lu\n", Status, (ULONG)Iosb.Information);
    ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the event was not signaled\n");

    Status = CopyChunk(Source, Dest, NULL, &Iosb, sizeof(Data), &Zero, &Zero, NULL, NULL, 2);
    ok(Status == STATUS_INVALID_PARAMETER, "unknown flag: 0x%lx\n", Status);

    memset(&Iosb, 0xcc, sizeof(Iosb));
    Status = CopyChunk(Source, Dest, NULL, &Iosb, sizeof(Data), &Zero, &Zero, NULL, NULL, 1);
    ok(Status == STATUS_INVALID_DEVICE_REQUEST, "duplicate extents: 0x%lx\n", Status);
    ok(Iosb.Status == (NTSTATUS)0xcccccccc, "duplicate extents wrote the IO status block: 0x%lx\n", Iosb.Status);
    trace("duplicate extents: 0x%lx, iosb 0x%lx %lu\n", Status, Iosb.Status, (ULONG)Iosb.Information);

    CloseHandle(Event);
    CloseHandle(Dest);
    CloseHandle(Source);
}
