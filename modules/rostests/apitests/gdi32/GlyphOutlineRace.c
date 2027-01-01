/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that several threads can read glyph outlines at the same time
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "precomp.h"

#define RACE_THREADS 8
#define RACE_ROUNDS 50

static const WCHAR RaceText[] = L"ABGQSag&@8";
#define RACE_CHARS (_countof(RaceText) - 1)

typedef struct _RACE_THREAD
{
    HDC hDC;
    HFONT hFont;
    HGDIOBJ hOldFont;
    UINT Format;
    DWORD Size[RACE_CHARS];
    GLYPHMETRICS Metrics[RACE_CHARS];
    PBYTE Expected[RACE_CHARS];
    PBYTE Buffer;
    ULONG Calls;
    ULONG Mismatches;
} RACE_THREAD, *PRACE_THREAD;

static const MAT2 RaceMatrix = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
static HANDLE RaceStart;

static
BOOL
PrepareThread(
    _Inout_ PRACE_THREAD Race,
    _In_ ULONG Index,
    _In_ UINT Format)
{
    DWORD Largest = 1;
    ULONG i;

    ZeroMemory(Race, sizeof(*Race));
    Race->Format = Format;
    Race->hDC = CreateCompatibleDC(NULL);
    Race->hFont = CreateFontW(-(LONG)(20 + 9 * Index), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
                              DEFAULT_QUALITY, DEFAULT_PITCH, (Index & 1) ? L"Arial" : L"Tahoma");
    if (!Race->hDC || !Race->hFont)
        return FALSE;
    Race->hOldFont = SelectObject(Race->hDC, Race->hFont);

    for (i = 0; i < RACE_CHARS; i++)
    {
        Race->Size[i] = GetGlyphOutlineW(Race->hDC, RaceText[i], Format, &Race->Metrics[i], 0, NULL, &RaceMatrix);
        if (Race->Size[i] == GDI_ERROR || Race->Size[i] == 0)
            return FALSE;
        if (Format == GGO_METRICS)
            continue;

        Race->Expected[i] = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Race->Size[i]);
        if (!Race->Expected[i])
            return FALSE;
        if (GetGlyphOutlineW(Race->hDC, RaceText[i], Format, &Race->Metrics[i], Race->Size[i],
                             Race->Expected[i], &RaceMatrix) != Race->Size[i])
        {
            return FALSE;
        }
        Largest = max(Largest, Race->Size[i]);
    }

    Race->Buffer = HeapAlloc(GetProcessHeap(), 0, Largest);
    return Race->Buffer != NULL;
}

static
VOID
CleanupThread(
    _Inout_ PRACE_THREAD Race)
{
    ULONG i;

    for (i = 0; i < RACE_CHARS; i++)
        HeapFree(GetProcessHeap(), 0, Race->Expected[i]);
    HeapFree(GetProcessHeap(), 0, Race->Buffer);
    if (Race->hOldFont)
        SelectObject(Race->hDC, Race->hOldFont);
    if (Race->hFont)
        DeleteObject(Race->hFont);
    if (Race->hDC)
        DeleteDC(Race->hDC);
}

static
DWORD
WINAPI
ReadOutlines(
    _In_ PVOID Parameter)
{
    PRACE_THREAD Race = Parameter;
    GLYPHMETRICS Metrics;
    DWORD Length, Result;
    ULONG Round, i;

    WaitForSingleObject(RaceStart, INFINITE);

    for (Round = 0; Round < RACE_ROUNDS; Round++)
    {
        for (i = 0; i < RACE_CHARS; i++)
        {
            Length = (Race->Format == GGO_METRICS) ? 0 : Race->Size[i];
            ZeroMemory(&Metrics, sizeof(Metrics));
            ZeroMemory(Race->Buffer, max(Length, 1));
            Result = GetGlyphOutlineW(Race->hDC, RaceText[i], Race->Format, &Metrics, Length,
                                      Length ? Race->Buffer : NULL, &RaceMatrix);
            Race->Calls++;
            if (Result != Race->Size[i] ||
                memcmp(&Metrics, &Race->Metrics[i], sizeof(Metrics)) != 0 ||
                (Length && memcmp(Race->Buffer, Race->Expected[i], Length) != 0))
            {
                Race->Mismatches++;
            }
        }
    }

    return 0;
}

static
VOID
TestFormat(
    _In_ UINT Format)
{
    static RACE_THREAD Races[RACE_THREADS];
    HANDLE Threads[RACE_THREADS];
    ULONG Count, i, Calls = 0, Mismatches = 0;
    DWORD Wait;
    BOOL Prepared = TRUE;

    RaceStart = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(RaceStart != NULL, "format %u: CreateEventW failed: %lu\n", Format, GetLastError());
    if (!RaceStart)
        return;

    for (i = 0; i < RACE_THREADS; i++)
        Prepared = PrepareThread(&Races[i], i, Format) && Prepared;
    ok(Prepared, "format %u: a single thread cannot read the glyphs\n", Format);

    for (Count = 0; Prepared && Count < RACE_THREADS; Count++)
    {
        Threads[Count] = CreateThread(NULL, 0, ReadOutlines, &Races[Count], 0, NULL);
        if (!Threads[Count])
            break;
    }

    SetEvent(RaceStart);
    if (Count != 0)
    {
        Wait = WaitForMultipleObjects(Count, Threads, TRUE, INFINITE);
        ok(Wait < WAIT_OBJECT_0 + Count, "format %u: the wait returned %lu\n", Format, Wait);
    }

    for (i = 0; i < Count; i++)
    {
        CloseHandle(Threads[i]);
        Calls += Races[i].Calls;
        Mismatches += Races[i].Mismatches;
    }
    for (i = 0; i < RACE_THREADS; i++)
        CleanupThread(&Races[i]);
    CloseHandle(RaceStart);

    ok(Calls == RACE_THREADS * RACE_ROUNDS * RACE_CHARS, "format %u: only %lu calls were made\n", Format, Calls);
    ok(Mismatches == 0, "format %u: %lu of %lu calls returned something else than a single thread gets\n",
       Format, Mismatches, Calls);
}

START_TEST(GlyphOutlineRace)
{
    TestFormat(GGO_METRICS);
    TestFormat(GGO_BITMAP);
    TestFormat(GGO_GRAY8_BITMAP);
    TestFormat(GGO_NATIVE);
    TestFormat(GGO_BEZIER);
}
