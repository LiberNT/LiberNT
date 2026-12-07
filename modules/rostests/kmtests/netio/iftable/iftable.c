/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     NETIO GetIfTable2Ex/ConvertInterfaceAliasToLuid kernel exports
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <kmt_test.h>
#include <ndis.h>
#include <netioapi.h>

#define NDEBUG
#include <debug.h>

#include "iftable.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;

static
VOID
TestBadArguments(VOID)
{
    PMIB_IF_TABLE2 Table = NULL;
    NET_LUID Luid;
    NTSTATUS Status;

    Status = GetIfTable2(NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Table = NULL;
    Status = GetIfTable2Ex(MibIfTableNormal, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Table = NULL;
    Status = GetIfTable2Ex((MIB_IF_TABLE_LEVEL)3, &Table);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(Table == NULL, "level 3 left table at %p\n", Table);
    if (Table != NULL)
        FreeMibTable(Table);

    Table = NULL;
    Status = GetIfTable2Ex((MIB_IF_TABLE_LEVEL)77, &Table);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(Table == NULL, "level 77 left table at %p\n", Table);
    if (Table != NULL)
        FreeMibTable(Table);

    RtlZeroMemory(&Luid, sizeof(Luid));
    Status = ConvertInterfaceAliasToLuid(NULL, &Luid);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = ConvertInterfaceAliasToLuid(L"", &Luid);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = ConvertInterfaceAliasToLuid(L"Ethernet", NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
}

static
VOID
TestTable(
    _In_ MIB_IF_TABLE_LEVEL Level,
    _In_ BOOLEAN WantStatistics)
{
    PMIB_IF_TABLE2 Table = NULL;
    ULONG LoopbackCount = 0;
    ULONG AliasedCount = 0;
    ULONG LoopbackIndex = 0;
    ULONG i;
    NTSTATUS Status;

    Status = GetIfTable2Ex(Level, &Table);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || !skip(Table != NULL, "no table\n"))
        return;

    ok(Table->NumEntries >= 1, "NumEntries is %lu\n", Table->NumEntries);
    if (Table->NumEntries == 0)
    {
        FreeMibTable(Table);
        return;
    }

    for (i = 0; i < Table->NumEntries; i++)
    {
        PMIB_IF_ROW2 Row = &Table->Table[i];

        ok(Row->InterfaceLuid.Info.IfType == Row->Type,
           "row %lu luid type %u != row type %u\n", i,
           (ULONG)Row->InterfaceLuid.Info.IfType, (ULONG)Row->Type);
        ok(Row->InterfaceIndex != 0, "row %lu has a zero interface index\n", i);

        if (Row->Type == IF_TYPE_SOFTWARE_LOOPBACK)
        {
            LoopbackCount++;
            LoopbackIndex = i;
        }
        if (Row->Alias[0] != L'\0')
            AliasedCount++;

        if (!WantStatistics)
        {
            ok_eq_ulonglong(Row->InOctets, 0);
            ok_eq_ulonglong(Row->OutOctets, 0);
            ok_eq_ulonglong(Row->InUcastPkts, 0);
            ok_eq_ulonglong(Row->OutUcastPkts, 0);
            ok_eq_ulonglong(Row->InErrors, 0);
            ok_eq_ulonglong(Row->OutErrors, 0);
        }
    }

    ok_eq_ulong(LoopbackCount, 1UL);
    if (LoopbackCount == 1)
    {
        PMIB_IF_ROW2 Row = &Table->Table[LoopbackIndex];

        ok_eq_int(Row->AccessType, NET_IF_ACCESS_LOOPBACK);
        ok(Row->InterfaceAndOperStatusFlags.HardwareInterface == FALSE,
           "loopback is flagged as hardware\n");
        ok(Row->InterfaceAndOperStatusFlags.ConnectorPresent == FALSE,
           "loopback is flagged as connector-present\n");
        ok_eq_int(Row->OperStatus, IfOperStatusUp);
        ok_eq_ulong((ULONG)Row->InterfaceLuid.Info.IfType, (ULONG)IF_TYPE_SOFTWARE_LOOPBACK);
        ok_eq_ulonglong(Row->TransmitLinkSpeed, 1073741824ULL);
        ok_eq_ulonglong(Row->ReceiveLinkSpeed, 1073741824ULL);
    }

    if (WantStatistics)
    {
        ULONG RowWithAlias = Table->NumEntries;
        NET_LUID Luid;
        NET_LUID ZeroLuid;

        RtlZeroMemory(&ZeroLuid, sizeof(ZeroLuid));
        for (i = 0; i < Table->NumEntries; i++)
        {
            if (Table->Table[i].Alias[0] != L'\0')
            {
                RowWithAlias = i;
                break;
            }
        }

        ok(AliasedCount >= 1, "no row carries an alias\n");
        if (!skip(RowWithAlias < Table->NumEntries, "no aliased row\n"))
        {
            WCHAR UpperAlias[IF_MAX_STRING_SIZE + 1];
            ULONG CharIndex;

            RtlZeroMemory(&Luid, sizeof(Luid));
            Status = ConvertInterfaceAliasToLuid(Table->Table[RowWithAlias].Alias, &Luid);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
                ok_eq_ulonglong(Luid.Value, Table->Table[RowWithAlias].InterfaceLuid.Value);

            for (CharIndex = 0; CharIndex <= wcslen(Table->Table[RowWithAlias].Alias); CharIndex++)
            {
                WCHAR Character = Table->Table[RowWithAlias].Alias[CharIndex];

                if (Character >= L'a' && Character <= L'z')
                    Character -= L'a' - L'A';
                UpperAlias[CharIndex] = Character;
            }
            Luid.Value = 0;
            Status = ConvertInterfaceAliasToLuid(UpperAlias, &Luid);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
                ok_eq_ulonglong(Luid.Value, Table->Table[RowWithAlias].InterfaceLuid.Value);
        }

        Luid.Value = ~(ULONG64)0;
        Status = ConvertInterfaceAliasToLuid(L"KmtestNoSuchInterface987654321", &Luid);
        ok(Status != STATUS_SUCCESS, "a missing alias resolved with status %lx\n", Status);
        trace("missing-alias status is %lx, luid %llx\n", Status, Luid.Value);
    }

    FreeMibTable(Table);
}

static
VOID
TestRun(VOID)
{
    TestBadArguments();
    TestTable(MibIfTableNormal, TRUE);
    TestTable(MibIfTableRaw, TRUE);
    TestTable(MibIfTableNormalWithoutStatistics, FALSE);
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode == IOCTL_IFTABLE_RUN)
        TestRun();

    return STATUS_SUCCESS;
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    *DeviceName = L"IfTable";
    *Flags = TESTENTRY_NO_EXCLUSIVE_DEVICE | TESTENTRY_BUFFERED_IO_DEVICE | TESTENTRY_NO_READONLY_DEVICE;

    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}
