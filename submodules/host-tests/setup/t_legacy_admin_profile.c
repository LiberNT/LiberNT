/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Loading a user profile registered on the system profile moves it to the profiles directory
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

#define KEY_PROFILE_LIST ((HKEY)0x100)
#define KEY_USER_ENTRY ((HKEY)0x101)
#define KEY_SYSTEM_ENTRY ((HKEY)0x102)
#define KEY_OTHER ((HKEY)0x103)
#define KEY_LOADED_HIVE ((HKEY)0x200)

static const WCHAR ProfileListName[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList";
static const WCHAR LegacyPath[] = L"%systemroot%\\system32\\config\\systemprofile";
static const WCHAR SystemProfileDir[] = L"C:\\Windows\\system32\\config\\systemprofile";

static PCWSTR UserSid;
static WCHAR UserImagePath[MAX_PATH];
static WCHAR SystemImagePath[MAX_PATH];
static WCHAR UserDataDir[MAX_PATH];
static WCHAR LoadedHive[MAX_PATH];
static WCHAR CopiedTo[MAX_PATH];
static WCHAR CopiedFrom[MAX_PATH];
static BOOL TargetTaken;
static BOOL SystemProfileRecreated;
static BOOL HiveLoaded;
static DWORD LastError;
static BYTE Pool[16384];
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

static BOOL EndsWithNoCase(PCWSTR Text, PCWSTR Tail)
{
    size_t TextLength = wcslen(Text), TailLength = wcslen(Tail);

    return TextLength >= TailLength && !_wcsicmp(Text + TextLength - TailLength, Tail);
}

HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String) { String->Buffer = NULL; String->Length = String->MaximumLength = 0; }
ULONG NTAPI RtlLengthSid(PSID Sid) { return FIELD_OFFSET(SID, SubAuthority[((SID *)Sid)->SubAuthorityCount]); }
ULONG __cdecl DbgPrint(PCSTR Format, ...) { return 0; }
BOOL WINAPI InitializeSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, DWORD Revision) { return TRUE; }
BOOL WINAPI SetSecurityDescriptorDacl(PSECURITY_DESCRIPTOR Descriptor, BOOL Present, PACL Dacl, BOOL Defaulted) { return TRUE; }
BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { *Token = (HANDLE)0x20; return TRUE; }
BOOL WINAPI LookupPrivilegeValueW(LPCWSTR System, LPCWSTR Name, PLUID Luid) { Luid->LowPart = 18; Luid->HighPart = 0; return TRUE; }
BOOL WINAPI LookupPrivilegeValueA(LPCSTR System, LPCSTR Name, PLUID Luid) { Luid->LowPart = 18; Luid->HighPart = 0; return TRUE; }
BOOL WINAPI AdjustTokenPrivileges(HANDLE Token, BOOL DisableAll, PTOKEN_PRIVILEGES New, DWORD Length,
                                  PTOKEN_PRIVILEGES Previous, PDWORD Returned) { LastError = ERROR_SUCCESS; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES Attributes, BOOL Owner, LPCWSTR Name) { return (HANDLE)0x30; }
BOOL WINAPI ReleaseMutex(HANDLE Mutex) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { return PoolAlloc(Bytes); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { return TRUE; }
HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }
DWORD WINAPI GetLengthSid(PSID Sid) { return RtlLengthSid(Sid); }
BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR Text, DWORD Revision,
                                                                 PSECURITY_DESCRIPTOR *Descriptor, PULONG Size) { return FALSE; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { Time->dwLowDateTime = Time->dwHighDateTime = 0; }
BOOL WINAPI GetTokenInformation(HANDLE Token, TOKEN_INFORMATION_CLASS Class, LPVOID Data, DWORD Length, PDWORD Returned)
{
    LastError = ERROR_ACCESS_DENIED;
    return FALSE;
}
BOOL CopyDirectory(LPCWSTR Destination, LPCWSTR Source, BOOL KeepDest)
{
    wcscpy(CopiedTo, Destination);
    wcscpy(CopiedFrom, Source);
    return TRUE;
}
BOOL CreateDirectoryPath(LPCWSTR Path, LPSECURITY_ATTRIBUTES Attributes) { return TRUE; }
static DWORD ReportedError;
VOID __cdecl ReportError(DWORD Flags, PCWSTR Format, ...) { ReportedError = LastError; }
BOOL WINAPI CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Attributes)
{
    if (!_wcsicmp(Path, SystemProfileDir))
        SystemProfileRecreated = TRUE;
    LastError = ERROR_ALREADY_EXISTS;
    return FALSE;
}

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
    size_t Bytes = (wcslen(UserSid) + 1) * sizeof(WCHAR);

    SidString->Buffer = PoolAlloc(Bytes);
    memcpy(SidString->Buffer, UserSid, Bytes);
    SidString->Length = (USHORT)(Bytes - sizeof(WCHAR));
    SidString->MaximumLength = (USHORT)Bytes;
    return TRUE;
}

