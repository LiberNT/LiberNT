/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test who may open transaction managers that the program did not make, and that it can use its own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <lm.h>

/*
 * This compares behaviour that Windows and LiberNT share. Which rights LiberNT grants on a manager of the kernel is checked
 * exactly by the host test ke.tm_manager_security, which controls who creates the manager.
 */

#define TRANSACTION_NOTIFY_TWO_PHASES 0x0000000F
#define TRANSACTION_MANAGER_VOLATILE_OPTION 0x00000001
#define RESOURCE_MANAGER_VOLATILE_OPTION 0x00000001
#define TM_QUERY 0x0001
#define TM_CREATE_RM 0x0010
#define RM_QUERY 0x0001
#define RM_RECOVER 0x0004
#define RM_ENLIST 0x0008
#define ENLISTMENT_ALL 0x000F001F
#define TX_ALL 0x001F003F
#define TYPE_TRANSACTION_MANAGER 1
#define TM_BASIC_INFORMATION 0
#define MAXIMUM_MANAGERS 128

#define TEST_PASSWORD L"Ap1-Test.Passw0rd"

typedef struct _OBJECT_CURSOR
{
    GUID LastQuery;
    ULONG ObjectIdCount;
    GUID ObjectIds[64];
} OBJECT_CURSOR;

typedef struct _MANAGER_LIST
{
    ULONG Count;
    GUID Ids[MAXIMUM_MANAGERS];
} MANAGER_LIST;

typedef enum _EXPECTATION
{
    OpensNone,
    OpensSome,
    OpensAll
} EXPECTATION;

static NTSTATUS (NTAPI *pNtCreateTransaction)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, LPGUID, HANDLE, ULONG, ULONG, ULONG,
                                              PLARGE_INTEGER, PUNICODE_STRING);
static NTSTATUS (NTAPI *pNtCommitTransaction)(HANDLE, BOOLEAN);
static NTSTATUS (NTAPI *pNtCreateTransactionManager)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PUNICODE_STRING, ULONG, ULONG);
static NTSTATUS (NTAPI *pNtOpenTransactionManager)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PUNICODE_STRING, LPGUID, ULONG);
static NTSTATUS (NTAPI *pNtQueryInformationTransactionManager)(HANDLE, ULONG, PVOID, ULONG, PULONG);
static NTSTATUS (NTAPI *pNtCreateResourceManager)(PHANDLE, ACCESS_MASK, HANDLE, LPGUID, POBJECT_ATTRIBUTES, ULONG,
                                                  PUNICODE_STRING);
static NTSTATUS (NTAPI *pNtRecoverResourceManager)(HANDLE);
static NTSTATUS (NTAPI *pNtCreateEnlistment)(PHANDLE, ACCESS_MASK, HANDLE, HANDLE, POBJECT_ATTRIBUTES, ULONG, ULONG, PVOID);
static NTSTATUS (NTAPI *pNtEnumerateTransactionObject)(HANDLE, ULONG, PVOID, ULONG, PULONG);
static LONG (WINAPI *pRegCreateKeyTransactedW)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY,
                                               LPDWORD, HANDLE, PVOID);
static HANDLE (WINAPI *pCreateFileTransactedW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE, HANDLE,
                                               PUSHORT, PVOID);

static
BOOLEAN
Load(VOID)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pNtCreateTransaction = (PVOID)GetProcAddress(Ntdll, "NtCreateTransaction");
    pNtCommitTransaction = (PVOID)GetProcAddress(Ntdll, "NtCommitTransaction");
    pNtCreateTransactionManager = (PVOID)GetProcAddress(Ntdll, "NtCreateTransactionManager");
    pNtOpenTransactionManager = (PVOID)GetProcAddress(Ntdll, "NtOpenTransactionManager");
    pNtQueryInformationTransactionManager = (PVOID)GetProcAddress(Ntdll, "NtQueryInformationTransactionManager");
    pNtCreateResourceManager = (PVOID)GetProcAddress(Ntdll, "NtCreateResourceManager");
    pNtRecoverResourceManager = (PVOID)GetProcAddress(Ntdll, "NtRecoverResourceManager");
    pNtCreateEnlistment = (PVOID)GetProcAddress(Ntdll, "NtCreateEnlistment");
    pNtEnumerateTransactionObject = (PVOID)GetProcAddress(Ntdll, "NtEnumerateTransactionObject");
    pRegCreateKeyTransactedW = (PVOID)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "RegCreateKeyTransactedW");
    pCreateFileTransactedW = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateFileTransactedW");
    return pNtCreateTransaction && pNtCommitTransaction && pNtCreateTransactionManager && pNtOpenTransactionManager &&
           pNtQueryInformationTransactionManager && pNtCreateResourceManager && pNtRecoverResourceManager &&
           pNtCreateEnlistment && pNtEnumerateTransactionObject && pRegCreateKeyTransactedW && pCreateFileTransactedW;
}

