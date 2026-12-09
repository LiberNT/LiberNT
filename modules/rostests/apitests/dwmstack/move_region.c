/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test candidate move geometry at compositor output edges
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#include <apitest.h>
#include "../../../../base/system/dwm/gpumoveregion.h"

START_TEST(move_region)
{
    RECT Output = {-50, -40, 150, 120};
    POINT Old = {-10, -10}, Current = {10, 5};
    SIZE Size = {80, 70};
    RECT Dirty[] = {{0, 0, 10, 10}, {65, 50, 115, 100}, {0, 0, 85, 60}};
    DWM_MOVE_RECT Move = {0};
    BOOL Found = DwmFindMoveRegion(&Output, &Old, &Current, &Size, Dirty, ARRAYSIZE(Dirty), &Move);
    ok(Found && Move.SourcePoint.x == 45 && Move.SourcePoint.y == 35 &&
       Move.DestRect.left == 65 && Move.DestRect.top == 50 &&
       Move.DestRect.right == 115 && Move.DestRect.bottom == 100,
       "Expected the largest damaged intersection and its diagonal source\n");

    Old.x = -80;
    Old.y = -70;
    Current.x = -60;
    Current.y = -55;
    SetRect(&Dirty[0], 0, 0, 200, 160);
    Found = DwmFindMoveRegion(&Output, &Old, &Current, &Size, Dirty, 1, &Move);
    ok(Found && Move.SourcePoint.x == 0 && Move.SourcePoint.y == 0 &&
       Move.DestRect.left == 20 && Move.DestRect.top == 15 &&
       Move.DestRect.right == 70 && Move.DestRect.bottom == 55,
       "Expected clipping against the old and new output bounds\n");

    ok(!DwmFindMoveRegion(&Output, &Old, &Old, &Size, Dirty, 1, &Move), "Accepted a stationary window\n");
    ok(!DwmFindMoveRegion(&Output, &Old, &Current, &Size, NULL, 0, &Move), "Accepted no damage\n");
    Old.x = -MAXLONG;
    Current.x = MAXLONG;
    ok(!DwmFindMoveRegion(&Output, &Old, &Current, &Size, Dirty, 1, &Move), "Accepted an off-output move\n");
}
