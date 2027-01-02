/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel-Mode Test Suite thermal zone cooling run by the power manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <kmt_test.h>
#include <acpiioct.h>
#include <poclass.h>
#include <libernt/drivers/acpi/acpithermal.h>

#define NDEBUG
#include <debug.h>

/* The zone comes from a test SSDT: _TMP returns TMPV, _AC0 is 333.2 K with the fan in _AL0, _CRT is 399.9 K */
#define TZ_COLD         0x0BB8
#define TZ_ACTIVE       0x0D04
#define TZ_HOT          0x0D7A
#define TZ_ABOVE_HOT    0x0F40
#define TZ_ABOVE_CRT    0x0FA0
#define TZ_TRIP_WAIT_MS 10000
#define TZ_WAIT_MS      3000
#define TZ_STEP_MS      10

static
NTSTATUS
Send(
    _In_ PDEVICE_OBJECT Target,
    _In_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    IoStatus.Status = STATUS_UNSUCCESSFUL;
    IoStatus.Information = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Target, Input, InputLength, Output, OutputLength, FALSE,
                                        &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
EvaluateInteger(
    _In_ PDEVICE_OBJECT Zone,
    _In_ ULONG Method,
    _Out_ PULONG Value)
{
    UCHAR Buffer[sizeof(ACPI_EVAL_OUTPUT_BUFFER) + 16];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    ACPI_EVAL_INPUT_BUFFER Input;
    NTSTATUS Status;

    *Value = MAXULONG;
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Input.MethodNameAsUlong = Method;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = Send(Zone, &Input, sizeof(Input), Buffer, sizeof(Buffer));
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Output->Count < 1) || (Output->Argument[0].Type != ACPI_METHOD_ARGUMENT_INTEGER))
        return STATUS_UNSUCCESSFUL;

    *Value = Output->Argument[0].Argument;
    return STATUS_SUCCESS;
}

static
NTSTATUS
EvaluateWithInteger(
    _In_ PDEVICE_OBJECT Zone,
    _In_ ULONG Method,
    _In_ ULONG Value)
{
    UCHAR Buffer[sizeof(ACPI_EVAL_OUTPUT_BUFFER) + 16];
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Input;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    Input.MethodNameAsUlong = Method;
    Input.IntegerArgument = Value;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    return Send(Zone, &Input, sizeof(Input), Buffer, sizeof(Buffer));
}

static
NTSTATUS
SetTemperature(
    _In_ PDEVICE_OBJECT Zone,
    _In_ ULONG Temperature)
{
    return EvaluateWithInteger(Zone, 'PMTS', Temperature);
}

static
PDEVICE_OBJECT
FindZoneWith(
    _In_ ULONG Method)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT *List, Found = NULL;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Value;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&Driver);
    if (!NT_SUCCESS(Status))
        return NULL;

    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'zTmK');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        if (NT_SUCCESS(Status))
        {
            for (Index = 0; Index < Count; Index++)
            {
                if ((Found == NULL) && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) &&
                    NT_SUCCESS(EvaluateInteger(List[Index], Method, &Value)))
                {
                    Found = List[Index];
                    continue;
                }
                ObDereferenceObject(List[Index]);
            }
        }
        ExFreePoolWithTag(List, 'zTmK');
    }

    ObDereferenceObject(Driver);
    return Found;
}

static
PDEVICE_OBJECT
FindZone(VOID)
{
    return FindZoneWith('PCSG');
}

