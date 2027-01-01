/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A view of a file and the handles of the file show the same data, and neither loses what the other wrote
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include <ndk/iofuncs.h>

/* A folder to test in instead of the temporary one, and the same folder by another name, such as another client's */
#define FOLDER_ENV L"APITEST_MAPPED_FOLDER"
#define OTHER_ENV  L"APITEST_MAPPED_OTHER"

#define ANY_SHARE (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define FILE_BYTES 0x10000

typedef struct _WRITE_MODE
{
    PCSTR Name;
    DWORD Flags;
    DWORD Offset;
    DWORD Length;
} WRITE_MODE;

static const WRITE_MODE Modes[] =
{
    { "cached", 0, 512, 512 },
    { "write-through", FILE_FLAG_WRITE_THROUGH, 512, 512 },
    { "write-through page", FILE_FLAG_WRITE_THROUGH, 0x1000, 0x1000 },
    { "no buffering", FILE_FLAG_NO_BUFFERING, 0x1000, 0x1000 },
    { "no buffering, write-through", FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, 0x1000, 0x1000 },
};

static WCHAR Name[MAX_PATH], OtherName[MAX_PATH];
static PCHAR Buffer;

static HANDLE
Open(_In_ PCWSTR Path, _In_ DWORD Disposition, _In_ DWORD Flags)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, ANY_SHARE, NULL, Disposition, Flags, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) failed: %lu\n", Path, GetLastError());
    return File;
}

static VOID
Put(_In_ HANDLE File, _In_ DWORD Offset, _In_ DWORD Length, _In_ CHAR Letter)
{
    DWORD Written = 0;
    BOOL Result;

    FillMemory(Buffer, Length, Letter);
    SetFilePointer(File, Offset, NULL, FILE_BEGIN);
    Result = WriteFile(File, Buffer, Length, &Written, NULL);
    ok(Result && Written == Length, "WriteFile failed: %lu, %lu bytes\n", GetLastError(), Written);
}

static HANDLE
NewFile(_In_ DWORD Flags)
{
    HANDLE File = Open(Name, CREATE_ALWAYS, Flags);

    Put(File, 0, FILE_BYTES, 'a');
    return File;
}

static PCHAR
MapFile(_In_ HANDLE File, _In_ DWORD Protection, _In_ DWORD Access)
{
    HANDLE Mapping = CreateFileMappingW(File, NULL, Protection, 0, 0, NULL);
    PCHAR View = Mapping ? MapViewOfFile(Mapping, Access, 0, 0, 0) : NULL;

    ok(View != NULL, "mapping the file failed: %lu\n", GetLastError());
    if (Mapping)
        CloseHandle(Mapping);
    return View;
}

static VOID
Holds(_In_ PCWSTR Path, _In_ DWORD Offset, _In_ CHAR Letter, _In_ PCSTR What)
{
    HANDLE File = Open(Path, OPEN_EXISTING, 0);
    DWORD Read = 0;
    CHAR Found = 0;

    SetFilePointer(File, Offset, NULL, FILE_BEGIN);
    ok(ReadFile(File, &Found, 1, &Read, NULL) && Read == 1, "%s: ReadFile failed: %lu\n", What, GetLastError());
    ok(Found == Letter, "%s: byte %lu of the file is '%c' and not '%c'\n", What, Offset, Found ? Found : '0', Letter);
    CloseHandle(File);
}

#define ok_view(View, Offset, Letter) \
    ok((View)[Offset] == (Letter), "%s: byte %lu of the view is '%c' and not '%c'\n", Mode->Name, (DWORD)(Offset), \
       (View)[Offset] ? (View)[Offset] : '0', Letter)

