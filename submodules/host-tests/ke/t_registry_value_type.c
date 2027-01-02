/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The kernel's crash control, processor name and time zone reads refuse a value of another type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#if defined(CASE_IODUMP)
#include "ntos/io/iomgr/iodump.c"
#elif defined(CASE_KDDUMP)
#include "ntos/kd64/kddump.c"
#else
#include "ntos/ex/exsysinfo.c"
#endif
#include <hostrt.h>
#include <hostregistry.h>

#if defined(CASE_IODUMP)
ULONG IopAutoReboot;
#elif defined(CASE_KDDUMP)
NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    return STATUS_SUCCESS;
}
#else
RTL_TIME_ZONE_INFORMATION ExpTimeZoneInfo;
ERESOURCE ExpTimeRefreshLock;

BOOLEAN
NTAPI
ExAcquireTimeRefreshLock(
    _In_ BOOLEAN Wait)
{
    KeEnterCriticalRegion();

    if (ExAcquireResourceExclusiveLite(&ExpTimeRefreshLock, Wait))
    {
        return TRUE;
    }

    KeLeaveCriticalRegion();
    return FALSE;
}

VOID
NTAPI
ExReleaseTimeRefreshLock(VOID)
{
    ExReleaseResourceLite(&ExpTimeRefreshLock);
    KeLeaveCriticalRegion();
}
#endif

static const WCHAR One[4] = L"1\0\0";
static UCHAR Binary[64];

static VOID SetString(PCWSTR Name, ULONG TargetSize)
{
    HostRegistrySet(Name, REG_SZ, One, sizeof(One), TargetSize);
}

static VOID SetBinary(PCWSTR Name, ULONG TargetSize)
{
    memset(Binary, 0x41, sizeof(Binary));
    HostRegistrySet(Name, REG_BINARY, Binary, sizeof(Binary), TargetSize);
}

int main(void)
{
#if defined(CASE_IODUMP)
    SetString(L"AutoReboot", sizeof(ULONG));
    IopReadCrashControl();
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string AutoReboot overran the variable it was read into");
    HOST_CHECK_MSG(IopAutoReboot == 0, "the variable a string AutoReboot was read into lost its default");
#elif defined(CASE_KDDUMP)
    ULONG Type = 0;
    BOOLEAN User = TRUE;
    FILE_OBJECT Boot;
    DEVICE_OBJECT Device;

    SetString(L"CrashDumpEnabled", sizeof(ULONG));
    KdpQueryCrashControlPolicy(&Type, &User);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string CrashDumpEnabled overran the variable it was read into");
    HOST_CHECK_MSG(Type == DUMP_TYPE_BITMAP_KERNEL && !User, "a string CrashDumpEnabled lost the default dump type");

    RtlZeroMemory(&Boot, sizeof(Boot));
    RtlZeroMemory(&Device, sizeof(Device));
    Boot.DeviceObject = &Device;
    KdpCrashDumpState.CoreInitialized = TRUE;
    SetString(L"DedicatedDumpPartitionType", sizeof(ULONG));
    HOST_CHECK(!KdpInitializeDedicatedCrashDump(&Boot));
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string DedicatedDumpPartitionType overran the variable it was read into");
    HOST_CHECK_MSG(strcmp(KdpCrashDumpInitializationStage, "raw crash dump disabled or invalid"),
                   "a string DedicatedDumpPartitionType lost the default partition type");
#else
    CHAR Brand[EXP_BRAND_STRING_LENGTH];
    RTL_DYNAMIC_TIME_ZONE_INFORMATION Dynamic;

    HOST_CHECK(NT_SUCCESS(ExInitializeResourceLite(&ExpTimeRefreshLock)));

    SetBinary(L"ProcessorNameString", sizeof(UNICODE_STRING));
    memset(Brand, 0x55, sizeof(Brand));
    ExpQueryProcessorBrandString(Brand);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a binary ProcessorNameString overran the variable it was read into");
    HOST_CHECK_MSG(Brand[0] == 0, "a binary ProcessorNameString left a processor name");

    SetBinary(L"TimeZoneKeyName", sizeof(UNICODE_STRING));
    ExpQueryDynamicTimeZone(&Dynamic);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a binary TimeZoneKeyName overran the variable it was read into");
    HOST_CHECK_MSG(Dynamic.TimeZoneKeyName[0] == 0 && !Dynamic.DynamicDaylightTimeDisabled,
                   "a binary TimeZoneKeyName left a key name");

    SetString(L"DynamicDaylightTimeDisabled", sizeof(ULONG));
    ExpQueryDynamicTimeZone(&Dynamic);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string DynamicDaylightTimeDisabled overran the variable it was read into");
    HOST_CHECK_MSG(Dynamic.TimeZoneKeyName[0] == 0 && !Dynamic.DynamicDaylightTimeDisabled,
                   "a string DynamicDaylightTimeDisabled turned dynamic daylight time off");
#endif
    return HOST_CHECK_DONE();
}
