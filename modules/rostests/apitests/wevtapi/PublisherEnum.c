/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the list of event publishers and their properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>
#include <winevt.h>

#define EVENTLOG_KEY    L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"
#define MESSAGE_FILE    L"%SystemRoot%\\System32\\netevent.dll"
#define PARAMETER_FILE  L"%SystemRoot%\\System32\\kernel32.dll"

static EVT_HANDLE (WINAPI *pEvtOpenPublisherEnum)(EVT_HANDLE, DWORD);
static BOOL (WINAPI *pEvtNextPublisherId)(EVT_HANDLE, DWORD, PWSTR, PDWORD);
static BOOL (WINAPI *pEvtGetPublisherMetadataProperty)(EVT_HANDLE, DWORD, DWORD, DWORD, PEVT_VARIANT, PDWORD);
static BOOL (WINAPI *pEvtGetObjectArraySize)(HANDLE, PDWORD);
static BOOL (WINAPI *pEvtGetObjectArrayProperty)(HANDLE, DWORD, DWORD, DWORD, DWORD, PEVT_VARIANT, PDWORD);
static EVT_HANDLE (WINAPI *pEvtOpenEventMetadataEnum)(EVT_HANDLE, DWORD);

static WCHAR Full[64], Bare[64], Twice[64], InSystem[64];
static EVT_VARIANT Values[64];

static void
SetSource(PCWSTR Log, PCWSTR Source, BOOL Files)
{
    WCHAR Path[256];
    HKEY Key;
    LONG Error;

    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls\\%ls", Log, Source);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed: %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return;
    if (Files)
    {
        RegSetValueExW(Key, L"EventMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)MESSAGE_FILE, sizeof(MESSAGE_FILE));
        RegSetValueExW(Key, L"ParameterMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)PARAMETER_FILE, sizeof(PARAMETER_FILE));
    }
    RegCloseKey(Key);
}

static void
DeleteSource(PCWSTR Log, PCWSTR Source)
{
    WCHAR Path[256];

    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls\\%ls", Log, Source);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
}

static void
TestEnum(void)
{
    ULONG FullCount = 0, BareCount = 0, TwiceCount = 0, SystemCount = 0, Total = 0;
    WCHAR Name[512];
    EVT_HANDLE Enum;
    DWORD Used, Again;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Enum = pEvtOpenPublisherEnum(NULL, 1);
    ok(Enum == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %p, error %lu\n", Enum, GetLastError());
    Result = pEvtNextPublisherId(NULL, ARRAYSIZE(Name), Name, &Used);
    ok(!Result && GetLastError() == ERROR_INVALID_HANDLE, "Returned %d, error %lu\n", Result, GetLastError());

    Enum = pEvtOpenPublisherEnum(NULL, 0);
    ok(Enum != NULL, "Error %lu\n", GetLastError());
    if (Enum == NULL)
        return;
    for (;;)
    {
        Used = 0;
        Result = pEvtNextPublisherId(Enum, 0, NULL, &Used);
        ok(!Result, "Succeeded without a buffer\n");
        if (GetLastError() == ERROR_NO_MORE_ITEMS)
            break;
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Error %lu\n", GetLastError());
        ok(Used > 1 && Used <= ARRAYSIZE(Name), "Length %lu\n", Used);
        Again = 0;
        Result = pEvtNextPublisherId(Enum, Used, Name, &Again);
        ok(Result, "Error %lu\n", GetLastError());
        if (!Result)
            break;
        ok(Again == Used, "Length %lu, expected %lu\n", Again, Used);
        ok(wcslen(Name) + 1 == Used, "Length %lu of %s\n", Used, wine_dbgstr_w(Name));
        Total++;
        FullCount += !wcscmp(Name, Full);
        BareCount += !wcscmp(Name, Bare);
        TwiceCount += !wcscmp(Name, Twice);
        SystemCount += !wcscmp(Name, InSystem);
    }
    Result = pEvtNextPublisherId(Enum, ARRAYSIZE(Name), Name, &Used);
    ok(!Result && GetLastError() == ERROR_NO_MORE_ITEMS, "Returned %d, error %lu\n", Result, GetLastError());
    ok(Total >= 4, "%lu publishers\n", Total);
    ok(FullCount == 1, "%lu times\n", FullCount);
    ok(BareCount == 1, "%lu times\n", BareCount);
    ok(TwiceCount == 1, "%lu times\n", TwiceCount);
    ok(SystemCount == 1, "%lu times\n", SystemCount);
    EvtClose(Enum);
}

static void
CheckText(BOOL Result, DWORD Used, PCWSTR Text, ULONG Line)
{
    ok_(__FILE__, Line)(Result, "Error %lu\n", GetLastError());
    if (!Result)
        return;
    if (Text == NULL)
    {
        ok_(__FILE__, Line)(Values->Type == EvtVarTypeNull, "Type %lu\n", Values->Type);
        ok_(__FILE__, Line)(Used == sizeof(EVT_VARIANT), "Size %lu\n", Used);
        return;
    }
    ok_(__FILE__, Line)(Values->Type == EvtVarTypeString, "Type %lu\n", Values->Type);
    ok_(__FILE__, Line)(Used == sizeof(EVT_VARIANT) + (wcslen(Text) + 1) * sizeof(WCHAR), "Size %lu\n", Used);
    if (Values->Type == EvtVarTypeString)
        ok_(__FILE__, Line)(!wcscmp(Values->StringVal, Text), "Got %s\n", wine_dbgstr_w(Values->StringVal));
}

static void
CheckNumber(BOOL Result, DWORD Used, UINT32 Number, ULONG Line)
{
    ok_(__FILE__, Line)(Result, "Error %lu\n", GetLastError());
    if (!Result)
        return;
    ok_(__FILE__, Line)(Used == sizeof(EVT_VARIANT), "Size %lu\n", Used);
    ok_(__FILE__, Line)(Values->Type == EvtVarTypeUInt32 && Values->UInt32Val == Number, "Type %lu, value %x\n", Values->Type, Values->UInt32Val);
}

static void
CheckArray(HANDLE Array, DWORD Id, PCWSTR Log, UINT32 LogId)
{
    DWORD Count = 0xdeadbeef, Used, Member, Expected;
    BOOL Result, Inside;

    Result = pEvtGetObjectArraySize(Array, &Count);
    ok(Result, "Error %lu\n", GetLastError());
    ok(Count == (Id == EvtPublisherMetadataChannelReferences ? 1 : 0), "Array %lu: size %lu\n", Id, Count);
    for (Member = 0; Member < EvtPublisherMetadataPropertyIdEND; Member++)
    {
        Inside = (Member > 6 && Member < 12 && Id == 6) || (Member > 12 && Member < 16 && Id == 12) ||
                 (Member > 16 && Member < 21 && Id == 16) || (Member > 21 && Member < 25 && Id == 21) || (Member > 25 && Id == 25);
        Expected = Inside && Id != EvtPublisherMetadataChannelReferences ? ERROR_INVALID_DATA : ERROR_INVALID_PARAMETER;
        Result = pEvtGetObjectArrayProperty(Array, Member, 1, 0, sizeof(Values), Values, &Used);
        ok(!Result && GetLastError() == Expected, "Array %lu, member %lu: returned %d, error %lu\n", Id, Member, Result, GetLastError());
    }
    if (Id != EvtPublisherMetadataChannelReferences)
        return;
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferencePath, 0, 0, 0, NULL, &Used);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Returned %d, error %lu\n", Result, GetLastError());
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferencePath, 0, 0, Used, Values, &Used);
    CheckText(Result, Used, Log, __LINE__);
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferenceIndex, 0, 0, sizeof(Values), Values, &Used);
    CheckNumber(Result, Used, 0xffffffff, __LINE__);
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferenceID, 0, 0, sizeof(Values), Values, &Used);
    CheckNumber(Result, Used, LogId, __LINE__);
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferenceFlags, 0, 0, sizeof(Values), Values, &Used);
    CheckNumber(Result, Used, EvtChannelReferenceImported, __LINE__);
    Result = pEvtGetObjectArrayProperty(Array, EvtPublisherMetadataChannelReferenceMessageID, 0, 0, sizeof(Values), Values, &Used);
    CheckNumber(Result, Used, 0xffffffff, __LINE__);
}

