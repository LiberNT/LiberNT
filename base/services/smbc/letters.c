/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive letters in the DOS devices of one logon session
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <sddl.h>
#include <ntsecapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <stdio.h>
#include <wchar.h>
#include <assert.h>
#include "mapping_control.h"
#include "mapping_record.h"
#include "letters.h"

#define SMBC_LETTERS_LOGONS       L"\\Sessions\\0\\DosDevices"
#define SMBC_LETTERS_GLOBAL       L"\\GLOBAL??"
#define SMBC_LETTER_PATH_CHARS    64
#define SMBC_LETTER_TARGET_CHARS  1024
#define SMBC_LETTER_SECURITY_CHARS 256
/* everybody reads where a letter of the machine leads, as with those of DefineDosDevice */
#define SMBC_LETTER_SECURITY      L"D:(A;;GA;;;SY)(A;;0x20001;;;WD)"
/* the letter of a logon belongs to its user, who could not announce it otherwise; as on Windows 11 */
#define SMBC_LETTER_USER_SECURITY L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;%ls)"

static BOOL
LetterIsOfMachine(const LUID *LogonId)
{
    static const LUID System = SYSTEM_LUID;

    return LogonId->HighPart == System.HighPart && LogonId->LowPart == System.LowPart;
}

static VOID
LetterPath(const LUID *LogonId, PCWSTR Local, WCHAR Path[SMBC_LETTER_PATH_CHARS])
{
    int Length;

    assert(Local[0] >= L'A' && Local[0] <= L'Z' && Local[1] == L':' && Local[2] == 0);
    if (LetterIsOfMachine(LogonId))
        Length = _snwprintf(Path, SMBC_LETTER_PATH_CHARS, SMBC_LETTERS_GLOBAL L"\\%s", Local);
    else
        Length = _snwprintf(Path, SMBC_LETTER_PATH_CHARS, SMBC_LETTERS_LOGONS L"\\%08x-%08x\\%s", LogonId->HighPart,
                            LogonId->LowPart, Local);
    assert(Length > 0 && Length < SMBC_LETTER_PATH_CHARS);
}

static NTSTATUS
LetterOpen(PCWSTR Path, ACCESS_MASK Access, PHANDLE Link)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenSymbolicLinkObject(Link, Access, &Attributes);
}

static NTSTATUS
LetterQuery(HANDLE Link, WCHAR Target[SMBC_LETTER_TARGET_CHARS])
{
    UNICODE_STRING Text;
    NTSTATUS Status;

    Text.Buffer = Target;
    Text.Length = 0;
    Text.MaximumLength = (SMBC_LETTER_TARGET_CHARS - 1) * sizeof(WCHAR);
    Status = NtQuerySymbolicLinkObject(Link, &Text, NULL);
    Target[NT_SUCCESS(Status) ? Text.Length / sizeof(WCHAR) : 0] = 0;
    return Status;
}

static BOOL
LetterSecurity(const LUID *LogonId, WCHAR Text[SMBC_LETTER_SECURITY_CHARS])
{
    PSECURITY_LOGON_SESSION_DATA Data = NULL;
    PWSTR User = NULL;
    int Length = -1;

    if (LetterIsOfMachine(LogonId))
    {
        wcscpy(Text, SMBC_LETTER_SECURITY);
        return TRUE;
    }
    if (LsaGetLogonSessionData((PLUID)LogonId, &Data) != 0 || Data == NULL)
        return FALSE;
    if (Data->Sid != NULL && ConvertSidToStringSidW(Data->Sid, &User))
    {
        Length = _snwprintf(Text, SMBC_LETTER_SECURITY_CHARS, SMBC_LETTER_USER_SECURITY, User);
        assert(Length > 0 && Length < SMBC_LETTER_SECURITY_CHARS);
        LocalFree(User);
    }
    LsaFreeReturnBuffer(Data);
    return Length > 0;
}

