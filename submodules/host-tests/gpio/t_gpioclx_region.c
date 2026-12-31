/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GpioClx serves GeneralPurposeIo region accesses through the controller driver's pin callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/cx/gpioclx.c"
#include <hostrt.h>

#define Check(Condition, What) HOST_CHECK_MSG(Condition, "%s: %s", Scenario, What)

static const char *Scenario;

static int Connects, Disconnects, Reads, Writes, InterfaceDisconnects;
static GPIO_CONNECT_IO_PINS_MODE LastConnectMode;
static BANK_ID LastBank;
static PIN_NUMBER LastConnectPin;
static int LastPreserve;
static ULONG64 LastSet, LastClear, PinState;

static NTSTATUS
ConnectIoPins(PVOID C, GPIO_CONNECT_IO_PINS_PARAMETERS *P)
{
    Connects++;
    LastConnectMode = P->ConnectMode;
    LastBank = P->BankId;
    LastConnectPin = P->PinNumberTable[0];
    return STATUS_SUCCESS;
}

static NTSTATUS
DisconnectIoPins(PVOID C, GPIO_DISCONNECT_IO_PINS_PARAMETERS *P)
{
    Disconnects++;
    LastPreserve = P->DisconnectFlags.PreserveConfiguration;
    return STATUS_SUCCESS;
}

static NTSTATUS
ReadPins(PVOID C, GPIO_READ_PINS_MASK_PARAMETERS *P)
{
    Reads++;
    LastBank = P->BankId;
    *P->PinValues = PinState;
    return STATUS_SUCCESS;
}

static NTSTATUS
WritePins(PVOID C, GPIO_WRITE_PINS_MASK_PARAMETERS *P)
{
    Writes++;
    LastBank = P->BankId;
    LastSet = P->SetMask;
    LastClear = P->ClearMask;
    return STATUS_SUCCESS;
}

static int TableReads, TableWrites;
static UCHAR TablePins;

static NTSTATUS
ReadPinTable(PVOID C, GPIO_READ_PINS_PARAMETERS *P)
{
    TableReads++;
    LastBank = P->BankId;
    LastConnectPin = P->PinNumberTable[0];
    HOST_CHECK(P->PinCount == 1 && P->Flags.WriteConfiguredPins);
    *(UCHAR *)P->Buffer = TablePins;
    return STATUS_SUCCESS;
}

static NTSTATUS
WritePinTable(PVOID C, GPIO_WRITE_PINS_PARAMETERS *P)
{
    TableWrites++;
    LastBank = P->BankId;
    LastConnectPin = P->PinNumberTable[0];
    HOST_CHECK(P->PinCount == 1);
    TablePins = *(UCHAR *)P->Buffer;
    return STATUS_SUCCESS;
}

static ACPI_GPIO_REGION_ACCESS *ConnectedAccess;
static PVOID ConnectedContext;

static NTSTATUS NTAPI
RegionConnect(PVOID Context, PACPI_GPIO_REGION_ACCESS Access, PVOID AccessContext)
{
    ConnectedAccess = Access;
    ConnectedContext = AccessContext;
    return STATUS_SUCCESS;
}

static VOID NTAPI
RegionDisconnect(PVOID Context)
{
    InterfaceDisconnects++;
    HOST_CHECK(Disconnects == 0);
}

/* An ACPI GpioIo descriptor (ACPI 6.5, 6.4.3.8.1) consuming pins of \\_SB.GPIO */
static ULONG GpioIo(UCHAR *Out, const USHORT *Pins, ULONG Count, USHORT Restriction)
{
    static const char Source[] = "\\_SB.GPIO";
    const USHORT PinTableOffset = 23, SourceOffset = (USHORT)(PinTableOffset + Count * 2);
    UCHAR *p = Out + 3;
    ULONG Index;

    *p++ = 1;
    *p++ = 1;
    p[0] = 0; p[1] = 0; p += 2;
    p[0] = (UCHAR)Restriction; p[1] = (UCHAR)(Restriction >> 8); p += 2;
    *p++ = 0;
    p[0] = 0; p[1] = 0; p += 2;
    p[0] = 0; p[1] = 0; p += 2;
    p[0] = (UCHAR)PinTableOffset; p[1] = (UCHAR)(PinTableOffset >> 8); p += 2;
    *p++ = 0;
    p[0] = (UCHAR)SourceOffset; p[1] = (UCHAR)(SourceOffset >> 8); p += 2;
    p[0] = 0; p[1] = 0; p += 2;
    p[0] = 0; p[1] = 0; p += 2;
    for (Index = 0; Index < Count; Index++, p += 2)
    {
        p[0] = (UCHAR)Pins[Index];
        p[1] = (UCHAR)(Pins[Index] >> 8);
    }
    memcpy(p, Source, sizeof(Source));
    p += sizeof(Source);
    Out[0] = 0x8C;
    Out[1] = (UCHAR)((p - Out - 3) & 0xFF);
    Out[2] = (UCHAR)((p - Out - 3) >> 8);
    return (ULONG)(p - Out);
}

