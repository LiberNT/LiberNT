/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that creating and deleting local accounts leaves no Names key open in lsass
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <tlhelp32.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <lmapibuf.h>
#include <lmerr.h>
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

#define WARMUP_ACCOUNTS 5
#define MEASURED_ACCOUNTS 40
#define STRAY_PREFIX L"lntsamh"

static DWORD FindProcessId(PCWSTR Name)
{
    PROCESSENTRY32W Entry;
    HANDLE Snapshot;
    DWORD ProcessId = 0;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    Entry.dwSize = sizeof(Entry);
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, Name))
            {
                ProcessId = Entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return ProcessId;
}

static BOOL EnableDebugPrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(Privileges), NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

static void RemoveStrayAccounts(VOID)
{
    PUSER_INFO_0 Users = NULL;
    DWORD EntriesRead = 0;
    DWORD TotalEntries = 0;
    NET_API_STATUS Status;
    ULONG Index;

    Status = NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, (LPBYTE *)&Users,
                         MAX_PREFERRED_LENGTH, &EntriesRead, &TotalEntries, NULL);
    if (Status != NERR_Success || Users == NULL)
        return;
    for (Index = 0; Index < EntriesRead; Index++)
    {
        if (Users[Index].usri0_name != NULL &&
            !_wcsnicmp(Users[Index].usri0_name, STRAY_PREFIX, ARRAYSIZE(STRAY_PREFIX) - 1))
        {
            NetUserDel(NULL, Users[Index].usri0_name);
        }
    }
    NetApiBufferFree(Users);
}

static BOOL AddAndDeleteAccount(PCWSTR Name)
{
    WCHAR Password[] = L"Lnt-Sam-7391!x";
    USER_INFO_1 Info;
    NET_API_STATUS Status;
    DWORD ParmErr = 0;

    ZeroMemory(&Info, sizeof(Info));
    Info.usri1_name = (PWSTR)Name;
    Info.usri1_password = Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_ACCOUNTDISABLE;

    Status = NetUserAdd(NULL, 1, (LPBYTE)&Info, &ParmErr);
    ok(Status == NERR_Success, "NetUserAdd(%ls) returned %lu, parm %lu\n", Name, Status, ParmErr);
    if (Status != NERR_Success)
        return FALSE;

    Status = NetUserDel(NULL, Name);
    ok(Status == NERR_Success, "NetUserDel(%ls) returned %lu\n", Name, Status);
    return Status == NERR_Success;
}

static UCHAR TypesBuffer[1 << 20];

static UCHAR FindTypeIndex(PCUNICODE_STRING Name)
{
    POBJECT_ALL_TYPES_INFORMATION AllTypes = (POBJECT_ALL_TYPES_INFORMATION)TypesBuffer;
    PUCHAR Entry = TypesBuffer + ALIGN_UP(sizeof(*AllTypes), ULONG_PTR);
    ULONG Index;

    for (Index = 0; Index < AllTypes->NumberOfTypes; Index++)
    {
        POBJECT_TYPE_INFORMATION Type = (POBJECT_TYPE_INFORMATION)Entry;

        if (RtlEqualUnicodeString(&Type->TypeName, Name, FALSE))
            return Type->TypeIndex;
        Entry += ALIGN_UP(sizeof(*Type) + Type->TypeName.MaximumLength, ULONG_PTR);
    }
    return 0;
}

/* Count of lsass key handles, or -1 when the enumeration fails and the check must stop. */
static LONG LsassKeyHandleCount(HANDLE Lsass, DWORD ProcessId, UCHAR KeyTypeIndex)
{
    PSYSTEM_HANDLE_INFORMATION_EX Handles = NULL;
    SIZE_T HandlesSize = 8 << 20;
    ULONG Length = 0;
    NTSTATUS Status;
    LONG Count = 0;
    ULONG Index;

    Status = NtAllocateVirtualMemory(NtCurrentProcess(), (PVOID *)&Handles, 0, &HandlesSize,
                                     MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return -1;
    Status = NtQuerySystemInformation(SystemExtendedHandleInformation, Handles,
                                      (ULONG)HandlesSize, &Length);
    if (!NT_SUCCESS(Status))
    {
        HandlesSize = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&Handles, &HandlesSize, MEM_RELEASE);
        return -1;
    }

    for (Index = 0; Index < Handles->NumberOfHandles; Index++)
    {
        if (Handles->Handles[Index].UniqueProcessId == ProcessId &&
            Handles->Handles[Index].ObjectTypeIndex == KeyTypeIndex)
        {
            Count++;
        }
    }

    HandlesSize = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&Handles, &HandlesSize, MEM_RELEASE);
    return Count;
}

START_TEST(NetUserAddHandles)
{
    LARGE_INTEGER Counter;
    ULONGLONG RunId;
    UNICODE_STRING KeyTypeName = RTL_CONSTANT_STRING(L"Key");
    HANDLE Lsass;
    DWORD ProcessId;
    UCHAR KeyTypeIndex;
    LONG Reference = -1;
    ULONG Length = 0;
    NTSTATUS Status;
    ULONG Index;

    QueryPerformanceCounter(&Counter);
    RunId = (ULONGLONG)GetTickCount64() ^ ((ULONGLONG)GetCurrentProcessId() << 32) ^
            (ULONGLONG)Counter.QuadPart;

    ProcessId = FindProcessId(L"lsass.exe");
    ok(ProcessId != 0, "lsass.exe not found\n");
    if (!ProcessId)
        return;

    if (!EnableDebugPrivilege())
    {
        skip("The caller cannot enable SeDebugPrivilege to query lsass\n");
        return;
    }
    Lsass = OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    ok(Lsass != NULL, "OpenProcess(lsass) failed with %lu\n", GetLastError());
    if (!Lsass)
        return;

    Status = NtQueryObject(NULL, ObjectTypesInformation, TypesBuffer, sizeof(TypesBuffer), &Length);
    if (!NT_SUCCESS(Status))
    {
        skip("The object type list is not available; the check stops here\n");
        CloseHandle(Lsass);
        return;
    }
    KeyTypeIndex = FindTypeIndex(&KeyTypeName);
    ok(KeyTypeIndex != 0, "the Key type is not in the object type list\n");
    if (KeyTypeIndex == 0)
    {
        CloseHandle(Lsass);
        return;
    }

    RemoveStrayAccounts();

    for (Index = 0; Index < WARMUP_ACCOUNTS + MEASURED_ACCOUNTS; Index++)
    {
        WCHAR Name[48];
        LONG Count;

        swprintf(Name, ARRAYSIZE(Name), L"%s%llx-%lu", STRAY_PREFIX, RunId, Index);
        if (!AddAndDeleteAccount(Name))
            break;

        /* The warm-up rounds settle one-time allocations; measure the rest */
        if (Index < WARMUP_ACCOUNTS)
            continue;
        if (Index == WARMUP_ACCOUNTS)
        {
            Reference = LsassKeyHandleCount(Lsass, ProcessId, KeyTypeIndex);
            if (Reference < 0)
            {
                skip("The lsass handle enumeration failed; the check stops here\n");
                break;
            }
            continue;
        }

        Count = LsassKeyHandleCount(Lsass, ProcessId, KeyTypeIndex);
        if (Count < 0)
        {
            skip("The lsass handle enumeration failed; the check stops here\n");
            break;
        }
        ok(Count == Reference, "lsass gained %ld key handles after %lu account creations\n",
           Count - Reference, Index - WARMUP_ACCOUNTS + 1);
    }

    CloseHandle(Lsass);
}
