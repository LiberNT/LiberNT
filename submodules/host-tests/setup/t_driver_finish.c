/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which packages both driver database writers leave to a user-mode installer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include <initguid.h>
#include <cguid.h>
#include "dll/win32/setupapi/driver.c"
#include <hostwine.h>
#include <hostkernel32.h>

const GUID GUID_NULL;
unsigned long InboxFlags(const char *Guid, int CoInstallers);

static BOOL CoInstallerSection;
static DWORD PackageConfigFlags;

LONG WINAPI
RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    *Result = (HKEY)1;
    return ERROR_SUCCESS;
}

LONG WINAPI
RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    if (!wcscmp(Name, L"ConfigFlags"))
    {
        HOST_CHECK(Type == REG_DWORD && Size == sizeof(DWORD));
        memcpy(&PackageConfigFlags, Data, sizeof(DWORD));
    }
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
LONG WINAPI RegDeleteKeyW(HKEY Key, LPCWSTR Name) { return ERROR_SUCCESS; }

LONG WINAPI
RegQueryInfoKeyW(HKEY Key, LPWSTR Class, LPDWORD ClassLength, LPDWORD Reserved, LPDWORD SubKeys, LPDWORD LongestSubKey,
                 LPDWORD LongestClass, LPDWORD Values, LPDWORD LongestName, LPDWORD LongestValue, LPDWORD Security, PFILETIME Time)
{
    *SubKeys = *Values = 0;
    return ERROR_SUCCESS;
}

BOOL WINAPI
SetupFindFirstLineW(HINF Inf, PCWSTR Section, PCWSTR Key, PINFCONTEXT Context)
{
    return CoInstallerSection && !wcscmp(Section, L"Install.CoInstallers");
}

static DWORD
PackageFlags(const GUID *Class, BOOL CoInstallers)
{
    CoInstallerSection = CoInstallers;
    PackageConfigFlags = MAXDWORD;
    DriverDatabaseRecordConfiguration((HINF)1, (HKEY)1, L"Install", Class);
    return PackageConfigFlags;
}

static void
CheckClass(const GUID *Class, DWORD Expected)
{
    char Text[40];

    snprintf(Text, sizeof(Text), "{%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
             (unsigned)Class->Data1, Class->Data2, Class->Data3, Class->Data4[0], Class->Data4[1],
             Class->Data4[2], Class->Data4[3], Class->Data4[4], Class->Data4[5], Class->Data4[6], Class->Data4[7]);
    HOST_CHECK_MSG(InboxFlags(Text, FALSE) == Expected, "in-box class %s", Text);
    HOST_CHECK_MSG(PackageFlags(Class, FALSE) == Expected, "added class %s", Text);
    HOST_CHECK(InboxFlags(Text, TRUE) == CONFIGFLAG_FINISH_INSTALL);
    HOST_CHECK(PackageFlags(Class, TRUE) == CONFIGFLAG_FINISH_INSTALL);
}

int main(void)
{
    CheckClass(&GUID_DEVCLASS_PORTS, CONFIGFLAG_FINISH_INSTALL);
    CheckClass(&GUID_DEVCLASS_NET, CONFIGFLAG_FINISH_INSTALL);
    CheckClass(&GUID_DEVCLASS_MEDIA, CONFIGFLAG_FINISH_INSTALL);
    CheckClass(&GUID_DEVCLASS_DISKDRIVE, 0);
    CheckClass(&GUID_DEVCLASS_VOLUME, 0);
    CheckClass(&GUID_DEVCLASS_KEYBOARD, 0);
    CheckClass(&GUID_DEVCLASS_MOUSE, 0);
    CheckClass(&GUID_DEVCLASS_MONITOR, 0);
    CheckClass(&GUID_DEVCLASS_DISPLAY, 0);
    CheckClass(&GUID_DEVCLASS_HDC, 0);
    return HOST_CHECK_DONE();
}
