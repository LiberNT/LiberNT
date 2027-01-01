/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only offer an update when the installed build is known to be older
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "updagent.h"

static const char Hash[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static void
Check(ULONG Installed, BOOL Published, BOOL Expected)
{
    UPDATE_INFO Info = { .Available = TRUE, .Staged = TRUE, .TagId = 42 };
    WCHAR Build[32];
    DWORD Error;

    LocalBuild = Installed;
    StagedTagId = 1;
    StageExists = TRUE;
    Requests = Writes = 0;
    RequestedUrl[0] = 0;
    snprintf(Response, sizeof(Response), "{\"available\": %s, \"tag_id\": 1, \"build\": 57, \"size\": 1, \"tag_name\": \"test\", "
             "\"url\": \"test\", \"sha256\": \"%s\"}", Published ? "true" : "false", Hash);
    Error = CheckForUpdate(&Info);
    HOST_CHECK(Error == (Installed ? ERROR_SUCCESS : ERROR_INVALID_DATA));
    HOST_CHECK_MSG(Info.Available == Expected, "installed %u, published %d: available %d", (unsigned)Installed, Published, Info.Available);
    HOST_CHECK_MSG(Info.Staged == Expected, "installed %u, published %d: staged %d", (unsigned)Installed, Published, Info.Staged);
    HOST_CHECK(Info.TagId == (Installed != 0));
    HOST_CHECK(Requests == (Installed != 0));
    HOST_CHECK(Writes == (Installed != 0) + 2 * Expected);
    if (Installed)
    {
        StringCchPrintfW(Build, ARRAYSIZE(Build), L"&build=%lu&", Installed);
        HOST_CHECK(wcsstr(RequestedUrl, Build) != NULL);
        HOST_CHECK(Info.Build == 57 && Info.Size == 1 && !wcscmp(Info.TagName, L"test"));
    }
}

int main(void)
{
    Check(0, TRUE, FALSE);
    Check(56, TRUE, TRUE);
    Check(57, TRUE, FALSE);
    Check(58, TRUE, FALSE);
    Check(56, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
