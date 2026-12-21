/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GpioClx serves GeneralPurposeIo region accesses through the controller driver's pin callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#define NTAPI
#define VOID void
#define _In_
#define _In_reads_bytes_(x)
#define _Out_writes_bytes_(x)
#define _Inout_
#define _Out_
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define ASSERT(x) do { if (!(x)) { printf("%s: ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define DPRINT1(...)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PASSIVE_LEVEL 0
#define MAXUSHORT 0xFFFF
#define ANYSIZE_ARRAY 1
#define PagedPool 1
#define WDFCX_TAG 0
#define TRUE 1
#define FALSE 0
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define RtlMoveMemory(d, s, n) memmove((d), (s), (n))
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT, PIN_NUMBER, *PPIN_NUMBER, BANK_ID;
typedef unsigned int ULONG;
typedef int32_t NTSTATUS;
typedef unsigned long long ULONG64, *PULONG64;
typedef union { long long QuadPart; } LARGE_INTEGER;
typedef void *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { PVOID OwnerThread; } KMUTEX;
typedef enum { ConnectModeInvalid, ConnectModeInput, ConnectModeOutput } GPIO_CONNECT_IO_PINS_MODE;
typedef struct { BANK_ID BankId; PPIN_NUMBER PinNumberTable; USHORT PinCount; GPIO_CONNECT_IO_PINS_MODE ConnectMode;
                 UCHAR PullConfiguration; USHORT DebounceTimeout; USHORT DriveStrength; } GPIO_CONNECT_IO_PINS_PARAMETERS;
typedef struct { BANK_ID BankId; PPIN_NUMBER PinNumberTable; ULONG PinCount; GPIO_CONNECT_IO_PINS_MODE DisconnectMode;
                 struct { ULONG PreserveConfiguration : 1; } DisconnectFlags; } GPIO_DISCONNECT_IO_PINS_PARAMETERS;
typedef struct { BANK_ID BankId; PULONG64 PinValues; struct { ULONG WriteConfiguredPins : 1; } Flags; } GPIO_READ_PINS_MASK_PARAMETERS;
typedef struct { BANK_ID BankId; ULONG64 SetMask; ULONG64 ClearMask; } GPIO_WRITE_PINS_MASK_PARAMETERS;
typedef struct { ULONG PropertiesLength; UCHAR ConnectionProperties[1]; } RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER,
    *PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER;
typedef NTSTATUS ACPI_GPIO_REGION_ACCESS(PVOID, BOOLEAN, const UCHAR *, ULONG, ULONG, ULONG, PULONG64);
typedef struct { BANK_ID BankId; PPIN_NUMBER PinNumberTable; ULONG PinCount; PVOID Buffer;
                 struct { ULONG WriteConfiguredPins : 1; } Flags; } GPIO_READ_PINS_PARAMETERS;
typedef struct { BANK_ID BankId; PPIN_NUMBER PinNumberTable; ULONG PinCount; PVOID Buffer; } GPIO_WRITE_PINS_PARAMETERS;
typedef struct { PVOID Context; NTSTATUS (*Connect)(PVOID, ACPI_GPIO_REGION_ACCESS *, PVOID); VOID (*Disconnect)(PVOID); }
    ACPI_GPIO_REGION_INTERFACE;
typedef struct
{
    NTSTATUS (*CLIENT_ConnectIoPins)(PVOID, GPIO_CONNECT_IO_PINS_PARAMETERS *);
    NTSTATUS (*CLIENT_DisconnectIoPins)(PVOID, GPIO_DISCONNECT_IO_PINS_PARAMETERS *);
    NTSTATUS (*CLIENT_ReadGpioPinsUsingMask)(PVOID, GPIO_READ_PINS_MASK_PARAMETERS *);
    NTSTATUS (*CLIENT_WriteGpioPinsUsingMask)(PVOID, GPIO_WRITE_PINS_MASK_PARAMETERS *);
    NTSTATUS (*CLIENT_ReadGpioPins)(PVOID, GPIO_READ_PINS_PARAMETERS *);
    NTSTATUS (*CLIENT_WriteGpioPins)(PVOID, GPIO_WRITE_PINS_PARAMETERS *);
} GPIO_CLIENT_REGISTRATION_PACKET;

#define GPIOCLX_MAX_CONNECTION_PINS 64
#include "gpioclx_region_defines.h"
#include "gpioclx_region_file.h"
#pragma pack(push, 1)
#include "gpioclx_region_descriptor.h"
#pragma pack(pop)

typedef struct
{
    GPIO_CLIENT_REGISTRATION_PACKET *Packet;
    struct { PVOID Context; } *Controller;
    struct { USHORT TotalPins; USHORT NumberOfPinsPerBank;
             struct { ULONG FormatIoRequestsAsMasks : 1; ULONG IndependentIoHwSupported : 1; } Flags; } Info;
    BOOLEAN Prepared;
    BOOLEAN Started;
    ACPI_GPIO_REGION_INTERFACE RegionInterface;
    BOOLEAN RegionConnected;
    KMUTEX RegionLock;
    LIST_ENTRY RegionConnections;
} GPIOCLX_DEVICE_CONTEXT, *PGPIOCLX_DEVICE_CONTEXT;

#include "gpioclx_region_connection.h"

static const char *Scenario;
static int Thread = 1;
static int Allocations;

static int KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static PVOID KeGetCurrentThread(void) { return &Thread; }
static void KeWaitForSingleObject(KMUTEX *M, int a, int b, int c, PVOID d)
{
    (void)a; (void)b; (void)c; (void)d;
    ASSERT(M->OwnerThread == NULL);
    M->OwnerThread = &Thread;
}
static void KeReleaseMutex(KMUTEX *M, int Wait) { (void)Wait; ASSERT(M->OwnerThread == &Thread); M->OwnerThread = NULL; }
#define Executive 0
#define KernelMode 0
static PVOID ExAllocatePoolZero(int Type, size_t Size, ULONG Tag) { (void)Type; (void)Tag; Allocations++; return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; Allocations--; free(P); }
static void InitializeListHead(PLIST_ENTRY H) { H->Flink = H->Blink = H; }
static int IsListEmpty(PLIST_ENTRY H) { return H->Flink == H; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY H) { PLIST_ENTRY E = H->Flink; H->Flink = E->Flink; E->Flink->Blink = H; return E; }
static void GpioCxAcquireBankLock(PGPIOCLX_DEVICE_CONTEXT Device, BANK_ID Bank) { (void)Device; (void)Bank; }
static void GpioCxReleaseBankLock(PGPIOCLX_DEVICE_CONTEXT Device, BANK_ID Bank) { (void)Device; (void)Bank; }

static int Connects, Disconnects, Reads, Writes, InterfaceDisconnects;
static GPIO_CONNECT_IO_PINS_MODE LastConnectMode;
static BANK_ID LastBank;
static PIN_NUMBER LastConnectPin;
static int LastPreserve;
static ULONG64 LastSet, LastClear, PinState;

static NTSTATUS ConnectIoPins(PVOID C, GPIO_CONNECT_IO_PINS_PARAMETERS *P)
{
    (void)C;
    Connects++;
    LastConnectMode = P->ConnectMode;
    LastBank = P->BankId;
    LastConnectPin = P->PinNumberTable[0];
    return STATUS_SUCCESS;
}
static NTSTATUS DisconnectIoPins(PVOID C, GPIO_DISCONNECT_IO_PINS_PARAMETERS *P)
{
    (void)C;
    Disconnects++;
    LastPreserve = P->DisconnectFlags.PreserveConfiguration;
    return STATUS_SUCCESS;
}
static NTSTATUS ReadPins(PVOID C, GPIO_READ_PINS_MASK_PARAMETERS *P) { (void)C; Reads++; LastBank = P->BankId; *P->PinValues = PinState; return STATUS_SUCCESS; }
static NTSTATUS WritePins(PVOID C, GPIO_WRITE_PINS_MASK_PARAMETERS *P)
{
    (void)C;
    Writes++;
    LastBank = P->BankId;
    LastSet = P->SetMask;
    LastClear = P->ClearMask;
    return STATUS_SUCCESS;
}

#include "gpioclx_region_code.h"

static ACPI_GPIO_REGION_ACCESS *ConnectedAccess;
static PVOID ConnectedContext;
static NTSTATUS RegionConnect(PVOID Context, ACPI_GPIO_REGION_ACCESS *Access, PVOID AccessContext)
{
    (void)Context;
    ConnectedAccess = Access;
    ConnectedContext = AccessContext;
    return STATUS_SUCCESS;
}
static VOID RegionDisconnect(PVOID Context)
{
    (void)Context;
    InterfaceDisconnects++;
    ASSERT(Disconnects == 0);
}

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s: %s\n", Scenario, What);
        exit(1);
    }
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

static UCHAR TableValue;

static NTSTATUS ReadPinTable(PVOID Context, GPIO_READ_PINS_PARAMETERS *Parameters)
{
    UNREFERENCED_PARAMETER(Context);
    Check(Parameters->BankId == 3 && Parameters->PinCount == 1 && Parameters->PinNumberTable[0] == 8,
          "incorrect read pin table");
    Check(Parameters->Flags.WriteConfiguredPins, "output pin read as input");
    *(PUCHAR)Parameters->Buffer = TableValue;
    return STATUS_SUCCESS;
}

static NTSTATUS WritePinTable(PVOID Context, GPIO_WRITE_PINS_PARAMETERS *Parameters)
{
    UNREFERENCED_PARAMETER(Context);
    Check(Parameters->BankId == 3 && Parameters->PinCount == 1 && Parameters->PinNumberTable[0] == 8,
          "incorrect write pin table");
    TableValue = *(PUCHAR)Parameters->Buffer;
    return STATUS_SUCCESS;
}

int main(void)
{
    static const USHORT PrmuPins[] = { 0x68 }, Prs1Pins[] = { 0x1E, 0x1F }, InputPins[] = { 0x20 };
    UCHAR Prmu[64], Prs1[64], Input[64];
    const ULONG PrmuLength = GpioIo(Prmu, PrmuPins, 1, 0);
    const ULONG Prs1Length = GpioIo(Prs1, Prs1Pins, 2, 0);
    const ULONG InputLength = GpioIo(Input, InputPins, 1, 1);
    static GPIO_CLIENT_REGISTRATION_PACKET Packet = { ConnectIoPins, DisconnectIoPins, ReadPins, WritePins,
                                                      ReadPinTable, WritePinTable };
    static struct { PVOID Context; } Controller;
    GPIOCLX_DEVICE_CONTEXT Device;
    ULONG64 Value;

    memset(&Device, 0, sizeof(Device));
    Device.Packet = &Packet;
    Device.Controller = (void *)&Controller;
    Device.Info.TotalPins = 256;
    Device.Info.NumberOfPinsPerBank = 32;
    Device.Info.Flags.FormatIoRequestsAsMasks = 1;
    Device.Info.Flags.IndependentIoHwSupported = 1;
    Device.Prepared = TRUE;
    Device.Started = TRUE;
    Device.RegionInterface.Connect = RegionConnect;
    Device.RegionInterface.Disconnect = RegionDisconnect;
    InitializeListHead(&Device.RegionConnections);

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

    Scenario = "controller stop";
    GpioCxDisconnectRegion(&Device);
    Check(InterfaceDisconnects == 1 && !Device.RegionConnected, "handler not removed first");
    Check(Disconnects == 2 && LastPreserve, "connections not released with their configuration kept");
    Check(IsListEmpty(&Device.RegionConnections) && Allocations == 0, "connections leaked");
    GpioCxDisconnectRegion(&Device);
    Check(InterfaceDisconnects == 1, "disconnected twice");

    Scenario = "pin table controller";
    Connects = Disconnects = 0;
    Device.Info.Flags.FormatIoRequestsAsMasks = 0;
    GpioCxConnectRegion(&Device);
    Check(Device.RegionConnected && ConnectedAccess != NULL, "table controller not connected");
    Value = 1;
    Check(ConnectedAccess(ConnectedContext, TRUE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "table write failed");
    Check(TableValue == 1, "incorrect table data");
    Value = 0;
    Check(ConnectedAccess(ConnectedContext, FALSE, Prmu, PrmuLength, 0, 1, &Value) == STATUS_SUCCESS, "table read failed");
    Check(Value == 1, "incorrect table value");
    GpioCxDisconnectRegion(&Device);
    Check(Connects == 1 && Disconnects == 1 && LastPreserve, "table pin lifetime mismatch");
    Check(InterfaceDisconnects == 2 && !Allocations, "table controller leaked a connection");

    printf("PASS\n");
    return 0;
}