static
NTSTATUS
NewTransaction(
    _Out_ PHANDLE Transaction)
{
    return pNtCreateTransaction(Transaction, TX_ALL, NULL, NULL, NULL, 0, 0, 0, NULL, NULL);
}

/* An ordinary transacted registry write and file write, after which the system has its own managers */
static
BOOLEAN
WriteTransacted(VOID)
{
    WCHAR KeyName[64], Path[MAX_PATH], Name[MAX_PATH];
    HANDLE Transaction, File = INVALID_HANDLE_VALUE;
    DWORD Value = 1, Read = 0, Length, Disposition = 0, Written = 0;
    BOOLEAN CreatedKey = FALSE, CreatedFile = FALSE, Committed = FALSE;
    CHAR Text[4] = { 0 };
    NTSTATUS Status;
    HKEY Key;
    LONG Error;

    Status = NewTransaction(&Transaction);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;

    /* A key of a name that nothing else uses, written only when this call has made it */
    StringCbPrintfW(KeyName, sizeof(KeyName), L"Software\\LiberNTTest-%08lx%08lx", GetCurrentProcessId(), GetTickCount());
    Error = pRegCreateKeyTransactedW(HKEY_CURRENT_USER, KeyName, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key,
                                     &Disposition, Transaction, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        ok(Disposition == REG_CREATED_NEW_KEY, "The key %ls was already there and is left alone\n", KeyName);
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            Error = RegSetValueExW(Key, L"Value", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
            ok_long(Error, ERROR_SUCCESS);
            CreatedKey = Error == ERROR_SUCCESS;
        }
        RegCloseKey(Key);
    }

    Length = GetTempPathW(RTL_NUMBER_OF(Path), Path);
    ok(Length != 0 && Length < RTL_NUMBER_OF(Path), "GetTempPathW error %lu\n", GetLastError());
    if (Length != 0 && Length < RTL_NUMBER_OF(Path))
    {
        CreatedFile = GetTempFileNameW(Path, L"tmt", 0, Name) != 0;
        ok(CreatedFile, "GetTempFileNameW error %lu\n", GetLastError());
    }
    if (CreatedFile)
    {
        File = pCreateFileTransactedW(Name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL, Transaction, NULL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileTransactedW error %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            ok(WriteFile(File, "test", 4, &Written, NULL) && Written == 4, "WriteFile error %lu\n", GetLastError());
            CloseHandle(File);
        }
    }

    if (CreatedKey && File != INVALID_HANDLE_VALUE)
    {
        Status = pNtCommitTransaction(Transaction, TRUE);
        ok_hex(Status, STATUS_SUCCESS);
        Committed = NT_SUCCESS(Status);
    }
    /* Closing the handle of a transaction that was not committed rolls it back */
    NtClose(Transaction);

    if (Committed)
    {
        /* What was written is there without the transaction */
        Length = sizeof(Read);
        Error = RegGetValueW(HKEY_CURRENT_USER, KeyName, L"Value", RRF_RT_REG_DWORD, NULL, &Read, &Length);
        ok(Error == ERROR_SUCCESS && Read == Value, "RegGetValueW returned %ld, value %lu\n", Error, Read);
        ok_long(RegDeleteKeyW(HKEY_CURRENT_USER, KeyName), ERROR_SUCCESS);

        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileW error %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            Length = 0;
            ok(ReadFile(File, Text, sizeof(Text), &Length, NULL) && Length == 4 && !memcmp(Text, "test", 4),
               "The file holds %lu bytes\n", Length);
            CloseHandle(File);
        }
    }

    if (CreatedFile)
        ok(DeleteFileW(Name), "DeleteFileW error %lu\n", GetLastError());
    return Committed;
}

