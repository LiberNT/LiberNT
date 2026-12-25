/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The accounts of a logon session: its own user, and what that user's Credential Manager holds
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * CredRead leaves the password out of a domain credential, as Windows does; only the authentication packages see
 * it. The engine is in their place here and reads the store of advapi32 (cred.c) itself.
 */
#define WIN32_NO_STATUS
#include <windows.h>
#include <ndk/cmfuncs.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <stdio.h>

#include "smbc.h"
#include "logon.h"

#define SMBC_STORE_KEY         L"Software\\Wine\\Credential Manager"
#define SMBC_STORE_KEY_LENGTH  8

typedef struct _SMBC_CRYPT_STRING {
    DWORD Length;
    DWORD MaximumLength;
    PUCHAR Buffer;
} SMBC_CRYPT_STRING;

NTSTATUS WINAPI SystemFunction032(SMBC_CRYPT_STRING *Data, const SMBC_CRYPT_STRING *Key);

static BOOL
SmbcStoreUtf8(PCWSTR Text, int Chars, char *Utf8, int Size)
{
    int Length = Chars == 0 ? 0 : WideCharToMultiByte(CP_UTF8, 0, Text, Chars, Utf8, Size - 1, NULL, NULL);

    Utf8[Length] = 0;
    return Length != 0 || Chars == 0;
}

/* the account's strings into Record; User may name a domain */
BOOL
SmbcStoreSetRecord(PCWSTR Server, PCWSTR User, PCWSTR Password, int PasswordChars, SMBC_CRED_RECORD *Record)
{
    char Name[SMBC_LOGON_USER_CHARS * 3];

    RtlZeroMemory(Record, sizeof(*Record));
    return SmbcStoreUtf8(Server, (int)wcslen(Server), Record->Server, sizeof(Record->Server)) &&
           SmbcStoreUtf8(User, (int)wcslen(User), Name, sizeof(Name)) &&
           SmbcStoreUtf8(Password, PasswordChars, (char *)Record->Password, sizeof(Record->Password)) &&
           SmbcCredSetAccount(Record, Name);
}

/* a session without a user of its own (the services) has the empty name: an anonymous logon */
BOOL
SmbcStoreOwnAccount(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record)
{
    PSECURITY_LOGON_SESSION_DATA Data = NULL;
    BOOL Known;

    RtlZeroMemory(Record, sizeof(*Record));
    if (LsaGetLogonSessionData((PLUID)LogonId, &Data) != 0 || Data == NULL)
        return FALSE;
    Known = Data->UserName.Buffer != NULL &&
            SmbcStoreUtf8(Server, (int)wcslen(Server), Record->Server, sizeof(Record->Server)) &&
            SmbcStoreUtf8(Data->UserName.Buffer, Data->UserName.Length / sizeof(WCHAR), Record->User,
                          sizeof(Record->User));
    LsaFreeReturnBuffer(Data);
    return Known;
}

BOOL
SmbcStoreLogonEnded(const LUID *LogonId)
{
    static const LUID System = SYSTEM_LUID;
    PSECURITY_LOGON_SESSION_DATA Data = NULL;
    NTSTATUS Status;

    /* those of the system and of the services never do, and the LSA has no data of them */
    if (LogonId->HighPart == 0 && LogonId->LowPart <= System.LowPart)
        return FALSE;
    Status = LsaGetLogonSessionData((PLUID)LogonId, &Data);
    if (Data != NULL)
        LsaFreeReturnBuffer(Data);
    return Status == (NTSTATUS)0xC000005F; /* STATUS_NO_SUCH_LOGON_SESSION */
}

/* A user can make a key of their own a link to one of another user, which this service may open */
static BOOL
SmbcStoreIsOf(HKEY Key, PCWSTR Sid)
{
    struct { KEY_NAME_INFORMATION Information; WCHAR Rest[768]; } Name;
    WCHAR User[256];
    ULONG Length;

    RtlZeroMemory(&Name, sizeof(Name));
    if (_snwprintf(User, ARRAYSIZE(User), L"\\REGISTRY\\USER\\%ls\\", Sid) < 0 ||
        !NT_SUCCESS(NtQueryKey(Key, KeyNameInformation, &Name, sizeof(Name) - sizeof(WCHAR), &Length)))
        return FALSE;
    return _wcsnicmp(Name.Information.Name, User, wcslen(User)) == 0;
}

static HKEY
SmbcStoreOpen(const LUID *LogonId)
{
    PSECURITY_LOGON_SESSION_DATA Data = NULL;
    WCHAR Path[256];
    PWSTR Sid = NULL;
    HKEY Key = NULL;

    if (LsaGetLogonSessionData((PLUID)LogonId, &Data) != 0 || Data == NULL)
        return NULL;
    if (Data->Sid != NULL && ConvertSidToStringSidW(Data->Sid, &Sid))
    {
        _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%ls\\" SMBC_STORE_KEY, Sid);
        Path[ARRAYSIZE(Path) - 1] = 0;
        if (RegOpenKeyExW(HKEY_USERS, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
            Key = NULL;
        else if (!SmbcStoreIsOf(Key, Sid))
        {
            RegCloseKey(Key);
            Key = NULL;
        }
        LocalFree(Sid);
    }
    LsaFreeReturnBuffer(Data);
    return Key;
}

/* the domain credential the user saved for the server */
BOOL
SmbcStoreFind(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record)
{
    WCHAR Name[SMBC_MAX_NAME + 16], User[SMBC_LOGON_USER_CHARS], Password[SMBC_LOGON_PASSWORD_CHARS];
    UCHAR KeyData[SMBC_STORE_KEY_LENGTH];
    DWORD KeySize = sizeof(KeyData), UserSize = sizeof(User) - sizeof(WCHAR), PasswordSize = sizeof(Password), Type;
    SMBC_CRYPT_STRING Data, Key;
    HKEY Store = SmbcStoreOpen(LogonId), Entry;
    BOOL Found = FALSE;

    if (Store == NULL)
        return FALSE;
    RtlZeroMemory(User, sizeof(User));
    _snwprintf(Name, ARRAYSIZE(Name) - 1, L"DomPasswd: %ls", Server);
    Name[ARRAYSIZE(Name) - 1] = 0;
    if (RegOpenKeyExW(Store, Name, 0, KEY_READ, &Entry) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(Entry, L"UserName", NULL, &Type, (LPBYTE)User, &UserSize) == ERROR_SUCCESS &&
            Type == REG_SZ &&
            RegQueryValueExW(Entry, L"Password", NULL, &Type, (LPBYTE)Password, &PasswordSize) == ERROR_SUCCESS &&
            Type == REG_BINARY && PasswordSize % sizeof(WCHAR) == 0 &&
            RegQueryValueExW(Store, L"EncryptionKey", NULL, &Type, KeyData, &KeySize) == ERROR_SUCCESS &&
            Type == REG_BINARY && KeySize == sizeof(KeyData))
        {
            Key.Length = Key.MaximumLength = sizeof(KeyData);
            Key.Buffer = KeyData;
            Data.Length = Data.MaximumLength = PasswordSize;
            Data.Buffer = (PUCHAR)Password;
            SystemFunction032(&Data, &Key);
            Found = SmbcStoreSetRecord(Server, User, Password, PasswordSize / sizeof(WCHAR), Record);
        }
        RegCloseKey(Entry);
    }
    RegCloseKey(Store);
    SecureZeroMemory(Password, sizeof(Password));
    SecureZeroMemory(KeyData, sizeof(KeyData));
    return Found;
}
