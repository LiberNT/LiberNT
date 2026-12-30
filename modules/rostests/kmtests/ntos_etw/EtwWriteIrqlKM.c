/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EtwWrite from raised IRQL, kernel-mode part
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <evntrace.h>

#include "EtwWriteIrql.h"

#define KMT_ETW_IRQL_TAG 'iwEK'

static
NTSTATUS
KmtEtwWriteAtIrql(
    _In_ REGHANDLE RegHandle,
    _In_ USHORT Id,
    _In_ KIRQL Irql,
    _In_ PULONG Payload)
{
    EVENT_DESCRIPTOR Descriptor;
    EVENT_DATA_DESCRIPTOR Data;
    KIRQL OldIrql;
    NTSTATUS Status;

    RtlZeroMemory(&Descriptor, sizeof(Descriptor));
    Descriptor.Id = Id;
    Descriptor.Level = TRACE_LEVEL_INFORMATION;
    EventDataDescCreate(&Data, Payload, 2 * sizeof(ULONG));

    KeRaiseIrql(Irql, &OldIrql);
    Status = EtwWrite(RegHandle, &Descriptor, NULL, 1, &Data);
    KeLowerIrql(OldIrql);

    return Status;
}

START_TEST(EtwWriteIrqlKM)
{
    EVENT_DESCRIPTOR Descriptor;
    REGHANDLE RegHandle = 0;
    PULONG Payload;
    NTSTATUS Status;

    Status = EtwRegister(&KmtEtwIrqlProviderGuid, NULL, NULL, &RegHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    RtlZeroMemory(&Descriptor, sizeof(Descriptor));
    Descriptor.Id = KMT_ETW_IRQL_DISPATCH_EVENT;
    Descriptor.Level = TRACE_LEVEL_INFORMATION;
    Payload = ExAllocatePoolZero(NonPagedPoolNx, 2 * sizeof(ULONG), KMT_ETW_IRQL_TAG);
    ok(Payload != NULL, "no payload\n");
    if (Payload != NULL &&
        !skip(EtwEventEnabled(RegHandle, &Descriptor), "no session enabled the provider\n"))
    {
        Payload[0] = KMT_ETW_IRQL_PAYLOAD0;
        Payload[1] = KMT_ETW_IRQL_PAYLOAD1;

        /* EtwWrite takes nonpaged data at any IRQL */
        Status = KmtEtwWriteAtIrql(RegHandle, KMT_ETW_IRQL_DISPATCH_EVENT, DISPATCH_LEVEL, Payload);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = KmtEtwWriteAtIrql(RegHandle, KMT_ETW_IRQL_HIGH_EVENT, HIGH_LEVEL, Payload);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (Payload != NULL)
        ExFreePoolWithTag(Payload, KMT_ETW_IRQL_TAG);

    Status = EtwUnregister(RegHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
}
