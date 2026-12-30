/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCMCIA driver reads IoctlInterface into a ULONG and only as REG_DWORD
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pcmcia/pcmcia.c"
#include <hostrt.h>
#include <hostregistry.h>

static ULONG SizeOf(PVOID EntryContext, ULONG TargetSize)
{
    return EntryContext == &IoctlEnabled ? sizeof(IoctlEnabled) : TargetSize;
}

static NTSTATUS Run(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length)
{
    static DRIVER_EXTENSION Extension;
    static DRIVER_OBJECT Driver;
    UNICODE_STRING Path = { 0, 0, NULL };

    HostRegistryClear();
    if (Name)
        HostRegistryAdd(Name, Type, Data, Length, sizeof(ULONG));
    Driver.DriverExtension = &Extension;
    IoctlEnabled = 0x55;
    return DriverEntry(&Driver, &Path);
}

int main(void)
{
    static const WCHAR Text[] = L"1";
    static const ULONG One = 1, High = 0x100;

    HostRegistrySizeOf = SizeOf;
    HOST_CHECK(Run(L"IoctlInterface", REG_SZ, Text, sizeof(Text)) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string IoctlInterface overran the variable it was read into");
    HOST_CHECK_MSG(IoctlEnabled == FALSE, "a string IoctlInterface enabled the IOCTL interface");
    HOST_CHECK(Run(L"IoctlInterface", REG_DWORD, &High, sizeof(High)) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!HostRegistryOverruns, "IoctlInterface 0x100 overran the variable it was read into");
    HOST_CHECK_MSG(IoctlEnabled == TRUE, "IoctlInterface 0x100 left the IOCTL interface disabled");
    HOST_CHECK_MSG(Run(L"IoctlInterface", REG_DWORD, &One, sizeof(One)) == STATUS_SUCCESS && IoctlEnabled == TRUE,
                   "IoctlInterface 1 left the IOCTL interface disabled");
    HOST_CHECK_MSG(Run(NULL, REG_NONE, NULL, 0) == STATUS_SUCCESS && IoctlEnabled == FALSE && !HostRegistryOverruns,
                   "a missing IoctlInterface enabled the IOCTL interface");
    return HOST_CHECK_DONE();
}
