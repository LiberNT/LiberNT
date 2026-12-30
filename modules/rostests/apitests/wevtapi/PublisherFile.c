/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test publisher metadata of a saved event log
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winevt.h>
#include <strsafe.h>

#define PROPERTY_COUNT 3
#define PROPERTY_SIZE  1024

static const WCHAR KnownPublisher[] = L"Service Control Manager";
static const WCHAR UnknownPublisher[] = L"LntNoSuchPublisher";

typedef struct _TEST_PATHS
{
    WCHAR Directory[MAX_PATH];
    WCHAR Log[MAX_PATH];
    WCHAR Text[MAX_PATH];
    WCHAR Missing[MAX_PATH];
    WCHAR MissingDirectory[MAX_PATH];
} TEST_PATHS;

static BOOL
CreatePaths(TEST_PATHS *Paths)
{
    WCHAR Temp[MAX_PATH];
    HANDLE File;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Paths->Directory, MAX_PATH, L"%lsLntPublisher%lu", Temp, GetCurrentProcessId());
    StringCchPrintfW(Paths->Log, MAX_PATH, L"%ls\\saved.evtx", Paths->Directory);
    StringCchPrintfW(Paths->Text, MAX_PATH, L"%ls\\text.evtx", Paths->Directory);
    StringCchPrintfW(Paths->Missing, MAX_PATH, L"%ls\\missing.evtx", Paths->Directory);
    StringCchPrintfW(Paths->MissingDirectory, MAX_PATH, L"%ls\\none\\missing.evtx", Paths->Directory);
    ok(CreateDirectoryW(Paths->Directory, NULL), "CreateDirectoryW failed, error %lu\n", GetLastError());
    File = CreateFileW(Paths->Text, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    CloseHandle(File);
    return EvtExportLog(NULL, L"System", L"*[System[EventID=65000]]", Paths->Log, EvtExportLogChannelPath);
}

static void
CheckRefused(const char *Name, const WCHAR *Publisher, const WCHAR *Path, DWORD Flags, DWORD Error)
{
    EVT_HANDLE Handle;

    SetLastError(0xdeadbeef);
    Handle = EvtOpenPublisherMetadata(NULL, Publisher, Path, 0, Flags);
    ok(Handle == NULL, "%s: the publisher was opened\n", Name);
    ok(GetLastError() == Error, "%s: error %lu, expected %lu\n", Name, GetLastError(), Error);
    if (Handle)
        EvtClose(Handle);
}

static void
ReadProperty(EVT_HANDLE Publisher, ULONG Id, WCHAR *Text)
{
    ULONGLONG Buffer[PROPERTY_SIZE];
    EVT_VARIANT *Value = (EVT_VARIANT *)Buffer;
    DWORD Used;

    ZeroMemory(Buffer, sizeof(Buffer));
    ok(EvtGetPublisherMetadataProperty(Publisher, Id, 0, sizeof(Buffer), Value, &Used), "property %lu: error %lu\n", Id,
       GetLastError());
    if (Value->Type == EvtVarTypeString)
        StringCchCopyW(Text, PROPERTY_SIZE, Value->StringVal);
}

static void
TestSameAsLive(const char *Name, const WCHAR *Path)
{
    static const ULONG Ids[PROPERTY_COUNT] = { EvtPublisherMetadataResourceFilePath, EvtPublisherMetadataParameterFilePath,
                                               EvtPublisherMetadataMessageFilePath };
    static WCHAR Live[PROPERTY_SIZE], Saved[PROPERTY_SIZE];
    EVT_HANDLE LiveHandle, SavedHandle;
    ULONG i;

    LiveHandle = EvtOpenPublisherMetadata(NULL, KnownPublisher, NULL, 0, 0);
    ok(LiveHandle != NULL, "%s: no live publisher, error %lu\n", Name, GetLastError());
    SavedHandle = EvtOpenPublisherMetadata(NULL, KnownPublisher, Path, 0, 0);
    ok(SavedHandle != NULL, "%s: no publisher, error %lu\n", Name, GetLastError());
    for (i = 0; LiveHandle && SavedHandle && i < PROPERTY_COUNT; i++)
    {
        Live[0] = Saved[0] = UNICODE_NULL;
        ReadProperty(LiveHandle, Ids[i], Live);
        ReadProperty(SavedHandle, Ids[i], Saved);
        ok(!wcscmp(Live, Saved), "%s: property %lu is %ls, expected %ls\n", Name, Ids[i], Saved, Live);
    }
    if (SavedHandle)
        EvtClose(SavedHandle);
    if (LiveHandle)
        EvtClose(LiveHandle);
}

START_TEST(PublisherFile)
{
    TEST_PATHS Paths;

    ok(CreatePaths(&Paths), "EvtExportLog failed, error %lu\n", GetLastError());
    TestSameAsLive("saved log", Paths.Log);
    TestSameAsLive("other file", Paths.Text);
    CheckRefused("unknown publisher", UnknownPublisher, Paths.Log, 0, ERROR_FILE_NOT_FOUND);
    CheckRefused("missing file", KnownPublisher, Paths.Missing, 0, ERROR_FILE_NOT_FOUND);
    CheckRefused("missing directory", KnownPublisher, Paths.MissingDirectory, 0, ERROR_PATH_NOT_FOUND);
    CheckRefused("unknown publisher in a missing file", UnknownPublisher, Paths.Missing, 0, ERROR_FILE_NOT_FOUND);
    CheckRefused("empty path", KnownPublisher, L"", 0, ERROR_INVALID_PARAMETER);
    CheckRefused("unknown publisher with an empty path", UnknownPublisher, L"", 0, ERROR_INVALID_PARAMETER);
    CheckRefused("flags", KnownPublisher, Paths.Log, 1, ERROR_INVALID_PARAMETER);
    DeleteFileW(Paths.Log);
    DeleteFileW(Paths.Text);
    RemoveDirectoryW(Paths.Directory);
}