static
VOID
Sleep(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

/* Milliseconds until the fan reads the expected state, or MAXULONG */
static
ULONG
WaitFan(
    _In_ PDEVICE_OBJECT Zone,
    _In_ ULONG Expected)
{
    ULONG Waited, Fan;

    for (Waited = 0; Waited <= TZ_WAIT_MS; Waited += TZ_STEP_MS)
    {
        if (NT_SUCCESS(EvaluateInteger(Zone, 'NAFG', &Fan)) && (Fan == Expected))
            return Waited;
        Sleep(TZ_STEP_MS);
    }
    return MAXULONG;
}

START_TEST(PoThermalZone)
{
    PDEVICE_OBJECT Zone;
    ULONG Scp, Fan, Counts, Waited;

    Zone = FindZone();
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone\n");
        return;
    }

    ok_eq_hex(EvaluateInteger(Zone, 'PCSG', &Scp), STATUS_SUCCESS);
    ok_eq_hex(EvaluateInteger(Zone, 'NAFG', &Fan), STATUS_SUCCESS);
    ok_eq_hex(EvaluateInteger(Zone, 'TNCG', &Counts), STATUS_SUCCESS);
    trace("boot: _SCP calls %lu last 0x%lx, fan %lu, fan on %lu off %lu, _TMP reads %lu\n",
          Scp >> 8, Scp & 0xFF, Fan, Counts >> 16, (Counts >> 8) & 0xFF, Counts & 0xFF);
    ok((Scp >> 8) >= 1, "_SCP was not evaluated when the zone arrived\n");
    ok_eq_ulong(Scp & 0xFF, 0UL);
    ok_eq_ulong(Fan, 0UL);

    ok_eq_hex(SetTemperature(Zone, TZ_HOT), STATUS_SUCCESS);
    Waited = WaitFan(Zone, 1);
    trace("above _AC0: fan on after %lu ms\n", Waited);
    ok(Waited != MAXULONG, "The fan of _AL0 was not turned on above _AC0\n");

    ok_eq_hex(SetTemperature(Zone, TZ_ACTIVE), STATUS_SUCCESS);
    Sleep(200);
    ok_eq_hex(EvaluateInteger(Zone, 'NAFG', &Fan), STATUS_SUCCESS);
    trace("at _AC0: fan %lu\n", Fan);
    ok_eq_ulong(Fan, 1UL);

    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    Waited = WaitFan(Zone, 0);
    trace("below _AC0: fan off after %lu ms\n", Waited);
    ok(Waited != MAXULONG, "The fan of _AL0 stayed on below _AC0\n");

    ok_eq_hex(SetTemperature(Zone, TZ_ACTIVE), STATUS_SUCCESS);
    Sleep(200);
    ok_eq_hex(EvaluateInteger(Zone, 'NAFG', &Fan), STATUS_SUCCESS);
    trace("cold to _AC0: fan %lu\n", Fan);
    ok_eq_ulong(Fan, 1UL);

    ok_eq_hex(SetTemperature(Zone, TZ_ACTIVE - 1), STATUS_SUCCESS);
    Sleep(200);
    ok_eq_hex(EvaluateInteger(Zone, 'NAFG', &Fan), STATUS_SUCCESS);
    trace("_AC0 - 0.1 K: fan %lu\n", Fan);
    ok_eq_ulong(Fan, 0UL);

    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    ok(WaitFan(Zone, 0) != MAXULONG, "The fan of _AL0 stayed on below _AC0\n");

    ok_eq_hex(EvaluateInteger(Zone, 'PCSG', &Scp), STATUS_SUCCESS);
    ok_eq_hex(EvaluateInteger(Zone, 'TNCG', &Counts), STATUS_SUCCESS);
    trace("end: _SCP calls %lu last 0x%lx, fan on %lu off %lu, _TMP reads %lu\n",
          Scp >> 8, Scp & 0xFF, Counts >> 16, (Counts >> 8) & 0xFF, Counts & 0xFF);

    ObDereferenceObject(Zone);
}

static const GUID CoolingPolicy = {0x94D3A615, 0xA899, 0x4AC5, {0xAE, 0x2B, 0xE4, 0xD8, 0xF6, 0x34, 0x36, 0x7F}};
static KEVENT PolicyEvent;
static ULONG PolicyValue;

static
NTSTATUS
NTAPI
PolicyCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(SettingGuid);
    UNREFERENCED_PARAMETER(Context);

    if (ValueLength == sizeof(ULONG))
    {
        PolicyValue = *(PULONG)Value;
        KeSetEvent(&PolicyEvent, IO_NO_INCREMENT, FALSE);
    }
    return STATUS_SUCCESS;
}

