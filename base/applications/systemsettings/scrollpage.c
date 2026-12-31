/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scrolling a page together with the controls on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scrollpage.h"

#include <stdlib.h>

/* A control that came along with the page is left alone, so that it does not paint again. One that stays out of view
 * gets its place when it comes into view or the page stops. The scroll moved a control that leaves over what is next to
 * the page, but its picture stayed on the page: nothing has to be painted there. */
static void
PlaceChild(HWND Window, const RECT *Page, const SCROLL_CHILD *Child, BOOL More)
{
    BOOL Was = (GetWindowLongW(Child->Window, GWL_STYLE) & WS_VISIBLE) != 0, Shown;
    UINT Flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
    RECT Visible, Region, Place, Both;
    BOOL Shrinks;
    HRGN Clip;

    Shown = IntersectRect(&Visible, &Child->Place, Page);
    if (!Shown && !Was && More)
        return;
    if (Shown)
    {
        OffsetRect(&Visible, -Child->Place.left, -Child->Place.top);
        SetRectEmpty(&Region);
        if (GetWindowRgnBox(Child->Window, &Region) != SIMPLEREGION || !EqualRect(&Region, &Visible))
        {
            Shrinks = UnionRect(&Both, &Region, &Visible) && EqualRect(&Both, &Region);
            Clip = CreateRectRgnIndirect(&Visible);
            if (Clip && !SetWindowRgn(Child->Window, Clip, Was && !Shrinks))
                DeleteObject(Clip);
        }
    }
    GetWindowRect(Child->Window, &Place);
    MapWindowPoints(NULL, Window, (POINT *)&Place, 2);
    if (Place.left == Child->Place.left && Place.top == Child->Place.top)
        Flags |= SWP_NOMOVE;
    if (Shown != Was)
        Flags |= Shown ? SWP_SHOWWINDOW : SWP_HIDEWINDOW | SWP_NOREDRAW;
    else if (Flags & SWP_NOMOVE)
        return;
    SetWindowPos(Child->Window, NULL, Child->Place.left, Child->Place.top, 0, 0, Flags);
}

void
SettingsScrollPage(HWND Window, const RECT *Page, int Distance, const SCROLL_CHILD *Children, UINT Count, BOOL More)
{
    UINT Index;

    if (Distance &&
        (abs(Distance) >= Page->bottom - Page->top ||
         ScrollWindowEx(Window, 0, -Distance, Page, Page, NULL, NULL, SW_SCROLLCHILDREN | SW_INVALIDATE) == ERROR))
    {
        RedrawWindow(Window, Page, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    for (Index = 0; Index < Count; Index++)
        PlaceChild(Window, Page, &Children[Index], More);
    UpdateWindow(Window);
}