static HKEY KeyFor(PCWSTR Name)
{
    if (!_wcsicmp(Name, ProfileListName))
        return KEY_PROFILE_LIST;
    if (!wcsncmp(Name, ProfileListName, wcslen(ProfileListName)) && Name[wcslen(ProfileListName)] == L'\\')
        Name += wcslen(ProfileListName) + 1;
    if (!_wcsicmp(Name, UserSid))
        return KEY_USER_ENTRY;
    if (!_wcsicmp(Name, L"S-1-5-18"))
        return KEY_SYSTEM_ENTRY;
    return KEY_OTHER;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Desired, PHKEY Result)
{
    if (Key == HKEY_USERS)
    {
        if (!HiveLoaded)
            return ERROR_FILE_NOT_FOUND;
        *Result = KEY_LOADED_HIVE;
        return ERROR_SUCCESS;
    }
    *Result = KeyFor(SubKey);
    return ERROR_SUCCESS;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Desired,
                            LPSECURITY_ATTRIBUTES Attributes, PHKEY Result, LPDWORD Disposition)
{
    *Result = KeyFor(SubKey);
    if (Disposition)
        *Disposition = REG_OPENED_EXISTING_KEY;
    return ERROR_SUCCESS;
}

static LONG ReturnString(PCWSTR Value, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD Bytes = (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR));

    if (Type)
        *Type = REG_EXPAND_SZ;
    if (Data && *Size < Bytes)
        return ERROR_MORE_DATA;
    if (Data)
        memcpy(Data, Value, Bytes);
    *Size = Bytes;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (Key == KEY_PROFILE_LIST && !wcscmp(Name, L"ProfilesDirectory"))
        return ReturnString(L"%SystemDrive%\\Users", Type, Data, Size);
    if (Key == KEY_PROFILE_LIST && !wcscmp(Name, L"Default"))
        return ReturnString(L"%SystemDrive%\\Users\\Default", Type, Data, Size);
    if (Key == KEY_USER_ENTRY && !wcscmp(Name, L"ProfileImagePath"))
        return ReturnString(UserImagePath, Type, Data, Size);
    if (Key == KEY_SYSTEM_ENTRY && !wcscmp(Name, L"ProfileImagePath") && SystemImagePath[0])
        return ReturnString(SystemImagePath, Type, Data, Size);
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    if (!wcscmp(Name, L"ProfileImagePath") && Size <= sizeof(UserImagePath))
    {
        if (Key == KEY_USER_ENTRY)
            memcpy(UserImagePath, Data, Size);
        else if (Key == KEY_SYSTEM_ENTRY)
            memcpy(SystemImagePath, Data, Size);
    }
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

LONG WINAPI RegLoadKeyW(HKEY Key, LPCWSTR SubKey, LPCWSTR File)
{
    wcscpy(LoadedHive, File);
    HiveLoaded = TRUE;
    return ERROR_SUCCESS;
}

