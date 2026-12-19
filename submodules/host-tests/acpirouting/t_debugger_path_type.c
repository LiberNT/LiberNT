/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver reads the debugging device Path only as REG_SZ
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/acpienum.c"
#include <hostrt.h>
#include <hostregistry.h>

static char LookedUp[128];
static int Lookups;
static int DeviceHandle;

ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Pathname, ACPI_HANDLE *RetHandle)
{
    Lookups++;
    snprintf(LookedUp, sizeof(LookedUp), "%s", Pathname);
    if (strcmp(Pathname, "\\_SB.UAR1"))
        return AE_NOT_FOUND;
    *RetHandle = &DeviceHandle;
    return AE_OK;
}

static ACPI_HANDLE Run(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length)
{
    HostRegistrySet(Name, Type, Data, Length, sizeof(UNICODE_STRING));
    LookedUp[0] = 0;
    Lookups = 0;
    return BuspGetDebuggerDevice();
}

int main(void)
{
    static const WCHAR Text[] = L"\\_SB.UAR1";
    static const UCHAR Binary[16] = { 0 };
    static const ULONG Number = 0x00200010;
    ACPI_HANDLE Handle;

    Handle = Run(L"Path", REG_BINARY, Binary, sizeof(Binary));
    HOST_CHECK_MSG(!HostRegistryOverruns, "a binary Path overran the string it was read into");
    HOST_CHECK_MSG(Handle == NULL && Lookups == 0, "a binary Path was looked up");
    Handle = Run(L"Path", REG_DWORD, &Number, sizeof(Number));
    HOST_CHECK_MSG(Handle == NULL && Lookups == 0, "a number Path was looked up");
    Handle = Run(L"Path", REG_SZ, Text, sizeof(Text));
    HOST_CHECK_MSG(Handle == &DeviceHandle && !strcmp(LookedUp, "\\_SB.UAR1") && !HostRegistryOverruns,
                   "a string Path did not find its device");
    return HOST_CHECK_DONE();
}