static VOID
TestWrite(_In_ const WRITE_MODE *Mode)
{
    DWORD First = Mode->Offset, Last = Mode->Offset + Mode->Length - 1;
    HANDLE File = NewFile(0), Writer;
    PCHAR View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);

    ok_view(View, First, 'a');
    Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    View[0] = 'X';
    View[0x4000] = 'X';
    Put(Writer, First, Mode->Length, 'B');
    ok_view(View, 0, 'X');
    ok_view(View, First, 'B');
    ok_view(View, Last, 'B');
    ok_view(View, Last + 1, 'a');
    ok_view(View, 0x4000, 'X');
    Holds(Name, 0, 'X', Mode->Name);
    Holds(Name, First, 'B', Mode->Name);

    View[First + 1] = 'Y';
    View[0x4001] = 'Y';
    Holds(Name, First + 1, 'Y', Mode->Name);
    Holds(Name, 0x4001, 'Y', Mode->Name);
    Put(Writer, First, Mode->Length, 'C');
    ok_view(View, First + 1, 'C');
    ok(FlushViewOfFile(View, 0), "%s: FlushViewOfFile failed: %lu\n", Mode->Name, GetLastError());
    ok_view(View, First + 1, 'C');
    View[Last + 1] = 'Z';
    UnmapViewOfFile(View);
    Holds(Name, 0, 'X', Mode->Name);
    Holds(Name, First, 'C', Mode->Name);
    Holds(Name, First + 1, 'C', Mode->Name);
    Holds(Name, Last, 'C', Mode->Name);
    Holds(Name, Last + 1, 'Z', Mode->Name);
    CloseHandle(Writer);
    CloseHandle(File);
    Holds(OtherName, First, 'C', Mode->Name);
    Holds(OtherName, Last + 1, 'Z', Mode->Name);
    Holds(OtherName, 0x4001, 'Y', Mode->Name);
}

static VOID
TestOtherViews(_In_ const WRITE_MODE *Mode)
{
    DWORD First = Mode->Offset;
    HANDLE File = NewFile(0), Writer;
    PCHAR Reader = MapFile(File, PAGE_READONLY, FILE_MAP_READ), Private = MapFile(File, PAGE_WRITECOPY, FILE_MAP_COPY);

    ok_view(Reader, First, 'a');
    ok_view(Private, First, 'a');
    Private[0x4000] = 'P';
    CloseHandle(File);
    Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    Put(Writer, First, Mode->Length, 'B');
    Put(Writer, 0x4000, 0x1000, 'B');
    Put(Writer, FILE_BYTES, 0x1000, 'B');
    ok_view(Reader, First, 'B');
    ok_view(Reader, 0x4000, 'B');
    ok_view(Private, First, 'B');
    ok_view(Private, 0x4000, 'P');
    ok_view(Private, 0x4001, 'a');
    CloseHandle(Writer);
    UnmapViewOfFile(Private);
    UnmapViewOfFile(Reader);
    Holds(OtherName, 0x4000, 'B', Mode->Name);
    Holds(OtherName, FILE_BYTES, 'B', Mode->Name);
}

static BOOL
InWorkingSet(_In_ PVOID Address)
{
    static BOOL (WINAPI *Query)(HANDLE, PVOID, DWORD);
    struct
    {
        PVOID Address;
        ULONG_PTR Attributes;
    } Page = { Address, 0 };

    if (!Query)
        Query = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32QueryWorkingSetEx");
    ok(Query && Query(GetCurrentProcess(), &Page, sizeof(Page)), "K32QueryWorkingSetEx failed: %lu\n", GetLastError());
    return (BOOL)(Page.Attributes & 1);
}

static VOID
TestLockedPage(_In_ const WRITE_MODE *Mode)
{
    DWORD First = Mode->Offset;
    HANDLE File = NewFile(0), Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    PCHAR View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);

    ok(VirtualLock(View, 0x3000), "VirtualLock failed: %lu\n", GetLastError());
    View[0] = 'X';
    Put(Writer, First, Mode->Length, 'B');
    ok(InWorkingSet(View), "%s: the first locked page left the working set\n", Mode->Name);
    ok(InWorkingSet(View + First), "%s: the written locked page left the working set\n", Mode->Name);
    ok_view(View, 0, 'X');
    ok_view(View, First, Mode->Flags & FILE_FLAG_NO_BUFFERING ? 'a' : 'B');
    View[First + Mode->Length] = 'Y';
    ok(VirtualUnlock(View, 0x3000), "%s: VirtualUnlock failed: %lu\n", Mode->Name, GetLastError());
    UnmapViewOfFile(View);
    CloseHandle(Writer);
    CloseHandle(File);
    Holds(OtherName, 0, 'X', Mode->Name);
    Holds(OtherName, First, Mode->Flags & FILE_FLAG_NO_BUFFERING ? 'a' : 'B', Mode->Name);
    Holds(OtherName, First + Mode->Length, 'Y', Mode->Name);
}

