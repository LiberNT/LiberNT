/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for image names, final paths, symbolic links, file identifiers and bandwidth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static WCHAR Directory[MAX_PATH];

#define EXPECT(Call, Result, LastError) do { \
    ULONG_PTR Value_; \
    DWORD Error_; \
    SetLastError(KEPT); \
    Value_ = (ULONG_PTR)(Call); \
    Error_ = GetLastError(); \
    ok(Value_ == (ULONG_PTR)(Result), #Call ": %Ix\n", (size_t)Value_); \
    ok(Error_ == (DWORD)(LastError), #Call ": error %lu, expected %lu\n", Error_, (DWORD)(LastError)); \
} while (0)

static void
TestImageName(void)
{
    static const DWORD BadFlags[] = { 2, 3, 0x80000000 };
    HANDLE Self = GetCurrentProcess(), Limited, Other;
    WCHAR Name[MAX_PATH], Module[MAX_PATH];
    CHAR NameA[MAX_PATH], ModuleA[MAX_PATH];
    DWORD Size, Length, i;

    Length = GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    GetModuleFileNameA(NULL, ModuleA, ARRAYSIZE(ModuleA));
    Size = ARRAYSIZE(Name);
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), TRUE, KEPT);
    ok(Size == Length, "%lu characters, expected %lu\n", Size, Length);
    ok(!_wcsicmp(Name, Module), "'%S', expected '%S'\n", Name, Module);
    Size = ARRAYSIZE(NameA);
    EXPECT(QueryFullProcessImageNameA(Self, 0, NameA, &Size), TRUE, KEPT);
    ok(Size == strlen(ModuleA), "%lu characters\n", Size);
    ok(!_stricmp(NameA, ModuleA), "'%s', expected '%s'\n", NameA, ModuleA);
    Size = ARRAYSIZE(Name);
    EXPECT(QueryFullProcessImageNameW(Self, PROCESS_NAME_NATIVE, Name, &Size), TRUE, KEPT);
    ok(!wcsncmp(Name, L"\\Device\\", 8), "'%S'\n", Name);
    ok(Size == wcslen(Name), "%lu characters\n", Size);

    for (i = 0; i < ARRAYSIZE(BadFlags); i++)
    {
        Size = 7;
        EXPECT(QueryFullProcessImageNameW(Self, BadFlags[i], Name, &Size), FALSE, ERROR_INVALID_PARAMETER);
        EXPECT(QueryFullProcessImageNameA(Self, BadFlags[i], NameA, &Size), FALSE, ERROR_INVALID_PARAMETER);
        ok(Size == 7, "flags %lx: size %lu\n", BadFlags[i], Size);
    }

    Name[0] = L'x';
    NameA[0] = 'x';
    Size = 0;
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(QueryFullProcessImageNameA(Self, 0, NameA, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    Size = Length;
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(QueryFullProcessImageNameA(Self, 0, NameA, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    ok(Size == Length, "size %lu\n", Size);
    ok(Name[0] == L'x' && NameA[0] == 'x', "the buffers were written\n");
    Size = Length + 1;
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), TRUE, KEPT);
    Size = 0x80000000;
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(QueryFullProcessImageNameA(Self, 0, NameA, &Size), FALSE, ERROR_INVALID_PARAMETER);
    Size = 1024;
    EXPECT(QueryFullProcessImageNameA(Self, 0, NULL, &Size), FALSE, ERROR_INVALID_PARAMETER);
    ok(Size == 1024, "Size %lu\n", Size);
    Size = 4;
    EXPECT(QueryFullProcessImageNameA(Self, 0, NULL, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    Size = MAXDWORD;
    EXPECT(QueryFullProcessImageNameW(Self, 0, Name, &Size), FALSE, ERROR_INVALID_PARAMETER);

    Size = ARRAYSIZE(Name);
    EXPECT(QueryFullProcessImageNameW(NULL, 0, Name, &Size), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(QueryFullProcessImageNameW((HANDLE)0x4444, 0, Name, &Size), FALSE, ERROR_INVALID_HANDLE);
    Limited = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    Other = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
    EXPECT(QueryFullProcessImageNameW(Limited, 0, Name, &Size), TRUE, KEPT);
    Size = ARRAYSIZE(Name);
    EXPECT(QueryFullProcessImageNameW(Other, 0, Name, &Size), FALSE, ERROR_ACCESS_DENIED);
    CloseHandle(Limited);
    CloseHandle(Other);

    Limited = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 4);
    if (!Limited)
    {
        skip("the System process cannot be opened: %lu\n", GetLastError());
        return;
    }
    Size = ARRAYSIZE(Name);
    EXPECT(QueryFullProcessImageNameW(Limited, 0, Name, &Size), FALSE, ERROR_GEN_FAILURE);
    ok(Size == ARRAYSIZE(Name), "size %lu\n", Size);
    EXPECT(QueryFullProcessImageNameW(Limited, PROCESS_NAME_NATIVE, Name, &Size), TRUE, KEPT);
    ok(Size == 0, "size %lu\n", Size);
    CloseHandle(Limited);
}

static void
TestFinalPath(void)
{
    static const struct
    {
        DWORD Flags;
        DWORD Error;
    } Tests[] = { { 0, 0 }, { VOLUME_NAME_GUID, 0 }, { VOLUME_NAME_NT, KEPT }, { VOLUME_NAME_NONE, KEPT }, { FILE_NAME_OPENED, 0 } };
    WCHAR Path[MAX_PATH], PathW[MAX_PATH];
    CHAR PathA[MAX_PATH], Expected[MAX_PATH];
    DWORD Length, LengthA, Error, ErrorA, i;
    HANDLE File;

    swprintf(Path, ARRAYSIZE(Path), L"%lsFinalName.txt", Directory);
    File = CreateFileW(Path, GENERIC_WRITE | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        SetLastError(KEPT);
        Length = GetFinalPathNameByHandleW(File, PathW, ARRAYSIZE(PathW), Tests[i].Flags);
        Error = GetLastError();
        SetLastError(KEPT);
        LengthA = GetFinalPathNameByHandleA(File, PathA, ARRAYSIZE(PathA), Tests[i].Flags);
        ErrorA = GetLastError();
        ok(Length && Length == LengthA, "flags %lx: %lu and %lu\n", Tests[i].Flags, Length, LengthA);
        ok(Error == Tests[i].Error, "flags %lx: error %lu\n", Tests[i].Flags, Error);
        ok(ErrorA == Tests[i].Error, "flags %lx: ANSI error %lu\n", Tests[i].Flags, ErrorA);
        WideCharToMultiByte(CP_ACP, 0, PathW, -1, Expected, sizeof(Expected), NULL, NULL);
        ok(!strcmp(PathA, Expected), "flags %lx: '%s', expected '%s'\n", Tests[i].Flags, PathA, Expected);
    }

    Length = GetFinalPathNameByHandleW(File, PathW, ARRAYSIZE(PathW), 0);
    memset(PathA, 0x55, sizeof(PathA));
    EXPECT(GetFinalPathNameByHandleW(File, PathW, Length, 0), Length + 1, ERROR_NOT_ENOUGH_MEMORY);
    EXPECT(GetFinalPathNameByHandleA(File, PathA, Length, 0), Length, 0);
    EXPECT(GetFinalPathNameByHandleA(File, NULL, 0, 0), Length, 0);
    ok(PathA[0] == 0x55, "the buffer was written\n");
    EXPECT(GetFinalPathNameByHandleA(File, PathA, Length + 1, 0), Length, 0);
    EXPECT(GetFinalPathNameByHandleA(File, PathA, sizeof(PathA), 3), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetFinalPathNameByHandleA((HANDLE)0x4444, PathA, sizeof(PathA), 0), 0, ERROR_INVALID_HANDLE);
    EXPECT(GetFinalPathNameByHandleA(INVALID_HANDLE_VALUE, PathA, sizeof(PathA), 0), 0, ERROR_INVALID_HANDLE);
    CloseHandle(File);
}

static void
TestLink(void)
{
    WCHAR Known[MAX_PATH], Missing[MAX_PATH];
    CHAR KnownA[MAX_PATH];
    HANDLE File;

    swprintf(Known, ARRAYSIZE(Known), L"%lsKnown", Directory);
    swprintf(Missing, ARRAYSIZE(Missing), L"%lsnone\\link", Directory);
    WideCharToMultiByte(CP_ACP, 0, Known, -1, KnownA, sizeof(KnownA), NULL, NULL);
    File = CreateFileW(Known, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    CloseHandle(File);

    EXPECT(CreateSymbolicLinkW(NULL, NULL, 0x100), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CreateSymbolicLinkW(NULL, L"C:\\t", 0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CreateSymbolicLinkW(Known, NULL, 0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CreateSymbolicLinkA(NULL, "C:\\t", 0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CreateSymbolicLinkA(KnownA, NULL, 0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CreateSymbolicLinkW(L"", L"C:\\t", 0), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateSymbolicLinkA("", "C:\\t", 0), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateSymbolicLinkW(L"a|b", L"C:\\t", 0), FALSE, ERROR_INVALID_NAME);
    EXPECT(CreateSymbolicLinkA("a|b", "C:\\t", 0), FALSE, ERROR_INVALID_NAME);
    EXPECT(CreateSymbolicLinkW(Missing, L"C:\\t", 0), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateSymbolicLinkW(Known, L"C:\\t", 0), FALSE, ERROR_ALREADY_EXISTS);
    EXPECT(CreateSymbolicLinkA(KnownA, "C:\\t", 0), FALSE, ERROR_ALREADY_EXISTS);
    ok(DeleteFileW(Known), "the file is gone: %lu\n", GetLastError());
}

static void
TestIdentifier(void)
{
    static const DWORD BadSizes[] = { 0, 16, sizeof(FILE_ID_DESCRIPTOR) - 1 };
    FILE_ID_DESCRIPTOR Id = { sizeof(Id), FileIdType };
    WCHAR Path[MAX_PATH];
    HANDLE Hint;
    DWORD i;

    swprintf(Path, ARRAYSIZE(Path), L"%lsById", Directory);
    Hint = CreateFileW(Path, GENERIC_WRITE | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Hint != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    Id.FileId.QuadPart = 0x7777777;
    EXPECT(OpenFileById(Hint, NULL, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_INVALID_PARAMETER);
    for (i = 0; i < ARRAYSIZE(BadSizes); i++)
    {
        Id.dwSize = BadSizes[i];
        EXPECT(OpenFileById(Hint, &Id, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_INVALID_PARAMETER);
    }
    Id.dwSize = sizeof(Id);
    EXPECT(OpenFileById((HANDLE)0x4444, &Id, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_INVALID_HANDLE);
    EXPECT(OpenFileById(INVALID_HANDLE_VALUE, &Id, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_INVALID_HANDLE);
    EXPECT(OpenFileById(NULL, &Id, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_BAD_PATHNAME);
    Id.Type = MaximumFileIdType;
    EXPECT(OpenFileById(Hint, &Id, GENERIC_READ, 0, NULL, 0), INVALID_HANDLE_VALUE, ERROR_INVALID_PARAMETER);
    CloseHandle(Hint);
}

static void
TestBandwidth(void)
{
    DWORD Period = 1, Bytes = 2, Transfer = 4, Requests = 5;
    WCHAR Path[MAX_PATH];
    BOOL Discardable = 3;
    HANDLE File;

    swprintf(Path, ARRAYSIZE(Path), L"%lsBandwidth", Directory);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    EXPECT(GetFileBandwidthReservation(File, &Period, &Bytes, &Discardable, &Transfer, &Requests), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetFileBandwidthReservation(File, 1000, 200, FALSE, &Transfer, &Requests), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetFileBandwidthReservation(File, 0, 0, TRUE, &Transfer, &Requests), FALSE, ERROR_INVALID_PARAMETER);
    CloseHandle(File);
    File = CreateFileW(Path, FILE_READ_ATTRIBUTES | GENERIC_WRITE | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    EXPECT(GetFileBandwidthReservation(File, &Period, &Bytes, &Discardable, &Transfer, &Requests), FALSE, ERROR_ACCESS_DENIED);
    CloseHandle(File);
    EXPECT(GetFileBandwidthReservation((HANDLE)0x4444, &Period, &Bytes, &Discardable, &Transfer, &Requests), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetFileBandwidthReservation((HANDLE)0x4444, 1000, 200, FALSE, &Transfer, &Requests), FALSE, ERROR_INVALID_HANDLE);
    ok(Period == 1 && Bytes == 2 && Discardable == 3 && Transfer == 4 && Requests == 5, "the results were written\n");
}

START_TEST(FileIdentity)
{
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    TestImageName();
    TestFinalPath();
    TestLink();
    TestIdentifier();
    TestBandwidth();
}
