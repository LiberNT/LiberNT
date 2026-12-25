/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the Optional Components interpretation of installer results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include "libernt.h"
#include "oobe.h"

START_TEST(InstallResult)
{
    static const struct
    {
        DWORD Code;
        DWORD Expected;
        BOOL Restart;
    } Cases[] =
    {
        { ERROR_SUCCESS, ERROR_SUCCESS, FALSE },
        { ERROR_SUCCESS_REBOOT_REQUIRED, ERROR_SUCCESS, TRUE },
        { ERROR_SUCCESS_REBOOT_INITIATED, ERROR_SUCCESS, FALSE },
        { ERROR_PRODUCT_VERSION, ERROR_SUCCESS, FALSE },
        { ERROR_INSTALL_FAILURE, ERROR_INSTALL_FAILURE, FALSE },
        { ERROR_INSTALL_USEREXIT, ERROR_INSTALL_USEREXIT, FALSE },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        OOBE_APP App = { 0 };
        DWORD Result = OobeNormalizeInstallResult(&App, Cases[Index].Code);

        ok(Result == Cases[Index].Expected, "Installer code %lu became %lu, expected %lu\n",
           Cases[Index].Code, Result, Cases[Index].Expected);
        ok(App.RestartRequired == Cases[Index].Restart, "Installer code %lu left restart %d, expected %d\n",
           Cases[Index].Code, App.RestartRequired, Cases[Index].Restart);
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        OOBE_APP App = { 0 };
        DWORD Result;

        OobeNormalizeInstallResult(&App, ERROR_SUCCESS_REBOOT_REQUIRED);
        Result = OobeNormalizeInstallResult(&App, Cases[Index].Code);
        ok(Result == Cases[Index].Expected, "Later installer code %lu became %lu, expected %lu\n",
           Cases[Index].Code, Result, Cases[Index].Expected);
        ok(App.RestartRequired, "Later installer code %lu lost the required restart\n", Cases[Index].Code);
    }
}
