/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The platform role comes from the firmware's preferred profile, else from the battery devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

#define FADT_PREFERRED_PROFILE 45

START_TEST(PlatformRole)
{
    SYSTEM_POWER_CAPABILITIES Capabilities;
    POWER_PLATFORM_ROLE Expected, Role;
    UCHAR Fadt[512];
    UINT Size;
    UCHAR Profile = PlatformRoleUnspecified;

    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed: %lu\n", GetLastError());
    Size = GetSystemFirmwareTable('ACPI', 'PCAF', Fadt, sizeof(Fadt));
    if (Size > FADT_PREFERRED_PROFILE && Size <= sizeof(Fadt))
        Profile = Fadt[FADT_PREFERRED_PROFILE];

    if (Profile != PlatformRoleUnspecified && Profile < PlatformRoleSlate)
        Expected = (POWER_PLATFORM_ROLE)Profile;
    else if (Profile == PlatformRoleUnspecified)
        Expected = (Capabilities.SystemBatteriesPresent && !Capabilities.BatteriesAreShortTerm) ? PlatformRoleMobile : PlatformRoleDesktop;
    else
        Expected = PlatformRoleMaximum;
    trace("FADT preferred profile %u, battery devices %u\n", Profile, Capabilities.SystemBatteriesPresent);

    Role = PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V2);
    if (Expected != PlatformRoleMaximum)
        ok_long(Role, Expected);
    ok_long(PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V1), Role);
    ok_long(PowerDeterminePlatformRole(), Role);
    ok_long(PowerDeterminePlatformRoleEx(0), Role);
    ok_long(PowerDeterminePlatformRoleEx(3), Role);
}
