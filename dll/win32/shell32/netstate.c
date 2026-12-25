/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether a server answers and the size of its shares, without waiting for it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shlobj.h>
#include <strsafe.h>
#include <debug.h>
#include "../../../base/services/smbc/servers.h"
#include "netstate.h"

#define NET_STATE_LIFETIME_MS   10000
#define NET_STATE_CONNECT_S     3
#define NET_STATE_NAMES         64
#define NET_STATE_THREADS       8

typedef struct _NET_ENTRY
{
    WCHAR Name[MAX_PATH];
    NET_STATE State;
    ULONGLONG AnsweredAt;
    ULONGLONG UsedAt;
    BOOLEAN Answered;
    BOOLEAN Waiting;
    BOOLEAN Asking;
} NET_ENTRY, *PNET_ENTRY;

static SRWLOCK NetLock = SRWLOCK_INIT;
static NET_ENTRY NetEntries[NET_STATE_NAMES];
static ULONG NetThreads;

static BOOL
NetAddressAnswers(_In_ PCWSTR Host)
{
    ADDRINFOW Hints = { 0 }, *List, *Address;
    BOOL Answers = FALSE;

    Hints.ai_family = AF_UNSPEC;
    Hints.ai_socktype = SOCK_STREAM;
    if (GetAddrInfoW(Host, L"445", &Hints, &List) != 0)
        return FALSE;
    for (Address = List; Address != NULL && !Answers; Address = Address->ai_next)
    {
        struct timeval Timeout = { NET_STATE_CONNECT_S, 0 };
        u_long NonBlocking = 1;
        fd_set Connected, Failed;
        SOCKET Socket;

        Socket = socket(Address->ai_family, Address->ai_socktype, Address->ai_protocol);
        if (Socket == INVALID_SOCKET)
            continue;
        if (ioctlsocket(Socket, FIONBIO, &NonBlocking) == 0)
        {
            if (connect(Socket, Address->ai_addr, (int)Address->ai_addrlen) == 0)
            {
                Answers = TRUE;
            }
            else if (WSAGetLastError() == WSAEWOULDBLOCK)
            {
                FD_ZERO(&Connected);
                FD_ZERO(&Failed);
                FD_SET(Socket, &Connected);
                FD_SET(Socket, &Failed);
                Answers = select(0, NULL, &Connected, &Failed, &Timeout) > 0 && FD_ISSET(Socket, &Connected);
            }
        }
        closesocket(Socket);
    }
    FreeAddrInfoW(List);
    return Answers;
}

/* only the port is tried: a logon here could lock the account of the user */
static BOOL
NetServerAnswers(_In_ PCWSTR Server)
{
    WCHAR Address[SMBC_SERVER_NAME_MAX];
    WSADATA Data;
    BOOL Answers;

    if (WSAStartup(MAKEWORD(2, 2), &Data) != 0)
        return FALSE;
    Answers = (SmbcServersAddress(Server, Address, ARRAYSIZE(Address), NULL) && NetAddressAnswers(Address)) ||
              NetAddressAnswers(Server);
    WSACleanup();
    return Answers;
}

static VOID
NetAsk(_In_ PCWSTR Name, _Out_ PNET_STATE State)
{
    WCHAR Root[MAX_PATH + 1];
    ULARGE_INTEGER Free, Total;

    ZeroMemory(State, sizeof(*State));
    if (wcschr(Name + 2, L'\\') == NULL)
    {
        State->Reach = NetServerAnswers(Name + 2) ? NetReachOnline : NetReachOffline;
        return;
    }
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%s\\", Name);
    if (GetDiskFreeSpaceExW(Root, &Free, &Total, NULL))
    {
        State->Reach = NetReachOnline;
        State->FreeBytes = Free.QuadPart;
        State->TotalBytes = Total.QuadPart;
    }
}

