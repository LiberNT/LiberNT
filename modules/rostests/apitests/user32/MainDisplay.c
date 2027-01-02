/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The main display is the one placed at the origin, whether or not CDS_SET_PRIMARY names it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define STORE (CDS_UPDATEREGISTRY | CDS_NORESET)

static WCHAR Names[2][CCHDEVICENAME];
static POINTL Start[2];
static LONG Widths[2], Heights[2];

static BOOL
FindDisplays(void)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Found[2] = { 0 }, Count = 0, Index;

    Device.cb = sizeof(Device);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        if (++Count > 2)
            return FALSE;
        Found[Count - 1] = Index;
    }
    if (Count != 2)
        return FALSE;
    for (Index = 0; Index < 2; Index++)
    {
        if (!EnumDisplayDevicesW(NULL, Found[Index], &Device, 0))
            return FALSE;
        lstrcpynW(Names[Index], Device.DeviceName, CCHDEVICENAME);
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(Names[Index], ENUM_CURRENT_SETTINGS, &Mode, 0))
            return FALSE;
        Start[Index].x = Mode.dmPosition.x;
        Start[Index].y = Mode.dmPosition.y;
        Widths[Index] = Mode.dmPelsWidth;
        Heights[Index] = Mode.dmPelsHeight;
    }
    return TRUE;
}

static LONG
Place(ULONG Display, LONG x, LONG y, DWORD Flags)
{
    DEVMODEW Mode;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    return ChangeDisplaySettingsExW(Names[Display], &Mode, NULL, Flags, NULL);
}

static LONG
Apply(void)
{
    return ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
}

static void
CheckDisplays(PCSTR Step, ULONG Main, LONG x, LONG y)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Index, Display, Seen = 0;
    BOOL Primary;

    Device.cb = sizeof(Device);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        for (Display = 0; Display < 2 && lstrcmpiW(Names[Display], Device.DeviceName) != 0; Display++)
            ;
        if (Display == 2)
            continue;
        Seen++;
        Primary = (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        ok(Primary == (Display == Main), "%s: display %lu %s the main one\n", Step, Display + 1, Primary ? "is" : "is not");
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsExW(Names[Display], ENUM_CURRENT_SETTINGS, &Mode, 0), "%s: display %lu has no mode\n", Step, Display + 1);
        ok(Mode.dmPosition.x == (Display == Main ? 0 : x) && Mode.dmPosition.y == (Display == Main ? 0 : y),
           "%s: display %lu is at (%ld,%ld), the other one belongs at (%ld,%ld)\n", Step, Display + 1, Mode.dmPosition.x,
           Mode.dmPosition.y, x, y);
    }
    ok(Seen == 2, "%s: %lu of the two displays are listed\n", Step, Seen);
}

static void
Arrange(PCSTR Name, LONG x, LONG y)
{
    ok(Place(0, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL, "%s: the first display was not stored\n", Name);
    ok(Place(1, x, y, STORE) == DISP_CHANGE_SUCCESSFUL, "%s: the second display was not stored\n", Name);
    ok(Apply() == DISP_CHANGE_SUCCESSFUL, "%s: the arrangement was not applied\n", Name);
    CheckDisplays(Name, 0, x, y);
}

static void
TestSwitch(PCSTR Name, LONG x, LONG y)
{
    static const DWORD Flags[] = { CDS_SET_PRIMARY, 0 };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
    {
        Arrange(Name, x, y);
        ok(Place(1, 0, 0, STORE | Flags[Index]) == DISP_CHANGE_SUCCESSFUL, "%s: the new main display was not stored\n", Name);
        ok(Place(0, -x, -y, STORE) == DISP_CHANGE_SUCCESSFUL, "%s: the old main display was not stored\n", Name);
        CheckDisplays(Name, 0, x, y);
        ok(Apply() == DISP_CHANGE_SUCCESSFUL, "%s: the switch was not applied\n", Name);
        CheckDisplays(Name, 1, -x, -y);
    }
}

static void
TestTakenOrigin(PCSTR Name, LONG x, LONG y)
{
    Arrange(Name, x, y);
    ok(Place(1, x, y, CDS_SET_PRIMARY | CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL, "%s: the same place was refused\n", Name);
    CheckDisplays(Name, 0, x, y);
    ok(Place(1, 0, 0, CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL, "%s: the place of the main display was refused\n", Name);
    CheckDisplays(Name, 0, Widths[0], 0);
    ok(Apply() == DISP_CHANGE_SUCCESSFUL, "%s: the stored arrangement was not applied\n", Name);
    CheckDisplays(Name, 0, x, y);
    ok(Place(1, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL, "%s: the place of the main display was not stored\n", Name);
    ok(Apply() == DISP_CHANGE_SUCCESSFUL, "%s: two displays at the origin were not applied\n", Name);
    CheckDisplays(Name, 0, Widths[0], 0);
    Arrange(Name, x, y);
    ok(Place(1, 0, 0, CDS_SET_PRIMARY | CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL, "%s: the place of the main display was refused\n", Name);
    CheckDisplays(Name, 0, Widths[0], 0);
}

START_TEST(MainDisplay)
{
    ULONG First;

    if (!FindDisplays())
    {
        skip("The test needs exactly two displays on the desktop\n");
        return;
    }
    TestSwitch("right", Widths[0], 0);
    TestSwitch("left", -Widths[1], 0);
    TestSwitch("above", 0, -Heights[1]);
    TestSwitch("below", 0, Heights[0]);
    TestTakenOrigin("right", Widths[0], 0);
    TestTakenOrigin("left", -Widths[1], 0);
    TestTakenOrigin("above", 0, -Heights[1]);

    First = Start[0].x == 0 && Start[0].y == 0 ? 0 : 1;
    ok(Place(First, 0, 0, STORE | CDS_SET_PRIMARY) == DISP_CHANGE_SUCCESSFUL, "The main display was not stored again\n");
    ok(Place(!First, Start[!First].x, Start[!First].y, STORE) == DISP_CHANGE_SUCCESSFUL, "The other display was not stored again\n");
    ok(Apply() == DISP_CHANGE_SUCCESSFUL, "The first arrangement was not applied again\n");
    CheckDisplays("restored", First, Start[!First].x, Start[!First].y);
}