static VOID
TestOwnMemory(_In_ const WRITE_MODE *Mode)
{
    HANDLE File = NewFile(0), Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    PCHAR View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);
    DWORD Written = 0;

    FillMemory(View + 0x4000, 0x1000, 'S');
    SetFilePointer(Writer, 0x1000, NULL, FILE_BEGIN);
    ok(WriteFile(Writer, View + 0x4000, 0x1000, &Written, NULL) && Written == 0x1000, "%s: WriteFile failed: %lu\n",
       Mode->Name, GetLastError());
    ok_view(View, 0x1000, 'S');
    ok_view(View, 0x1fff, 'S');
    ok_view(View, 0x2000, 'a');
    ok_view(View, 0x4000, 'S');
    UnmapViewOfFile(View);
    CloseHandle(Writer);
    CloseHandle(File);
    Holds(OtherName, 0x1000, 'S', Mode->Name);
    Holds(OtherName, 0x4000, 'S', Mode->Name);
}

static VOID
TestOtherClient(_In_ const WRITE_MODE *Mode)
{
    HANDLE File = NewFile(0), Writer, There;
    PCHAR View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);

    ok_view(View, 0x5000, 'a');
    View[0] = 'X';
    There = Open(OtherName, OPEN_EXISTING, Mode->Flags);
    Put(There, 0x5000, 0x1000, 'O');
    ok(FlushViewOfFile(View, 0), "%s: FlushViewOfFile failed: %lu\n", Mode->Name, GetLastError());
    Holds(OtherName, 0x5000, 'O', Mode->Name);
    Holds(OtherName, 0, 'X', Mode->Name);
    Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    Put(Writer, Mode->Offset, Mode->Length, 'B');
    ok_view(View, Mode->Offset, 'B');
    UnmapViewOfFile(View);
    CloseHandle(Writer);
    CloseHandle(There);
    CloseHandle(File);
    Holds(OtherName, 0, 'X', Mode->Name);
    Holds(OtherName, Mode->Offset, 'B', Mode->Name);
    Holds(OtherName, 0x5000, 'O', Mode->Name);
    Holds(OtherName, 0x5fff, 'O', Mode->Name);
}

static VOID
Child(_In_ DWORD Parent)
{
    WCHAR Text[64];
    HANDLE Ready, Go, File;
    PCHAR View;

    StringCchPrintfW(Text, _countof(Text), L"mapped-%lu-ready", Parent);
    Ready = OpenEventW(EVENT_ALL_ACCESS, FALSE, Text);
    StringCchPrintfW(Text, _countof(Text), L"mapped-%lu-go", Parent);
    Go = OpenEventW(EVENT_ALL_ACCESS, FALSE, Text);
    File = Open(Name, OPEN_EXISTING, 0);
    View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);
    CloseHandle(File);
    View[0] = 'X';
    SetEvent(Ready);
    WaitForSingleObject(Go, INFINITE);
    ok(View[0x1000] == 'B', "the other process sees '%c'\n", View[0x1000]);
    ok(View[0] == 'X', "the other process sees '%c'\n", View[0]);
    View[0x2000] = 'W';
    UnmapViewOfFile(View);
}

