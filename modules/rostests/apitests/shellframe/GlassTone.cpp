/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the colours shellframe draws on a light glass backdrop
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <uxtheme.h>
#include <apitest.h>

using namespace ShellFrame;

START_TEST(GlassTone)
{
    const COLORREF Key = RGB(0xF3, 0xF3, 0xF3);
    Theme Colors;
    COLORREF Text, Hover, Selected, Stroke, Clear;

    if (!IsAppThemed())
    {
        skip("Visual styles are off\n");
        return;
    }
    Colors.Update(NULL);
    Text = GlassToneColor(Colors, Key, GlassTone::Text);
    Hover = GlassToneColor(Colors, Key, GlassTone::Hover);
    Selected = GlassToneColor(Colors, Key, GlassTone::Selected);
    Stroke = GlassToneColor(Colors, Key, GlassTone::Stroke);
    Clear = GlassToneColor(Colors, Key, GlassTone::Clear);
    ok(Text == RGB(0x1B, 0x1B, 0x1B), "Text on light glass is 0x%06lx\n", Text);
    ok(Hover == RGB(234, 234, 234), "The hover fill on light glass is 0x%06lx\n", Hover);
    ok(Selected == RGB(234, 234, 234), "The selection fill on light glass is 0x%06lx\n", Selected);
    ok(Stroke == RGB(229, 229, 229), "The stroke on light glass is 0x%06lx\n", Stroke);
    ok(Clear == Key, "The clear tone is 0x%06lx instead of the backdrop key\n", Clear);

    Colors.SetDarkPreference(0);
    Colors.Update(NULL);
    if (Colors.IsDark())
    {
        skip("The active theme palette is dark\n");
        return;
    }
    Text = GlassToneColor(Colors, CLR_INVALID, GlassTone::Text);
    Selected = GlassToneColor(Colors, CLR_INVALID, GlassTone::Selected);
    Hover = GlassToneColor(Colors, CLR_INVALID, GlassTone::Hover);
    Clear = GlassToneColor(Colors, CLR_INVALID, GlassTone::Clear);
    ok(Text == RGB(0x1B, 0x1B, 0x1B), "Text on light glass without a backdrop key is 0x%06lx\n", Text);
    ok(Selected == RGB(234, 234, 234), "The selection on light glass without a backdrop key is 0x%06lx\n", Selected);
    ok(Hover == RGB(234, 234, 234), "The hover fill on light glass without a backdrop key is 0x%06lx\n", Hover);
    ok(Clear == RGB(0, 0, 0), "The clear tone without a backdrop key is 0x%06lx\n", Clear);
    Selected = GlassTintColor(Colors, CLR_INVALID, 26);
    ok(Selected == RGB(220, 220, 220), "The selected pill tint on light glass without a backdrop key is 0x%06lx\n",
       Selected);
    Selected = GlassTintColor(Colors, Key, 26);
    ok(Selected == RGB(220, 220, 220), "The selected pill tint on a light backdrop key is 0x%06lx\n", Selected);
}
