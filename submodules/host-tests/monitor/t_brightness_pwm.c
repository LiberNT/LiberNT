/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The monitor's PCH PWM backlight follows the brightness actually sent to the miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/monitor/monitor.h"
#include <hostrt.h>
#include <hostregistry.h>

static ULONG FakePwm[0x1000 / sizeof(ULONG)];
static ULONG PwmReads, PwmWrites, PciCalls, MapCount, UnmapCalls, SetCalls, LastSet;
static NTSTATUS SetStatus;

static ULONG FakePwmRead(volatile ULONG *Address);
static VOID FakePwmWrite(volatile ULONG *Address, ULONG Value);

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_ULONG(Address) FakePwmRead(Address)
#define WRITE_REGISTER_ULONG(Address, Value) FakePwmWrite(Address, Value)

#include "drivers/base/monitor/brightness.c"

#define PWM_CTL1_INDEX (0x250 / sizeof(ULONG))
#define PWM_CTL2_INDEX (0x254 / sizeof(ULONG))
#define FAKE_BAR       0xF0000000UL
#define CONTEXT        ((PVOID)(ULONG_PTR)0x5A5A0000)
#define LOWER_DEVICE   ((PDEVICE_OBJECT)(ULONG_PTR)0x5A5A1000)

UNICODE_STRING MonitorRegistryPath;

static IRP FakeIrp;
static ULONG AcpiCalls, AcpiLevel;
static NTSTATUS AcpiStatus;

static ULONG FakePwmRead(volatile ULONG *Address)
{
    ULONG_PTR Offset = (ULONG_PTR)Address - (ULONG_PTR)FakePwm;

    HOST_CHECK(Offset < sizeof(FakePwm) && Offset % sizeof(ULONG) == 0);
    PwmReads++;
    return *Address;
}

static VOID FakePwmWrite(volatile ULONG *Address, ULONG Value)
{
    ULONG_PTR Offset = (ULONG_PTR)Address - (ULONG_PTR)FakePwm;

    HOST_CHECK(Offset < sizeof(FakePwm) && Offset % sizeof(ULONG) == 0);
    PwmWrites++;
    *Address = Value;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PULONG Config = Buffer;

    PciCalls++;
    if (Type != PCIConfiguration || Bus != 0 || Slot != 2 || Offset != 0 || Length < 16 * sizeof(ULONG))
        return 0;
    RtlZeroMemory(Config, 16 * sizeof(ULONG));
    Config[0] = 0x8086;
    Config[2] = 0x03000000;
    Config[4] = FAKE_BAR | 0x4;
    return Length;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(PhysicalAddress.QuadPart == (ULONGLONG)FAKE_BAR + 0xC8000);
    HOST_CHECK(NumberOfBytes == sizeof(FakePwm));
    HOST_CHECK(CacheType == MmNonCached);
    MapCount++;
    return FakePwm;
}

VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    HOST_CHECK(BaseAddress == FakePwm && NumberOfBytes == sizeof(FakePwm));
    UnmapCalls++;
}

static NTSTATUS APIENTRY FakeSetBrightness(PVOID Context, UCHAR Level)
{
    HOST_CHECK(Context == CONTEXT);
    SetCalls++;
    LastSet = Level;
    return SetStatus;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Input = InputBuffer;

    HOST_CHECK(IoControlCode == IOCTL_ACPI_EVAL_METHOD && DeviceObject == LOWER_DEVICE);
    HOST_CHECK(InputBufferLength == sizeof(*Input) && OutputBuffer == NULL && OutputBufferLength == 0);
    HOST_CHECK(Input->Signature == ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE);
    HOST_CHECK(!memcmp(Input->MethodName, "_BCM", 4));
    AcpiCalls++;
    AcpiLevel = Input->IntegerArgument;
    return &FakeIrp;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == LOWER_DEVICE && Irp == &FakeIrp);
    return AcpiStatus;
}

