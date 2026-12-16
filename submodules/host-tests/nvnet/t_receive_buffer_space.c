/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The nForce receive-buffer-space OID reports every receive descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/nvnet/requests.c"
#include <hostrt.h>

static NDIS_STATUS
QueryUlong(
    PNVNET_ADAPTER Adapter,
    NDIS_OID Oid,
    PULONG Value,
    ULONG BufferLength,
    PULONG BytesWritten,
    PULONG BytesNeeded)
{
    return MiniportQueryInformation(Adapter,
                                    Oid,
                                    Value,
                                    BufferLength,
                                    BytesWritten,
                                    BytesNeeded);
}

int main(void)
{
    NVNET_ADAPTER Adapter;
    ULONG Value;
    ULONG BytesWritten;
    ULONG BytesNeeded;
    NDIS_STATUS Status;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MaximumFrameSize = NVNET_MAXIMUM_FRAME_SIZE;

    Value = 0;
    BytesWritten = 0;
    BytesNeeded = 0;
    Status = QueryUlong(&Adapter,
                        OID_GEN_RECEIVE_BUFFER_SPACE,
                        &Value,
                        sizeof(Value),
                        &BytesWritten,
                        &BytesNeeded);
    HOST_CHECK(Status == NDIS_STATUS_SUCCESS);
    HOST_CHECK(BytesWritten == sizeof(Value));
    HOST_CHECK(BytesNeeded == 0);
    HOST_CHECK(Value == NVNET_RECEIVE_BUFFER_SIZE * NVNET_RECEIVE_DESCRIPTORS);

    Value = 0x11223344;
    BytesWritten = 77;
    BytesNeeded = 88;
    Status = QueryUlong(&Adapter,
                        OID_GEN_RECEIVE_BUFFER_SPACE,
                        &Value,
                        sizeof(Value) - 1,
                        &BytesWritten,
                        &BytesNeeded);
    HOST_CHECK(Status == NDIS_STATUS_BUFFER_TOO_SHORT);
    HOST_CHECK(BytesWritten == 0);
    HOST_CHECK(BytesNeeded == sizeof(Value));
    HOST_CHECK(Value == 0x11223344);

    Value = 0;
    BytesWritten = 0;
    BytesNeeded = 0;
    Status = QueryUlong(&Adapter,
                        OID_GEN_MAXIMUM_TOTAL_SIZE,
                        &Value,
                        sizeof(Value),
                        &BytesWritten,
                        &BytesNeeded);
    HOST_CHECK(Status == NDIS_STATUS_SUCCESS);
    HOST_CHECK(BytesWritten == sizeof(Value));
    HOST_CHECK(BytesNeeded == 0);
    HOST_CHECK(Value == NVNET_MAXIMUM_FRAME_SIZE);

    return HOST_CHECK_DONE();
}
