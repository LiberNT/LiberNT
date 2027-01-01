/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests in the form that a 32-bit program sends them. A handle or a pointer has 32 bits there
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _AFD_HANDLE32
{
    ULONG Handle;
    ULONG Events;
    NTSTATUS Status;
} AFD_HANDLE32;
C_ASSERT(sizeof(AFD_HANDLE32) == 12);

typedef struct _AFD_POLL_INFO32
{
    LARGE_INTEGER Timeout;
    ULONG HandleCount;
    ULONG Exclusive;
    AFD_HANDLE32 Handles[ANYSIZE_ARRAY];
} AFD_POLL_INFO32, *PAFD_POLL_INFO32;
C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO32, Handles) == 16);
C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO, Handles) == 16);

typedef struct _AFD_ACCEPT_DATA32
{
    ULONG UseSAN;
    ULONG SequenceNumber;
    ULONG ListenHandle;
} AFD_ACCEPT_DATA32, *PAFD_ACCEPT_DATA32;
C_ASSERT(sizeof(AFD_ACCEPT_DATA32) == 12);

typedef struct _AFD_SUPER_ACCEPT_INFO32
{
    ULONG AcceptHandle;
    ULONG ReceiveDataLength;
    ULONG LocalAddressLength;
    ULONG RemoteAddressLength;
} AFD_SUPER_ACCEPT_INFO32;
C_ASSERT(sizeof(AFD_SUPER_ACCEPT_INFO32) == 16);

typedef struct _AFD_EVENT_SELECT_INFO32
{
    ULONG EventObject;
    ULONG Events;
} AFD_EVENT_SELECT_INFO32;
C_ASSERT(sizeof(AFD_EVENT_SELECT_INFO32) == 8);

typedef struct _AFD_ENUM_NETWORK_EVENTS_INFO32
{
    ULONG Event;
    ULONG PollEvents;
    NTSTATUS EventStatus[AFD_MAX_EVENTS];
} AFD_ENUM_NETWORK_EVENTS_INFO32;
C_ASSERT(FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO32, EventStatus) == 8);

typedef struct _AFD_TDI_HANDLE_DATA32
{
    ULONG TdiAddressHandle;
    ULONG TdiConnectionHandle;
} AFD_TDI_HANDLE_DATA32;
C_ASSERT(sizeof(AFD_TDI_HANDLE_DATA32) == 8);

typedef struct _SOCK_SHARED_INFO32
{
    UCHAR Common[RTL_SIZEOF_THROUGH_FIELD(SOCK_SHARED_INFO, SocketLastError)];
    ULONG hWnd;
    LONG Unknown;
    DWORD SequenceNumber;
    UINT wMsg;
    LONG AsyncEvents;
    LONG AsyncDisabledEvents;
    DWORD CatalogEntryId;
    SOCKADDR_STORAGE WSLocalAddress;
    SOCKADDR_STORAGE WSRemoteAddress;
} SOCK_SHARED_INFO32;
C_ASSERT(sizeof(SOCK_SHARED_INFO32) == 368);
C_ASSERT(sizeof(PVOID) == 8 || sizeof(SOCK_SHARED_INFO32) == sizeof(SOCK_SHARED_INFO));

/* The length, the level and the type of a control message, without the gap that the header has for 64-bit programs */
#define AFD_CMSG32_HEADER_LENGTH (3 * sizeof(ULONG))

/* For code that runs in the process of the caller */
static inline BOOLEAN
AfdIs32bitCaller(KPROCESSOR_MODE Mode)
{
#ifdef _WIN64
    return Mode != KernelMode && IoIs32bitProcess(NULL);
#else
    UNREFERENCED_PARAMETER(Mode);
    return FALSE;
#endif
}

/* For code that may run anywhere. Reads and writes of a file have no structure */
static inline BOOLEAN
AfdIs32bitIoctl(PIRP Irp)
{
#ifdef _WIN64
    const UCHAR Major = IoGetCurrentIrpStackLocation(Irp)->MajorFunction;

    return (Major == IRP_MJ_DEVICE_CONTROL || Major == IRP_MJ_INTERNAL_DEVICE_CONTROL) && IoIs32bitProcess(Irp);
#else
    UNREFERENCED_PARAMETER(Irp);
    return FALSE;
#endif
}
