/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which changes mark a file or a folder as not archived
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <winuser.h>
#include <winioctl.h>
#include <sddl.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>

#ifndef FSCTL_SET_ZERO_DATA
#define FSCTL_SET_ZERO_DATA CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 50, METHOD_BUFFERED, FILE_WRITE_DATA)
#endif

static WCHAR Base[MAX_PATH];
static WCHAR Item[MAX_PATH];
static WCHAR Other[MAX_PATH];
static WCHAR Inner[MAX_PATH];
static WCHAR Stream[MAX_PATH];
static WCHAR NewStream[MAX_PATH];
static PCWSTR Current;

static HANDLE
Open(PCWSTR Path, DWORD Access, DWORD Disposition)
{
    HANDLE Handle = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                Disposition, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    ok(Handle != INVALID_HANDLE_VALUE, "%ls: got %lu\n", Path, GetLastError());
    return Handle;
}

static BOOL
Write(PCWSTR Path, DWORD Disposition, PCSTR Text)
{
    HANDLE Handle = Open(Path, GENERIC_WRITE, Disposition);
    DWORD Written;
    BOOL Done = WriteFile(Handle, Text, (DWORD)strlen(Text), &Written, NULL);

    CloseHandle(Handle);
    return Done;
}

static BOOL
SetSize(LONG Size)
{
    HANDLE Handle = Open(Item, GENERIC_WRITE, OPEN_EXISTING);
    BOOL Done = SetFilePointer(Handle, Size, NULL, FILE_BEGIN) == (DWORD)Size && SetEndOfFile(Handle);

    CloseHandle(Handle);
    return Done;
}

static BOOL
Control(DWORD Code, PVOID Input, DWORD Length)
{
    HANDLE Handle = Open(Item, GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING);
    BYTE Output[256];
    DWORD Returned;
    BOOL Done = DeviceIoControl(Handle, Code, Input, Length, Output, sizeof(Output), &Returned, NULL);

    CloseHandle(Handle);
    return Done;
}

static BOOL
SetEa(BYTE ValueLength)
{
    struct { FILE_FULL_EA_INFORMATION Ea; CHAR Rest[16]; } Buffer = { { 0 } };
    HANDLE Handle = Open(Item, FILE_WRITE_EA | SYNCHRONIZE, OPEN_EXISTING);
    IO_STATUS_BLOCK Status;
    NTSTATUS Result;

    Buffer.Ea.EaNameLength = 4;
    Buffer.Ea.EaValueLength = ValueLength;
    memcpy(Buffer.Ea.EaName, "TEST\0value", 10);
    Result = NtSetEaFile(Handle, &Status, &Buffer, FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 5 + ValueLength);
    CloseHandle(Handle);
    return NT_SUCCESS(Result);
}

static BOOL
SetSecurity(PCWSTR Text, SECURITY_INFORMATION Information)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Done;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    Done = SetFileSecurityW(Item, Information, Descriptor);
    LocalFree(Descriptor);
    return Done;
}

static BOOL Nothing(VOID) { CloseHandle(Open(Item, GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING)); return TRUE; }
static BOOL NothingInFolder(VOID) { CloseHandle(Open(Item, GENERIC_READ, OPEN_EXISTING)); return TRUE; }
static BOOL WriteData(VOID) { return Write(Item, OPEN_EXISTING, "new"); }
static BOOL Overwrite(VOID) { return Write(Item, TRUNCATE_EXISTING, ""); }
static BOOL Grow(VOID) { return SetSize(100); }
static BOOL Shrink(VOID) { return SetSize(1); }
static BOOL KeepSize(VOID) { return SetSize(4); }
static BOOL SetDacl(VOID) { return SetSecurity(L"D:P(A;;FA;;;WD)", DACL_SECURITY_INFORMATION); }
static BOOL SetOwner(VOID) { return SetSecurity(L"O:BA", OWNER_SECURITY_INFORMATION); }
static BOOL AddEa(VOID) { return SetEa(5); }
static BOOL AddLink(VOID) { return CreateHardLinkW(Other, Item, NULL); }
static BOOL AddStream(VOID) { CloseHandle(Open(NewStream, GENERIC_WRITE, CREATE_NEW)); return TRUE; }
static BOOL WriteStream(VOID) { return Write(Stream, OPEN_EXISTING, "new"); }
static BOOL DeleteStream(VOID) { return DeleteFileW(Stream); }
static BOOL AddObjectId(VOID) { return Control(FSCTL_CREATE_OR_GET_OBJECT_ID, NULL, 0); }
static BOOL AddChild(VOID) { return CreateDirectoryW(Inner, NULL); }