static VOID InitBrightness(_Out_ PMONITOR_BRIGHTNESS Brightness, _In_ UCHAR Current)
{
    RtlZeroMemory(Brightness, sizeof(*Brightness));
    Brightness->Levels[0] = 10;
    Brightness->Levels[1] = 40;
    Brightness->Levels[2] = 50;
    Brightness->Levels[3] = 100;
    Brightness->LevelCount = 4;
    Brightness->Current = Current;
    Brightness->Ac = Current;
    Brightness->Dc = Current;
    Brightness->Source = MonitorBrightnessKmd;
    Brightness->Interface.Context = CONTEXT;
    Brightness->Interface.SetBrightness = FakeSetBrightness;
    KeInitializeMutex(&Brightness->Lock, 0);
    SetCalls = 0;
    LastSet = 0;
    SetStatus = STATUS_SUCCESS;
}

static VOID SetRegisters(_In_ ULONG Ctl1, _In_ ULONG Ctl2)
{
    RtlZeroMemory(FakePwm, sizeof(FakePwm));
    FakePwm[PWM_CTL1_INDEX] = Ctl1;
    FakePwm[PWM_CTL2_INDEX] = Ctl2;
    PwmReads = 0;
    PwmWrites = 0;
    PciCalls = 0;
    MapCount = 0;
    UnmapCalls = 0;
}

#ifdef MONITOR_PWM_PCH_CTL1
static VOID ResetPwmState(_In_ ULONG Enable)
{
    RtlZeroMemory(&MonitorPwmBacklight, sizeof(MonitorPwmBacklight));
    HostRegistryClear();
    if (Enable)
        HostRegistrySet(L"EnablePwmBacklight", REG_DWORD, &Enable, sizeof(Enable), sizeof(ULONG));
}

static VOID ProbePwm(_In_ ULONG Enable)
{
    ResetPwmState(Enable);
    MonitorPwmProbe(NULL);
}
#endif

static NTSTATUS Apply(_In_ PMONITOR_BRIGHTNESS Brightness, _In_ UCHAR Level, _Out_ PBOOLEAN Changed)
{
    MONITOR_DEVICE_EXTENSION Extension;
    NTSTATUS Status;

    RtlZeroMemory(&Extension, sizeof(Extension));
    KeEnterCriticalRegion();
    Status = MonitorBrightnessApplyLocked(&Extension, Brightness, Level, Changed);
    KeLeaveCriticalRegion();
    return Status;
}

static UCHAR QueryCurrent(_In_ PMONITOR_BRIGHTNESS Brightness)
{
    MONITOR_DEVICE_EXTENSION Extension;
    UCHAR Current;
    ULONG Levels;

    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Brightness = Brightness;
    HOST_CHECK(NT_SUCCESS(MonitorBrightnessQuery(&Extension, &Current, NULL, 0, &Levels)));
    HOST_CHECK(Levels == MONITOR_BRIGHTNESS_LEVELS);
    return Current;
}

#ifdef MONITOR_PWM_PCH_CTL1
static VOID CheckStartupUsesCurrentLevel(VOID)
{
    MONITOR_BRIGHTNESS Brightness;

    InitBrightness(&Brightness, 40);
    SetRegisters(0x00000000, 0x1D4C1D4C);
    ResetPwmState(1);
    MonitorPwmStart(&Brightness);
    HOST_CHECK(MonitorPwmBacklight.Owner == &Brightness);
    HOST_CHECK(MonitorPwmBacklight.Enable && MonitorPwmBacklight.Pch == FakePwm);
    HOST_CHECK(MonitorPwmBacklight.Period == 7500 && MapCount == 1);
    HOST_CHECK(PwmWrites == 4);
    HOST_CHECK(FakePwm[PWM_CTL1_INDEX] == 0x80000000UL);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);
}

