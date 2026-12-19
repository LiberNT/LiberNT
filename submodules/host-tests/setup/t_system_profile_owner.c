/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copying the system profile registers it for the system account, whoever runs setup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>

#include <intrin.h>
/* rtl.h declares these as functions */
#undef _byteswap_ushort
#undef _byteswap_ulong
#undef _byteswap_uint64

/* The host C library has its own sockets types: keep winsock2.h out */
#define WIN32_LEAN_AND_MEAN
#include "dll/win32/userenv/profile.c"

static const BYTE AdministratorSid[] = { 1, 4, 0, 0, 0, 0, 0, 5, 21, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0xf4, 1, 0, 0 };
static const BYTE LocalSystemSid[] = { 1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0 };
static WCHAR ProfileKey[MAX_PATH];
static WCHAR ProfilePath[MAX_PATH];
static BYTE SidValue[64];
static DWORD SidValueSize;
static BYTE Pool[4096];
static SIZE_T PoolUsed;

static PVOID PoolAlloc(SIZE_T Bytes)
{
    PVOID Memory;

    Bytes = (Bytes + 15) & ~(SIZE_T)15;
    if (Bytes > sizeof(Pool) - PoolUsed)
        return NULL;
    Memory = Pool + PoolUsed;
    PoolUsed += Bytes;
    memset(Memory, 0, Bytes);
    return Memory;
}

HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String) { String->Buffer = NULL; String->Length = String->MaximumLength = 0; }
ULONG NTAPI RtlLengthSid(PSID Sid) { return FIELD_OFFSET(SID, SubAuthority[((SID *)Sid)->SubAuthorityCount]); }
ULONG __cdecl DbgPrint(PCSTR Format, ...) { return 0; }
BOOL WINAPI InitializeSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, DWORD Revision) { return TRUE; }
BOOL WINAPI SetSecurityDescriptorDacl(PSECURITY_DESCRIPTOR Descriptor, BOOL Present, PACL Dacl, BOOL Defaulted) { return TRUE; }
BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { *Token = (HANDLE)0x20; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES Attributes, BOOL Owner, LPCWSTR Name) { return (HANDLE)0x30; }
BOOL WINAPI ReleaseMutex(HANDLE Mutex) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { return PoolAlloc(Bytes); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { return TRUE; }
HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }

PSID WINAPI GetUserSid(HANDLE Token)
{
    PSID Sid = PoolAlloc(sizeof(AdministratorSid));

    memcpy(Sid, AdministratorSid, sizeof(AdministratorSid));
    return Sid;
}

DWORD WINAPI GetLengthSid(PSID Sid) { return RtlLengthSid(Sid); }

/* WCHAR is 16-bit here, so the host wide-character routines cannot read it */
static ULONG ReadNumber(PCWSTR *Text)
{
    ULONG Value = 0;

    while (**Text >= L'0' && **Text <= L'9')
        Value = Value * 10 + (*(*Text)++ - L'0');
    return Value;
}

BOOL WINAPI ConvertStringSidToSidW(LPCWSTR Text, PSID *Sid)
{
    SID *Built = PoolAlloc(SECURITY_MAX_SID_SIZE);
    PCWSTR Next = Text + 4;

    if (memcmp(Text, L"S-1-", 4 * sizeof(WCHAR)) || !Built)
        return FALSE;
    Built->Revision = SID_REVISION;
    Built->IdentifierAuthority.Value[5] = (BYTE)ReadNumber(&Next);
    while (*Next == L'-' && Built->SubAuthorityCount < SID_MAX_SUB_AUTHORITIES)
    {
        Next++;
        Built->SubAuthority[Built->SubAuthorityCount++] = ReadNumber(&Next);
    }
    *Sid = Built;
    return *Next == L'\0';
}

BOOL GetUserSidStringFromToken(HANDLE Token, PUNICODE_STRING SidString)
{
    static const WCHAR Text[] = L"S-1-5-21-1-2-3-500";

    SidString->Buffer = PoolAlloc(sizeof(Text));
    memcpy(SidString->Buffer, Text, sizeof(Text));
    SidString->Length = sizeof(Text) - sizeof(WCHAR);
    SidString->MaximumLength = sizeof(Text);
    return TRUE;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Desired,
                            LPSECURITY_ATTRIBUTES Attributes, PHKEY Result, LPDWORD Disposition)
{
    if (Key == HKEY_LOCAL_MACHINE && wcslen(SubKey) < MAX_PATH)
        wcscpy(ProfileKey, SubKey);
    *Result = (HKEY)0x40;
    if (Disposition)
        *Disposition = REG_CREATED_NEW_KEY;
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    if (!wcscmp(Name, L"Sid") && Size <= sizeof(SidValue))
    {
        memcpy(SidValue, Data, Size);
        SidValueSize = Size;
    }
    if (!wcscmp(Name, L"ProfileImagePath") && Size <= sizeof(ProfilePath))
        memcpy(ProfilePath, Data, Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

/* The rest of the copy is not what is checked: stop it after the registration */
DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Destination, DWORD Size) { return 0; }

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

int main(void)
{
    CopySystemProfile(0);

    CHECK(!wcscmp(ProfileKey, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\S-1-5-18"),
          "the system profile is registered under the system account, not under the account that runs setup");
    CHECK(SidValueSize == sizeof(LocalSystemSid) && !memcmp(SidValue, LocalSystemSid, sizeof(LocalSystemSid)),
          "the Sid value of the system profile is the system account");
    CHECK(!wcscmp(ProfilePath, L"%systemroot%\\system32\\config\\systemprofile"), "the system profile path is written");

    printf("system_profile_owner: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