static BOOL
SetTimes(VOID)
{
    HANDLE Handle = Open(Item, FILE_WRITE_ATTRIBUTES, OPEN_EXISTING);
    FILETIME Time = { 0, 0x1d00000 };
    BOOL Done = SetFileTime(Handle, &Time, &Time, &Time);

    CloseHandle(Handle);
    return Done;
}

static BOOL
Rename(VOID)
{
    Current = Other;
    return MoveFileW(Item, Other);
}

static BOOL
RenameCase(VOID)
{
    WCHAR Upper[MAX_PATH];

    wcscpy(Upper, Item);
    CharUpperW(wcsrchr(Upper, L'\\'));
    return MoveFileW(Item, Upper);
}

static BOOL
RemoveLink(VOID)
{
    return CreateHardLinkW(Other, Item, NULL) && SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL) && DeleteFileW(Other);
}

static BOOL
RemoveEa(VOID)
{
    return SetEa(5) && SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL) && SetEa(0);
}

static BOOL
Compress(VOID)
{
    USHORT Format = COMPRESSION_FORMAT_DEFAULT;

    return Control(FSCTL_SET_COMPRESSION, &Format, sizeof(Format));
}

static BOOL
MakeSparse(VOID)
{
    return Control(FSCTL_SET_SPARSE, NULL, 0);
}

static BOOL
ClearAttributes(HANDLE Handle)
{
    FILE_BASIC_INFO Information = { { { 0 } } };

    Information.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return SetFileInformationByHandle(Handle, FileBasicInfo, &Information, sizeof(Information));
}

static BOOL
WriteAround(BOOL WriteAgain)
{
    HANDLE Handle = Open(Item, GENERIC_WRITE, OPEN_EXISTING);
    DWORD Written;
    BOOL Done = WriteFile(Handle, "new", 3, &Written, NULL) && ClearAttributes(Handle) &&
                (!WriteAgain || WriteFile(Handle, "new", 3, &Written, NULL));

    CloseHandle(Handle);
    return Done;
}

typedef struct
{
    PCSTR Name;
    PCSTR Steps;
    DWORD Expected;
} SEQUENCE;

/* w: write, c: clear by path, C: clear by the writing handle, f: flush, t: set the write time by path,
 * T: set the write time by the writing handle */
static const SEQUENCE Sequences[] =
{
    { "cleared by path", "wc", FILE_ATTRIBUTE_ARCHIVE },
    { "cleared by path, flushed", "wcf", FILE_ATTRIBUTE_ARCHIVE },
    { "cleared by path between writes", "wcw", FILE_ATTRIBUTE_ARCHIVE },
    { "cleared by path between writes, flushed", "wcwf", FILE_ATTRIBUTE_ARCHIVE },
    { "cleared by handle", "wC", FILE_ATTRIBUTE_NORMAL },
    { "cleared by handle between writes", "wCw", FILE_ATTRIBUTE_ARCHIVE },
    { "cleared by path, then by handle", "wcC", FILE_ATTRIBUTE_NORMAL },
    { "cleared by handle, then by path", "wCc", FILE_ATTRIBUTE_NORMAL },
    { "cleared by path after a flush", "wfc", FILE_ATTRIBUTE_NORMAL },
    { "cleared by path before and after a flush", "wcfc", FILE_ATTRIBUTE_NORMAL },
    { "written again after a flush", "wfcw", FILE_ATTRIBUTE_ARCHIVE },
    { "time set by path", "wt", FILE_ATTRIBUTE_ARCHIVE },
    { "time set by path between writes", "wtw", FILE_ATTRIBUTE_ARCHIVE },
    { "time set by handle, then cleared by path", "wTc", FILE_ATTRIBUTE_NORMAL },
    { "cleared without a write", "c", FILE_ATTRIBUTE_NORMAL },
};

