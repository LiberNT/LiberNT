/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            lib/ntdll/rtl/process.c
 * PURPOSE:         Process functions
 * PROGRAMMER:      Ariadne (ariadne@xs4all.nl)
 * UPDATE HISTORY:
 *                  Created 01/11/98
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define CHECKED_BUILD_NUMBER 0xC0000000
#define FREE_BUILD_NUMBER 0xF0000000
#define ELEVATION_FLAGS_SHIFT 1
#define ELEVATION_FLAGS_MASK 7
#define ELEVATION_FLAGS_ALWAYS 8

typedef struct _RTLP_OSVERSIONINFOEX2
{
    RTL_OSVERSIONINFOEXW Ex;
    ULONG SuiteMask;
    ULONG Reserved;
} RTLP_OSVERSIONINFOEX2, *PRTLP_OSVERSIONINFOEX2;

C_ASSERT(sizeof(RTL_OSVERSIONINFOEXW) == 284);
C_ASSERT(sizeof(RTLP_OSVERSIONINFOEX2) == 292);

static
USHORT
RtlpReportedSuiteMask(VOID)
{
    USHORT SuiteMask = (USHORT)SharedUserData->SuiteMask;

    /* A terminal server that serves one user only reports the single-user suite */
    if (SuiteMask & VER_SUITE_SINGLEUSERTS)
        SuiteMask &= ~VER_SUITE_TERMINAL;
    return SuiteMask;
}

NTSTATUS
NTAPI
RtlGetVersion(
    _Out_ PRTL_OSVERSIONINFOW Info)
{
    PPEB Peb = NtCurrentPeb();
    PRTL_OSVERSIONINFOEXW Ex = (PRTL_OSVERSIONINFOEXW)Info;
    ULONG Length = 0;

    Info->dwMajorVersion = Peb->OSMajorVersion;
    Info->dwMinorVersion = Peb->OSMinorVersion;
    Info->dwBuildNumber = Peb->OSBuildNumber;
    Info->dwPlatformId = Peb->OSPlatformId;

    if (Peb->CSDVersion.Buffer)
    {
        Length = min(Peb->CSDVersion.Length / sizeof(WCHAR), RTL_NUMBER_OF(Info->szCSDVersion) - 1);
        RtlCopyMemory(Info->szCSDVersion, Peb->CSDVersion.Buffer, Length * sizeof(WCHAR));
    }
    Info->szCSDVersion[Length] = UNICODE_NULL;

    if (Info->dwOSVersionInfoSize != sizeof(RTL_OSVERSIONINFOEXW) &&
        Info->dwOSVersionInfoSize != sizeof(RTLP_OSVERSIONINFOEX2))
    {
        return STATUS_SUCCESS;
    }

    Ex->wServicePackMajor = HIBYTE(Peb->OSCSDVersion);
    Ex->wServicePackMinor = LOBYTE(Peb->OSCSDVersion);
    Ex->wSuiteMask = RtlpReportedSuiteMask();
    Ex->wProductType = (UCHAR)SharedUserData->NtProductType;
    if (Info->dwOSVersionInfoSize == sizeof(RTLP_OSVERSIONINFOEX2))
        ((PRTLP_OSVERSIONINFOEX2)Info)->SuiteMask = RtlpReportedSuiteMask();
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlGetNtVersionNumbers(
    _Out_opt_ PULONG MajorVersion,
    _Out_opt_ PULONG MinorVersion,
    _Out_opt_ PULONG BuildNumber)
{
    PPEB Peb = NtCurrentPeb();

    if (MajorVersion)
        *MajorVersion = Peb->OSMajorVersion;
    if (MinorVersion)
        *MinorVersion = Peb->OSMinorVersion;
    if (BuildNumber)
        *BuildNumber = Peb->OSBuildNumber | (DBG ? CHECKED_BUILD_NUMBER : FREE_BUILD_NUMBER);
}

BOOLEAN
NTAPI
RtlGetNtProductType(
    _Out_ PNT_PRODUCT_TYPE ProductType)
{
    *ProductType = SharedUserData->NtProductType;
    return SharedUserData->ProductTypeIsValid;
}

static
ULONG
RtlpQueryDeviceFamilyValue(
    _In_ PCWSTR KeyPath,
    _In_ PCWSTR ValueName,
    _In_ ULONG DefaultValue)
{
    struct
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        ULONG Tail;
    } Buffer;
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG Length, Value = DefaultValue;
    NTSTATUS Status;
    HANDLE Key;

    RtlInitUnicodeString(&Name, KeyPath);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return DefaultValue;

    RtlInitUnicodeString(&Name, ValueName);
    Status = NtQueryValueKey(Key, &Name, KeyValuePartialInformation, &Buffer, sizeof(Buffer), &Length);
    if (NT_SUCCESS(Status) && Buffer.Information.Type == REG_DWORD &&
        Buffer.Information.DataLength == sizeof(Value))
    {
        RtlCopyMemory(&Value, Buffer.Information.Data, sizeof(Value));
    }
    NtClose(Key);
    return Value;
}

