/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket handles that a provider makes known to the library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

static INT
AddProviderSocket(
    _In_ PTCATALOG_ENTRY Entry,
    _In_ SOCKET Handle)
{
    PWSSOCKET Socket = WsSockAllocate();
    INT Error;

    if (!Socket)
        return WSAENOBUFS;
    WsSockInitialize(Socket, Entry);
    Error = WsSockAssociateHandle(Socket, Handle, TRUE);

    /* A new socket has two references: one for the handle table and one for this function */
    if (Error != NO_ERROR)
        WsSockDereference(Socket);
    WsSockDereference(Socket);
    return Error;
}

static INT
FindCatalogEntry(
    _In_ DWORD CatalogId,
    _Out_ PTCATALOG_ENTRY *Entry)
{
    PWSPROCESS Process = WsGetProcess();
    PTCATALOG Catalog = Process ? WsProcGetTCatalog(Process) : NULL;

    return Catalog ? WsTcGetEntryFromCatalogEntryId(Catalog, CatalogId, Entry) : WSANOTINITIALISED;
}

SOCKET
WSPAPI
WPUModifyIFSHandle(
    _In_ DWORD dwCatalogEntryId,
    _In_ SOCKET ProposedHandle,
    _Out_ LPINT lpErrno)
{
    PTCATALOG_ENTRY Entry;
    INT Error = FindCatalogEntry(dwCatalogEntryId, &Entry);

    if (Error == NO_ERROR)
    {
        Error = AddProviderSocket(Entry, ProposedHandle);
        WsTcEntryDereference(Entry);
    }
    *lpErrno = Error;
    return Error == NO_ERROR ? ProposedHandle : INVALID_SOCKET;
}

/* TODO: socket handles for providers without handles of their own; none can be made, so there is none to ask or to close */
SOCKET
WSPAPI
WPUCreateSocketHandle(
    _In_ DWORD dwCatalogEntryId,
    _In_ DWORD_PTR dwContext,
    _Out_ LPINT lpErrno)
{
    PTCATALOG_ENTRY Entry;
    INT Error = FindCatalogEntry(dwCatalogEntryId, &Entry);

    if (Error == NO_ERROR)
    {
        WsTcEntryDereference(Entry);
        Error = WSASYSCALLFAILURE;
    }
    *lpErrno = Error;
    return INVALID_SOCKET;
}

/* These calls are for handles that WPUCreateSocketHandle made */
static INT
RefuseProviderHandle(
    _In_ SOCKET Handle,
    _Out_ LPINT ErrorPointer)
{
    PWSSOCKET Socket = WsSockGetSocket(Handle);

    *ErrorPointer = Socket ? WSAEINVAL : WSAENOTSOCK;
    if (Socket)
        WsSockDereference(Socket);
    return SOCKET_ERROR;
}

INT
WSPAPI
WPUCloseSocketHandle(
    _In_ SOCKET s,
    _Out_ LPINT lpErrno)
{
    if (!WsGetProcess())
    {
        *lpErrno = WSANOTINITIALISED;
        return SOCKET_ERROR;
    }
    return RefuseProviderHandle(s, lpErrno);
}

INT
WSPAPI
WPUQuerySocketHandleContext(
    _In_ SOCKET s,
    _Out_ PDWORD_PTR lpContext,
    _Out_ LPINT lpErrno)
{
    return RefuseProviderHandle(s, lpErrno);
}