static VOID CheckEnabledPwmWritesDutyOnly(VOID)
{
    SetRegisters(0x80000000UL, 0x1D4C1D4CUL);
    MonitorPwmApply(MonitorPwmBacklight.Owner, 40);
    HOST_CHECK(PwmWrites == 1);
    HOST_CHECK(FakePwm[PWM_CTL1_INDEX] == 0x80000000UL);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);
}

static VOID CheckEnabledPwmUsesLivePeriod(VOID)
{
    SetRegisters(0x80000000UL, 0x1D4C1D4CUL);
    ProbePwm(1);
    HOST_CHECK(MonitorPwmBacklight.Period == 7500);
    SetRegisters(0x80000000UL, 6000UL << 16);
    MonitorPwmApply(MonitorPwmBacklight.Owner, 40);
    HOST_CHECK(PwmWrites == 1);
    HOST_CHECK(MonitorPwmBacklight.Period == 6000);
    HOST_CHECK(FakePwm[PWM_CTL1_INDEX] == 0x80000000UL);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == ((6000UL << 16) | 2400UL));
}

static VOID CheckStopAndRestart(VOID)
{
    MONITOR_DEVICE_EXTENSION Extension;
    PMONITOR_BRIGHTNESS Brightness;

    SetRegisters(0x00000000UL, 0x1D4C1D4CUL);
    ResetPwmState(1);
    Brightness = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Brightness), MONITOR_TAG);
    HOST_CHECK(Brightness != NULL);
    InitBrightness(Brightness, 40);
    MonitorPwmStart(Brightness);
    HOST_CHECK(MonitorPwmBacklight.Owner == Brightness && MapCount == 1 && UnmapCalls == 0);
    HOST_CHECK(PwmWrites == 4 && FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);

    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Brightness = Brightness;
    MonitorBrightnessStop(&Extension);
    HOST_CHECK(Extension.Brightness == NULL);
    HOST_CHECK(UnmapCalls == 1);
    HOST_CHECK(MonitorPwmBacklight.Owner == NULL && MonitorPwmBacklight.Pch == NULL);
    HOST_CHECK(!MonitorPwmBacklight.Probed && !MonitorPwmBacklight.Enable);

    SetRegisters(0x00000000UL, 0x1D4C1D4CUL);
    ResetPwmState(1);
    Brightness = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Brightness), MONITOR_TAG);
    HOST_CHECK(Brightness != NULL);
    InitBrightness(Brightness, 40);
    MonitorPwmStart(Brightness);
    HOST_CHECK(MonitorPwmBacklight.Owner == Brightness && MapCount == 1 && UnmapCalls == 0);
    HOST_CHECK(PwmWrites == 4 && FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);
    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Brightness = Brightness;
    MonitorBrightnessStop(&Extension);
    HOST_CHECK(UnmapCalls == 1);
}

static VOID CheckUnrelatedStopKeepsPwm(VOID)
{
    MONITOR_DEVICE_EXTENSION Other, Extension;
    PMONITOR_BRIGHTNESS Brightness;
    BOOLEAN Changed;
    NTSTATUS Status;

    SetRegisters(0x00000000UL, 0x1D4C1D4CUL);
    ResetPwmState(1);
    Brightness = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Brightness), MONITOR_TAG);
    HOST_CHECK(Brightness != NULL);
    InitBrightness(Brightness, 40);
    MonitorPwmStart(Brightness);
    HOST_CHECK(MonitorPwmBacklight.Owner == Brightness && MapCount == 1 && UnmapCalls == 0);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);
    PwmWrites = 0;
    PwmReads = 0;
    PciCalls = 0;

    RtlZeroMemory(&Other, sizeof(Other));
    MonitorBrightnessStop(&Other);
    HOST_CHECK(Other.Brightness == NULL && UnmapCalls == 0 && PwmWrites == 0);
    HOST_CHECK(MonitorPwmBacklight.Owner == Brightness && MonitorPwmBacklight.Pch == FakePwm);
    HOST_CHECK(MapCount == 1);

    Status = Apply(Brightness, 47, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed);
    HOST_CHECK(SetCalls == 1 && LastSet == 50);
    HOST_CHECK(Brightness->Current == 47);
    HOST_CHECK(PwmWrites == 1);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);
    HOST_CHECK(UnmapCalls == 0);

    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Brightness = Brightness;
    MonitorBrightnessStop(&Extension);
    HOST_CHECK(UnmapCalls == 1 && Extension.Brightness == NULL);
    MonitorBrightnessStop(&Extension);
    HOST_CHECK(UnmapCalls == 1);
}

