/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NdisWriteEventLogEntry status codes and size limit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndis.h>

START_TEST(NdisWriteEventLogEntry)
{
    static const PCWSTR Strings[] = { L"\\Device\\KmtestNdisLog", L"kmtest ndis string" };
    static UCHAR Data[512];
    ULONG DataSize;
    ULONG Index;
    NDIS_STATUS Status;

    if (skip(KmtDriverObject != NULL, "no kmtest driver object\n"))
        return;

    for (Index = 0; Index < sizeof(Data); Index++)
        Data[Index] = (UCHAR)(Index + 1);

    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444901, 0, NULL, 0, NULL);
    ok_eq_hex(Status, NDIS_STATUS_SUCCESS);

    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444902,
                                    RTL_NUMBER_OF(Strings), (PVOID)Strings, 5, Data);
    ok_eq_hex(Status, NDIS_STATUS_SUCCESS);

    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444903,
                                    0, NULL, NDIS_MAX_EVENT_LOG_DATA_SIZE, Data);
    ok_eq_hex(Status, NDIS_STATUS_SUCCESS);

    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444904,
                                    0, NULL, NDIS_MAX_EVENT_LOG_DATA_SIZE + 1, Data);
    ok_eq_hex(Status, NDIS_STATUS_BUFFER_TOO_SHORT);

    DataSize = NDIS_MAX_EVENT_LOG_DATA_SIZE - sizeof(L"kmtest ndis string");
    DataSize = ALIGN_DOWN_BY(DataSize, sizeof(ULONG));
    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444905,
                                    1, (PVOID)&Strings[1], DataSize, Data);
    ok_eq_hex(Status, NDIS_STATUS_SUCCESS);

    Status = NdisWriteEventLogEntry(KmtDriverObject, EVENT_NDIS_DRIVER_FAILURE, 0x4E444906,
                                    1, (PVOID)&Strings[1], DataSize + 1, Data);
    ok_eq_hex(Status, NDIS_STATUS_BUFFER_TOO_SHORT);
}
