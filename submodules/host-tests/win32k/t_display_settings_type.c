/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     win32k reads the display settings only as DWORDs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/device.c"
#include <hostrt.h>
#include <hostregistry.h>

static PROCESSINFO Process;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

NTSTATUS NTAPI RegOpenKey(LPCWSTR pwszKeyName, PHKEY phkey)
{
    *phkey = (HKEY)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RegQueryValue(IN HKEY hkey, IN PCWSTR pwszValueName, IN ULONG ulType, OUT PVOID pvData, IN OUT PULONG pcbValue)
{
    wcscpy(pvData, L"\\Registry\\Machine\\Video");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

/* The driver does not tell whether a monitor is connected */
PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PKEVENT Event,
                                         PIO_STATUS_BLOCK IoStatusBlock)
{
    return NULL;
}

static GRAPHICS_DEVICE Device;

static VOID Set(PCWSTR Name, BOOLEAN Wrong)
{
    static const WCHAR Text[] = L"not a number";
    static const DWORD Number = 7;

    if (Wrong)
        HostRegistrySet(Name, REG_SZ, Text, sizeof(Text), sizeof(DWORD));
    else
        HostRegistrySet(Name, REG_DWORD, &Number, sizeof(Number), sizeof(DWORD));
}

static VOID CheckField(PCWSTR Name, const char *Text, ULONG Offset, BOOLEAN Wrong)
{
    DEVMODEW Mode, Expected;

    RtlZeroMemory(&Mode, sizeof(Mode));
    RtlZeroMemory(&Expected, sizeof(Expected));
    if (!Wrong)
        *(PDWORD)((PUCHAR)&Expected + Offset) = 7;
    Set(Name, Wrong);
    HOST_CHECK_MSG(EngpGetDisplayDriverParameters(&Device, &Mode) == STATUS_SUCCESS, "%s: a %s failed the read", Text,
                   Wrong ? "string" : "DWORD");
    HOST_CHECK_MSG(!HostRegistryOverruns, "%s: a string was written past its field", Text);
    HOST_CHECK_MSG(!memcmp(&Mode, &Expected, sizeof(Mode)), "%s: a %s did not leave the settings as expected", Text,
                   Wrong ? "string" : "DWORD");
}

int main(void)
{
    static const struct { PCWSTR Name; const char *Text; ULONG Offset; } Fields[] =
    {
        { L"DefaultSettings.BitsPerPel", "DefaultSettings.BitsPerPel", FIELD_OFFSET(DEVMODEW, dmBitsPerPel) },
        { L"DefaultSettings.XResolution", "DefaultSettings.XResolution", FIELD_OFFSET(DEVMODEW, dmPelsWidth) },
        { L"DefaultSettings.YResolution", "DefaultSettings.YResolution", FIELD_OFFSET(DEVMODEW, dmPelsHeight) },
        { L"DefaultSettings.Flags", "DefaultSettings.Flags", FIELD_OFFSET(DEVMODEW, dmDisplayFlags) },
        { L"DefaultSettings.VRefresh", "DefaultSettings.VRefresh", FIELD_OFFSET(DEVMODEW, dmDisplayFrequency) },
        { L"DefaultSettings.XPanning", "DefaultSettings.XPanning", FIELD_OFFSET(DEVMODEW, dmPanningWidth) },
        { L"DefaultSettings.YPanning", "DefaultSettings.YPanning", FIELD_OFFSET(DEVMODEW, dmPanningHeight) },
        { L"DefaultSettings.Orientation", "DefaultSettings.Orientation", FIELD_OFFSET(DEVMODEW, dmDisplayOrientation) },
        { L"DefaultSettings.FixedOutput", "DefaultSettings.FixedOutput", FIELD_OFFSET(DEVMODEW, dmDisplayFixedOutput) },
        { L"Attach.RelativeX", "Attach.RelativeX", FIELD_OFFSET(DEVMODEW, dmPosition.x) },
        { L"Attach.RelativeY", "Attach.RelativeY", FIELD_OFFSET(DEVMODEW, dmPosition.y) },
    };
    static DEVICE_OBJECT DeviceObject;
    ULONG Index;

    Device.DeviceObject = &DeviceObject;
    for (Index = 0; Index < RTL_NUMBER_OF(Fields); Index++)
    {
        CheckField(Fields[Index].Name, Fields[Index].Text, Fields[Index].Offset, TRUE);
        CheckField(Fields[Index].Name, Fields[Index].Text, Fields[Index].Offset, FALSE);
    }

    Set(L"Attach.ToDesktop", TRUE);
    HOST_CHECK_MSG(!EngpIsDisplayAttached(&Device) && !HostRegistryOverruns, "a string Attach.ToDesktop attached the display");
    Set(L"Attach.ToDesktop", FALSE);
    HOST_CHECK_MSG(EngpIsDisplayAttached(&Device), "a DWORD Attach.ToDesktop did not attach the display");
    Set(L"Acceleration.Level", TRUE);
    HOST_CHECK_MSG(EngpGetDisplayDriverAccelerationLevel(&Device) == 0 && !HostRegistryOverruns,
                   "a string Acceleration.Level was taken as the acceleration level");
    Set(L"Acceleration.Level", FALSE);
    HOST_CHECK_MSG(EngpGetDisplayDriverAccelerationLevel(&Device) == 7, "a DWORD Acceleration.Level was not read");
    return HOST_CHECK_DONE();
}
