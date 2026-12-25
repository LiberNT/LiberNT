/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the access, sharing and inheritance of the handles OpenFile returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum _OPEN_STAMP
{
    StampUntouched,
    StampFile,
    StampZero,
    StampOther,
} OPEN_STAMP;

typedef struct _OPEN_MODE_TEST
{
    UINT Style;
    BOOL Opened;
    BOOL Read;
    BOOL Write;
    BOOL OtherRead;
    BOOL OtherWrite;
    BOOL OtherDelete;
    BOOL Inherit;
    DWORD Size;
    WORD ErrCode;
    BYTE FixedDisk;
    OPEN_STAMP Stamp;
} OPEN_MODE_TEST;

typedef enum _OPEN_TARGET
{
    TargetFile,
    TargetMissing,
    TargetFolder,
    TargetReopen,
    TargetLong,
    TargetVerify,
    TargetVerifyChanged,
    TargetVerifyNoBytes,
    TargetVerifyNoPath,
    TargetVerifyNoStamp,
} OPEN_TARGET;

typedef enum _OPEN_RESULT
{
    ResultError,
    ResultZero,
    ResultOne,
    ResultHandle,
} OPEN_RESULT;

typedef enum _OPEN_PATH
{
    PathUntouched,
    PathTarget,
    PathOther,
} OPEN_PATH;

typedef struct _OPEN_OPERATION_TEST
{
    UINT Style;
    OPEN_TARGET Target;
    OPEN_RESULT Result;
    DWORD Error;
    BYTE Size;
    WORD ErrCode;
    BYTE FixedDisk;
    OPEN_PATH Path;
    BOOL Exists;
    OPEN_STAMP Stamp;
} OPEN_OPERATION_TEST;

static CHAR Base[MAX_PATH];
static CHAR Item[MAX_PATH];
static CHAR Missing[MAX_PATH];
static CHAR Long[MAX_PATH];

static BOOL
SetItemTime(VOID)
{
    SYSTEMTIME System = { 2001, 1, 1, 1, 10, 20, 30, 0 };
    FILETIME Time;
    HANDLE Handle;
    BOOL Set;

    if (!SystemTimeToFileTime(&System, &Time))
        return FALSE;
    Handle = CreateFileA(Item, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Set = SetFileTime(Handle, NULL, NULL, &Time);
    CloseHandle(Handle);
    return Set;
}

static BOOL
MakeItem(VOID)
{
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Made;

    DeleteFileA(Item);
    Handle = CreateFileA(Item, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, "xyz", 3, &Written, NULL) && Written == 3;
    if (Handle != INVALID_HANDLE_VALUE)
        Made = CloseHandle(Handle) && Made;
    ok(Made, "%s was not made: %lu\n", Item, GetLastError());
    return Made;
}

static OPEN_STAMP
ReadStamp(PCSTR Target, const OFSTRUCT *Open)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WORD Date, Time;

    if (Open->Reserved1 == 0xA5A5 && Open->Reserved2 == 0xA5A5)
        return StampUntouched;
    if (!Open->Reserved1 && !Open->Reserved2)
        return StampZero;
    if (GetFileAttributesExA(Target, GetFileExInfoStandard, &Data) &&
        FileTimeToDosDateTime(&Data.ftLastWriteTime, &Date, &Time) && Open->Reserved1 == Date &&
        Open->Reserved2 == Time)
    {
        return StampFile;
    }
    return StampOther;
}

