/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of accounts, asked for on a thread of their own because a server may have to answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include "accounts.h"
#include <ntsecapi.h>

struct _ACCOUNT_LOOKUP {
    CRITICAL_SECTION Lock;
    LONG References;        /* the page and the thread */
    HWND Window;            /* NULL once the page is gone */
    UINT Message;
    BOOL Running;
    LIST_ENTRY Asked;
    LIST_ENTRY Found;
    PWSTR Server;
    PWSTR Computer;
    BOOL Unreachable;
};

VOID
AccountNameFree(PACCOUNT_NAME Name)
{
    LocalFree(Name->Name);
    LocalFree(Name->Domain);
    HeapFree(GetProcessHeap(), 0, Name);
}

static VOID
AccountListFree(PLIST_ENTRY List)
{
    while (!IsListEmpty(List))
        AccountNameFree(CONTAINING_RECORD(RemoveHeadList(List), ACCOUNT_NAME, Entry));
}

static VOID
AccountLookupRelease(PACCOUNT_LOOKUP Lookup)
{
    if (InterlockedDecrement(&Lookup->References) != 0)
        return;
    AccountListFree(&Lookup->Asked);
    AccountListFree(&Lookup->Found);
    DeleteCriticalSection(&Lookup->Lock);
    LocalFree(Lookup->Server);
    LocalFree(Lookup->Computer);
    HeapFree(GetProcessHeap(), 0, Lookup);
}

static DWORD
AccountSize(PCWSTR Server, PACCOUNT_NAME Name, PDWORD NameLength, PDWORD DomainLength)
{
    *NameLength = *DomainLength = 0;
    if (LookupAccountSidW(Server, Name->Sid, NULL, NameLength, NULL, DomainLength, &Name->Use))
        return ERROR_NONE_MAPPED;
    return GetLastError();
}

static PWSTR
TextCopy(PCWSTR Text, SIZE_T Length)
{
    PWSTR Copy = LocalAlloc(LMEM_ZEROINIT, (Length + 1) * sizeof(WCHAR));

    if (Copy != NULL)
        memcpy(Copy, Text, Length * sizeof(WCHAR));
    return Copy;
}

static PWSTR
ServerComputerName(PCWSTR Server)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    PPOLICY_ACCOUNT_DOMAIN_INFO Info;
    LSA_UNICODE_STRING Name;
    LSA_HANDLE Policy;
    PWSTR Computer = NULL;

    Name.Buffer = (PWSTR)Server;
    Name.Length = (USHORT)(wcslen(Server) * sizeof(WCHAR));
    Name.MaximumLength = Name.Length + sizeof(WCHAR);
    if (LsaOpenPolicy(&Name, &Attributes, POLICY_VIEW_LOCAL_INFORMATION, &Policy) != STATUS_SUCCESS)
        return NULL;
    if (LsaQueryInformationPolicy(Policy, PolicyAccountDomainInformation, (PVOID *)&Info) == STATUS_SUCCESS)
    {
        if (Info->DomainName.Length != 0)
            Computer = TextCopy(Info->DomainName.Buffer, Info->DomainName.Length / sizeof(WCHAR));
        LsaFreeMemory(Info);
    }
    LsaClose(Policy);
    return Computer;
}

static PWSTR
ComputerName(PACCOUNT_LOOKUP Lookup)
{
    WCHAR Local[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAYSIZE(Local);
    PWSTR Computer = NULL;
    PCWSTR Server;

    if (Lookup->Server == NULL)
        return GetComputerNameW(Local, &Length) ? TextCopy(Local, Length) : NULL;
    if (!Lookup->Unreachable)
        Computer = ServerComputerName(Lookup->Server);
    if (Computer != NULL)
        return Computer;
    Server = Lookup->Server + wcsspn(Lookup->Server, L"\\");
    return TextCopy(Server, wcscspn(Server, L"."));
}

static BOOL
IsBuiltinGroup(PSID Sid)
{
    static const SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };

    return *GetSidSubAuthorityCount(Sid) == 2 && *GetSidSubAuthority(Sid, 0) == SECURITY_BUILTIN_DOMAIN_RID &&
           memcmp(GetSidIdentifierAuthority(Sid), &Nt, sizeof(Nt)) == 0;
}

static VOID
AccountUseComputer(PACCOUNT_LOOKUP Lookup, PACCOUNT_NAME Name)
{
    PWSTR Computer;

    if (Lookup->Computer == NULL)
        Lookup->Computer = ComputerName(Lookup);
    Computer = Lookup->Computer != NULL ? TextCopy(Lookup->Computer, wcslen(Lookup->Computer)) : NULL;
    if (Computer == NULL)
        return;
    LocalFree(Name->Domain);
    Name->Domain = Computer;
}