static void
CheckPublisher(PCWSTR Name, BOOL Files, PCWSTR Log, UINT32 LogId)
{
    static const DWORD Arrays[] = { 6, 12, 16, 21, 25 };
    static const GUID Zero;
    EVT_HANDLE Publisher, Enum;
    DWORD Used, Id, i;
    HANDLE Array;
    BOOL Result;

    Publisher = EvtOpenPublisherMetadata(NULL, Name, NULL, 0, 0);
    ok(Publisher != NULL, "%ls: error %lu\n", Name, GetLastError());
    if (Publisher == NULL)
        return;

    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataHelpLink, 1, sizeof(Values), Values, &Used);
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %d, error %lu\n", Result, GetLastError());
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataPublisherGuid, 0, 0, NULL, &Used);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Returned %d, error %lu\n", Result, GetLastError());
    ok(Used == sizeof(EVT_VARIANT) + sizeof(GUID), "Size %lu\n", Used);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataPublisherGuid, 0, Used, Values, &Used);
    ok(Result, "Error %lu\n", GetLastError());
    ok(Result && Values->Type == EvtVarTypeGuid && !memcmp(Values->GuidVal, &Zero, sizeof(Zero)), "Type %lu\n", Values->Type);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataResourceFilePath, 0, sizeof(Values), Values, &Used);
    CheckText(Result, Used, NULL, __LINE__);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataParameterFilePath, 0, sizeof(Values), Values, &Used);
    CheckText(Result, Used, Files ? PARAMETER_FILE : NULL, __LINE__);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataMessageFilePath, 0, sizeof(Values), Values, &Used);
    CheckText(Result, Used, Files ? MESSAGE_FILE : NULL, __LINE__);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataHelpLink, 0, sizeof(Values), Values, &Used);
    CheckText(Result, Used, L"", __LINE__);
    Result = pEvtGetPublisherMetadataProperty(Publisher, EvtPublisherMetadataPublisherMessageID, 0, sizeof(Values), Values, &Used);
    CheckNumber(Result, Used, 0xffffffff, __LINE__);
    for (Id = EvtPublisherMetadataChannelReferencePath; Id <= EvtPublisherMetadataPropertyIdEND; Id++)
    {
        if (Id == 12 || Id == 16 || Id == 21 || Id == 25)
            continue;
        Result = pEvtGetPublisherMetadataProperty(Publisher, Id, 0, sizeof(Values), Values, &Used);
        ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Property %lu: returned %d, error %lu\n", Id, Result, GetLastError());
    }
    for (i = 0; i < ARRAYSIZE(Arrays); i++)
    {
        Result = pEvtGetPublisherMetadataProperty(Publisher, Arrays[i], 0, sizeof(Values), Values, &Used);
        ok(Result, "Property %lu: error %lu\n", Arrays[i], GetLastError());
        if (!Result)
            continue;
        ok(Used == sizeof(EVT_VARIANT) && Values->Type == EvtVarTypeEvtHandle, "Property %lu: type %lu\n", Arrays[i], Values->Type);
        Array = Values->EvtHandleVal;
        CheckArray(Array, Arrays[i], Log, LogId);
        ok(EvtClose(Array), "Error %lu\n", GetLastError());
    }

    Enum = pEvtOpenEventMetadataEnum(Publisher, 0);
    ok(Enum == NULL && GetLastError() == ERROR_FILE_NOT_FOUND, "Returned %p, error %lu\n", Enum, GetLastError());
    Enum = pEvtOpenEventMetadataEnum(Publisher, 1);
    ok(Enum == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %p, error %lu\n", Enum, GetLastError());
    EvtClose(Publisher);
}

