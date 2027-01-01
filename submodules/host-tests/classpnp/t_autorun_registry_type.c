/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The storage class driver library reads the Autorun value only as a DWORD
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DEBUG_MAIN_SOURCE 1
#include "drivers/storage/class/classpnp/autorun.c"
#include <hostrt.h>
#include <hostregistry.h>

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    *KeyHandle = (HANDLE)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

int main(void)
{
    static const WCHAR Text[] = L"0";
    static const ULONG Off = 0, On = 1;
    static FUNCTIONAL_DEVICE_EXTENSION Extension;
    UNICODE_STRING RegistryPath = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\cdrom");

    HostRegistryClear();
    HOST_CHECK_MSG(!ClasspIsMediaChangeDisabledForClass(&Extension, &RegistryPath),
                   "media change notification is off without an Autorun value");
    HostRegistrySet(L"Autorun", REG_DWORD, &Off, sizeof(Off), sizeof(ULONG));
    HOST_CHECK_MSG(ClasspIsMediaChangeDisabledForClass(&Extension, &RegistryPath), "Autorun 0 left the notification on");
    HostRegistrySet(L"Autorun", REG_DWORD, &On, sizeof(On), sizeof(ULONG));
    HOST_CHECK_MSG(!ClasspIsMediaChangeDisabledForClass(&Extension, &RegistryPath), "Autorun 1 turned the notification off");
    HostRegistrySet(L"Autorun", REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    HOST_CHECK_MSG(!ClasspIsMediaChangeDisabledForClass(&Extension, &RegistryPath),
                   "a string Autorun value changed the default");
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string Autorun value was written past its ULONG");
    return HOST_CHECK_DONE();
}
