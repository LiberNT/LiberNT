/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the records of unloaded modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winver.h>

#define EVENT_SIZE FIELD_OFFSET(TEST_EVENT, End)

typedef struct _TEST_EVENT
{
    PVOID BaseAddress;
    SIZE_T SizeOfImage;
    ULONG Sequence;
    ULONG TimeDateStamp;
    ULONG CheckSum;
    WCHAR ImageName[32];
    ULONG Version[2];
    PVOID End;
} TEST_EVENT, *PTEST_EVENT;

static
PTEST_EVENT
UnloadCopy(
    PULONG Sequence,
    PCWSTR Name)
{
    WCHAR Source[MAX_PATH], Target[MAX_PATH];
    HMODULE Module;

    GetSystemDirectoryW(Source, MAX_PATH);
    wcscat(Source, L"\\lz32.dll");
    GetTempPathW(MAX_PATH, Target);
    wcscat(Target, Name);
    ok(CopyFileW(Source, Target, FALSE), "CopyFile failed: %lu\n", GetLastError());
    Module = LoadLibraryW(Target);
    ok(Module != NULL, "LoadLibrary failed: %lu\n", GetLastError());
    FreeLibrary(Module);
    DeleteFileW(Target);
    return (PTEST_EVENT)((PUCHAR)RtlGetUnloadEventTrace() + EVENT_SIZE * ((*Sequence)++ % 64));
}

START_TEST(RtlUnloadEvents)
{
    PULONG ElementSize, ElementCount;
    PTEST_EVENT Event, *Events;
    VS_FIXEDFILEINFO *Info;
    ULONG Sequence = 0;
    HMODULE Module;

    RtlGetUnloadEventTraceEx(&ElementSize, &ElementCount, (PVOID *)&Events);
    ok_long(*ElementSize, EVENT_SIZE);
    ok_long(*ElementCount, 64);
    Event = (PTEST_EVENT)RtlGetUnloadEventTrace();
    while (Sequence < 64 && *(PVOID *)((PUCHAR)Event + EVENT_SIZE * Sequence) != NULL)
        Sequence++;

    Event = UnloadCopy(&Sequence, L"lntunload.dll");
    ok_long(Event->Sequence, Sequence - 1);
    ok(Event->BaseAddress != NULL, "no base address\n");
    ok(!wcscmp(Event->ImageName, L"lntunload.dll"), "wrong name %.32ls\n", Event->ImageName);

    Module = LoadLibraryExW(L"lz32.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(Module != NULL, "LoadLibraryEx failed: %lu\n", GetLastError());
    Info = LockResource(LoadResource(Module, FindResourceW(Module, (LPCWSTR)VS_VERSION_INFO, (LPCWSTR)16)));
    ok(Info != NULL, "no version resource\n");
    if (Info == NULL)
        return;
    Info = (VS_FIXEDFILEINFO *)((PUCHAR)Info + 40);
    ok_hex(Info->dwSignature, VS_FFI_SIGNATURE);
    ok_hex(Event->Version[0], Info->dwFileVersionMS);
    ok_hex(Event->Version[1], Info->dwFileVersionLS);

    ok(*Events != NULL && *Events != (PTEST_EVENT)RtlGetUnloadEventTrace(), "wrong extended records\n");
    if (*Events != NULL)
    {
        ok(!memcmp((PUCHAR)*Events + EVENT_SIZE * ((Sequence - 1) % 64), Event, EVENT_SIZE), "the records differ\n");
    }

    Event = UnloadCopy(&Sequence, L"aaaaaaaaaabbbbbbbbbbccccccccccddddd.dll");
    ok(!memcmp(Event->ImageName, L"aaaaaaaaaabbbbbbbbbbccccccccccdd", sizeof(Event->ImageName)),
       "wrong name %.32ls\n", Event->ImageName);
    ok_hex(Event->Version[0], Info->dwFileVersionMS);
}
