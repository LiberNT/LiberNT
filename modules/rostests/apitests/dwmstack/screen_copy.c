/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when the compositor's copy of the desktop no longer shows what the screen shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include "../../../../subsystems/win/win32k/user/ntuser/screencopy.h"

START_TEST(screen_copy)
{
    DWM_SCREEN_COPY Copy = { FALSE, FALSE };

    ok(!DwmScreenCopyIsCurrent(&Copy), "A copy that was never stored is current\n");

    /* Nothing changes: looking for a frame does not age the copy */
    DwmScreenCopyFrameFetched(&Copy, TRUE);
    DwmScreenCopyStored(&Copy);
    ok(DwmScreenCopyIsCurrent(&Copy), "A stored copy is out of date\n");
    DwmScreenCopyFramePresented(&Copy);
    ok(DwmScreenCopyIsCurrent(&Copy), "Presenting the frame that went into the copy aged it\n");
    DwmScreenCopyFrameFetched(&Copy, FALSE);
    ok(DwmScreenCopyIsCurrent(&Copy), "A fetch without changes aged the copy\n");

    /* A fetch with changes ages it at once, whether or not the frame is ever presented */
    DwmScreenCopyFrameFetched(&Copy, TRUE);
    ok(!DwmScreenCopyIsCurrent(&Copy), "The copy is current although the frame has changes\n");

    /* A frame that did not go into the copy ages it when it is presented */
    DwmScreenCopyFrameFetched(&Copy, TRUE);
    DwmScreenCopyStored(&Copy);
    DwmScreenCopyFramePresented(&Copy);
    DwmScreenCopyFrameFetched(&Copy, FALSE);
    DwmScreenCopyFramePresented(&Copy);
    ok(!DwmScreenCopyIsCurrent(&Copy), "The copy is current although a newer frame was presented\n");

    /* Content that arrives right after a fetch without changes is drawn in that frame. An occluded output presents none */
    DwmScreenCopyFrameFetched(&Copy, TRUE);
    DwmScreenCopyStored(&Copy);
    DwmScreenCopyFrameFetched(&Copy, FALSE);
    DwmScreenCopyContentTaken(&Copy);
    ok(!DwmScreenCopyIsCurrent(&Copy), "The copy is current although the frame took new content\n");
    DwmScreenCopyFrameFetched(&Copy, FALSE);
    ok(!DwmScreenCopyIsCurrent(&Copy), "The next fetch made the old copy current again\n");

    /* The same content with a reader waiting: the copy stored afterwards has it */
    DwmScreenCopyContentTaken(&Copy);
    DwmScreenCopyStored(&Copy);
    ok(DwmScreenCopyIsCurrent(&Copy), "The copy with the new content is out of date\n");
}
