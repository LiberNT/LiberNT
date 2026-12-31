/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/dprocess.c
 * PURPOSE:     Process Object
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

PWSPROCESS CurrentWsProcess;

static INT
OpenCatalogs(PWSPROCESS Program, HKEY Root)
{
    Program->ProtocolCatalogEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Program->ProtocolCatalogEvent)
        return GetLastError();

    Program->ProtocolCatalog = WsTcAllocate();
    if (!Program->ProtocolCatalog)
        return WSA_NOT_ENOUGH_MEMORY;

    /* FIXME: a protocol catalog that cannot be read must fail the start, now the first use of the empty catalog reads it again */
    WsTcInitializeFromRegistry(Program->ProtocolCatalog, Root, Program->ProtocolCatalogEvent);

    Program->NamespaceCatalogEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Program->NamespaceCatalogEvent)
        return GetLastError();

    Program->NamespaceCatalog = WsNcAllocate();
    if (!Program->NamespaceCatalog)
        return WSA_NOT_ENOUGH_MEMORY;

    return WsNcInitializeFromRegistry(Program->NamespaceCatalog, Root, Program->NamespaceCatalogEvent);
}

/* The process is published when it is complete, other threads use it without a lock */
INT
WSAAPI
WsProcStartup(VOID)
{
    PWSPROCESS Program;
    INT Error;
    HKEY Root;

    Program = HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, sizeof(*Program));
    if (!Program)
        return WSA_NOT_ENOUGH_MEMORY;

    Program->Version = MAKEWORD(2, 2);
    InitializeCriticalSection(&Program->ThreadLock);

    Root = WsOpenRegistryRoot();
    if (Root)
    {
        Error = OpenCatalogs(Program, Root);
        RegCloseKey(Root);
    }
    else
    {
        Error = WSASYSCALLFAILURE;
    }

    if (Error != ERROR_SUCCESS)
    {
        WsProcDelete(Program);
        return Error;
    }

    InterlockedExchangePointer((PVOID *)&CurrentWsProcess, Program);
    return ERROR_SUCCESS;
}

INT
WSAAPI
WsProcGetAsyncHelper(IN PWSPROCESS Program, OUT PHANDLE Handle)
{
    INT Error = ERROR_SUCCESS;

    if (!Program->ApcHelper)
    {
        EnterCriticalSection(&Program->ThreadLock);
        if (!Program->ApcHelper && WahOpenApcHelper(&Program->ApcHelper) != ERROR_SUCCESS)
            Error = WSASYSCALLFAILURE;

        LeaveCriticalSection(&Program->ThreadLock);
    }

    if (Error == ERROR_SUCCESS)
        *Handle = Program->ApcHelper;

    return Error;
}

/* An empty catalog is read again: a process may start before the providers are registered */
PTCATALOG
WSAAPI
WsProcGetTCatalog(IN PWSPROCESS Program)
{
    if (!Program->ProtocolCatalog->ItemCount || WsCheckCatalogState(Program->ProtocolCatalogEvent))
        WsTcRefreshFromRegistry(Program->ProtocolCatalog, Program->ProtocolCatalogEvent);

    return Program->ProtocolCatalog;
}

PNSCATALOG
WSAAPI
WsProcGetNsCatalog(IN PWSPROCESS Program)
{
    if (!Program->NamespaceCatalog->ItemCount || WsCheckCatalogState(Program->NamespaceCatalogEvent))
        WsNcRefreshFromRegistry(Program->NamespaceCatalog, Program->NamespaceCatalogEvent);

    return Program->NamespaceCatalog;
}

VOID
WSAAPI
WsProcSetVersion(IN PWSPROCESS Program, IN WORD VersionRequested)
{
    WORD Current = LOWORD(Program->Version);

    /* The lowest version that was asked for counts */
    if (MAKEWORD(HIBYTE(VersionRequested), LOBYTE(VersionRequested)) < MAKEWORD(HIBYTE(Current), LOBYTE(Current)))
        Program->Version = VersionRequested;
}

BOOL
WSAAPI
WsProcDetachSocket(IN PWSPROCESS Program, IN PWAH_HANDLE Context)
{
    PWSSOCKET Closed = (PWSSOCKET)Context;

    WahRemoveHandleContext(WsSockHandleTable, Context);

    /* The handle of a provider without handles of its own comes from the helper */
    if (!Closed->IsProvider && Program->HandleHelper)
        WahCloseSocketHandle(Program->HandleHelper, (SOCKET)Closed->Handle);

    WsSockDereference(Closed);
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
WsProcDelete(IN PWSPROCESS Program)
{
    InterlockedExchangePointer((PVOID *)&CurrentWsProcess, NULL);

    if (WsSockHandleTable)
        WahEnumerateHandleContexts(WsSockHandleTable, WsSockDeleteSockets, Program);

    if (Program->ApcHelper)
        WahCloseApcHelper(Program->ApcHelper);

    if (Program->HandleHelper)
        WahCloseHandleHelper(Program->HandleHelper);

    if (Program->NotificationHelper)
        WahCloseNotificationHandleHelper(Program->NotificationHelper);

    if (Program->ProtocolCatalog)
    {
        WsTcEnumerateCatalogItems(Program->ProtocolCatalog, CleanupProtocolProvider, NULL);
        WsTcDelete(Program->ProtocolCatalog);
    }

    if (Program->ProtocolCatalogEvent)
        CloseHandle(Program->ProtocolCatalogEvent);

    if (Program->NamespaceCatalog)
    {
        WsNcEnumerateCatalogItems(Program->NamespaceCatalog, CleanupNamespaceProvider, NULL);
        WsNcDelete(Program->NamespaceCatalog);
    }

    if (Program->NamespaceCatalogEvent)
        CloseHandle(Program->NamespaceCatalogEvent);

    DeleteCriticalSection(&Program->ThreadLock);
    HeapFree(WsSockHeap, 0, Program);
}