static
BOOLEAN
Enumerate(
    _Out_ MANAGER_LIST *List)
{
    OBJECT_CURSOR Cursor;
    ULONG Length, Index;
    NTSTATUS Status;

    List->Count = 0;
    RtlZeroMemory(&Cursor, sizeof(Cursor));
    do
    {
        Cursor.ObjectIdCount = 0;
        Status = pNtEnumerateTransactionObject(NULL, TYPE_TRANSACTION_MANAGER, &Cursor, sizeof(Cursor), &Length);
        if (Status != STATUS_SUCCESS && Status != STATUS_NO_MORE_ENTRIES)
            break;
        for (Index = 0; Index < Cursor.ObjectIdCount && List->Count < MAXIMUM_MANAGERS; Index++)
            List->Ids[List->Count++] = Cursor.ObjectIds[Index];
    } while (Status == STATUS_SUCCESS && Cursor.ObjectIdCount != 0 && List->Count < MAXIMUM_MANAGERS);
    ok(Status == STATUS_SUCCESS || Status == STATUS_NO_MORE_ENTRIES, "NtEnumerateTransactionObject returned 0x%lx\n", Status);
    return Status == STATUS_SUCCESS || Status == STATUS_NO_MORE_ENTRIES;
}

static
BOOLEAN
IsListed(
    _In_ const MANAGER_LIST *List,
    _In_ const GUID *Id)
{
    ULONG Index;

    for (Index = 0; Index < List->Count; Index++)
    {
        if (IsEqualGUID(&List->Ids[Index], Id))
            return TRUE;
    }
    return FALSE;
}

/* A program makes a transaction manager and a resource manager, opens the first and enlists in the second */
static
VOID
UseOwnManager(
    _In_ PCSTR Who)
{
    HANDLE Manager, Opened, ResourceManager, Transaction, Enlistment;
    struct { GUID Identity; LARGE_INTEGER VirtualClock; } Basic;
    NTSTATUS Status;
    ULONG Length, Key = 0;
    GUID Id;

    Status = pNtCreateTransactionManager(&Manager, TM_QUERY | TM_CREATE_RM, NULL, NULL, TRANSACTION_MANAGER_VOLATILE_OPTION, 0);
    ok(Status == STATUS_SUCCESS, "%s: NtCreateTransactionManager returned 0x%lx\n", Who, Status);
    if (!NT_SUCCESS(Status))
        return;

    Status = pNtQueryInformationTransactionManager(Manager, TM_BASIC_INFORMATION, &Basic, sizeof(Basic), &Length);
    ok(Status == STATUS_SUCCESS, "%s: NtQueryInformationTransactionManager returned 0x%lx\n", Who, Status);
    if (NT_SUCCESS(Status))
    {
        Status = pNtOpenTransactionManager(&Opened, TM_QUERY, NULL, NULL, &Basic.Identity, 0);
        ok(Status == STATUS_SUCCESS, "%s: opening the program's own manager returned 0x%lx\n", Who, Status);
        if (NT_SUCCESS(Status))
            NtClose(Opened);
    }

    Id.Data1 = GetTickCount();
    Id.Data2 = (USHORT)GetCurrentProcessId();
    Id.Data3 = 0x4321;
    RtlFillMemory(Id.Data4, sizeof(Id.Data4), 0x5A);
    Status = pNtCreateResourceManager(&ResourceManager, RM_ENLIST | RM_RECOVER | RM_QUERY, Manager, &Id, NULL,
                                      RESOURCE_MANAGER_VOLATILE_OPTION, NULL);
    ok(Status == STATUS_SUCCESS, "%s: NtCreateResourceManager returned 0x%lx\n", Who, Status);
    if (NT_SUCCESS(Status))
    {
        Status = pNtRecoverResourceManager(ResourceManager);
        ok(NT_SUCCESS(Status), "%s: NtRecoverResourceManager returned 0x%lx\n", Who, Status);

        Status = NewTransaction(&Transaction);
        ok(Status == STATUS_SUCCESS, "%s: NtCreateTransaction returned 0x%lx\n", Who, Status);
        if (NT_SUCCESS(Status))
        {
            Status = pNtCreateEnlistment(&Enlistment, ENLISTMENT_ALL, ResourceManager, Transaction, NULL, 0,
                                         TRANSACTION_NOTIFY_TWO_PHASES, &Key);
            ok(Status == STATUS_SUCCESS, "%s: NtCreateEnlistment returned 0x%lx\n", Who, Status);
            if (NT_SUCCESS(Status))
                NtClose(Enlistment);
            NtClose(Transaction);
        }
        NtClose(ResourceManager);
    }
    NtClose(Manager);
}

