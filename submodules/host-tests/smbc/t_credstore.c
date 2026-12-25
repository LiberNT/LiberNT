/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB client takes the saved password of the user who asks, and of nobody else
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <string.h>
#include "base/services/smbc/credstore.c"
#include "base/services/smbc/creds.c"
#include <hostcheck.h>

#define USER_SID L"S-1-5-21-1-2-3-1001"

/* the key that the path of the user leads to, whatever the user made of it */
static PCWSTR Real;
static NTSTATUS Logon;
static ULONG Keys;
static SECURITY_LOGON_SESSION_DATA Session;

NTSTATUS WINAPI LsaGetLogonSessionData(PLUID LogonId, PSECURITY_LOGON_SESSION_DATA *Data)
{
    Session.Sid = (PSID)&Session;
    *Data = Logon == 0 ? &Session : NULL;
    return Logon;
}

NTSTATUS WINAPI LsaFreeReturnBuffer(PVOID Buffer) { return 0; }

BOOL WINAPI ConvertSidToStringSidW(PSID Sid, LPWSTR *Text)
{
    static WCHAR User[] = USER_SID;

    *Text = User;
    return TRUE;
}

HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Key == HKEY_USERS)
        HOST_CHECK(wcscmp(Name, USER_SID L"\\" SMBC_STORE_KEY) == 0);
    else if (wcscmp(Name, L"DomPasswd: nas") != 0)
        return ERROR_FILE_NOT_FOUND;
    Keys++;
    *Result = (HKEY)&Real;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { Keys--; return ERROR_SUCCESS; }

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    static const WCHAR User[] = L"user", Password[] = { 'p', 'a', 's', 's' };
    const void *From = wcscmp(Name, L"UserName") == 0 ? (const void *)User : (const void *)Password;
    DWORD Length = wcscmp(Name, L"UserName") == 0 ? sizeof(User) : 8;

    HOST_CHECK(*Size >= Length);
    *Type = From == User ? REG_SZ : REG_BINARY;
    memcpy(Data, From, *Size = Length);
    return ERROR_SUCCESS;
}

NTSTATUS NTAPI NtQueryKey(HANDLE Key, KEY_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG Needed)
{
    PKEY_NAME_INFORMATION Name = Information;

    HOST_CHECK(Class == KeyNameInformation);
    Name->NameLength = (ULONG)wcslen(Real) * sizeof(WCHAR);
    *Needed = FIELD_OFFSET(KEY_NAME_INFORMATION, Name) + Name->NameLength;
    HOST_CHECK(*Needed <= Length);
    memcpy(Name->Name, Real, Name->NameLength);
    return 0;
}

NTSTATUS WINAPI SystemFunction032(SMBC_CRYPT_STRING *Data, const SMBC_CRYPT_STRING *Key) { return 0; }

int WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWCH Wide, int Chars, LPSTR Text, int Size, LPCCH Default,
                               LPBOOL Used)
{
    int i;

    for (i = 0; i < Chars && i < Size; i++)
        Text[i] = (char)Wide[i];
    return i;
}

int main(void)
{
    static const struct { PCWSTR Key; BOOL Mine; } Cases[] =
    {
        { L"\\REGISTRY\\USER\\" USER_SID L"\\" SMBC_STORE_KEY, TRUE },
        { L"\\Registry\\User\\s-1-5-21-1-2-3-1001\\" SMBC_STORE_KEY, TRUE },
        { L"\\REGISTRY\\USER\\S-1-5-21-1-2-3-500\\" SMBC_STORE_KEY, FALSE },
        { L"\\REGISTRY\\USER\\S-1-5-21-1-2-3-10012\\" SMBC_STORE_KEY, FALSE },
        { L"\\REGISTRY\\MACHINE\\SOFTWARE", FALSE },
    };
    static const LUID LogonId = { 0x12345, 0 }, System = SYSTEM_LUID;
    SMBC_CRED_RECORD Record;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        memset(&Record, 0, sizeof(Record));
        Real = Cases[i].Key;
        HOST_CHECK_MSG(SmbcStoreFind(&LogonId, L"nas", &Record) == Cases[i].Mine, "case %u", i);
        HOST_CHECK((Record.Password[0] != 0) == Cases[i].Mine);
        HOST_CHECK(Keys == 0);
    }
    Real = Cases[0].Key;
    HOST_CHECK(!SmbcStoreFind(&LogonId, L"other", &Record) && Keys == 0);
    HOST_CHECK(!SmbcStoreLogonEnded(&LogonId));
    Logon = (NTSTATUS)0xC000005F;
    HOST_CHECK(!SmbcStoreLogonEnded(&System));
    HOST_CHECK(SmbcStoreLogonEnded(&LogonId) && !SmbcStoreFind(&LogonId, L"nas", &Record));
    Logon = (NTSTATUS)0xC0000022;
    HOST_CHECK(!SmbcStoreLogonEnded(&LogonId));
    return HOST_CHECK_DONE();
}