static VOID CheckSecondPanelDoesNotWritePwm(VOID)
{
    MONITOR_DEVICE_EXTENSION ExtensionA, ExtensionB;
    PMONITOR_BRIGHTNESS First, Second;
    BOOLEAN Changed;
    NTSTATUS Status;

    SetRegisters(0x00000000UL, 0x1D4C1D4CUL);
    ResetPwmState(1);
    First = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*First), MONITOR_TAG);
    Second = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Second), MONITOR_TAG);
    HOST_CHECK(First != NULL && Second != NULL);

    InitBrightness(First, 40);
    MonitorPwmStart(First);
    HOST_CHECK(MonitorPwmBacklight.Owner == First && PwmWrites == 4);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0BB8UL);
    PwmWrites = 0;
    Status = Apply(First, 50, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed && PwmWrites == 1);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);

    InitBrightness(Second, 10);
    PwmWrites = 0;
    PwmReads = 0;
    PciCalls = 0;
    MapCount = 0;
    UnmapCalls = 0;
    MonitorPwmStart(Second);
    HOST_CHECK(MonitorPwmBacklight.Owner == First && Second->Current == 10);
    HOST_CHECK(PwmWrites == 0 && PwmReads == 0 && PciCalls == 0 && MapCount == 0 && UnmapCalls == 0);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);

    Status = Apply(Second, 100, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed && LastSet == 100 && Second->Current == 100);
    HOST_CHECK(PwmWrites == 0 && PwmReads == 0 && UnmapCalls == 0);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);

    Status = Apply(First, 47, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed && LastSet == 50 && First->Current == 47);
    HOST_CHECK(PwmWrites == 1 && UnmapCalls == 0);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);

    RtlZeroMemory(&ExtensionB, sizeof(ExtensionB));
    ExtensionB.Brightness = Second;
    MonitorBrightnessStop(&ExtensionB);
    HOST_CHECK(UnmapCalls == 0 && MonitorPwmBacklight.Owner == First);
    RtlZeroMemory(&ExtensionA, sizeof(ExtensionA));
    ExtensionA.Brightness = First;
    MonitorBrightnessStop(&ExtensionA);
    HOST_CHECK(UnmapCalls == 1);
}
#endif

static VOID CheckInBetweenLevelUsesNearestForBoth(VOID)
{
    MONITOR_BRIGHTNESS Brightness;
    BOOLEAN Changed;
    NTSTATUS Status;

    InitBrightness(&Brightness, 40);
#ifdef MONITOR_PWM_PCH_CTL1
    MonitorPwmBacklight.Owner = &Brightness;
#endif
    SetRegisters(0x80000000UL, 0x1D4C1D4CUL);
    Status = Apply(&Brightness, 47, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed);
    HOST_CHECK(SetCalls == 1 && LastSet == 50);
    HOST_CHECK(Brightness.Current == 47 && QueryCurrent(&Brightness) == 47);
    HOST_CHECK(PwmWrites == 1);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);
}

