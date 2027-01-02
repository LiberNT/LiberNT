/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TCP address association and connected socket options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/tcpsettings.h>

NTSTATUS
TCPAssociate(PCONNECTION_ENDPOINT Connection, PADDRESS_FILE File)
{
    PCONNECTION_ENDPOINT *Slot;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    LockObject(File);
    if (!Connection->Closing && !Connection->AddressFile && File->Sharers && File->Protocol == IPPROTO_TCP)
    {
        Slot = &File->Connection;
        while (*Slot)
            Slot = &(*Slot)->Next;
        ReferenceObject(File);
        ReferenceObject(Connection);
        Connection->AddressFile = File;
        *Slot = Connection;
        WriteULongRelease(&Connection->InitialRto, File->InitialRto);
        if (File->PendingKeepAliveSet)
            TCPSetKeepAlive(Connection, File->PendingKeepAlive);
        if (File->PendingKeepAliveValuesSet)
            TCPSetKeepAliveValues(Connection, File->PendingKeepAliveTime, File->PendingKeepAliveInterval);
        if (File->PendingKeepAliveCountSet)
            TCPSetKeepAliveCount(Connection, File->PendingKeepAliveCount);
        if (File->PendingNoDelaySet)
            TCPSetNoDelay(Connection, File->PendingNoDelay);
        Status = STATUS_SUCCESS;
    }
    UnlockObject(File);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}

static TDI_STATUS
SetOption(PADDRESS_FILE File, PCONNECTION_ENDPOINT Connection, ULONG Option, PVOID Data, UINT Size)
{
    ULONG Values[3] = {0};
    BOOLEAN Deferred = !Connection || !Connection->SocketContext;
    BOOLEAN Enabled;
    ULONG Length;

    ASSERT(LibTCPCoreHeld());
    if (File)
    {
        ASSERT_TCPIP_OBJECT_LOCKED(File);
        ASSERT(Connection == File->Connection);
    }
    else
    {
        ASSERT(Connection != NULL);
        ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    }
    if (Option == TCP_SOCKET_NODELAY)
        Length = sizeof(BOOLEAN);
    else if (Option == TCP_SET_PROBE_TIMES)
        Length = sizeof(Values);
    else
        Length = sizeof(ULONG);
    if (!Data || Size < Length)
        return TDI_INVALID_PARAMETER;
    if (!File && Deferred)
    {
        /* Winsock retains TCP_NODELAY after the transport has detached. */
        if (Option == TCP_SOCKET_NODELAY && !Connection->Closing && Connection->SendShutdown && Connection->ReceiveShutdown)
            return TDI_SUCCESS;
        return TDI_INVALID_STATE;
    }
    RtlCopyMemory(Values, Data, Length);
    Enabled = Values[0] != 0;
    switch (Option)
    {
        case TCP_SET_INITIAL_RTO:
            if (!File || File->Protocol != IPPROTO_TCP || Size != sizeof(ULONG) || (Values[0] >> 16) > MAXUCHAR)
                return TDI_INVALID_PARAMETER;
            File->InitialRto = Values[0];
            if (Connection)
                WriteULongRelease(&Connection->InitialRto, Values[0]);
            if (File->Listener)
                WriteULongRelease(&File->Listener->InitialRto, Values[0]);
            break;
        case TCP_SOCKET_NODELAY:
            if (!Deferred)
                return TCPSetNoDelay(Connection, Enabled);
            File->PendingNoDelaySet = TRUE;
            File->PendingNoDelay = Enabled;
            break;
        case TCP_SET_PROBING:
        case TCP_SET_PROBE_TIMES:
            if (!Deferred)
            {
                NTSTATUS Status = TCPSetKeepAlive(Connection, Enabled);

                if (!NT_SUCCESS(Status) || Option == TCP_SET_PROBING)
                    return Status;
                return TCPSetKeepAliveValues(Connection, Values[1], Values[2]);
            }
            File->PendingKeepAliveSet = TRUE;
            File->PendingKeepAlive = Enabled;
            if (Option == TCP_SET_PROBE_TIMES)
            {
                File->PendingKeepAliveValuesSet = TRUE;
                File->PendingKeepAliveTime = Values[1];
                File->PendingKeepAliveInterval = Values[2];
            }
            break;
        case TCP_SET_PROBE_COUNT:
            if (!Deferred)
                return TCPSetKeepAliveCount(Connection, Values[0]);
            File->PendingKeepAliveCountSet = TRUE;
            File->PendingKeepAliveCount = Values[0];
            break;
        case TCP_SOCKET_QOS_DSCP:
            if (File || (Values[0] != QOS_MARK_UNMARKED && Values[0] > QOS_MARK_DSCP_LAST))
                return TDI_INVALID_PARAMETER;
            return TCPSetQosTos(Connection, Values[0] == QOS_MARK_UNMARKED ? 0 : (UCHAR)(Values[0] << 2));
        default:
            return TDI_INVALID_PARAMETER;
    }
    return TDI_SUCCESS;
}

TDI_STATUS
SetConnectionInfo(TDIObjectID *ID, PADDRESS_FILE File, PVOID Buffer, UINT Size)
{
    TDI_STATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!ID || !File || ID->toi_type != INFO_TYPE_CONNECTION)
        return TDI_INVALID_PARAMETER;
    LOCK_TCPIP_CORE();
    LockObject(File);
    Status = SetOption(File, File->Connection, ID->toi_id, Buffer, Size);
    UnlockObject(File);
    UNLOCK_TCPIP_CORE();
    return Status;
}

TDI_STATUS
SetConnectionEndpointInfo(TDIObjectID *ID, PCONNECTION_ENDPOINT Connection, PVOID Buffer, UINT Size)
{
    TDI_STATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!ID || !Connection || ID->toi_type != INFO_TYPE_CONNECTION)
        return TDI_INVALID_PARAMETER;
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    Status = SetOption(NULL, Connection, ID->toi_id, Buffer, Size);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}
