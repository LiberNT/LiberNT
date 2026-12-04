/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that concurrent image section creation for one file prepares the image once
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CREATORS 16

typedef struct _CREATOR
{
    PCWSTR Path;
    HANDLE Start;
    volatile LONG *Ready;
    HANDLE Section;
    NTSTATUS Status;
    ULONG64 Cpu;
} CREATOR, *PCREATOR;

static
ULONG64
ThreadCpu(VOID)
{
    THREAD_CYCLE_TIME_INFORMATION Information;

    if (!NT_SUCCESS(NtQueryInformationThread(NtCurrentThread(), ThreadCycleTime, &Information, sizeof(Information), NULL)))
        return 0;

    return Information.AccumulatedCycles;
}

static
NTSTATUS
CreateImageSection(
    _In_ PCWSTR Path,
    _Out_ PHANDLE Section,
    _Out_ PULONG64 Cpu)
{
    HANDLE File;
    NTSTATUS Status;
    ULONG64 Before;

    *Section = NULL;
    *Cpu = 0;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Before = ThreadCpu();
    Status = NtCreateSection(Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_READONLY, SEC_IMAGE, File);
    *Cpu = ThreadCpu() - Before;

    CloseHandle(File);
    return Status;
}

static
DWORD
WINAPI
CreatorThread(
    _In_ PVOID Context)
{
    PCREATOR Creator = Context;

    InterlockedIncrement(Creator->Ready);
    WaitForSingleObject(Creator->Start, INFINITE);
    Creator->Status = CreateImageSection(Creator->Path, &Creator->Section, &Creator->Cpu);
    return 0;
}

static
PVOID
ImageTransfer(
    _In_ HANDLE Section)
{
    SECTION_IMAGE_INFORMATION Information;
    NTSTATUS Status;

    Status = NtQuerySection(Section, SectionImageInformation, &Information, sizeof(Information), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Information.TransferAddress : NULL;
}

/* The creators would otherwise also pay for writing back what the copy left in the cache */
static
BOOL
FlushCopy(
    _In_ PCWSTR Path)
{
    HANDLE File;
    BOOL Flushed;

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Flushed = FlushFileBuffers(File);
    CloseHandle(File);
    return Flushed;
}

static
BOOLEAN
RunCreators(
    _In_reads_(CREATORS) PCWSTR *Paths,
    _Out_writes_(CREATORS) PCREATOR Creators,
    _Out_ PULONG64 MedianCpu)
{
    HANDLE Threads[CREATORS];
    HANDLE Start;
    volatile LONG Ready = 0;
    ULONG64 Cpu[CREATORS], Value;
    ULONG i, j, Started = 0;

    *MedianCpu = 0;
    for (i = 0; i < CREATORS; i++)
        Creators[i].Section = NULL;
    Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Start != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (Start == NULL)
        return FALSE;

    for (i = 0; i < CREATORS; i++)
    {
        Creators[i].Path = Paths[i];
        Creators[i].Start = Start;
        Creators[i].Ready = &Ready;
        Creators[i].Status = STATUS_PENDING;
        Creators[i].Cpu = 0;
        Threads[i] = CreateThread(NULL, 0, CreatorThread, &Creators[i], 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed %lu\n", GetLastError());
        if (Threads[i] == NULL)
            break;
        Started++;
    }

    while (Ready != (LONG)Started)
        Sleep(1);
    SetEvent(Start);
    WaitForMultipleObjects(Started, Threads, TRUE, INFINITE);

    for (i = 0; i < Started; i++)
    {
        ok_ntstatus(Creators[i].Status, STATUS_SUCCESS);
        CloseHandle(Threads[i]);
        for (j = i, Value = Creators[i].Cpu; j > 0 && Cpu[j - 1] > Value; j--)
            Cpu[j] = Cpu[j - 1];
        Cpu[j] = Value;
    }
    CloseHandle(Start);
    if (Started != 0)
        *MedianCpu = Cpu[Started / 2];

    ok(Started == CREATORS, "Started %lu of %u creators\n", Started, CREATORS);
    return Started == CREATORS;
}

static
VOID
CloseCreators(
    _Inout_updates_(CREATORS) PCREATOR Creators)
{
    ULONG i;

    for (i = 0; i < CREATORS; i++)
    {
        if (Creators[i].Section != NULL)
            NtClose(Creators[i].Section);
        Creators[i].Section = NULL;
    }
}

static
VOID
CompareCreators(
    _In_reads_(CREATORS) PCWSTR *Shared,
    _In_reads_(CREATORS) PCWSTR *Distinct)
{
    CREATOR Creators[CREATORS];
    ULONG64 SharedCpu, DistinctCpu;
    PVOID Transfer = NULL;
    BOOLEAN Ran;
    ULONG i;

    /* Sixteen creators of one file against sixteen creators of as many files, under the same load */
    Ran = RunCreators(Shared, Creators, &SharedCpu);
    for (i = 0; Ran && i < CREATORS; i++)
    {
        if (Creators[i].Section == NULL)
            continue;
        if (Transfer == NULL)
            Transfer = ImageTransfer(Creators[i].Section);
        else
            ok(ImageTransfer(Creators[i].Section) == Transfer, "Section %lu has a different image\n", i);
    }
    CloseCreators(Creators);
    if (!Ran)
        return;

    Ran = RunCreators(Distinct, Creators, &DistinctCpu);
    CloseCreators(Creators);
    if (!Ran)
        return;

    /* A creator that finds the image being prepared waits for it instead of preparing it again */
    ok(DistinctCpu != 0, "No cycles counted for the creators of distinct files\n");
    ok(SharedCpu * 16 <= DistinctCpu,
       "The median creator of one file used %I64u cycles, the median creator of distinct files %I64u cycles\n",
       SharedCpu, DistinctCpu);
    trace("The median creator of one file used %I64u cycles, the median creator of distinct files %I64u cycles\n",
          SharedCpu, DistinctCpu);
}

START_TEST(NtCreateSection_ConcurrentImage)
{
    WCHAR Source[MAX_PATH], TempDir[MAX_PATH], Files[CREATORS + 1][MAX_PATH];
    PCWSTR Shared[CREATORS], Distinct[CREATORS];
    ULONG Length, i, Named = 0;
    BOOL Copied = TRUE;

    Length = GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source));
    if (!Length || Length >= ARRAYSIZE(Source))
    {
        skip("GetModuleFileNameW failed %lu\n", GetLastError());
        return;
    }

    ok(GetTempPathW(ARRAYSIZE(TempDir), TempDir) != 0, "GetTempPathW failed %lu\n", GetLastError());
    for (i = 0; Copied && i < CREATORS + 1; i++)
    {
        Copied = GetTempFileNameW(TempDir, L"ics", 0, Files[i]) != 0;
        ok(Copied, "GetTempFileNameW failed %lu\n", GetLastError());
        if (!Copied)
            break;
        Named++;
        Copied = CopyFileW(Source, Files[i], FALSE) && FlushCopy(Files[i]);
        ok(Copied, "Copying %ls failed %lu\n", Files[i], GetLastError());
    }
    for (i = 0; i < CREATORS; i++)
    {
        Shared[i] = Files[0];
        Distinct[i] = Files[i + 1];
    }

    if (Copied)
        CompareCreators(Shared, Distinct);

    for (i = 0; i < Named; i++)
        DeleteFileW(Files[i]);
}