static VOID CheckAcpiPathUsesNearestForPwm(VOID)
{
    MONITOR_DEVICE_EXTENSION Extension;
    MONITOR_BRIGHTNESS Brightness;
    BOOLEAN Changed;
    NTSTATUS Status;

    InitBrightness(&Brightness, 40);
    Brightness.Source = MonitorBrightnessAcpi;
#ifdef MONITOR_PWM_PCH_CTL1
    MonitorPwmBacklight.Owner = &Brightness;
#endif
    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.LowerDevice = LOWER_DEVICE;
    SetRegisters(0x80000000UL, 0x1D4C1D4CUL);
    AcpiCalls = 0;
    AcpiLevel = 0;
    AcpiStatus = STATUS_SUCCESS;

    KeEnterCriticalRegion();
    Status = MonitorBrightnessApplyLocked(&Extension, &Brightness, 47, &Changed);
    KeLeaveCriticalRegion();

    HOST_CHECK(NT_SUCCESS(Status) && Changed);
    HOST_CHECK(AcpiCalls == 1 && AcpiLevel == 50);
    HOST_CHECK(Brightness.Current == 47);
    HOST_CHECK(PwmWrites == 1);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);
}

static VOID CheckFailedRequestLeavesPwmAndReadbackAlone(VOID)
{
    MONITOR_BRIGHTNESS Brightness;
    BOOLEAN Changed;
    NTSTATUS Status;

    InitBrightness(&Brightness, 47);
#ifdef MONITOR_PWM_PCH_CTL1
    MonitorPwmBacklight.Owner = &Brightness;
#endif
    SetRegisters(0x80000000UL, 0x1D4C0EA6UL);
    SetStatus = STATUS_ACCESS_DENIED;
    Changed = TRUE;
    Status = Apply(&Brightness, 80, &Changed);
    HOST_CHECK(Status == STATUS_ACCESS_DENIED && !Changed);
    HOST_CHECK(SetCalls == 1 && LastSet == 100);
    HOST_CHECK(Brightness.Current == 47 && QueryCurrent(&Brightness) == 47);
    HOST_CHECK(PwmWrites == 0);
    HOST_CHECK(FakePwm[PWM_CTL2_INDEX] == 0x1D4C0EA6UL);
}

static VOID CheckExistingPathWithPwmDisabled(VOID)
{
    MONITOR_BRIGHTNESS Brightness;
    BOOLEAN Changed;
    NTSTATUS Status;

    SetRegisters(0x00000000UL, 0x1D4C1D4CUL);
    InitBrightness(&Brightness, 40);
#ifdef MONITOR_PWM_PCH_CTL1
    ResetPwmState(0);
    MonitorPwmStart(&Brightness);
    HOST_CHECK(!MonitorPwmBacklight.Enable);
    HOST_CHECK(PciCalls == 0 && MapCount == 0 && PwmReads == 0 && PwmWrites == 0);
#endif
    Status = Apply(&Brightness, 47, &Changed);
    HOST_CHECK(NT_SUCCESS(Status) && Changed);
    HOST_CHECK(SetCalls == 1 && LastSet == 50);
    HOST_CHECK(Brightness.Current == 47 && QueryCurrent(&Brightness) == 47);
    HOST_CHECK(PciCalls == 0 && MapCount == 0 && PwmReads == 0 && PwmWrites == 0);
    HOST_CHECK(FakePwm[PWM_CTL1_INDEX] == 0x00000000UL && FakePwm[PWM_CTL2_INDEX] == 0x1D4C1D4CUL);
}

int main(void)
{
    HostIrql = PASSIVE_LEVEL;
    MonitorBrightnessInitialize();
    RtlInitUnicodeString(&MonitorRegistryPath, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Mon");
#ifdef MONITOR_PWM_PCH_CTL1
    CheckStartupUsesCurrentLevel();
    CheckEnabledPwmWritesDutyOnly();
    CheckEnabledPwmUsesLivePeriod();
#endif
    CheckInBetweenLevelUsesNearestForBoth();
    CheckAcpiPathUsesNearestForPwm();
    CheckFailedRequestLeavesPwmAndReadbackAlone();
#ifdef MONITOR_PWM_PCH_CTL1
    CheckStopAndRestart();
    CheckUnrelatedStopKeepsPwm();
    CheckSecondPanelDoesNotWritePwm();
#endif
    CheckExistingPathWithPwmDisabled();
    return HOST_CHECK_DONE();
}