static VOID
TestTwoProcesses(_In_ const WRITE_MODE *Mode)
{
    WCHAR Text[64], Module[MAX_PATH], Command[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Ready, Go, Writer;

    CloseHandle(NewFile(0));
    StringCchPrintfW(Text, _countof(Text), L"mapped-%lu-ready", GetCurrentProcessId());
    Ready = CreateEventW(NULL, FALSE, FALSE, Text);
    StringCchPrintfW(Text, _countof(Text), L"mapped-%lu-go", GetCurrentProcessId());
    Go = CreateEventW(NULL, FALSE, FALSE, Text);
    GetModuleFileNameW(NULL, Module, _countof(Module));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" MappedFileCoherency child %lu", Module,
                     GetCurrentProcessId());
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Ready, INFINITE);
    Writer = Open(Name, OPEN_EXISTING, Mode->Flags);
    Put(Writer, 0x1000, 0x1000, 'B');
    Holds(Name, 0, 'X', Mode->Name);
    SetEvent(Go);
    winetest_wait_child_process(Process.hProcess);
    Holds(Name, 0x1000, 'B', Mode->Name);
    Holds(Name, 0x2000, 'W', Mode->Name);
    CloseHandle(Writer);
    Holds(OtherName, 0x1000, 'B', Mode->Name);
    Holds(OtherName, 0x2000, 'W', Mode->Name);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Ready);
    CloseHandle(Go);
}

static VOID
Cut(_In_ HANDLE File, _In_ DWORD Size, _In_ DWORD Error, _In_ PCSTR What)
{
    DWORD Found;

    SetFilePointer(File, Size, NULL, FILE_BEGIN);
    SetLastError(NO_ERROR);
    Found = SetEndOfFile(File) ? NO_ERROR : GetLastError();
    ok(Found == Error, "%s: SetEndOfFile(%lu) gave %lu\n", What, Size, Found);
}

static VOID
TestSize(_In_ BOOL Unmapped, _In_ DWORD MappedBytes)
{
    PCSTR What = Unmapped ? "a mapping without a view" : MappedBytes ? "a part mapped" : "a view";
    HANDLE File, Mapping, Second;
    FILE_ALLOCATION_INFO Allocation = { { { 0 } } };
    PCHAR View;
    DWORD Error;

    CloseHandle(NewFile(FILE_FLAG_NO_BUFFERING));
    File = Open(Name, OPEN_EXISTING, 0);
    Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, MappedBytes, NULL);
    View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0);
    ok(View != NULL, "mapping the file failed: %lu\n", GetLastError());
    if (View == NULL)
    {
        if (Mapping)
            CloseHandle(Mapping);
        CloseHandle(File);
        return;
    }
    View[5] = 'X';
    if (Unmapped)
        UnmapViewOfFile(View);
    else
        CloseHandle(Mapping);
    Second = Open(Name, OPEN_EXISTING, 0);
    Cut(Second, FILE_BYTES, NO_ERROR, What);
    Cut(Second, FILE_BYTES + 100, NO_ERROR, What);
    if (MappedBytes)
        Cut(Second, MappedBytes + 100, ERROR_USER_MAPPED_FILE, What);
    Cut(Second, 100, ERROR_USER_MAPPED_FILE, What);
    Cut(File, 100, ERROR_USER_MAPPED_FILE, What);
    Error = SetFileInformationByHandle(Second, FileAllocationInfo, &Allocation, sizeof(Allocation)) ? 0 : GetLastError();
    ok(Error == ERROR_USER_MAPPED_FILE, "%s: no allocation gave %lu\n", What, Error);
    CloseHandle(Second);
    Second = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, ANY_SHARE, NULL, TRUNCATE_EXISTING, 0, NULL);
    ok(Second == INVALID_HANDLE_VALUE && GetLastError() == ERROR_USER_MAPPED_FILE, "%s: TRUNCATE_EXISTING gave %lu\n", What,
       GetLastError());
    if (Second != INVALID_HANDLE_VALUE)
        CloseHandle(Second);
    ok(GetFileSize(File, NULL) == FILE_BYTES + 100, "%s: the file has %lu bytes\n", What, GetFileSize(File, NULL));
    Holds(Name, 5, 'X', What);
    Holds(OtherName, FILE_BYTES - 1, 'a', What);

    if (Unmapped)
        CloseHandle(Mapping);
    else
        UnmapViewOfFile(View);
    Cut(File, 100, NO_ERROR, "not mapped any more");
    ok(GetFileSize(File, NULL) == 100, "the file has %lu bytes\n", GetFileSize(File, NULL));
    Holds(Name, 5, 'X', "not mapped any more");
    CloseHandle(File);
}

