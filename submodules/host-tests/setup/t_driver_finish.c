/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which packages both driver database writers leave to a user-mode installer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <string.h>
#include <windef.h>
#include <regstr.h>
#include <initguid.h>
#include <devguid.h>
#include <hostcheck.h>
#include "finish_classes.h"

static DWORD
InboxFlags(const char *Guid, int Found)
{
    char *ClassGuid;
    DWORD Result;

#define LineField(...) strdup(Guid)
#define PutDword(Key, Name, Value) Result = (Value)
#include "finish_inbox.h"
    return Result;
}

static DWORD
PackageFlags(const GUID *ClassGuid, BOOL CoInstallers)
{
    DWORD Result;
    WCHAR Included[1];

#define SetupFindFirstLineW(...) CoInstallers
#define DriverDatabaseSetDword(Key, Name, Value) Result = (Value)
#include "finish_package.h"
    (void)Included;
    return Result;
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
