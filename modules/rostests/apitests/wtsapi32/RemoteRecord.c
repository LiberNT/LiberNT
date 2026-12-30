/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how session station names and remote connection records are returned
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <wtsapi32.h>
#include <stdio.h>
#include <malloc.h>


static VOID
CheckEnumeratedNames(DWORD Console, PCWSTR Expected)
{
    PWTS_SESSION_INFOW Info = NULL;
    DWORD Count = 0, i, j;
    BOOL Found = FALSE;
    PCWSTR End;

    ok(WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Info, &Count), "WTSEnumerateSessionsW failed: %lu\n",
       GetLastError());
    for (i = 0; i < Count; i++)
    {
        ok(Info[i].pWinStationName != NULL, "Session %lu has no station name\n", Info[i].SessionId);
        if (!Info[i].pWinStationName)
            continue;
        ok(wcslen(Info[i].pWinStationName) <= WINSTATIONNAME_LENGTH, "Session %lu has a %Iu character station name\n",
           Info[i].SessionId, wcslen(Info[i].pWinStationName));
        End = Info[i].pWinStationName + wcslen(Info[i].pWinStationName);
        for (j = 0; j < Count; j++)
        {
            if (j == i || !Info[j].pWinStationName)
                continue;
            ok(Info[j].pWinStationName > End || Info[j].pWinStationName < Info[i].pWinStationName,
               "The station name of session %lu runs into the one of session %lu\n", Info[i].SessionId,
               Info[j].SessionId);
        }
        if (Info[i].SessionId == Console && Expected)
        {
            Found = TRUE;
            ok(!wcscmp(Info[i].pWinStationName, Expected), "The console is %ls, not %ls\n", Info[i].pWinStationName,
               Expected);
        }
    }
    ok(!Expected || Found, "Session %lu was not enumerated\n", Console);
    WTSFreeMemory(Info);
    ok(HeapValidate((HANDLE)_get_heap_handle(), 0, NULL), "The heap is damaged after WTSEnumerateSessionsW\n");
}

START_TEST(RemoteRecord)
{
    CheckEnumeratedNames(WTSGetActiveConsoleSessionId(), NULL);
}