static void Append(PWSTR Out, DWORD *Used, DWORD Size, PCWSTR Text)
{
    while (*Text)
    {
        if (*Used + 1 < Size)
            Out[*Used] = *Text;
        (*Used)++;
        Text++;
    }
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Destination, DWORD Size)
{
    DWORD Used = 0;

    while (*Source)
    {
        if (!_wcsnicmp(Source, L"%SystemRoot%", 12))
        {
            Append(Destination, &Used, Size, L"C:\\Windows");
            Source += 12;
        }
        else if (!_wcsnicmp(Source, L"%SystemDrive%", 13))
        {
            Append(Destination, &Used, Size, L"C:");
            Source += 13;
        }
        else
        {
            if (Used + 1 < Size)
                Destination[Used] = *Source;
            Used++;
            Source++;
        }
    }
    if (Size)
        Destination[Used < Size ? Used : Size - 1] = L'\0';
    return Used + 1;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    WCHAR Hive[MAX_PATH];

    if (!_wcsicmp(Path, UserDataDir))
        return FILE_ATTRIBUTE_DIRECTORY;
    if (TargetTaken && !_wcsicmp(Path, L"C:\\Users\\Administrator"))
        return FILE_ATTRIBUTE_DIRECTORY;
    if (!_wcsicmp(Path, L"C:\\Users") || !_wcsicmp(Path, L"C:\\Users\\Default"))
        return FILE_ATTRIBUTE_DIRECTORY;
    wcscpy(Hive, UserDataDir);
    wcscat(Hive, L"\\ntuser.dat");
    if (!_wcsicmp(Path, Hive))
        return FILE_ATTRIBUTE_NORMAL;
    LastError = ERROR_FILE_NOT_FOUND;
    return INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI MoveFileExW(LPCWSTR From, LPCWSTR To, DWORD Flags)
{
    if (_wcsicmp(From, UserDataDir) || GetFileAttributesW(To) != INVALID_FILE_ATTRIBUTES)
    {
        LastError = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    wcscpy(UserDataDir, To);
    return TRUE;
}

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static BOOL Load(PCWSTR Sid, PCWSTR UserName, BOOL Taken)
{
    PROFILEINFOW Info;

    UserSid = Sid;
    wcscpy(UserImagePath, LegacyPath);
    SystemImagePath[0] = L'\0';
    wcscpy(UserDataDir, SystemProfileDir);
    LoadedHive[0] = CopiedTo[0] = CopiedFrom[0] = L'\0';
    TargetTaken = Taken;
    SystemProfileRecreated = FALSE;
    HiveLoaded = FALSE;
    PoolUsed = 0;
    memset(&Info, 0, sizeof(Info));
    Info.dwSize = sizeof(Info);
    Info.lpUserName = (LPWSTR)UserName;
    return LoadUserProfileW((HANDLE)0x50, &Info);
}

int main(void)
{
    CHECK(Load(L"S-1-5-21-1-2-3-500", L"Administrator", FALSE), "the administrator profile loads");
    CHECK(!_wcsicmp(LoadedHive, L"C:\\Users\\Administrator\\ntuser.dat"),
          "the administrator hive is loaded from the profiles directory, not from under system32");
    CHECK(!_wcsicmp(UserImagePath, L"%SystemDrive%\\Users\\Administrator"),
          "the administrator ProfileImagePath names the profiles directory");
    CHECK(!_wcsicmp(UserDataDir, L"C:\\Users\\Administrator"), "the profile contents moved with the hive");
    CHECK(!_wcsicmp(SystemImagePath, LegacyPath), "the system account keeps the system profile");
    CHECK(SystemProfileRecreated && !_wcsicmp(CopiedTo, SystemProfileDir) && !_wcsicmp(CopiedFrom, L"C:\\Users\\Default"),
          "the system profile is made again from the default profile");

    CHECK(Load(L"S-1-5-21-1-2-3-500", L"Administrator", TRUE), "the administrator profile loads when its name is taken");
    CHECK(!_wcsicmp(LoadedHive, L"C:\\Users\\Administrator.000\\ntuser.dat"),
          "a taken profile folder name gets the next free suffix");

    CHECK(Load(L"S-1-5-18", L"SYSTEM", FALSE), "the system profile loads");
    CHECK(!_wcsicmp(LoadedHive, L"C:\\Windows\\system32\\config\\systemprofile\\ntuser.dat"),
          "the system account keeps its profile under system32");
    CHECK(!_wcsicmp(UserImagePath, LegacyPath) && !_wcsicmp(UserDataDir, SystemProfileDir),
          "the system profile is not moved");

    printf("legacy_admin_profile: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