int
main(void)
{
    static const USHORT PrmuPins[] = { 0x68 }, Prs1Pins[] = { 0x1E, 0x1F }, InputPins[] = { 0x20 };
    UCHAR Prmu[64], Prs1[64], Input[64];
    const ULONG PrmuLength = GpioIo(Prmu, PrmuPins, 1, 0);
    const ULONG Prs1Length = GpioIo(Prs1, Prs1Pins, 2, 0);
    const ULONG InputLength = GpioIo(Input, InputPins, 1, 1);
    static GPIO_CLIENT_REGISTRATION_PACKET Packet = {
        .CLIENT_ConnectIoPins = ConnectIoPins, .CLIENT_DisconnectIoPins = DisconnectIoPins,
        .CLIENT_ReadGpioPinsUsingMask = ReadPins, .CLIENT_WriteGpioPinsUsingMask = WritePins };
    static GPIOCLX_CONTROLLER Controller;
    static GPIOCLX_DEVICE_CONTEXT Device;
    unsigned Before = HostPoolAllocations - HostPoolFrees;
    ULONG64 Value;

    Device.Packet = &Packet;
    Device.Controller = &Controller;
    Device.Info.TotalPins = 256;
    Device.Info.NumberOfPinsPerBank = 32;
    Device.Info.Flags.FormatIoRequestsAsMasks = 1;
    Device.Info.Flags.IndependentIoHwSupported = 1;
    Device.Prepared = TRUE;
    Device.Started = TRUE;
    Device.RegionInterface.Connect = RegionConnect;
    Device.RegionInterface.Disconnect = RegionDisconnect;
    InitializeListHead(&Device.RegionConnections);
    KeInitializeMutex(&Device.RegionLock, 0);

    Scenario = "controller start";
    GpioCxConnectRegion(&Device);
    Check(Device.RegionConnected && ConnectedAccess != NULL && ConnectedContext == &Device, "region not connected");

    Scenario = "PRMU._ON: ESD1 = One (pin 0x68)";
    Value = 1;
    Check(ConnectedAccess(ConnectedContext, TRUE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "write failed");
    Check(Connects == 1 && LastConnectMode == ConnectModeOutput, "pin not connected as an output");
    Check(LastBank == 3 && LastConnectPin == 8, "wrong bank or pin");
    Check(Writes == 1 && LastSet == (1ULL << 8) && LastClear == 0, "pin not driven high");

    Scenario = "PRMU._OFF: ESD1 = Zero";
    Value = 0;
    Check(ConnectedAccess(ConnectedContext, TRUE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "write failed");
    Check(Connects == 1, "connected again");
    Check(Writes == 2 && LastSet == 0 && LastClear == (1ULL << 8), "pin not driven low");

    Scenario = "PRMU._STA: Return (ESD1)";
    PinState = 1ULL << 8;
    Value = 0;
    Check(ConnectedAccess(ConnectedContext, FALSE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "read failed");
    Check(Reads == 1 && Value == 1 && Connects == 1, "pin state not read back");

    Scenario = "two pins, field at index 1";
    PinState = 1ULL << 0x1F;
    Value = 0;
    Check(ConnectedAccess(ConnectedContext, FALSE, Prs1, Prs1Length, 1, 1, &Value) == STATUS_SUCCESS, "read failed");
    Check(Connects == 2 && LastConnectMode == ConnectModeInput && LastBank == 0 && LastConnectPin == 0x1E,
          "first access read did not connect as input");
    Check(Value == 1, "second pin of the connection not read");

    Scenario = "write after a first read";
    Value = 1;
    Check(ConnectedAccess(ConnectedContext, TRUE, Prs1, Prs1Length, 0, 1, &Value) == STATUS_INVALID_DEVICE_REQUEST,
          "direction changed");
    Check(Connects == 2 && Writes == 2, "pins reconfigured");

    Scenario = "input-only connection written first";
    Check(ConnectedAccess(ConnectedContext, TRUE, Input, InputLength, 0, 1, &Value) != STATUS_SUCCESS, "accepted");
    Check(Writes == 2, "input-only pin driven");

    Scenario = "pins past the connection";
    Check(ConnectedAccess(ConnectedContext, FALSE, Prs1, Prs1Length, 1, 2, &Value) == STATUS_INVALID_PARAMETER, "accepted");
    Check(ConnectedAccess(ConnectedContext, FALSE, Prmu, PrmuLength, 1, 1, &Value) == STATUS_INVALID_PARAMETER, "accepted");

    Scenario = "controller that takes pin tables";
    Device.Info.Flags.FormatIoRequestsAsMasks = 0;
    Packet.CLIENT_ReadGpioPins = ReadPinTable;
    Packet.CLIENT_WriteGpioPins = WritePinTable;
    Value = 1;
    Check(ConnectedAccess(ConnectedContext, TRUE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "write failed");
    Check(TableWrites == 1 && TablePins == 1 && LastBank == 3 && LastConnectPin == 8, "pin table not written");
    Value = 0;
    Check(ConnectedAccess(ConnectedContext, FALSE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "read failed");
    Check(TableReads == 1 && Value == 1, "pin table not read back");
    Check(Reads == 2 && Writes == 2, "pin masks used");

    Scenario = "controller stop";
    GpioCxDisconnectRegion(&Device);
    Check(InterfaceDisconnects == 1 && !Device.RegionConnected, "handler not removed first");
    Check(Disconnects == 2 && LastPreserve, "connections not released with their configuration kept");
    Check(IsListEmpty(&Device.RegionConnections) && HostPoolAllocations - HostPoolFrees == Before, "connections leaked");
    GpioCxDisconnectRegion(&Device);
    Check(InterfaceDisconnects == 1, "disconnected twice");

    return HOST_CHECK_DONE();
}