DWORD
SmbcLetterDefine(const LUID *LogonId, PCWSTR Local, PCWSTR Target)
{
    PSECURITY_DESCRIPTOR Security;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name, Text;
    WCHAR Path[SMBC_LETTER_PATH_CHARS], Access[SMBC_LETTER_SECURITY_CHARS];
    HANDLE Link;
    NTSTATUS Status;

    if (!LetterSecurity(LogonId, Access))
        return ERROR_NO_SUCH_LOGON_SESSION;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Access, SDDL_REVISION_1, &Security, NULL))
        return GetLastError();
    LetterPath(LogonId, Local, Path);
    RtlInitUnicodeString(&Name, Path);
    RtlInitUnicodeString(&Text, Target);
    /* the kernel takes permanent links away with the logon they belong to */
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_PERMANENT, NULL, Security);
    Status = NtCreateSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &Attributes, &Text);
    LocalFree(Security);
    if (Status == STATUS_OBJECT_NAME_COLLISION)
        return ERROR_ALREADY_ASSIGNED;
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    NtClose(Link);
    return NO_ERROR;
}

DWORD
SmbcLetterRemove(const LUID *LogonId, PCWSTR Local, PCWSTR Target)
{
    WCHAR Path[SMBC_LETTER_PATH_CHARS], Current[SMBC_LETTER_TARGET_CHARS];
    HANDLE Link;
    NTSTATUS Status;

    LetterPath(LogonId, Local, Path);
    Status = LetterOpen(Path, DELETE | SYMBOLIC_LINK_QUERY, &Link);
    if (NT_SUCCESS(Status))
    {
        Status = LetterQuery(Link, Current);
        if (NT_SUCCESS(Status))
            Status = _wcsicmp(Current, Target) == 0 ? NtMakeTemporaryObject(Link) : STATUS_OBJECT_NAME_NOT_FOUND;
        NtClose(Link);
    }
    return NT_SUCCESS(Status) ? NO_ERROR : RtlNtStatusToDosError(Status);
}

BOOL
SmbcLetterIsUsed(const LUID *LogonId, PCWSTR Local)
{
    static const LUID System = SYSTEM_LUID;
    WCHAR Path[SMBC_LETTER_PATH_CHARS];
    NTSTATUS Status;
    HANDLE Link;

    LetterPath(LogonId, Local, Path);
    Status = LetterOpen(Path, SYMBOLIC_LINK_QUERY, &Link);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND)
    {
        LetterPath(&System, Local, Path);
        Status = LetterOpen(Path, SYMBOLIC_LINK_QUERY, &Link);
    }
    if (NT_SUCCESS(Status))
        NtClose(Link);
    return Status != STATUS_OBJECT_NAME_NOT_FOUND && Status != STATUS_OBJECT_PATH_NOT_FOUND;
}

static VOID
LettersOfLogon(const LUID *LogonId, PSMBC_LETTER_FOUND Found)
{
    WCHAR Local[] = L"A:", Path[SMBC_LETTER_PATH_CHARS], Target[SMBC_LETTER_TARGET_CHARS];
    NTSTATUS Status;
    HANDLE Link;

    for (; Local[0] <= L'Z'; Local[0]++)
    {
        LetterPath(LogonId, Local, Path);
        if (!NT_SUCCESS(LetterOpen(Path, SYMBOLIC_LINK_QUERY, &Link)))
            continue;
        Status = LetterQuery(Link, Target);
        NtClose(Link);
        if (NT_SUCCESS(Status))
            Found(LogonId, Local, Target);
    }
}

VOID
SmbcLettersEnumerate(PSMBC_LETTER_FOUND Found)
{
    union
    {
        OBJECT_DIRECTORY_INFORMATION Entry;
        BYTE Bytes[512];
    } Buffer;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    LUID LogonId = SYSTEM_LUID;
    HANDLE Directory;
    ULONG Context = 0, High, Low, Chars;
    PCWSTR Text;
    BOOLEAN Restart = TRUE;

    LettersOfLogon(&LogonId, Found);
    RtlInitUnicodeString(&Name, SMBC_LETTERS_LOGONS);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenDirectoryObject(&Directory, DIRECTORY_QUERY, &Attributes)))
        return;
    while (NtQueryDirectoryObject(Directory, &Buffer, sizeof(Buffer), TRUE, Restart, &Context, NULL) == STATUS_SUCCESS)
    {
        Restart = FALSE;
        Chars = Buffer.Entry.Name.Length / sizeof(WCHAR);
        Text = Buffer.Entry.Name.Buffer;
        if (Chars != 17 || Text[8] != L'-' || !SmbcMappingGetHexadecimal(Text, &High) ||
            !SmbcMappingGetHexadecimal(Text + 9, &Low))
            continue;
        LogonId.HighPart = (LONG)High;
        LogonId.LowPart = Low;
        LettersOfLogon(&LogonId, Found);
    }
    NtClose(Directory);
}