/* The zone follows the system cooling policy setting, whose value is the _SCP mode: 0 active, 1 passive */
START_TEST(PoThermalZonePolicy)
{
    LARGE_INTEGER Timeout;
    PDEVICE_OBJECT Zone;
    PVOID Handle = NULL;
    ULONG Scp = MAXULONG, Expected, Waited;
    NTSTATUS Status;

    Zone = FindZone();
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone\n");
        return;
    }

    KeInitializeEvent(&PolicyEvent, NotificationEvent, FALSE);
    PolicyValue = MAXULONG;
    Status = PoRegisterPowerSettingCallback(NULL, &CoolingPolicy, PolicyCallback, NULL, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Timeout.QuadPart = -10000LL * TZ_WAIT_MS;
        ok_eq_hex(KeWaitForSingleObject(&PolicyEvent, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        PoUnregisterPowerSettingCallback(Handle);
    }

    Expected = (PolicyValue == PASSIVE_COOLING) ? PASSIVE_COOLING : ACTIVE_COOLING;
    for (Waited = 0; Waited <= TZ_WAIT_MS; Waited += TZ_STEP_MS)
    {
        if (NT_SUCCESS(EvaluateInteger(Zone, 'PCSG', &Scp)) && ((Scp & 0xFF) == Expected))
            break;
        Sleep(TZ_STEP_MS);
    }
    trace("cooling policy setting %lu: _SCP calls %lu last 0x%lx\n", PolicyValue, Scp >> 8, Scp & 0xFF);
    ok_eq_ulong(Scp & 0xFF, Expected);

    ObDereferenceObject(Zone);
}

/* Waits for the power manager to act on a trip point; returns only if the system kept running */
static
VOID
TripPoint(
    _In_ ULONG Method,
    _In_ ULONG Temperature,
    _In_ PCSTR Name)
{
    PDEVICE_OBJECT Zone;
    ULONG Trip, Waited;

    Zone = FindZone();
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone\n");
        return;
    }
    if (!NT_SUCCESS(EvaluateInteger(Zone, Method, &Trip)) || (Trip >= Temperature))
    {
        skip(FALSE, "The test zone has no %s below %lu\n", Name, Temperature);
        ObDereferenceObject(Zone);
        return;
    }

    trace("%s %lu: temperature %lu\n", Name, Trip, Temperature);
    ok_eq_hex(SetTemperature(Zone, Temperature), STATUS_SUCCESS);
    for (Waited = 0; Waited < TZ_TRIP_WAIT_MS; Waited += 100)
        Sleep(100);
    ok(FALSE, "The system kept running %lu ms above %s\n", Waited, Name);
    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    ObDereferenceObject(Zone);
}

/* Above _HOT the system hibernates, and shuts down when it cannot */
START_TEST(PoThermalZoneHot)
{
    TripPoint('TOH_', TZ_ABOVE_HOT, "_HOT");
}

/* Above _CRT the system shuts down at once */
START_TEST(PoThermalZoneCritical)
{
    TripPoint('TRC_', TZ_ABOVE_CRT, "_CRT");
}

static
ULONG
ReadCount(
    _In_ PDEVICE_OBJECT Zone)
{
    ULONG Counts = 0;

    ok_eq_hex(EvaluateInteger(Zone, 'TNCG', &Counts), STATUS_SUCCESS);
    return Counts & 0xFF;
}

/* Above _PSV the zone is sampled every _TSP until it has cooled and the processors run at full speed again */
START_TEST(PoThermalZonePassive)
{
    PDEVICE_OBJECT Zone;
    ULONG Trip, Period, Before, Hot, Cooled, After;

    Zone = FindZone();
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone\n");
        return;
    }
    if (!NT_SUCCESS(EvaluateInteger(Zone, 'VSP_', &Trip)) || !NT_SUCCESS(EvaluateInteger(Zone, 'PST_', &Period)) ||
        (Period == 0))
    {
        skip(FALSE, "The test zone has no passive trip point\n");
        ObDereferenceObject(Zone);
        return;
    }

    Before = ReadCount(Zone);
    ok_eq_hex(SetTemperature(Zone, Trip + 100), STATUS_SUCCESS);
    Sleep(2000);
    Hot = ReadCount(Zone);
    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    Sleep(3000);
    Cooled = ReadCount(Zone);
    Sleep(2000);
    After = ReadCount(Zone);

    trace("_PSV %lu, _TSP %lu: _TMP reads %lu in 2 s above _PSV, %lu in 3 s cooling, %lu in the next 2 s\n", Trip, Period,
          (Hot - Before) & 0xFF, (Cooled - Hot) & 0xFF, (After - Cooled) & 0xFF);
    ok(((Hot - Before) & 0xFF) >= 2000 / (Period * 100) - 1, "The zone was not sampled every _TSP above _PSV\n");
    ok(((After - Cooled) & 0xFF) <= 1, "The zone was still sampled after it cooled down\n");
    ObDereferenceObject(Zone);
}

static KEVENT QueryEvent;
static IO_STATUS_BLOCK QueryStatus;
static ACPI_THERMAL_INFORMATION_EX QueryInformation;

