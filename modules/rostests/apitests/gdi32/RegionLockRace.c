/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests that several threads can query one region at the same time
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define RACE_THREADS 3
#define RACE_ROUNDS 20000

static HRGN RaceRegion;
static volatile LONG RaceMismatches;

static
DWORD
WINAPI
QueryRegion(
    _In_ PVOID Parameter)
{
    RECT Box;
    ULONG Round;

    UNREFERENCED_PARAMETER(Parameter);

    for (Round = 0; Round < RACE_ROUNDS; Round++)
    {
        SetRectEmpty(&Box);
        if (GetRgnBox(RaceRegion, &Box) != SIMPLEREGION ||
            Box.left != 1 || Box.top != 2 || Box.right != 30 || Box.bottom != 40)
        {
            InterlockedIncrement(&RaceMismatches);
        }
    }

    return 0;
}

START_TEST(RegionLockRace)
{
    HANDLE Threads[RACE_THREADS];
    ULONG Count, i;

    RaceRegion = CreateRectRgn(1, 2, 30, 40);
    ok(RaceRegion != NULL, "CreateRectRgn failed\n");
    if (RaceRegion == NULL)
        return;

    for (Count = 0; Count < RACE_THREADS; Count++)
    {
        Threads[Count] = CreateThread(NULL, 0, QueryRegion, NULL, 0, NULL);
        ok(Threads[Count] != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (Threads[Count] == NULL)
            break;
    }

    QueryRegion(NULL);

    if (Count != 0)
        WaitForMultipleObjects(Count, Threads, TRUE, INFINITE);
    for (i = 0; i < Count; i++)
        CloseHandle(Threads[i]);

    ok(RaceMismatches == 0, "%ld queries returned a wrong region box\n", RaceMismatches);
    DeleteObject(RaceRegion);
}