static VOID
CheckSequence(const SEQUENCE *Sequence, PCWSTR Path, DWORD Flags, PCSTR Kind)
{
    static const FILETIME OldTime = { 0, 0x1d00000 };
    static DECLSPEC_ALIGN(4096) CHAR Data[4096];
    WIN32_FILE_ATTRIBUTE_DATA Information = { 0 };
    BOOL Done, KeepsTime = FALSE;
    DWORD Attributes, Written;
    HANDLE Handle, Times;
    PCSTR Step;

    ok(Write(Item, CREATE_NEW, "data"), "got %lu\n", GetLastError());
    ok(Write(Stream, CREATE_NEW, "data"), "got %lu\n", GetLastError());
    ok(SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL), "got %lu\n", GetLastError());
    Times = Open(Item, FILE_WRITE_ATTRIBUTES, OPEN_EXISTING);
    ok(SetFileTime(Times, NULL, NULL, &OldTime), "got %lu\n", GetLastError());

    Handle = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, Flags, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    for (Step = Sequence->Steps; *Step; ++Step)
    {
        Done = FALSE;
        switch (*Step)
        {
            case 'w': Done = WriteFile(Handle, Data, sizeof(Data), &Written, NULL); KeepsTime = FALSE; break;
            case 'c': Done = SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL); break;
            case 'C': Done = ClearAttributes(Handle); break;
            case 'f': Done = FlushFileBuffers(Handle); break;
            case 't': Done = SetFileTime(Times, NULL, NULL, &OldTime); KeepsTime = TRUE; break;
            case 'T': Done = SetFileTime(Handle, NULL, NULL, &OldTime); KeepsTime = TRUE; break;
        }
        ok(Done, "%s, %s: step %c failed with %lu\n", Kind, Sequence->Name, *Step, GetLastError());
    }
    CloseHandle(Handle);
    CloseHandle(Times);

    Attributes = GetFileAttributesW(Item);
    ok(Attributes == Sequence->Expected, "%s, %s: the attributes are 0x%lx\n", Kind, Sequence->Name, Attributes);
    ok(GetFileAttributesExW(Item, GetFileExInfoStandard, &Information), "got %lu\n", GetLastError());
    if (Sequence->Steps[0] == 'w')
    {
        Done = !CompareFileTime(&Information.ftLastWriteTime, &OldTime);
        ok(Done == KeepsTime, "%s, %s: the write time is %s\n", Kind, Sequence->Name, Done ? "kept" : "new");
    }
    ok(DeleteFileW(Item), "got %lu\n", GetLastError());
}

static BOOL
ClearAfterGrowth(VOID)
{
    static CHAR Data[100000];
    HANDLE Handle = Open(Item, GENERIC_WRITE, OPEN_EXISTING);
    DWORD Written;
    BOOL Done = WriteFile(Handle, Data, sizeof(Data), &Written, NULL) && ClearAttributes(Handle);

    CloseHandle(Handle);
    return Done;
}

static BOOL
ZeroData(VOID)
{
    LARGE_INTEGER Range[2];

    Range[0].QuadPart = 0;
    Range[1].QuadPart = 2;
    return Control(FSCTL_SET_ZERO_DATA, Range, sizeof(Range));
}

static BOOL ClearAfterWrite(VOID) { return WriteAround(FALSE); }
static BOOL ClearBetweenWrites(VOID) { return WriteAround(TRUE); }

static BOOL
WriteKeepingTimes(VOID)
{
    HANDLE Handle = Open(Item, GENERIC_WRITE, OPEN_EXISTING);
    FILETIME Keep = { 0xffffffff, 0xffffffff };
    DWORD Written;
    BOOL Done = SetFileTime(Handle, NULL, &Keep, &Keep) && WriteFile(Handle, "new", 3, &Written, NULL);

    CloseHandle(Handle);
    return Done;
}

static BOOL
WriteMapped(VOID)
{
    HANDLE Handle = Open(Item, GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING);
    HANDLE Section = CreateFileMappingW(Handle, NULL, PAGE_READWRITE, 0, 0, NULL);
    PCHAR View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
    BOOL Done = View != NULL;

    if (View)
    {
        View[0] = 'n';
        Done = FlushViewOfFile(View, 0);
        UnmapViewOfFile(View);
    }
    CloseHandle(Section);
    CloseHandle(Handle);
    return Done;
}

