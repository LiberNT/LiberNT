/*
 * PROJECT:     LiberNT Previous Versions Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The versions of a file or folder that its server keeps
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <stdlib.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>
#include <winnls.h>
#include <winnetwk.h>
#include <strsafe.h>

#include "versions.h"

/* MS-SMB2 2.2.31 and 2.2.32.2; no SDK header has them, and DeviceIoControl does not take it to the file system */
#define SRV_ENUMERATE_SNAPSHOTS 0x00144064
#define TOKEN_LENGTH            24
#define ANSWER_MAX              0x10000
#define PATH_CHARS              0x7FFF

typedef struct
{
    ULONG Count;
    ULONG Returned;
    ULONG Bytes;
    WCHAR Names[2];
} SNAPSHOTS;

C_ASSERT(sizeof(SNAPSHOTS) == 16);

static PVOID
Allocate(_In_ SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

static VOID
Free(_In_opt_ PVOID Memory)
{
    if (Memory != NULL)
        HeapFree(GetProcessHeap(), 0, Memory);
}

/* the path of a file as \\server\share\path; the length of \\server\share, or 0 */
static SIZE_T
ServerPath(_In_ PCWSTR Path, _Out_writes_(PATH_CHARS) PWSTR Buffer)
{
    DWORD Size = PATH_CHARS * sizeof(WCHAR);
    PVOID Universal = NULL;
    HRESULT Result = E_FAIL;
    PWSTR End;

    Buffer[0] = 0;
    if (Path[0] == L'\\' && Path[1] == L'\\')
    {
        Result = StringCchCopyW(Buffer, PATH_CHARS, Path);
    }
    else
    {
        Universal = Allocate(Size);
        if (Universal != NULL && WNetGetUniversalNameW(Path, UNIVERSAL_NAME_INFO_LEVEL, Universal, &Size) == NO_ERROR)
            Result = StringCchCopyW(Buffer, PATH_CHARS, ((LPUNIVERSAL_NAME_INFOW)Universal)->lpUniversalName);
        Free(Universal);
    }
    if (FAILED(Result) || wcslen(Buffer) < 3 || Buffer[2] == L'?' || Buffer[2] == L'.')
        return 0;
    End = wcschr(Buffer + 2, L'\\');
    if (End == NULL || End[1] == 0)
        return 0;
    End = wcschr(End + 1, L'\\');
    return End != NULL ? (SIZE_T)(End - Buffer) : wcslen(Buffer);
}

static DWORD
AskServer(_In_ PCWSTR Path, _Outptr_result_maybenull_ SNAPSHOTS **Answer)
{
    DWORD Size = sizeof(SNAPSHOTS), Error = NO_ERROR;
    IO_STATUS_BLOCK Iosb = { 0 };
    SNAPSHOTS *Snapshots;
    HANDLE File;

    *Answer = NULL;
    File = CreateFileW(Path, FILE_READ_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    for (;;)
    {
        Snapshots = Allocate(Size);
        if (Snapshots == NULL)
            Error = ERROR_NOT_ENOUGH_MEMORY;
        else
            Error = RtlNtStatusToDosError(NtFsControlFile(File, NULL, NULL, NULL, &Iosb, SRV_ENUMERATE_SNAPSHOTS, NULL, 0,
                                                          Snapshots, Size));
        if (Error == NO_ERROR && Iosb.Information < FIELD_OFFSET(SNAPSHOTS, Names))
            Error = ERROR_INVALID_DATA;
        if (Error != NO_ERROR)
            break;
        /* a Windows server looks for new snapshots only when it is asked for the size first */
        if (Snapshots->Returned == 0 && Snapshots->Count != 0 && Snapshots->Bytes <= ANSWER_MAX &&
            Size < FIELD_OFFSET(SNAPSHOTS, Names) + Snapshots->Bytes)
        {
            Size = FIELD_OFFSET(SNAPSHOTS, Names) + Snapshots->Bytes;
            Free(Snapshots);
            continue;
        }
        Snapshots->Bytes = min(Snapshots->Bytes, (ULONG)Iosb.Information - FIELD_OFFSET(SNAPSHOTS, Names));
        *Answer = Snapshots;
        Snapshots = NULL;
        break;
    }
    Free(Snapshots);
    CloseHandle(File);
    return Error;
}

static BOOL
TokenTime(_In_reads_(TOKEN_LENGTH) PCWSTR Token, _Out_ PFILETIME Time)
{
    static const BYTE Starts[] = { 5, 10, 13, 16, 19, 22 };
    SYSTEMTIME Fields = { 0 };
    WORD Values[_countof(Starts)];
    ULONG i;

    if (CompareStringOrdinal(Token, 5, L"@GMT-", 5, TRUE) != CSTR_EQUAL)
        return FALSE;
    for (i = 0; i < _countof(Starts); i++)
        Values[i] = (WORD)wcstoul(Token + Starts[i], NULL, 10);
    Fields.wYear = Values[0];
    Fields.wMonth = Values[1];
    Fields.wDay = Values[2];
    Fields.wHour = Values[3];
    Fields.wMinute = Values[4];
    Fields.wSecond = Values[5];
    return SystemTimeToFileTime(&Fields, Time);
}

static int __cdecl
NewestFirst(const void *First, const void *Second)
{
    return -wcscmp(*(const PCWSTR *)First, *(const PCWSTR *)Second);
}

static BOOL
SameContents(_In_ const WIN32_FILE_ATTRIBUTE_DATA *First, _In_ const WIN32_FILE_ATTRIBUTE_DATA *Second)
{
    return CompareFileTime(&First->ftLastWriteTime, &Second->ftLastWriteTime) == 0 &&
           First->nFileSizeLow == Second->nFileSizeLow && First->nFileSizeHigh == Second->nFileSizeHigh;
}

VOID
VersionsFree(PVERSION Versions, ULONG Count)
{
    while (Count != 0)
        Free(Versions[--Count].Path);
    Free(Versions);
}

DWORD
VersionsList(PCWSTR Path, PVERSION *Versions, PULONG Count)
{
    WIN32_FILE_ATTRIBUTE_DATA Last, Data;
    SNAPSHOTS *Snapshots = NULL;
    PCWSTR *Tokens = NULL, Token, End;
    ULONG Found = 0, Kept = 0, i;
    PVERSION List = NULL;
    SIZE_T Root, Chars;
    PWSTR Full;
    DWORD Error;

    *Versions = NULL;
    *Count = 0;
    Full = Allocate(PATH_CHARS * sizeof(WCHAR));
    if (Full == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Root = ServerPath(Path, Full);
    if (Root == 0)
        Error = ERROR_NOT_SUPPORTED;
    else if (!GetFileAttributesExW(Full, GetFileExInfoStandard, &Last))
        Error = GetLastError();
    else
        Error = AskServer(Full, &Snapshots);
    if (Error != NO_ERROR)
        goto Done;

    End = Snapshots->Names + Snapshots->Bytes / sizeof(WCHAR);
    Found = Snapshots->Bytes / sizeof(WCHAR) / (TOKEN_LENGTH + 1);
    Tokens = Allocate((Found + 1) * sizeof(*Tokens));
    List = Allocate((Found + 1) * sizeof(*List));
    if (Tokens == NULL || List == NULL)
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    Found = 0;
    for (Token = Snapshots->Names; End - Token > TOKEN_LENGTH && Token[TOKEN_LENGTH] == 0; Token += TOKEN_LENGTH + 1)
        Tokens[Found++] = Token;
    qsort((void *)Tokens, Found, sizeof(*Tokens), NewestFirst);

    Chars = wcslen(Full) + TOKEN_LENGTH + 2;
    for (i = 0; i < Found; i++)
    {
        PVERSION Version = &List[Kept];

        if (!TokenTime(Tokens[i], &Version->Time))
            continue;
        Version->Path = Allocate(Chars * sizeof(WCHAR));
        if (Version->Path == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            goto Done;
        }
        StringCchPrintfW(Version->Path, Chars, L"%.*s\\%s%s", (int)Root, Full, Tokens[i], Full + Root);
        if (GetFileAttributesExW(Version->Path, GetFileExInfoStandard, &Data) &&
            !((Data.dwFileAttributes ^ Last.dwFileAttributes) & FILE_ATTRIBUTE_DIRECTORY))
        {
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                Kept++;
                continue;
            }
            if (!SameContents(&Data, &Last))
            {
                Version->Time = Data.ftLastWriteTime;
                Last = Data;
                Kept++;
                continue;
            }
        }
        Free(Version->Path);
        Version->Path = NULL;
    }

Done:
    if (Error == NO_ERROR)
    {
        *Versions = List;
        *Count = Kept;
    }
    else
    {
        VersionsFree(List, List != NULL ? Kept : 0);
    }
    Free((PVOID)Tokens);
    Free(Snapshots);
    Free(Full);
    return Error;
}
