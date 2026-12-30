/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the background region of a theme part for empty and inverted rectangles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <pseh/pseh2.h>

#define UNTOUCHED ((HRGN)(LONG_PTR)0xDEAD)

static HRESULT GetRegion(HTHEME Theme, int Part, int State, const RECT *Rect, HRGN *Region)
{
    HRESULT Result = E_UNEXPECTED;
    DWORD Exception = 0;

    *Region = UNTOUCHED;
    _SEH2_TRY
    {
        Result = GetThemeBackgroundRegion(Theme, NULL, Part, State, Rect, Region);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ok(Exception == 0, "Part %d, rect %s: exception 0x%08lx\n", Part, wine_dbgstr_rect(Rect), Exception);
    return Result;
}

START_TEST(GetThemeBackgroundRegion)
{
    static const struct
    {
        PCWSTR Class;
        int Part;
        int State;
        HRESULT Filled;
    } Parts[] =
    {
        { L"BUTTON", BP_PUSHBUTTON, PBS_NORMAL, S_OK },
        { L"WINDOW", WP_CAPTION, CS_ACTIVE, S_OK },
        { L"REBAR", RP_BAND, 0, E_UNEXPECTED },
    };
    static const RECT Empty[] =
    {
        { 0, 0, 0, 0 },
        { 0, 0, 100, 0 },
        { 0, 0, 0, 30 },
        { 0, 0, 100, -6 },
        { 0, 0, 136, -6 },
        { 0, 30, 100, 0 },
        { 0, 0, -6, 30 },
        { 100, 0, 0, 30 },
        { 100, 30, 0, 0 },
    };
    static const RECT Filled = { 10, 20, 110, 50 };
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Parts); i++)
    {
        HTHEME Theme = OpenThemeData(NULL, Parts[i].Class);
        HRESULT Result;
        HRGN Region;
        RECT Box;

        ok(Theme != NULL, "%ls: OpenThemeData failed with %lu\n", Parts[i].Class, GetLastError());
        if (Theme == NULL)
            continue;

        for (j = 0; j < ARRAYSIZE(Empty); j++)
        {
            Result = GetRegion(Theme, Parts[i].Part, Parts[i].State, &Empty[j], &Region);
            ok(Result == S_FALSE, "%ls, rect %s: got 0x%08lx\n", Parts[i].Class, wine_dbgstr_rect(&Empty[j]), Result);
            ok(Region == NULL, "%ls, rect %s: got region %p\n", Parts[i].Class, wine_dbgstr_rect(&Empty[j]), Region);
            if (Region != NULL && Region != UNTOUCHED)
                DeleteObject(Region);
        }

        Result = GetRegion(Theme, Parts[i].Part, Parts[i].State, &Filled, &Region);
        ok(Result == Parts[i].Filled, "%ls: got 0x%08lx\n", Parts[i].Class, Result);
        if (Parts[i].Filled == S_OK)
        {
            ok(Region != NULL && Region != UNTOUCHED, "%ls: got region %p\n", Parts[i].Class, Region);
            if (Region != NULL && Region != UNTOUCHED)
            {
                SetRectEmpty(&Box);
                GetRgnBox(Region, &Box);
                ok(Box.left >= Filled.left && Box.top >= Filled.top && Box.right <= Filled.right &&
                       Box.bottom <= Filled.bottom && !IsRectEmpty(&Box),
                   "%ls: got box %s\n", Parts[i].Class, wine_dbgstr_rect(&Box));
                DeleteObject(Region);
            }
        }
        else
        {
            ok(Region == UNTOUCHED, "%ls: got region %p\n", Parts[i].Class, Region);
        }
        CloseThemeData(Theme);
    }
}
