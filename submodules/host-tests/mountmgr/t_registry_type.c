/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The mount manager reads the Offline and NoAutoMount values only as REG_DWORD
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/mountmgr.c"
#include <hostrt.h>
#include <hostregistry.h>

PWSTR OfflinePath = L"\\Registry\\Machine\\System\\MountedDevices\\Offline";

int main(void)
{
    static WCHAR VolumeBuffer[] = L"\\??\\Volume{00000000-0000-0000-0000-000000000001}";
    static WCHAR ServiceBuffer[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\MountMgr";
    UNICODE_STRING Volume = { sizeof(VolumeBuffer) - sizeof(WCHAR), sizeof(VolumeBuffer), VolumeBuffer };
    UNICODE_STRING Service = { sizeof(ServiceBuffer) - sizeof(WCHAR), sizeof(ServiceBuffer), ServiceBuffer };
    static const WCHAR Text[] = L"1";
    static const ULONG One = 1;

    HostRegistrySet(VolumeBuffer, REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    HOST_CHECK_MSG(!IsOffline(&Volume), "a string Offline value took the volume offline");
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string Offline value overran the variable it was read into");
    HostRegistrySet(VolumeBuffer, REG_DWORD, &One, sizeof(One), sizeof(ULONG));
    HOST_CHECK_MSG(IsOffline(&Volume), "an Offline value of 1 left the volume online");
    HostRegistrySet(L"NoAutoMount", REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    HOST_CHECK_MSG(!MountmgrReadNoAutoMount(&Service), "a string NoAutoMount turned automatic mounting off");
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string NoAutoMount overran the variable it was read into");
    HostRegistrySet(L"NoAutoMount", REG_DWORD, &One, sizeof(One), sizeof(ULONG));
    HOST_CHECK_MSG(MountmgrReadNoAutoMount(&Service), "NoAutoMount 1 left automatic mounting on");
    return HOST_CHECK_DONE();
}