static BOOL
RenameStream(VOID)
{
    struct { FILE_RENAME_INFO Info; WCHAR Rest[8]; } Buffer = { { 0 } };
    HANDLE Handle = Open(Stream, DELETE | SYNCHRONIZE, OPEN_EXISTING);
    BOOL Done;

    Buffer.Info.FileNameLength = 5 * sizeof(WCHAR);
    memcpy(Buffer.Info.FileName, L":next", 6 * sizeof(WCHAR));
    Done = SetFileInformationByHandle(Handle, FileRenameInfo, &Buffer, sizeof(Buffer));
    CloseHandle(Handle);
    return Done;
}

typedef struct
{
    PCSTR Name;
    BOOL (*Change)(VOID);
    DWORD Expected;
} CHANGE;

static const CHANGE FileChanges[] =
{
    { "open", Nothing, FILE_ATTRIBUTE_NORMAL },
    { "write", WriteData, FILE_ATTRIBUTE_ARCHIVE },
    { "overwrite", Overwrite, FILE_ATTRIBUTE_ARCHIVE },
    { "clear after write", ClearAfterWrite, FILE_ATTRIBUTE_NORMAL },
    { "clear between writes", ClearBetweenWrites, FILE_ATTRIBUTE_ARCHIVE },
    { "clear after growth", ClearAfterGrowth, FILE_ATTRIBUTE_NORMAL },
    { "zero data", ZeroData, FILE_ATTRIBUTE_ARCHIVE },
    { "write with kept times", WriteKeepingTimes, FILE_ATTRIBUTE_ARCHIVE },
    { "mapped write", WriteMapped, FILE_ATTRIBUTE_NORMAL },
    { "grow", Grow, FILE_ATTRIBUTE_ARCHIVE },
    { "shrink", Shrink, FILE_ATTRIBUTE_ARCHIVE },
    { "same size", KeepSize, FILE_ATTRIBUTE_ARCHIVE },
    { "times", SetTimes, FILE_ATTRIBUTE_NORMAL },
    { "permissions", SetDacl, FILE_ATTRIBUTE_ARCHIVE },
    { "owner", SetOwner, FILE_ATTRIBUTE_ARCHIVE },
    { "rename", Rename, FILE_ATTRIBUTE_ARCHIVE },
    { "rename case", RenameCase, FILE_ATTRIBUTE_ARCHIVE },
    { "add link", AddLink, FILE_ATTRIBUTE_ARCHIVE },
    { "remove link", RemoveLink, FILE_ATTRIBUTE_NORMAL },
    { "add stream", AddStream, FILE_ATTRIBUTE_ARCHIVE },
    { "write stream", WriteStream, FILE_ATTRIBUTE_ARCHIVE },
    { "delete stream", DeleteStream, FILE_ATTRIBUTE_ARCHIVE },
    { "rename stream", RenameStream, FILE_ATTRIBUTE_ARCHIVE },
    { "add EA", AddEa, FILE_ATTRIBUTE_ARCHIVE },
    { "remove EA", RemoveEa, FILE_ATTRIBUTE_ARCHIVE },
    { "object ID", AddObjectId, FILE_ATTRIBUTE_NORMAL },
    { "compress", Compress, FILE_ATTRIBUTE_COMPRESSED },
    { "sparse", MakeSparse, FILE_ATTRIBUTE_SPARSE_FILE },
};

static const CHANGE FolderChanges[] =
{
    { "open", NothingInFolder, FILE_ATTRIBUTE_DIRECTORY },
    { "times", SetTimes, FILE_ATTRIBUTE_DIRECTORY },
    { "permissions", SetDacl, FILE_ATTRIBUTE_DIRECTORY },
    { "owner", SetOwner, FILE_ATTRIBUTE_DIRECTORY },
    { "rename", Rename, FILE_ATTRIBUTE_DIRECTORY },
    { "rename case", RenameCase, FILE_ATTRIBUTE_DIRECTORY },
    { "add stream", AddStream, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE },
    { "write stream", WriteStream, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE },
    { "delete stream", DeleteStream, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE },
    { "rename stream", RenameStream, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE },
    { "add EA", AddEa, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE },
    { "object ID", AddObjectId, FILE_ATTRIBUTE_DIRECTORY },
    { "compress", Compress, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_COMPRESSED },
    { "add child", AddChild, FILE_ATTRIBUTE_DIRECTORY },
};

