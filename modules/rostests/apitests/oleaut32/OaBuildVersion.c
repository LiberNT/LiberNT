/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OLE Automation build version
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ole2.h>

START_TEST(OaBuildVersion)
{
    ULONG Version = OaBuildVersion();

    ok(HIWORD(Version) == 50, "OLE Automation version %u\n", HIWORD(Version));
    ok(LOWORD(Version) == 5014, "OLE Automation build %u\n", LOWORD(Version));
}