static VOID
AccountFind(PACCOUNT_LOOKUP Lookup, PACCOUNT_NAME Name)
{
    DWORD NameLength = 0, DomainLength = 0;
    PCWSTR Server = Lookup->Unreachable ? NULL : Lookup->Server;

    Name->Use = SidTypeUnknown;
    Name->Error = AccountSize(Server, Name, &NameLength, &DomainLength);
    if (Server != NULL && Name->Error != ERROR_INSUFFICIENT_BUFFER && Name->Error != ERROR_NONE_MAPPED)
    {
        Lookup->Unreachable = TRUE;
        Server = NULL;
        Name->Error = AccountSize(Server, Name, &NameLength, &DomainLength);
    }
    if (Name->Error != ERROR_INSUFFICIENT_BUFFER)
        return;
    Name->Name = LocalAlloc(LMEM_ZEROINIT, (NameLength + 1) * sizeof(WCHAR));
    Name->Domain = LocalAlloc(LMEM_ZEROINIT, (DomainLength + 1) * sizeof(WCHAR));
    if (Name->Name == NULL || Name->Domain == NULL)
        Name->Error = ERROR_NOT_ENOUGH_MEMORY;
    else if (LookupAccountSidW(Server, Name->Sid, Name->Name, &NameLength, Name->Domain, &DomainLength, &Name->Use))
        Name->Error = ERROR_SUCCESS;
    else
        Name->Error = GetLastError();
    if (Name->Error == ERROR_SUCCESS && IsBuiltinGroup(Name->Sid))
        AccountUseComputer(Lookup, Name);
}

static DWORD WINAPI
AccountLookupThread(PVOID Context)
{
    PACCOUNT_LOOKUP Lookup = Context;
    PACCOUNT_NAME Name;

    EnterCriticalSection(&Lookup->Lock);
    while (Lookup->Window != NULL && !IsListEmpty(&Lookup->Asked))
    {
        Name = CONTAINING_RECORD(RemoveHeadList(&Lookup->Asked), ACCOUNT_NAME, Entry);
        LeaveCriticalSection(&Lookup->Lock);
        AccountFind(Lookup, Name);
        EnterCriticalSection(&Lookup->Lock);
        InsertTailList(&Lookup->Found, &Name->Entry);
        if (Lookup->Window != NULL)
            PostMessageW(Lookup->Window, Lookup->Message, 0, 0);
    }
    Lookup->Running = FALSE;
    LeaveCriticalSection(&Lookup->Lock);
    AccountLookupRelease(Lookup);
    FreeLibraryAndExitThread(hDllInstance, 0);
}

PACCOUNT_LOOKUP
AccountLookupCreate(HWND Window, UINT Message, PCWSTR Server)
{
    PACCOUNT_LOOKUP Lookup = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Lookup));
    SIZE_T Size;

    if (Lookup == NULL)
        return NULL;
    if (Server != NULL && Server[0] != UNICODE_NULL)
    {
        Size = (wcslen(Server) + 1) * sizeof(WCHAR);
        Lookup->Server = LocalAlloc(LMEM_FIXED, Size);
        if (Lookup->Server == NULL)
        {
            HeapFree(GetProcessHeap(), 0, Lookup);
            return NULL;
        }
        memcpy(Lookup->Server, Server, Size);
    }
    InitializeCriticalSection(&Lookup->Lock);
    InitializeListHead(&Lookup->Asked);
    InitializeListHead(&Lookup->Found);
    Lookup->References = 1;
    Lookup->Window = Window;
    Lookup->Message = Message;
    return Lookup;
}

VOID
AccountLookupClose(PACCOUNT_LOOKUP Lookup)
{
    EnterCriticalSection(&Lookup->Lock);
    Lookup->Window = NULL;
    LeaveCriticalSection(&Lookup->Lock);
    AccountLookupRelease(Lookup);
}

BOOL
AccountLookupAsk(PACCOUNT_LOOKUP Lookup, PSID Sid)
{
    DWORD Length = GetLengthSid(Sid);
    PACCOUNT_NAME Name = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(ACCOUNT_NAME, Sid) + Length);
    HMODULE Module;
    HANDLE Thread;

    if (Name == NULL)
        return FALSE;
    CopySid(Length, Name->Sid, Sid);
    EnterCriticalSection(&Lookup->Lock);
    InsertTailList(&Lookup->Asked, &Name->Entry);
    if (!Lookup->Running &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)AccountLookupThread, &Module))
    {
        InterlockedIncrement(&Lookup->References);
        Thread = CreateThread(NULL, 0, AccountLookupThread, Lookup, 0, NULL);
        if (Thread != NULL)
        {
            Lookup->Running = TRUE;
            CloseHandle(Thread);
        }
        else
        {
            InterlockedDecrement(&Lookup->References);
            FreeLibrary(Module);
        }
    }
    LeaveCriticalSection(&Lookup->Lock);
    return TRUE;
}

PACCOUNT_NAME
AccountLookupTake(PACCOUNT_LOOKUP Lookup)
{
    PACCOUNT_NAME Name = NULL;

    EnterCriticalSection(&Lookup->Lock);
    if (!IsListEmpty(&Lookup->Found))
        Name = CONTAINING_RECORD(RemoveHeadList(&Lookup->Found), ACCOUNT_NAME, Entry);
    LeaveCriticalSection(&Lookup->Lock);
    return Name;
}