static
VOID
OpenOtherManagers(
    _In_ PCSTR Who,
    _In_ const MANAGER_LIST *Others,
    _In_ EXPECTATION Expected)
{
    ULONG Index, Opened = 0;
    NTSTATUS Status;
    HANDLE Manager;

    for (Index = 0; Index < Others->Count; Index++)
    {
        Status = pNtOpenTransactionManager(&Manager, TM_QUERY, NULL, NULL, (LPGUID)&Others->Ids[Index], 0);
        if (Expected == OpensNone)
            ok(Status == STATUS_ACCESS_DENIED, "%s: other manager %lu: 0x%lx\n", Who, Index, Status);
        else if (Expected == OpensAll)
            ok(Status == STATUS_SUCCESS, "%s: other manager %lu: 0x%lx\n", Who, Index, Status);
        else
            ok(Status == STATUS_SUCCESS || Status == STATUS_ACCESS_DENIED, "%s: other manager %lu: 0x%lx\n",
               Who, Index, Status);
        if (NT_SUCCESS(Status))
        {
            Opened++;
            NtClose(Manager);
        }
    }
    trace("%s: opened %lu of %lu managers that the program did not make\n", Who, Opened, Others->Count);
    if (Expected == OpensSome)
        ok(Opened != 0, "%s: no other manager opened\n", Who);
}

static
BOOLEAN
IsLocalSystem(VOID)
{
    union { TOKEN_USER User; BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } Information;
    BOOLEAN Result = FALSE;
    HANDLE Token;
    DWORD Length;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenUser, &Information, sizeof(Information), &Length))
        Result = IsWellKnownSid(Information.User.User.Sid, WinLocalSystemSid);
    CloseHandle(Token);
    return Result;
}

static
BOOL
IsAdministrator(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    BOOL Member = FALSE;
    PSID Administrators;

    if (AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &Administrators))
    {
        CheckTokenMembership(NULL, Administrators, &Member);
        FreeSid(Administrators);
    }
    return Member;
}

/* An account of no group but the users. Only an account that this run has made is used and removed */
static
VOID
TestOrdinaryAccount(
    _In_ const MANAGER_LIST *Others)
{
    USER_INFO_1 Information = { 0 };
    WCHAR Name[UNLEN + 1];
    NET_API_STATUS Error;
    HANDLE Token;
    BOOL Impersonating, Reverted;

    StringCbPrintfW(Name, sizeof(Name), L"tm%04lx%08lx", GetCurrentProcessId() & 0xFFFF, GetTickCount());
    Information.usri1_name = Name;
    Information.usri1_password = (LPWSTR)TEST_PASSWORD;
    Information.usri1_priv = USER_PRIV_USER;
    Information.usri1_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT;
    /* A name that is taken makes this fail, and the account that has it is not touched */
    Error = NetUserAdd(NULL, 1, (LPBYTE)&Information, NULL);
    ok(Error == NERR_Success, "NetUserAdd of %ls returned %lu\n", Name, Error);
    if (Error != NERR_Success)
        return;

    if (!LogonUserW(Name, L".", TEST_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &Token))
    {
        ok(FALSE, "LogonUserW error %lu\n", GetLastError());
    }
    else
    {
        Impersonating = ImpersonateLoggedOnUser(Token);
        ok(Impersonating, "ImpersonateLoggedOnUser error %lu\n", GetLastError());
        if (Impersonating)
        {
            UseOwnManager("ordinary account");
            OpenOtherManagers("ordinary account", Others, OpensNone);
            Reverted = RevertToSelf();
            ok(Reverted, "RevertToSelf error %lu\n", GetLastError());
        }
        CloseHandle(Token);
    }

    Error = NetUserDel(NULL, Name);
    ok(Error == NERR_Success, "NetUserDel of %ls returned %lu\n", Name, Error);
}

START_TEST(NtOpenTransactionManager)
{
    MANAGER_LIST Before, After, Others;
    BOOL Administrator;
    ULONG Index;

    if (!Load())
    {
        skip("No transactions\n");
        return;
    }

    if (!WriteTransacted())
    {
        skip("The transacted writes did not work\n");
        return;
    }

    /* The managers that are there before the program makes its own and after it has closed it are not its own */
    if (!Enumerate(&Before))
        return;
    UseOwnManager("process token");
    if (!Enumerate(&After))
        return;
    Others.Count = 0;
    for (Index = 0; Index < Before.Count; Index++)
    {
        if (IsListed(&After, &Before.Ids[Index]))
            Others.Ids[Others.Count++] = Before.Ids[Index];
    }
    ok(Others.Count != 0, "No other transaction manager was found\n");

    Administrator = IsAdministrator();
    if (IsLocalSystem())
        OpenOtherManagers("local system", &Others, OpensAll);
    else if (Administrator)
        OpenOtherManagers("elevated administrator", &Others, OpensSome);
    else
        OpenOtherManagers("not elevated", &Others, OpensNone);

    if (Administrator)
        TestOrdinaryAccount(&Others);
    else
        trace("Only an administrator can make an account to test with\n");
}