static BOOL
OtherOpen(DWORD Access)
{
    HANDLE Handle;

    Handle = CreateFileA(Item, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(Handle);
    return TRUE;
}

static VOID
CheckHandle(ULONG Index, const OPEN_MODE_TEST *Test, HANDLE Handle)
{
    CHAR Byte;
    DWORD Done, Flags = 0;
    BOOL Read, Write;

    Read = ReadFile(Handle, &Byte, 1, &Done, NULL);
    ok(Read == Test->Read, "%lu: read %d\n", Index, Read);
    Write = WriteFile(Handle, "w", 1, &Done, NULL);
    ok(Write == Test->Write, "%lu: write %d\n", Index, Write);
    ok(OtherOpen(GENERIC_READ) == Test->OtherRead, "%lu: other read %d\n", Index, OtherOpen(GENERIC_READ));
    ok(OtherOpen(GENERIC_WRITE) == Test->OtherWrite, "%lu: other write %d\n", Index, OtherOpen(GENERIC_WRITE));
    ok(OtherOpen(DELETE) == Test->OtherDelete, "%lu: other delete %d\n", Index, OtherOpen(DELETE));
    ok(GetHandleInformation(Handle, &Flags), "%lu: handle information error %lu\n", Index, GetLastError());
    ok(((Flags & HANDLE_FLAG_INHERIT) != 0) == Test->Inherit, "%lu: inherit %d\n", Index,
       (Flags & HANDLE_FLAG_INHERIT) != 0);
}

static VOID
TestOperations(VOID)
{
    static const OPEN_OPERATION_TEST Tests[] =
    {
        { OF_PARSE, TargetFile, ResultZero, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampZero },
        { OF_PARSE, TargetMissing, ResultZero, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, FALSE, StampZero },
        { OF_EXIST, TargetFile, ResultOne, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          0xA5, PathTarget, TRUE, StampUntouched },
        { OF_EXIST, TargetMissing, ResultError, ERROR_FILE_NOT_FOUND, 0xA5, ERROR_FILE_NOT_FOUND,
          0xA5, PathTarget, FALSE, StampUntouched },
        { OF_EXIST, TargetFolder, ResultError, ERROR_ACCESS_DENIED, 0xA5, ERROR_ACCESS_DENIED,
          0xA5, PathTarget, TRUE, StampUntouched },
        { OF_EXIST | OF_SHARE_EXCLUSIVE, TargetFile, ResultOne, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          0xA5, PathTarget, TRUE, StampUntouched },
        { OF_DELETE, TargetFile, ResultOne, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          0xA5, PathTarget, FALSE, StampUntouched },
        { OF_DELETE, TargetMissing, ResultError, ERROR_FILE_NOT_FOUND, 0xA5, ERROR_FILE_NOT_FOUND,
          0xA5, PathTarget, FALSE, StampUntouched },
        { OF_READ, TargetMissing, ResultError, ERROR_FILE_NOT_FOUND, 0xA5, ERROR_FILE_NOT_FOUND,
          0xA5, PathTarget, FALSE, StampUntouched },
        { OF_READ, TargetFolder, ResultError, ERROR_ACCESS_DENIED, 0xA5, ERROR_ACCESS_DENIED,
          0xA5, PathTarget, TRUE, StampUntouched },
        { OF_READ | OF_REOPEN, TargetReopen, ResultHandle, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampFile },
        { OF_CREATE, TargetMissing, ResultHandle, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampFile },
        { OF_EXIST, TargetLong, ResultError, ERROR_INVALID_DATA, 0xA5, ERROR_INVALID_DATA,
          0xA5, PathUntouched, FALSE, StampUntouched },
        { OF_READ | OF_VERIFY, TargetFile, ResultError, ERROR_SUCCESS, 0xA5, ERROR_SUCCESS,
          0xA5, PathUntouched, TRUE, StampUntouched },
        { OF_READ | OF_VERIFY, TargetVerify, ResultError, ERROR_FILE_NOT_FOUND, sizeof(OFSTRUCT), ERROR_FILE_NOT_FOUND,
          TRUE, PathOther, TRUE, StampFile },
        { OF_READ | OF_VERIFY | OF_REOPEN, TargetVerify, ResultHandle, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampFile },
        { OF_READ | OF_VERIFY, TargetVerifyChanged, ResultError, ERROR_FILE_NOT_FOUND, sizeof(OFSTRUCT),
          ERROR_FILE_NOT_FOUND, TRUE, PathOther, TRUE, StampOther },
        { OF_READ | OF_VERIFY | OF_REOPEN, TargetVerifyChanged, ResultError, ERROR_SUCCESS, sizeof(OFSTRUCT),
          ERROR_SUCCESS, TRUE, PathTarget, TRUE, StampOther },
        { OF_READ | OF_REOPEN, TargetVerifyChanged, ResultHandle, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampFile },
        { OF_READ | OF_VERIFY, TargetVerifyNoBytes, ResultHandle, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampFile },
        { OF_READ | OF_VERIFY, TargetVerifyNoPath, ResultError, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathUntouched, TRUE, StampFile },
        { OF_READ | OF_VERIFY, TargetVerifyNoStamp, ResultError, ERROR_SUCCESS, sizeof(OFSTRUCT), ERROR_SUCCESS,
          TRUE, PathTarget, TRUE, StampUntouched },
        { OF_CREATE | OF_EXIST, TargetFile, ResultOne, ERROR_ALREADY_EXISTS, sizeof(OFSTRUCT), ERROR_ALREADY_EXISTS,
          0xA5, PathTarget, TRUE, StampUntouched },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        OFSTRUCT Open;
        PCSTR Name;
        PCSTR Target;
        HFILE File;
        OPEN_RESULT Result;
        DWORD Error;
        OPEN_PATH Path;
        OPEN_STAMP Stamp;
        CHAR Untouched[OFS_MAXPATHNAME];

        if (!MakeItem())
            break;
        DeleteFileA(Missing);
        memset(&Open, 0xA5, sizeof(Open));
        memset(Untouched, 0xA5, sizeof(Untouched));
        switch (Tests[Index].Target)
        {
            case TargetMissing:
                Name = Target = Missing;
                break;
            case TargetFolder:
                Name = Target = Base;
                break;
            case TargetLong:
                Name = Target = Long;
                break;
            case TargetVerify:
            case TargetVerifyChanged:
                Target = Item;
                Name = Missing;
                File = OpenFile(Item, &Open, OF_READ);
                ok(File != HFILE_ERROR, "%lu: first open error %lu\n", Index, GetLastError());
                if (File != HFILE_ERROR)
                    CloseHandle((HANDLE)(LONG_PTR)File);
                if (Tests[Index].Target == TargetVerifyChanged)
                    ok(SetItemTime(), "%lu: time error %lu\n", Index, GetLastError());
                break;
            case TargetVerifyNoBytes:
            case TargetVerifyNoPath:
            case TargetVerifyNoStamp:
                Target = Name = Item;
                File = OpenFile(Item, &Open, OF_READ);
                ok(File != HFILE_ERROR, "%lu: first open error %lu\n", Index, GetLastError());
                if (File != HFILE_ERROR)
                    CloseHandle((HANDLE)(LONG_PTR)File);
                if (Tests[Index].Target == TargetVerifyNoBytes)
                    Open.cBytes = 0xA5;
                else if (Tests[Index].Target == TargetVerifyNoPath)
                    memset(Open.szPathName, 0xA5, sizeof(Open.szPathName));
                else
                    Open.Reserved1 = Open.Reserved2 = 0xA5A5;
                break;
            case TargetReopen:
                Target = Item;
                Name = Missing;
                strcpy(Open.szPathName, Item);
                break;
            default:
                Name = Target = Item;
                break;
        }
        SetLastError(0xdeadbeef);
        File = OpenFile(Name, &Open, Tests[Index].Style);
        Error = GetLastError();
        Result = File == HFILE_ERROR ? ResultError : File == 0 ? ResultZero : File == 1 ? ResultOne : ResultHandle;
        ok(Result == Tests[Index].Result, "%lu: result %d\n", Index, Result);
        ok(Error == Tests[Index].Error, "%lu: error %lu\n", Index, Error);
        ok(Open.cBytes == Tests[Index].Size, "%lu: cBytes 0x%x\n", Index, Open.cBytes);
        ok(Open.nErrCode == Tests[Index].ErrCode, "%lu: nErrCode 0x%x\n", Index, Open.nErrCode);
        ok(Open.fFixedDisk == Tests[Index].FixedDisk, "%lu: fFixedDisk 0x%x\n", Index, Open.fFixedDisk);
        Path = !memcmp(Open.szPathName, Untouched, sizeof(Untouched)) ? PathUntouched :
               !lstrcmpiA(Open.szPathName, Target) ? PathTarget : PathOther;
        ok(Path == Tests[Index].Path, "%lu: path %d '%.*s'\n", Index, Path, OFS_MAXPATHNAME, Open.szPathName);
        if (Result == ResultHandle)
            ok(CloseHandle((HANDLE)(LONG_PTR)File), "%lu: close error %lu\n", Index, GetLastError());
        ok((GetFileAttributesA(Target) != INVALID_FILE_ATTRIBUTES) == Tests[Index].Exists, "%lu: exists %d\n",
           Index, GetFileAttributesA(Target) != INVALID_FILE_ATTRIBUTES);
        Stamp = ReadStamp(Target, &Open);
        ok(Stamp == Tests[Index].Stamp, "%lu: stamp %d\n", Index, Stamp);
    }
    DeleteFileA(Missing);
}

START_TEST(OpenFileModes)
{
    static const OPEN_MODE_TEST Tests[] =
    {
        { OF_READ, TRUE, TRUE, FALSE, TRUE, TRUE, FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_WRITE, TRUE, FALSE, TRUE, TRUE, TRUE, FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READWRITE, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READ | OF_SHARE_EXCLUSIVE, TRUE, TRUE, FALSE, FALSE, FALSE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READ | OF_SHARE_DENY_WRITE, TRUE, TRUE, FALSE, TRUE, FALSE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READ | OF_SHARE_DENY_READ, TRUE, TRUE, FALSE, FALSE, TRUE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READ | OF_SHARE_DENY_NONE, TRUE, TRUE, FALSE, TRUE, TRUE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READWRITE | OF_SHARE_DENY_WRITE, TRUE, TRUE, TRUE, TRUE, FALSE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_READWRITE | OF_SHARE_EXCLUSIVE, TRUE, TRUE, TRUE, FALSE, FALSE,
          FALSE, FALSE, 3, ERROR_SUCCESS, TRUE, StampFile },
        { OF_CREATE, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, FALSE, 0, ERROR_ALREADY_EXISTS, TRUE, StampFile },
        { OF_CREATE | OF_READ, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, FALSE, 0, ERROR_ALREADY_EXISTS, TRUE, StampFile },
        { OF_CREATE | OF_WRITE, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, FALSE, 0, ERROR_ALREADY_EXISTS, TRUE, StampFile },
        { OF_CREATE | OF_READWRITE | OF_SHARE_EXCLUSIVE, TRUE, TRUE, TRUE, FALSE, FALSE, FALSE, FALSE, 0,
          ERROR_ALREADY_EXISTS, TRUE, StampFile },
        { OF_CREATE | OF_SHARE_DENY_WRITE, TRUE, TRUE, TRUE, TRUE, FALSE,
          FALSE, FALSE, 0, ERROR_ALREADY_EXISTS, TRUE, StampFile },
        { OF_CREATE | OF_SHARE_DENY_NONE, TRUE, TRUE, TRUE, TRUE, TRUE,
          FALSE, FALSE, 0, ERROR_ALREADY_EXISTS, TRUE, StampFile },
    };
    CHAR Temp[MAX_PATH];
    DWORD Length;
    ULONG Index;

    Length = GetTempPathA(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) || !GetTempFileNameA(Temp, "ofm", 0, Base) || !DeleteFileA(Base) ||
        !CreateDirectoryA(Base, NULL))
    {
        ok(0, "The test folder was not made: %lu\n", GetLastError());
        return;
    }
    if (_snprintf(Item, ARRAYSIZE(Item), "%s\\item.txt", Base) < 0 ||
        _snprintf(Missing, ARRAYSIZE(Missing), "%s\\missing.txt", Base) < 0)
    {
        ok(0, "The item path is too long\n");
        RemoveDirectoryA(Base);
        return;
    }
    Item[ARRAYSIZE(Item) - 1] = ANSI_NULL;
    Missing[ARRAYSIZE(Missing) - 1] = ANSI_NULL;
    if (_snprintf(Long, ARRAYSIZE(Long), "%s\\%0150d.txt", Base, 0) < 0)
        Long[0] = ANSI_NULL;
    Long[ARRAYSIZE(Long) - 1] = ANSI_NULL;
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        WIN32_FILE_ATTRIBUTE_DATA Data;
        OFSTRUCT Open;
        HFILE File;

        if (!MakeItem())
            break;
        memset(&Open, 0xA5, sizeof(Open));
        File = OpenFile(Item, &Open, Tests[Index].Style);
        ok((File != HFILE_ERROR) == Tests[Index].Opened, "%lu: opened %d, error %lu\n", Index, File != HFILE_ERROR,
           GetLastError());
        if (File == HFILE_ERROR)
            continue;
        ok(Open.cBytes == sizeof(Open), "%lu: cBytes %u\n", Index, Open.cBytes);
        ok(Open.nErrCode == Tests[Index].ErrCode, "%lu: nErrCode %u\n", Index, Open.nErrCode);
        ok(!lstrcmpiA(Open.szPathName, Item), "%lu: path '%s'\n", Index, Open.szPathName);
        ok(Open.fFixedDisk == Tests[Index].FixedDisk, "%lu: fFixedDisk 0x%x\n", Index, Open.fFixedDisk);
        ok(ReadStamp(Item, &Open) == Tests[Index].Stamp, "%lu: stamp %d\n", Index, ReadStamp(Item, &Open));
        if (GetFileAttributesExA(Item, GetFileExInfoStandard, &Data))
            ok(Data.nFileSizeLow == Tests[Index].Size, "%lu: size %lu\n", Index, Data.nFileSizeLow);
        else
            ok(0, "%lu: attributes error %lu\n", Index, GetLastError());
        CheckHandle(Index, &Tests[Index], (HANDLE)(LONG_PTR)File);
        ok(CloseHandle((HANDLE)(LONG_PTR)File), "%lu: close error %lu\n", Index, GetLastError());
    }
    TestOperations();
    DeleteFileA(Item);
    ok(RemoveDirectoryA(Base), "%s was not removed: %lu\n", Base, GetLastError());
}
