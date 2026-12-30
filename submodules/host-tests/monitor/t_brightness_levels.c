/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The brightness of the display miniport is used when it reports two defaults and 101 levels
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 *
 * DXGK_BRIGHTNESS_GET_POSSIBLE: the first value is the default on AC power, the second the default on DC power, and the
 * levels of the panel follow.
 */

#include "drivers/base/monitor/brightness.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((PVOID)(ULONG_PTR)0x5A5A0000)
#define AC_DEFAULT 100
#define DC_DEFAULT 40
#define CURRENT_LEVEL 78

static DEVICE_OBJECT LowerDevice;
static IRP Irp;
static IO_STACK_LOCATION Stack[2];
static PIO_STATUS_BLOCK IrpStatus;
static ULONG LevelCount, Dereferences;
static BOOLEAN Defaults;

static NTSTATUS APIENTRY FakeGetPossible(PVOID Context, ULONG BufferSize, PUCHAR Count, PUCHAR Levels)
{
    ULONG Index, Used = 0;

    HOST_CHECK(Context == MINIPORT_CONTEXT);
    *Count = 0;
    if (BufferSize < LevelCount + (Defaults ? 2 : 0))
        return STATUS_BUFFER_TOO_SMALL;
    if (Defaults)
    {
        Levels[Used++] = AC_DEFAULT;
        Levels[Used++] = DC_DEFAULT;
    }
    for (Index = 0; Index < LevelCount; Index++)
        Levels[Used++] = (UCHAR)(100 - Index);
    *Count = (UCHAR)Used;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY FakeSet(PVOID Context, UCHAR Level) { (void)Context; (void)Level; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY FakeGet(PVOID Context, PUCHAR Level) { (void)Context; *Level = CURRENT_LEVEL; return STATUS_SUCCESS; }
static VOID NTAPI FakeReference(PVOID Context) { (void)Context; }
static VOID NTAPI FakeDereference(PVOID Context) { (void)Context; Dereferences++; }

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    (void)Buffer; (void)Length; (void)StartingOffset; (void)Event;
    HOST_CHECK(MajorFunction == IRP_MJ_PNP && DeviceObject == &LowerDevice);
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    Irp.StackCount = RTL_NUMBER_OF(Stack);
    Irp.CurrentLocation = RTL_NUMBER_OF(Stack);
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    IrpStatus = IoStatusBlock;
    return &Irp;
}

/* A miniport with the first version of the interface only */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Request)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Request);
    PDXGK_BRIGHTNESS_INTERFACE Interface = (PDXGK_BRIGHTNESS_INTERFACE)Next->Parameters.QueryInterface.Interface;

    HOST_CHECK(DeviceObject == &LowerDevice && Next->MinorFunction == IRP_MN_QUERY_INTERFACE);
    if (!IsEqualGUID(Next->Parameters.QueryInterface.InterfaceType, &MonitorGuidBrightness))
        return IrpStatus->Status = STATUS_NOT_SUPPORTED;
    Interface->Context = MINIPORT_CONTEXT;
    Interface->InterfaceReference = FakeReference;
    Interface->InterfaceDereference = FakeDereference;
    Interface->GetPossibleBrightness = FakeGetPossible;
    Interface->SetBrightness = FakeSet;
    Interface->GetBrightness = FakeGet;
    return IrpStatus->Status = STATUS_SUCCESS;
}

static VOID CheckLevels(BOOLEAN WithDefaults, ULONG Count)
{
    MONITOR_DEVICE_EXTENSION Extension;
    MONITOR_BRIGHTNESS Brightness;
    BOOLEAN Used;
    ULONG Index;

    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Brightness, sizeof(Brightness));
    Brightness.Source = MonitorBrightnessAcpi;
    Extension.LowerDevice = &LowerDevice;
    Defaults = WithDefaults;
    LevelCount = Count;
    Dereferences = 0;

    Used = MonitorBrightnessFromMiniport(&Extension, &Brightness);
    HOST_CHECK_MSG(Used, "a miniport with %u defaults and %u levels is not used", WithDefaults ? 2 : 0, (unsigned)Count);
    if (!Used)
        return;
    HOST_CHECK(Brightness.Source == MonitorBrightnessKmd && Dereferences == 0);
    HOST_CHECK_MSG(Brightness.LevelCount == Count, "%u levels instead of %u", (unsigned)Brightness.LevelCount, (unsigned)Count);
    HOST_CHECK(Brightness.Levels[0] == 101 - Count && Brightness.Levels[Brightness.LevelCount - 1] == 100);
    for (Index = 1; Index < Brightness.LevelCount; Index++)
        HOST_CHECK(Brightness.Levels[Index] == Brightness.Levels[Index - 1] + 1);
    HOST_CHECK(Brightness.Current == CURRENT_LEVEL && Brightness.Ac == CURRENT_LEVEL && Brightness.Dc == CURRENT_LEVEL);
}

int main(void)
{
    HostIrql = PASSIVE_LEVEL;
    CheckLevels(TRUE, 101);
    CheckLevels(FALSE, 101);
    CheckLevels(FALSE, 100);
    return HOST_CHECK_DONE();
}