static NTSTATUS
Replace(_In_ ULONG Disposition, _Out_ PULONG_PTR Information)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus = { { 0 } };
    UNICODE_STRING Path;
    HANDLE File;
    NTSTATUS Status;

    *Information = 0;
    if (!RtlDosPathNameToNtPathName_U(Name, &Path, NULL, NULL))
        return STATUS_OBJECT_PATH_INVALID;
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&File, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                          ANY_SHARE, Disposition, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    RtlFreeUnicodeString(&Path);
    if (NT_SUCCESS(Status))
    {
        *Information = IoStatus.Information;
        CloseHandle(File);
    }
    return Status;
}

static const struct
{
    ULONG Disposition;
    ULONG Information;
} Replacements[] =
{
    { FILE_SUPERSEDE, FILE_SUPERSEDED },
    { FILE_OVERWRITE, FILE_OVERWRITTEN },
    { FILE_OVERWRITE_IF, FILE_OVERWRITTEN },
};

static VOID
TestReplace(_In_ ULONG Index, _In_ BOOL Unmapped)
{
    ULONG Disposition = Replacements[Index].Disposition;
    HANDLE File = NewFile(0), Mapping;
    ULONG_PTR Information;
    NTSTATUS Status;
    PCHAR View;

    Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    ok(Mapping != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
    View = MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0);
    ok(View != NULL && View[5] == 'a', "MapViewOfFile failed: %lu\n", GetLastError());
    if (Unmapped)
        UnmapViewOfFile(View);
    else
        CloseHandle(Mapping);

    Status = Replace(Disposition, &Information);
    ok(Status == STATUS_USER_MAPPED_FILE, "disposition %lu, view %d: status %lx\n", Disposition, !Unmapped, Status);
    ok(GetFileSize(File, NULL) == FILE_BYTES, "disposition %lu, view %d: the file has %lu bytes\n", Disposition, !Unmapped,
       GetFileSize(File, NULL));
    Holds(Name, FILE_BYTES - 1, 'a', "not replaced");

    if (Unmapped)
        CloseHandle(Mapping);
    else
        UnmapViewOfFile(View);
    Status = Replace(Disposition, &Information);
    ok(Status == STATUS_SUCCESS, "disposition %lu, not mapped any more: status %lx\n", Disposition, Status);
    ok(Information == Replacements[Index].Information, "disposition %lu gave %Iu\n", Disposition, (size_t)Information);
    ok(GetFileSize(File, NULL) == 0, "disposition %lu: the file has %lu bytes\n", Disposition, GetFileSize(File, NULL));
    Put(File, 0, 100, 'n');
    Holds(Name, 99, 'n', "replaced");
    CloseHandle(File);
}

static volatile LONG StopMapping;

static DWORD WINAPI
MapAndUnmap(_In_ PVOID Context)
{
    volatile CHAR *View;
    HANDLE Mapping;

    while (!StopMapping)
    {
        Mapping = CreateFileMappingW(Context, NULL, PAGE_READONLY, 0, 0, NULL);
        View = Mapping ? MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
        if (View)
        {
            (void)View[0];
            UnmapViewOfFile((PVOID)View);
        }
        if (Mapping)
            CloseHandle(Mapping);
    }
    return 0;
}