static VOID
NetAskWaiting(VOID)
{
    WCHAR Name[MAX_PATH];
    PNET_ENTRY Entry;
    NET_STATE State;
    BOOLEAN Changed;
    ULONG i;

    for (;;)
    {
        AcquireSRWLockExclusive(&NetLock);
        for (i = 0; i < NET_STATE_NAMES && !NetEntries[i].Waiting; i++)
            ;
        if (i == NET_STATE_NAMES)
        {
            ASSERT(NetThreads != 0);
            NetThreads--;
            ReleaseSRWLockExclusive(&NetLock);
            return;
        }
        Entry = &NetEntries[i];
        ASSERT(!Entry->Asking);
        Entry->Waiting = FALSE;
        Entry->Asking = TRUE;
        wcscpy(Name, Entry->Name);
        ReleaseSRWLockExclusive(&NetLock);

        NetAsk(Name, &State);

        AcquireSRWLockExclusive(&NetLock);
        ASSERT(Entry->Asking);
        ASSERT(wcscmp(Entry->Name, Name) == 0);
        Changed = !Entry->Answered || memcmp(&Entry->State, &State, sizeof(State)) != 0;
        Entry->State = State;
        Entry->Answered = TRUE;
        Entry->AnsweredAt = GetTickCount64();
        Entry->Asking = FALSE;
        ReleaseSRWLockExclusive(&NetLock);
        if (Changed)
            SHChangeNotify(SHCNE_FREESPACE, SHCNF_DWORD, NULL, NULL);
    }
}

static DWORD WINAPI
NetStateThread(_In_ PVOID Module)
{
    NetAskWaiting();
    FreeLibraryAndExitThread((HMODULE)Module, 0);
}

static BOOL
NetStartThread(VOID)
{
    HMODULE Module;
    HANDLE Thread;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)NetStateThread, &Module))
        return FALSE;
    Thread = CreateThread(NULL, 0, NetStateThread, Module, 0, NULL);
    if (Thread == NULL)
    {
        FreeLibrary(Module);
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

/* the entry of the name, or the one used the longest ago; NULL when every entry is being asked */
static PNET_ENTRY
NetFindEntry(_In_ PCWSTR Name)
{
    PNET_ENTRY Entry = NULL;
    ULONG i;

    for (i = 0; i < NET_STATE_NAMES; i++)
    {
        if (_wcsicmp(NetEntries[i].Name, Name) == 0)
            return &NetEntries[i];
        if (!NetEntries[i].Waiting && !NetEntries[i].Asking && (Entry == NULL || NetEntries[i].UsedAt < Entry->UsedAt))
            Entry = &NetEntries[i];
    }
    if (Entry != NULL)
    {
        ZeroMemory(Entry, sizeof(*Entry));
        wcscpy(Entry->Name, Name);
    }
    return Entry;
}

BOOL
NetGetState(_In_ PCWSTR Name, _Out_ PNET_STATE State)
{
    ULONGLONG Now = GetTickCount64();
    BOOLEAN Answered, Start = FALSE;
    PNET_ENTRY Entry;
    ULONG i;

    ZeroMemory(State, sizeof(*State));
    if (Name[0] != L'\\' || Name[1] != L'\\' || Name[2] == UNICODE_NULL || wcslen(Name) >= MAX_PATH)
        return FALSE;

    AcquireSRWLockExclusive(&NetLock);
    Entry = NetFindEntry(Name);
    if (Entry == NULL)
    {
        ReleaseSRWLockExclusive(&NetLock);
        return FALSE;
    }
    Entry->UsedAt = Now;
    if (!Entry->Waiting && !Entry->Asking && (!Entry->Answered || Now - Entry->AnsweredAt >= NET_STATE_LIFETIME_MS))
    {
        Entry->Waiting = TRUE;
        Start = NetThreads < NET_STATE_THREADS;
        if (Start)
            NetThreads++;
    }
    Answered = Entry->Answered;
    *State = Entry->State;
    ReleaseSRWLockExclusive(&NetLock);

    if (Start && !NetStartThread())
    {
        AcquireSRWLockExclusive(&NetLock);
        ASSERT(NetThreads != 0);
        NetThreads--;
        /* the threads that run take what waits; without one, the next call asks again */
        for (i = 0; NetThreads == 0 && i < NET_STATE_NAMES; i++)
            NetEntries[i].Waiting = FALSE;
        ReleaseSRWLockExclusive(&NetLock);
    }
    return Answered;
}
