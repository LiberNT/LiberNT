/*
 * PROJECT:     LiberNT TakeOwn
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Makes the user or the administrators the owner of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <winnls.h>
#include <wincon.h>
#include <winuser.h>
#include <accctrl.h>
#include <aclapi.h>
#include <lmcons.h>

#include "resource.h"

#define TAKEOWN_TOOL L"TAKEOWN"

enum
{
    OptionHelp,
    OptionSystem,
    OptionUser,
    OptionPassword,
    OptionFile,
    OptionAdministrators,
    OptionRecurse,
    OptionAnswer,
    OptionSkipLinks,
    OptionCount
};

static const PCWSTR Answers[] = { L"Y", L"N" };

static CMD_OPTION Options[OptionCount] =
{
    [OptionHelp] = { L"/?", CmdOptionSwitch },
    [OptionSystem] = { L"/S", CmdOptionValue },
    [OptionUser] = { L"/U", CmdOptionValue },
    [OptionPassword] = { L"/P", CmdOptionOptionalValue },
    [OptionFile] = { L"/F", CmdOptionValue },
    [OptionAdministrators] = { L"/A", CmdOptionSwitch },
    [OptionRecurse] = { L"/R", CmdOptionSwitch },
    [OptionAnswer] = { L"/D", CmdOptionValue, Answers, ARRAYSIZE(Answers) },
    [OptionSkipLinks] = { L"/SKIPSL", CmdOptionSwitch }
};

typedef struct _FOLDER_ID
{
    const struct _FOLDER_ID *Parent;
    DWORD Volume;
    DWORD IndexHigh;
    DWORD IndexLow;
} FOLDER_ID, *PFOLDER_ID;

static union
{
    TOKEN_USER User;
    BYTE Bytes[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
} Token;

static BYTE Administrators[SECURITY_MAX_SID_SIZE];
static WCHAR UserName[DNLEN + UNLEN + 260];
static BOOL Cancelled, Failed;
static ULONG DoneCount;

static int
Fail(_In_ UINT Message)
{
    CmdPrintResource(STD_ERROR_HANDLE, Message);
    return 1;
}

static int
FailSystem(_In_ DWORD Error)
{
    CmdPrintSystemError(Error);
    return 1;
}

static DWORD
ReadIdentity(VOID)
{
    static const PCWSTR Privileges[] = { SE_TAKE_OWNERSHIP_NAME, SE_RESTORE_NAME };
    WCHAR Name[UNLEN + 1], Domain[256];
    DWORD NameSize = ARRAYSIZE(Name), DomainSize = ARRAYSIZE(Domain), Size = sizeof(Administrators), Index;
    DWORD Error = ERROR_SUCCESS;
    TOKEN_PRIVILEGES State;
    SID_NAME_USE Use;
    HANDLE Handle;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &Handle))
        return GetLastError();
    State.PrivilegeCount = 1;
    State.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    for (Index = 0; Index < ARRAYSIZE(Privileges); ++Index)
    {
        if (LookupPrivilegeValueW(NULL, Privileges[Index], &State.Privileges[0].Luid))
            AdjustTokenPrivileges(Handle, FALSE, &State, 0, NULL, NULL);
    }
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, (PSID)Administrators, &Size) ||
        !GetTokenInformation(Handle, TokenUser, &Token, sizeof(Token), &Size) ||
        !LookupAccountSidW(NULL, Token.User.User.Sid, Name, &NameSize, Domain, &DomainSize, &Use))
    {
        Error = GetLastError();
    }
    CloseHandle(Handle);
    if (Error == ERROR_SUCCESS)
    {
        _snwprintf(UserName, ARRAYSIZE(UserName), L"%s\\%s", Domain, Name);
        UserName[ARRAYSIZE(UserName) - 1] = UNICODE_NULL;
    }
    return Error;
}

static PWSTR
JoinPath(_In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    size_t Length = wcslen(Folder);
    PWSTR Path = malloc((Length + wcslen(Name) + 2) * sizeof(WCHAR));

    if (!Path)
        ExitProcess(FailSystem(ERROR_NOT_ENOUGH_MEMORY));
    wcscpy(Path, Folder);
    if (Length && Path[Length - 1] != L'\\')
        wcscat(Path, L"\\");
    wcscat(Path, Name);
    return Path;
}

static VOID
TakeFile(_In_ PCWSTR Path)
{
    BOOL Group = Options[OptionAdministrators].Present;
    DWORD Error;

    Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
                                  Group ? (PSID)Administrators : Token.User.User.Sid, NULL, NULL, NULL);
    if (Error == ERROR_SUCCESS)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, Group ? IDS_OWNER_ADMINS : IDS_OWNER_USER, Path, UserName);
        ++DoneCount;
        return;
    }
    Failed = TRUE;
    if (Error == ERROR_SHARING_VIOLATION)
        CmdPrintResource(STD_ERROR_HANDLE, IDS_IN_USE, Path);
    else if (Error == ERROR_ACCESS_DENIED)
        CmdPrintResource(STD_ERROR_HANDLE, IDS_DENIED, Path);
    else
        CmdPrintSystemError(Error);
}

static WCHAR
ReadAnswer(VOID)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    WCHAR Answer = UNICODE_NULL, Next;
    CHAR Byte;
    DWORD Mode, Read;

    for (;;)
    {
        if (GetConsoleMode(Input, &Mode))
        {
            if (!ReadConsoleW(Input, &Next, 1, &Read, NULL) || !Read)
                return UNICODE_NULL;
        }
        else
        {
            if (!ReadFile(Input, &Byte, 1, &Read, NULL) || !Read)
                return Answer;
            Next = (UCHAR)Byte;
        }
        if (Next == L'\n')
            return Answer;
        if (!Answer && Next > L' ')
            Answer = towupper(Next);
    }
}

static BOOL
MayReplacePermissions(_In_ PCWSTR Folder)
{
    WCHAR Answer;

    if (Options[OptionAnswer].Present)
        return Options[OptionAnswer].Choice == 0;
    do
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_ASK, Folder);
        Answer = ReadAnswer();
    } while (Answer && Answer != L'Y' && Answer != L'N' && Answer != L'C');
    if (!Answer)
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    Cancelled = !Answer || Answer == L'C';
    return Answer == L'Y';
}

static DWORD
ReplacePermissions(_In_ PCWSTR Folder)
{
    EXPLICIT_ACCESSW Access = { GENERIC_ALL, SET_ACCESS, SUB_CONTAINERS_AND_OBJECTS_INHERIT };
    DWORD Error;
    PACL Acl;

    Access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Access.Trustee.TrusteeType = TRUSTEE_IS_USER;
    Access.Trustee.ptstrName = (PWSTR)Token.User.User.Sid;
    Error = SetEntriesInAclW(1, &Access, NULL, &Acl);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SetNamedSecurityInfoW((PWSTR)Folder, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, Acl, NULL);
    LocalFree(Acl);
    return Error;
}

static HANDLE
OpenFolder(_In_ PCWSTR Folder, _In_ PCWSTR Pattern, _Out_ WIN32_FIND_DATAW *Data)
{
    PWSTR Path = JoinPath(Folder, Pattern);
    HANDLE Find = FindFirstFileW(Path, Data);
    DWORD Error = GetLastError();

    free(Path);
    SetLastError(Error);
    return Find;
}

/* A link below itself would never end */
static BOOL
IsNewFolder(_In_ PCWSTR Folder, _Inout_ PFOLDER_ID Id)
{
    BY_HANDLE_FILE_INFORMATION Information;
    const FOLDER_ID *Parent;
    HANDLE Handle;
    BOOL Known;

    Handle = CreateFileW(Folder, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return TRUE;
    Known = GetFileInformationByHandle(Handle, &Information);
    CloseHandle(Handle);
    if (!Known)
        return TRUE;
    Id->Volume = Information.dwVolumeSerialNumber;
    Id->IndexHigh = Information.nFileIndexHigh;
    Id->IndexLow = Information.nFileIndexLow;
    for (Parent = Id->Parent; Parent; Parent = Parent->Parent)
    {
        if (Parent->Volume == Id->Volume && Parent->IndexHigh == Id->IndexHigh && Parent->IndexLow == Id->IndexLow)
            return FALSE;
    }
    return TRUE;
}

static BOOL
IsDots(_In_ PCWSTR Name)
{
    return Name[0] == L'.' && (!Name[1] || (Name[1] == L'.' && !Name[2]));
}

static DWORD
TakeFolder(_In_ PCWSTR Folder, _In_ PCWSTR Pattern, _In_opt_ const FOLDER_ID *Parent)
{
    FOLDER_ID Id = { Parent };
    WIN32_FIND_DATAW Data;
    DWORD Error;
    HANDLE Find;
    PWSTR Path;

    if (Parent && !IsNewFolder(Folder, &Id))
        return ERROR_SUCCESS;
    Find = OpenFolder(Folder, L"*", &Data);
    Error = Find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (Error == ERROR_ACCESS_DENIED && Options[OptionRecurse].Present)
    {
        if (!MayReplacePermissions(Folder))
            return ERROR_SUCCESS;
        Error = ReplacePermissions(Folder);
        if (Error != ERROR_SUCCESS)
        {
            CmdPrintSystemError(Error);
            Failed = TRUE;
            return ERROR_SUCCESS;
        }
        Find = OpenFolder(Folder, L"*", &Data);
        Error = Find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    }
    if (Error != ERROR_SUCCESS)
        return Error;
    FindClose(Find);
    if (!Parent)
        IsNewFolder(Folder, &Id);

    Find = OpenFolder(Folder, Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (IsDots(Data.cFileName))
                continue;
            Path = JoinPath(Folder, Data.cFileName);
            TakeFile(Path);
            free(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    if (!Options[OptionRecurse].Present)
        return ERROR_SUCCESS;

    Find = OpenFolder(Folder, L"*", &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return ERROR_SUCCESS;
    do
    {
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || IsDots(Data.cFileName) ||
            ((Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && Options[OptionSkipLinks].Present))
            continue;
        Path = JoinPath(Folder, Data.cFileName);
        Error = TakeFolder(Path, Pattern, &Id);
        if (Error != ERROR_SUCCESS)
        {
            CmdPrintSystemError(Error);
            Failed = TRUE;
        }
        free(Path);
    } while (!Cancelled && FindNextFileW(Find, &Data));
    FindClose(Find);
    return ERROR_SUCCESS;
}

static PWSTR
FullPath(_In_ PCWSTR Name)
{
    DWORD Size = GetFullPathNameW(Name, 0, NULL, NULL);
    PWSTR Path = Size ? malloc(Size * sizeof(WCHAR)) : NULL;

    if (Path && !GetFullPathNameW(Name, Size, Path, NULL))
    {
        free(Path);
        Path = NULL;
    }
    return Path;
}

static BOOL
HasPermissions(_In_ PCWSTR Path)
{
    WCHAR Root[MAX_PATH];
    DWORD Flags;

    return !GetVolumePathNameW(Path, Root, ARRAYSIZE(Root)) ||
           !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, NULL, 0) || (Flags & FILE_PERSISTENT_ACLS);
}

static int
TakePath(_Inout_ PWSTR Path)
{
    PWSTR Name = wcsrchr(Path, L'\\');
    DWORD Attributes, Error = ERROR_SUCCESS;
    BOOL Pattern;

    Name = Name ? Name + 1 : Path;
    Pattern = wcschr(Name, L'*') != NULL;
    if (wcspbrk(Path, L"?\""))
        return Fail(IDS_NOT_FOUND);
    if (!HasPermissions(Path))
        return Fail(IDS_NO_ACLS);

    if (Pattern)
    {
        PWSTR Folder = _wcsdup(Path);

        if (!Folder)
            return FailSystem(ERROR_NOT_ENOUGH_MEMORY);
        Folder[Name - Path] = UNICODE_NULL;
        if (Name - Path > 3)
            Folder[Name - Path - 1] = UNICODE_NULL;
        Error = TakeFolder(Folder, Name, NULL);
        free(Folder);
    }
    else
    {
        Attributes = GetFileAttributesW(Path);
        if (Attributes == INVALID_FILE_ATTRIBUTES)
        {
            Error = GetLastError();
            if (Error == ERROR_ACCESS_DENIED || Error == ERROR_SHARING_VIOLATION)
                Error = ERROR_SUCCESS;
        }
        else if (Options[OptionRecurse].Present && !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
        {
            return Fail(IDS_NOT_FOLDER);
        }
        if (Error == ERROR_SUCCESS)
            TakeFile(Path);
        if (Error == ERROR_SUCCESS && Options[OptionRecurse].Present)
            Error = TakeFolder(Path, L"*", NULL);
    }
    if (Error != ERROR_SUCCESS)
        return FailSystem(Error);
    if (!DoneCount && !Failed)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NONE);
        return 1;
    }
    return Failed;
}

static int
TakeRemotePath(_In_ PCWSTR System, _In_ PCWSTR File)
{
    size_t ShareLength = wcscspn(File, L"\\");
    WCHAR Connection[512];
    PWSTR Share, Path;
    DWORD Error;
    int Result;

    Share = _wcsdup(File);
    if (!Share)
        return FailSystem(ERROR_NOT_ENOUGH_MEMORY);
    Share[ShareLength] = UNICODE_NULL;
    Error = CmdConnect(System, Share, Options[OptionUser].Value, Options[OptionPassword].Value, Connection,
                       ARRAYSIZE(Connection));
    free(Share);
    if (Error != ERROR_SUCCESS)
        return FailSystem(Error);
    Path = JoinPath(Connection, File[ShareLength] ? File + ShareLength + 1 : L"");
    Result = TakePath(Path);
    free(Path);
    CmdDisconnect(Connection);
    return Result;
}

int
wmain(int Count, WCHAR **Arguments)
{
    PCWSTR System;
    PWSTR Path;
    DWORD Error;
    int Result;

    if (!CmdParseOptions(TAKEOWN_TOOL, Count, Arguments, Options, OptionCount, NULL))
        return 1;
    if (Options[OptionHelp].Present)
    {
        if (Count > 2)
            return !CmdFailSyntax(TAKEOWN_TOOL);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }
    if (!CmdCheckLogon(TAKEOWN_TOOL, &Options[OptionSystem], &Options[OptionUser], &Options[OptionPassword]))
        return 1;
    if (!Options[OptionFile].Present)
        return !CmdFailSyntax(TAKEOWN_TOOL);
    if (Options[OptionAnswer].Present && !Options[OptionRecurse].Present)
        return Fail(IDS_ANSWER_ALONE);

    Error = ReadIdentity();
    if (Error != ERROR_SUCCESS)
        return FailSystem(Error);
    System = Options[OptionSystem].Value;
    if (System && !CmdIsLocalSystem(System))
        return TakeRemotePath(System, Options[OptionFile].Value);
    if (System && Options[OptionUser].Present)
        CmdWarnLocalLogon();
    Path = FullPath(Options[OptionFile].Value);
    if (!Path)
        return FailSystem(GetLastError());
    Result = TakePath(Path);
    free(Path);
    return Result;
}
