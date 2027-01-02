/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the identifiers of the newest UI Automation events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <ole2.h>
#include <uiautomation.h>
#include <versionhelpers.h>

DEFINE_GUID(ActiveTextPositionChanged, 0xa5c09e9c, 0xc77d, 0x4f25, 0xb4, 0x91, 0xe5, 0xbb, 0x70, 0x17, 0xcb, 0xd4);

static void
CheckEvent(const GUID *Guid, LONG Expected, LONG Documented)
{
    LONG Id = UiaLookupId(AutomationIdentifierType_Event, Guid);

    ok(Expected == Documented, "the header has %ld for event %ld\n", Expected, Documented);
    ok(Id == Expected, "UiaLookupId returned %ld for event %ld\n", Id, Expected);
}

START_TEST(EventIds)
{
    CheckEvent(&TextEdit_ConversionTargetChanged_Event_GUID, UIA_TextEdit_ConversionTargetChangedEventId, 20033);
    CheckEvent(&Changes_Event_GUID, UIA_ChangesEventId, 20034);
    CheckEvent(&Notification_Event_GUID, UIA_NotificationEventId, 20035);
    if (IsReactOS())
        ok(UIA_ActiveTextPositionChangedEventId == 20036, "the header has %d\n", (int)UIA_ActiveTextPositionChangedEventId);
    else
        CheckEvent(&ActiveTextPositionChanged, UIA_ActiveTextPositionChangedEventId, 20036);
}