/* The query of a zone that was never read, whose answer goes to the static data above */
static
NTSTATUS
QueryZone(
    _In_ PDEVICE_OBJECT Zone)
{
    PIRP Irp;

    RtlZeroMemory(&QueryInformation, sizeof(QueryInformation));
    KeInitializeEvent(&QueryEvent, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_THERMAL_QUERY_INFORMATION, Zone, &QueryInformation, sizeof(ULONG),
                                        &QueryInformation, sizeof(QueryInformation), FALSE, &QueryEvent, &QueryStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    return IoCallDriver(Zone, Irp);
}

/* STATUS_TIMEOUT while the query has no answer */
static
NTSTATUS
WaitQuery(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Timeout.QuadPart = -(LONGLONG)Milliseconds * 10000;
    Status = KeWaitForSingleObject(&QueryEvent, Executive, KernelMode, FALSE, &Timeout);
    return Status == STATUS_SUCCESS ? QueryStatus.Status : Status;
}

/* Milliseconds until _TMP was read again, or MAXULONG */
static
ULONG
WaitRead(
    _In_ PDEVICE_OBJECT Zone,
    _In_ ULONG Before)
{
    ULONG Waited, Counts;

    for (Waited = 0; Waited <= TZ_WAIT_MS; Waited += TZ_STEP_MS)
    {
        if (NT_SUCCESS(EvaluateInteger(Zone, 'TNCG', &Counts)) && (((Counts ^ Before) & 0xFF) != 0))
            return Waited;
        Sleep(TZ_STEP_MS);
    }
    return MAXULONG;
}

/* An embedded controller that does not answer once must not leave the machine without its fan */
START_TEST(PoThermalZoneFailedRead)
{
    PDEVICE_OBJECT Zone;
    ULONG Before, Waited;
    NTSTATUS Status;

    Zone = FindZone();
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone\n");
        return;
    }

    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    ok(WaitFan(Zone, 0) != MAXULONG, "The fan of _AL0 stayed on below _AC0\n");
    Sleep(200);
    ok_eq_hex(EvaluateInteger(Zone, 'TNCG', &Before), STATUS_SUCCESS);

    ok_eq_hex(EvaluateWithInteger(Zone, 'LAFS', 1), STATUS_SUCCESS);
    Waited = WaitRead(Zone, Before);
    ok(Waited != MAXULONG, "The failing _TMP was not read\n");
    Sleep(200);
    Status = QueryZone(Zone);
    ok(NT_SUCCESS(Status), "The query failed with 0x%lx while _TMP fails\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(WaitQuery(TZ_WAIT_MS), STATUS_SUCCESS);
        ok_eq_ulong(QueryInformation.CurrentTemperature, (ULONG)TZ_COLD);
    }

    ok_eq_hex(EvaluateWithInteger(Zone, 'LAFS', 0), STATUS_SUCCESS);
    ok_eq_hex(SetTemperature(Zone, TZ_HOT), STATUS_SUCCESS);
    Waited = WaitFan(Zone, 1);
    trace("above _AC0 after a failed read: fan on after %lu ms\n", Waited);
    ok(Waited != MAXULONG, "The zone is no longer cooled after a failed read of _TMP\n");

    ok_eq_hex(SetTemperature(Zone, TZ_COLD), STATUS_SUCCESS);
    ok(WaitFan(Zone, 0) != MAXULONG, "The fan of _AL0 stayed on below _AC0\n");
    ObDereferenceObject(Zone);
}

/* The zone and fans of PoThermalFan.asl. Power has a byte for each fan with a power resource, in the lists of _AC0 and _AC1 */
START_TEST(PoThermalFanSpeed)
{
    static const struct
    {
        ULONG Temperature;
        ULONG Power;
        PCSTR Name;
    } Steps[] =
    {
        { 3000, 0x0000, "below _AC2" },
        { 3450, 0x0000, "above _AC2" },
        { 3550, 0x0101, "above _AC1" },
        { 3650, 0x0101, "above _AC0" },
        { 3450, 0x0000, "back below _AC1" },
        { 3650, 0x0101, "straight above _AC0" },
        { 3000, 0x0000, "straight below _AC2" },
    };
    PDEVICE_OBJECT Zone;
    ULONG Index, Waited, Levels, Power;

    Zone = FindZoneWith('LVLG');
    if (!Zone)
    {
        skip(FALSE, "No test thermal zone with fan speeds\n");
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Steps); Index++)
    {
        ok_eq_hex(SetTemperature(Zone, Steps[Index].Temperature), STATUS_SUCCESS);
        for (Waited = 0; Waited <= TZ_WAIT_MS; Waited += TZ_STEP_MS)
        {
            if (!NT_SUCCESS(EvaluateInteger(Zone, 'RWPG', &Power)) || (Power == Steps[Index].Power))
                break;
            Sleep(TZ_STEP_MS);
        }
        ok(Power == Steps[Index].Power, "%s: power 0x%04lx, expected 0x%04lx\n", Steps[Index].Name, Power, Steps[Index].Power);
        ok_eq_hex(EvaluateInteger(Zone, 'LVLG', &Levels), STATUS_SUCCESS);
        ok(Levels == 0xEEEEEEEE, "%s: _FSL was called, levels 0x%08lx\n", Steps[Index].Name, Levels);
    }

    ObDereferenceObject(Zone);
}