static VOID
CheckChange(const CHANGE *Change, BOOL Directory)
{
    PCSTR Kind = Directory ? "folder" : "file";
    WIN32_FIND_DATAW Data = { 0 };
    WIN32_FILE_ATTRIBUTE_DATA Information = { 0 };
    DWORD Attributes;
    HANDLE Find;

    Current = Item;
    if (Directory)
        ok(CreateDirectoryW(Item, NULL), "got %lu\n", GetLastError());
    else
        ok(Write(Item, CREATE_NEW, "data"), "got %lu\n", GetLastError());
    ok(Write(Stream, CREATE_NEW, "data"), "got %lu\n", GetLastError());
    ok(SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL), "got %lu\n", GetLastError());
    Attributes = GetFileAttributesW(Item);
    ok(Attributes == (Directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL), "got 0x%lx\n", Attributes);

    ok(Change->Change(), "%s, %s: got %lu\n", Kind, Change->Name, GetLastError());
    Attributes = GetFileAttributesW(Current);
    ok(Attributes == Change->Expected, "%s, %s: the attributes are 0x%lx\n", Kind, Change->Name, Attributes);
    Find = FindFirstFileW(Current, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    FindClose(Find);
    ok(Data.dwFileAttributes == Attributes, "%s, %s: the listed attributes are 0x%lx instead of 0x%lx\n", Kind,
       Change->Name, Data.dwFileAttributes, Attributes);

    ok(GetFileAttributesExW(Current, GetFileExInfoStandard, &Information), "got %lu\n", GetLastError());
    ok(!CompareFileTime(&Data.ftLastWriteTime, &Information.ftLastWriteTime), "%s, %s: the listed write time differs\n",
       Kind, Change->Name);
    ok(!CompareFileTime(&Data.ftCreationTime, &Information.ftCreationTime), "%s, %s: the listed creation time differs\n",
       Kind, Change->Name);

    RemoveDirectoryW(Inner);
    DeleteFileW(Other);
    if (Directory)
        ok(RemoveDirectoryW(Current), "got %lu\n", GetLastError());
    else if (Current == Item)
        ok(DeleteFileW(Item), "got %lu\n", GetLastError());
}

START_TEST(ArchiveAttribute)
{
    WCHAR Temp[MAX_PATH];
    ULONG Index;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetTempFileNameW(Temp, L"arc", 0, Base);
    DeleteFileW(Base);
    ok(CreateDirectoryW(Base, NULL), "got %lu\n", GetLastError());
    _snwprintf(Item, ARRAYSIZE(Item), L"%s\\item", Base);
    _snwprintf(Other, ARRAYSIZE(Other), L"%s\\other", Base);
    _snwprintf(Inner, ARRAYSIZE(Inner), L"%s\\inner", Item);
    _snwprintf(Stream, ARRAYSIZE(Stream), L"%s:stream", Item);
    _snwprintf(NewStream, ARRAYSIZE(NewStream), L"%s:new", Item);

    for (Index = 0; Index < ARRAYSIZE(FileChanges); ++Index)
        CheckChange(&FileChanges[Index], FALSE);
    for (Index = 0; Index < ARRAYSIZE(FolderChanges); ++Index)
        CheckChange(&FolderChanges[Index], TRUE);
    for (Index = 0; Index < ARRAYSIZE(Sequences); ++Index)
    {
        CheckSequence(&Sequences[Index], Item, 0, "file");
        CheckSequence(&Sequences[Index], Stream, 0, "stream");
        CheckSequence(&Sequences[Index], Item, FILE_FLAG_WRITE_THROUGH, "file, write through");
        CheckSequence(&Sequences[Index], Stream, FILE_FLAG_WRITE_THROUGH, "stream, write through");
        CheckSequence(&Sequences[Index], Item, FILE_FLAG_NO_BUFFERING, "file, no buffering");
        CheckSequence(&Sequences[Index], Stream, FILE_FLAG_NO_BUFFERING, "stream, no buffering");
    }
    ok(RemoveDirectoryW(Base), "got %lu\n", GetLastError());
}
