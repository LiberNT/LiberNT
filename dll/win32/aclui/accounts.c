/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of accounts, asked for on a thread of their own because a server may have to answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include "accounts.h"

struct _ACCOUNT_LOOKUP {
    CRITICAL_SECTION Lock;
    LONG References;        /* the page and the thread */
    HWND Window;            /* NULL once the page is gone */
    UINT Message;
    BOOL Running;
    LIST_ENTRY Asked;
    LIST_ENTRY Found;
    PWSTR Server;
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
    HeapFree(GetProcessHeap(), 0, Lookup);
}

static VOID
AccountFind(PACCOUNT_LOOKUP Lookup, PACCOUNT_NAME Name)
{
    DWORD NameLength = 0, DomainLength = 0;

    Name->Use = SidTypeUnknown;
    if (LookupAccountSidW(Lookup->Server, Name->Sid, NULL, &NameLength, NULL, &DomainLength, &Name->Use))
    {
        Name->Error = ERROR_NONE_MAPPED;
        return;
    }
    Name->Error = GetLastError();
    if (Name->Error != ERROR_INSUFFICIENT_BUFFER)
        return;
    Name->Name = LocalAlloc(LMEM_ZEROINIT, (NameLength + 1) * sizeof(WCHAR));
    Name->Domain = LocalAlloc(LMEM_ZEROINIT, (DomainLength + 1) * sizeof(WCHAR));
    if (Name->Name == NULL || Name->Domain == NULL)
        Name->Error = ERROR_NOT_ENOUGH_MEMORY;
    else if (LookupAccountSidW(Lookup->Server, Name->Sid, Name->Name, &NameLength, Name->Domain, &DomainLength, &Name->Use))
        Name->Error = ERROR_SUCCESS;
    else
        Name->Error = GetLastError();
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