static void
TestErrors(void)
{
    EVT_HANDLE Publisher;
    DWORD Used;
    BOOL Result;

    Publisher = EvtOpenPublisherMetadata(NULL, L"LntNoSuchPublisher", NULL, 0, 0);
    ok(Publisher == NULL && GetLastError() == ERROR_FILE_NOT_FOUND, "Returned %p, error %lu\n", Publisher, GetLastError());
    Result = pEvtGetPublisherMetadataProperty(NULL, EvtPublisherMetadataHelpLink, 0, sizeof(Values), Values, &Used);
    ok(!Result && GetLastError() == ERROR_INVALID_HANDLE, "Returned %d, error %lu\n", Result, GetLastError());
    Result = pEvtGetObjectArraySize(NULL, &Used);
    ok(!Result && GetLastError() == ERROR_INVALID_HANDLE, "Returned %d, error %lu\n", Result, GetLastError());
}

#define LOAD(Name) \
    p##Name = (PVOID)GetProcAddress(Module, #Name); \
    ok(p##Name != NULL, #Name " is missing\n"); \
    Missing = Missing || p##Name == NULL

START_TEST(PublisherEnum)
{
    HMODULE Module = LoadLibraryW(L"wevtapi.dll");
    const ULONG Tag = GetCurrentProcessId() ^ GetTickCount();
    BOOL Missing = FALSE;
    WCHAR Upper[64];

    LOAD(EvtOpenPublisherEnum);
    LOAD(EvtNextPublisherId);
    LOAD(EvtGetPublisherMetadataProperty);
    LOAD(EvtGetObjectArraySize);
    LOAD(EvtGetObjectArrayProperty);
    LOAD(EvtOpenEventMetadataEnum);
    if (Missing)
        return;

    swprintf(Full, ARRAYSIZE(Full), L"LntFull%lx", Tag);
    swprintf(Bare, ARRAYSIZE(Bare), L"LntBare%lx", Tag);
    swprintf(Twice, ARRAYSIZE(Twice), L"LntTwice%lx", Tag);
    swprintf(InSystem, ARRAYSIZE(InSystem), L"LntSystem%lx", Tag);
    SetSource(L"Application", Full, TRUE);
    SetSource(L"Application", Bare, FALSE);
    SetSource(L"Application", Twice, TRUE);
    SetSource(L"System", Twice, TRUE);
    SetSource(L"System", InSystem, TRUE);

    TestEnum();
    TestErrors();
    CheckPublisher(Full, TRUE, L"Application", 9);
    wcscpy(Upper, Full);
    _wcsupr(Upper);
    CheckPublisher(Upper, TRUE, L"Application", 9);
    CheckPublisher(Bare, FALSE, L"Application", 9);
    CheckPublisher(InSystem, TRUE, L"System", 8);

    DeleteSource(L"Application", Full);
    DeleteSource(L"Application", Bare);
    DeleteSource(L"Application", Twice);
    DeleteSource(L"System", Twice);
    DeleteSource(L"System", InSystem);
}