VOID
NTAPI
RtlGetDeviceFamilyInfoEnum(
    _Out_opt_ PULONGLONG UapInfo,
    _Out_opt_ PULONG DeviceFamily,
    _Out_opt_ PULONG DeviceForm)
{
    PPEB Peb = NtCurrentPeb();
    ULARGE_INTEGER Version;
    ULONG Value;

    if (UapInfo)
    {
        Value = RtlpQueryDeviceFamilyValue(UNIFIEDBUILDREVISION_KEY, UNIFIEDBUILDREVISION_VALUE, UNIFIEDBUILDREVISION_MIN);
        Version.HighPart = MAKELONG(Peb->OSMinorVersion, Peb->OSMajorVersion);
        Version.LowPart = MAKELONG(Value, Peb->OSBuildNumber);
        *UapInfo = Version.QuadPart;
    }

    if (DeviceFamily)
    {
        *DeviceFamily = SharedUserData->NtProductType == NtProductWinNt ? DEVICEFAMILYINFOENUM_DESKTOP :
                                                                         DEVICEFAMILYINFOENUM_SERVER;
    }

    if (DeviceForm)
    {
        Value = RtlpQueryDeviceFamilyValue(DEVICEFAMILYDEVICEFORM_KEY, DEVICEFAMILYDEVICEFORM_VALUE,
                                           DEVICEFAMILYDEVICEFORM_UNKNOWN);
        *DeviceForm = Value <= DEVICEFAMILYDEVICEFORM_MAX ? Value : DEVICEFAMILYDEVICEFORM_UNKNOWN;
    }
}

/* FIXME: only the desktop family and the unknown form are named; Windows 11 strings for the other values are not known */
DWORD
WINAPI
RtlConvertDeviceFamilyInfoToString(
    _Inout_ PDWORD DeviceFamilySize,
    _Inout_ PDWORD DeviceFormSize,
    _Out_writes_bytes_opt_(*DeviceFamilySize) PWSTR DeviceFamily,
    _Out_writes_bytes_opt_(*DeviceFormSize) PWSTR DeviceForm)
{
    static const WCHAR Family[] = L"Windows.Desktop";
    static const WCHAR Form[] = L"Unknown";
    BOOLEAN Fits = *DeviceFamilySize >= sizeof(Family) && *DeviceFormSize >= sizeof(Form);

    *DeviceFamilySize = sizeof(Family);
    *DeviceFormSize = sizeof(Form);
    if (!Fits)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(DeviceFamily, Family, sizeof(Family));
    RtlCopyMemory(DeviceForm, Form, sizeof(Form));
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlQueryElevationFlags(
    _Out_ PULONG Flags)
{
    *Flags = ((SharedUserData->SharedDataFlags >> ELEVATION_FLAGS_SHIFT) & ELEVATION_FLAGS_MASK) | ELEVATION_FLAGS_ALWAYS;
    return STATUS_SUCCESS;
}