/* The view of the other thread comes and goes: the file is replaced or cut as a whole, or stays as it is */
static VOID
TestPassingViews(VOID)
{
    HANDLE File = NewFile(0), Thread;
    ULONG i, Refused = 0, Torn = 0, Other = 0;
    ULONG_PTR Information;
    NTSTATUS Status;
    DWORD Size;

    StopMapping = FALSE;
    Thread = CreateThread(NULL, 0, MapAndUnmap, File, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    for (i = 0; i < 1000 && Thread; i++)
    {
        BOOL CutFile = i % 4 == 3;
        BOOL Done;

        Put(File, 0, FILE_BYTES, 'a' + i % 26);
        if (CutFile)
        {
            SetFilePointer(File, 100, NULL, FILE_BEGIN);
            Done = SetEndOfFile(File);
            if (!Done && GetLastError() != ERROR_USER_MAPPED_FILE)
                Other++;
        }
        else
        {
            Status = Replace(Replacements[i % 4].Disposition, &Information);
            Done = NT_SUCCESS(Status);
            if (!Done && Status != STATUS_USER_MAPPED_FILE)
                Other++;
        }
        Refused += !Done;
        Size = GetFileSize(File, NULL);
        if (Size != (Done ? (CutFile ? 100 : 0) : FILE_BYTES))
            Torn++;
        if (Size)
        {
            SetFilePointer(File, Size - 1, NULL, FILE_BEGIN);
            if (!ReadFile(File, Buffer, 1, &Size, NULL) || Size != 1 || Buffer[0] != (CHAR)('a' + i % 26))
                Torn++;
        }
    }
    StopMapping = TRUE;
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    trace("%lu of %lu changes refused\n", Refused, i);
    ok(Torn == 0, "%lu changes left a file of a wrong size or with wrong data\n", Torn);
    ok(Other == 0, "%lu changes failed for another reason\n", Other);
    CloseHandle(File);
}

static VOID
TestCancelledDelete(VOID)
{
    static const WRITE_MODE Cancelled = { "cancelled delete" }, *Mode = &Cancelled;
    FILE_DISPOSITION_INFO Disposition = { TRUE };
    HANDLE File, Second;
    PCHAR View;

    CloseHandle(NewFile(0));
    File = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE | DELETE, ANY_SHARE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    ok(SetFileInformationByHandle(File, FileDispositionInfo, &Disposition, sizeof(Disposition)), "delete: %lu\n", GetLastError());
    Disposition.DeleteFile = FALSE;
    ok(SetFileInformationByHandle(File, FileDispositionInfo, &Disposition, sizeof(Disposition)), "cancel: %lu\n", GetLastError());
    Second = Open(Name, OPEN_EXISTING, 0);
    View = MapFile(File, PAGE_READWRITE, FILE_MAP_WRITE);
    View[0] = 'X';
    Holds(Name, 0, 'X', Mode->Name);
    Put(Second, 1, 1, 'Y');
    ok_view(View, 1, 'Y');
    UnmapViewOfFile(View);
    CloseHandle(Second);
    CloseHandle(File);
    Holds(OtherName, 0, 'X', Mode->Name);
    Holds(OtherName, 1, 'Y', Mode->Name);
}

START_TEST(MappedFileCoherency)
{
    WCHAR Folder[MAX_PATH], Other[MAX_PATH];
    DWORD Parent = 0, Owner;
    ULONG i;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "child"))
        Parent = strtoul(Arguments[3], NULL, 10);
    Owner = Parent ? Parent : GetCurrentProcessId();
    if (!GetEnvironmentVariableW(FOLDER_ENV, Folder, _countof(Folder)))
        GetTempPathW(_countof(Folder), Folder);
    if (!GetEnvironmentVariableW(OTHER_ENV, Other, _countof(Other)))
        StringCchCopyW(Other, _countof(Other), Folder);
    StringCchPrintfW(Name, _countof(Name), L"%s\\apitest-mapped-%lu.tmp", Folder, Owner);
    StringCchPrintfW(OtherName, _countof(OtherName), L"%s\\apitest-mapped-%lu.tmp", Other, Owner);
    if (Parent)
    {
        Child(Parent);
        return;
    }
    Buffer = VirtualAlloc(NULL, FILE_BYTES, MEM_COMMIT, PAGE_READWRITE);

    for (i = 0; i < _countof(Modes); i++)
    {
        TestWrite(&Modes[i]);
        TestOtherViews(&Modes[i]);
        TestLockedPage(&Modes[i]);
        TestOwnMemory(&Modes[i]);
        TestOtherClient(&Modes[i]);
        TestTwoProcesses(&Modes[i]);
    }
    TestSize(FALSE, 0);
    TestSize(TRUE, 0);
    TestSize(FALSE, 0x2000);
    for (i = 0; i < _countof(Replacements); i++)
    {
        TestReplace(i, FALSE);
        TestReplace(i, TRUE);
    }
    TestPassingViews();
    TestCancelledDelete();
    ok(DeleteFileW(Name), "DeleteFileW failed: %lu\n", GetLastError());
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
