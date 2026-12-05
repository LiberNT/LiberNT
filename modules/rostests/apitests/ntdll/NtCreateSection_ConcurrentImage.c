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
} CREATOR, *PCREATOR;

static
NTSTATUS
CreateImageSection(
    _In_ PCWSTR Path,
    _Out_ PHANDLE Section)
{
    HANDLE File;
    NTSTATUS Status;

    *Section = NULL;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Status = NtCreateSection(Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_READONLY, SEC_IMAGE, File);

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
    Creator->Status = CreateImageSection(Creator->Path, &Creator->Section);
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

static
BOOLEAN
RunCreators(
    _In_reads_(CREATORS) PCWSTR *Paths,
    _Out_writes_(CREATORS) PCREATOR Creators)
{
    HANDLE Threads[CREATORS];
    HANDLE Start;
    volatile LONG Ready = 0;
    ULONG i, Started = 0;
    DWORD Wait;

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
        Threads[i] = CreateThread(NULL, 0, CreatorThread, &Creators[i], 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed %lu\n", GetLastError());
        if (Threads[i] == NULL)
            break;
        Started++;
    }

    while (Ready != (LONG)Started)
        Sleep(1);
    SetEvent(Start);
    Wait = WaitForMultipleObjects(Started, Threads, TRUE, 60000);
    ok(Wait == WAIT_OBJECT_0, "The creators did not finish: %lu\n", Wait);

    for (i = 0; i < Started; i++)
    {
        ok_ntstatus(Creators[i].Status, STATUS_SUCCESS);
        CloseHandle(Threads[i]);
    }
    CloseHandle(Start);

    ok(Started == CREATORS, "Started %lu of %u creators\n", Started, CREATORS);
    return (Started == CREATORS) && (Wait == WAIT_OBJECT_0);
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
PVOID
MapImage(
    _In_ HANDLE Section)
{
    PVOID Base = NULL;
    SIZE_T Size = 0;
    NTSTATUS Status;

    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &Base, 0, 0, NULL, &Size, ViewUnmap, 0, PAGE_READONLY);
    ok(NT_SUCCESS(Status), "NtMapViewOfSection failed 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? Base : NULL;
}

/* Every section the creators got maps the image of the file they named, whichever creator prepared it */
static
VOID
CheckCreators(
    _In_reads_(CREATORS) PCREATOR Creators,
    _In_ BOOLEAN SameFile)
{
    PVOID Views[CREATORS];
    PVOID Transfer = NULL;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < CREATORS; i++)
    {
        Views[i] = NULL;
        if (Creators[i].Section == NULL)
            continue;
        if (SameFile && (Transfer == NULL))
            Transfer = ImageTransfer(Creators[i].Section);
        else if (SameFile)
            ok(ImageTransfer(Creators[i].Section) == Transfer, "Section %lu has a different image\n", i);
        Views[i] = MapImage(Creators[i].Section);
    }

    for (i = 1; i < CREATORS; i++)
    {
        if ((Views[0] == NULL) || (Views[i] == NULL))
            continue;
        Status = NtAreMappedFilesTheSame(Views[0], Views[i]);
        ok_ntstatus(Status, SameFile ? STATUS_SUCCESS : STATUS_NOT_SAME_DEVICE);
        if (SameFile)
            ok(memcmp(Views[0], Views[i], PAGE_SIZE) == 0, "Section %lu maps different headers\n", i);
    }

    for (i = 0; i < CREATORS; i++)
    {
        if (Views[i] != NULL)
            NtUnmapViewOfSection(NtCurrentProcess(), Views[i]);
    }
}

static
VOID
CompareCreators(
    _In_reads_(CREATORS) PCWSTR *Shared,
    _In_reads_(CREATORS) PCWSTR *Distinct)
{
    CREATOR Creators[CREATORS];

    /* TODO: that concurrent creators of one file prepare its image once needs a non-timing check */
    if (RunCreators(Shared, Creators))
        CheckCreators(Creators, TRUE);
    CloseCreators(Creators);

    if (RunCreators(Distinct, Creators))
        CheckCreators(Creators, FALSE);
    CloseCreators(Creators);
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
        Copied = CopyFileW(Source, Files[i], FALSE);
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
