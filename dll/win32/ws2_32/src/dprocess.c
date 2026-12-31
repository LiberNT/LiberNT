/*
 * PROJECT:     LiberNT Windows Sockets 2 Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state between the first WSAStartup and the last WSACleanup of the process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

PWSPROCESS CurrentWsProcess;

static INT
OpenCatalogs(PWSPROCESS Process, HKEY Root)
{
    Process->ProtocolCatalogEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Process->ProtocolCatalogEvent)
        return GetLastError();

    Process->ProtocolCatalog = WsTcAllocate();
    if (!Process->ProtocolCatalog)
        return WSA_NOT_ENOUGH_MEMORY;

    /* FIXME: a protocol catalog that cannot be read must fail the start, now the first use of the empty catalog reads it again */
    WsTcInitializeFromRegistry(Process->ProtocolCatalog, Root, Process->ProtocolCatalogEvent);

    Process->NamespaceCatalogEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Process->NamespaceCatalogEvent)
        return GetLastError();

    Process->NamespaceCatalog = WsNcAllocate();
    if (!Process->NamespaceCatalog)
        return WSA_NOT_ENOUGH_MEMORY;

    return WsNcInitializeFromRegistry(Process->NamespaceCatalog, Root, Process->NamespaceCatalogEvent);
}

/* The process is published when it is complete, other threads use it without a lock */
INT
WSAAPI
WsProcStartup(VOID)
{
    PWSPROCESS Process;
    INT Error;
    HKEY Root;

    Process = HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, sizeof(*Process));
    if (!Process)
        return WSA_NOT_ENOUGH_MEMORY;

    Process->Version = MAKEWORD(2, 2);
    InitializeCriticalSection(&Process->ThreadLock);

    Root = WsOpenRegistryRoot();
    if (Root)
    {
        Error = OpenCatalogs(Process, Root);
        RegCloseKey(Root);
    }
    else
    {
        Error = WSASYSCALLFAILURE;
    }

    if (Error != ERROR_SUCCESS)
    {
        WsProcDelete(Process);
        return Error;
    }

    InterlockedExchangePointer((PVOID *)&CurrentWsProcess, Process);
    return ERROR_SUCCESS;
}

INT
WSAAPI
WsProcGetAsyncHelper(IN PWSPROCESS Process, OUT PHANDLE Handle)
{
    INT Error = ERROR_SUCCESS;

    if (!Process->ApcHelper)
    {
        EnterCriticalSection(&Process->ThreadLock);
        if (!Process->ApcHelper && WahOpenApcHelper(&Process->ApcHelper) != ERROR_SUCCESS)
            Error = WSASYSCALLFAILURE;

        LeaveCriticalSection(&Process->ThreadLock);
    }

    if (Error == ERROR_SUCCESS)
        *Handle = Process->ApcHelper;

    return Error;
}

/* An empty catalog is read again: a process may start before the providers are registered */
PTCATALOG
WSAAPI
WsProcGetTCatalog(IN PWSPROCESS Process)
{
    if (!Process->ProtocolCatalog->ItemCount || WsCheckCatalogState(Process->ProtocolCatalogEvent))
        WsTcRefreshFromRegistry(Process->ProtocolCatalog, Process->ProtocolCatalogEvent);

    return Process->ProtocolCatalog;
}

PNSCATALOG
WSAAPI
WsProcGetNsCatalog(IN PWSPROCESS Process)
{
    if (!Process->NamespaceCatalog->ItemCount || WsCheckCatalogState(Process->NamespaceCatalogEvent))
        WsNcRefreshFromRegistry(Process->NamespaceCatalog, Process->NamespaceCatalogEvent);

    return Process->NamespaceCatalog;
}

VOID
WSAAPI
WsProcSetVersion(IN PWSPROCESS Process, IN WORD VersionRequested)
{
    WORD Current = LOWORD(Process->Version);

    /* The lowest version that was asked for counts */
    if (MAKEWORD(HIBYTE(VersionRequested), LOBYTE(VersionRequested)) < MAKEWORD(HIBYTE(Current), LOBYTE(Current)))
        Process->Version = VersionRequested;
}

BOOL
WSAAPI
WsProcDetachSocket(IN PWSPROCESS Process, IN PWAH_HANDLE Handle)
{
    PWSSOCKET Socket = (PWSSOCKET)Handle;

    WahRemoveHandleContext(WsSockHandleTable, Handle);

    /* The handle of a provider without handles of its own comes from the helper */
    if (!Socket->IsProvider && Process->HandleHelper)
        WahCloseSocketHandle(Process->HandleHelper, (SOCKET)Socket->Handle);

    WsSockDereference(Socket);
    return TRUE;
}

static BOOL WSAAPI
CleanupProtocolProvider(PVOID Context, PTCATALOG_ENTRY Entry)
{
    INT Error;

    if (Entry->Provider)
        WsTpWSPCleanup(Entry->Provider, &Error);

    return TRUE;
}

static BOOL WSAAPI
CleanupNamespaceProvider(PVOID Context, PNSCATALOG_ENTRY Entry)
{
    if (Entry->Provider)
        WsNpNSPCleanup(Entry->Provider);

    return TRUE;
}

/* Also takes a process whose start has failed half way */
VOID
WSAAPI
WsProcDelete(IN PWSPROCESS Process)
{
    CurrentWsProcess = NULL;

    if (WsSockHandleTable)
        WahEnumerateHandleContexts(WsSockHandleTable, WsSockDeleteSockets, Process);

    if (Process->ApcHelper)
        WahCloseApcHelper(Process->ApcHelper);

    if (Process->HandleHelper)
        WahCloseHandleHelper(Process->HandleHelper);

    if (Process->NotificationHelper)
        WahCloseNotificationHandleHelper(Process->NotificationHelper);

    if (Process->ProtocolCatalog)
    {
        WsTcEnumerateCatalogItems(Process->ProtocolCatalog, CleanupProtocolProvider, NULL);
        WsTcDelete(Process->ProtocolCatalog);
    }

    if (Process->ProtocolCatalogEvent)
        CloseHandle(Process->ProtocolCatalogEvent);

    if (Process->NamespaceCatalog)
    {
        WsNcEnumerateCatalogItems(Process->NamespaceCatalog, CleanupNamespaceProvider, NULL);
        WsNcDelete(Process->NamespaceCatalog);
    }

    if (Process->NamespaceCatalogEvent)
        CloseHandle(Process->NamespaceCatalogEvent);

    DeleteCriticalSection(&Process->ThreadLock);
    HeapFree(WsSockHeap, 0, Process);
}
