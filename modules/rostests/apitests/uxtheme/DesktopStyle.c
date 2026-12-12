/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test desktop theme transitions without changing the user's desktop
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../dll/win32/uxtheme/desktopstyle.h"

START_TEST(DesktopStyle)
{
    RECT Caption = { 0, 0, 798, 27 }, Join;
    WCHAR Path[MAX_PATH], LongRoot[MAX_PATH];
    LPCWSTR Root = L"C:\\Windows";
    LPCWSTR Current = L"C:\\WINDOWS\\Web\\Wallpaper\\Aurora.png";

    ok(ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L"Daybreak.png"), "Default not updated\n");
    ok(!lstrcmpW(Path, L"C:\\Windows\\Web\\Wallpaper\\Daybreak.png"), "Wrong default path\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Daisies.png", L"Daybreak.png"), "Replaced a chosen wallpaper\n");
    ok(!ThemeSelectWallpaper(Path, Root, L"C:\\Pics\\Aurora.png", L"Aurora.png", L"Daybreak.png"), "Wrong folder\n");
    ok(!ThemeSelectWallpaper(Path, Root, L"", L"Aurora.png", L"Daybreak.png"), "Changed solid color\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L"Aurora.png"), "Needless reset\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L"..\\Daybreak.png"), "Parent path accepted\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L"\\\\host\\file.png"), "UNC path accepted\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L"file:stream.png"), "Stream name accepted\n");
    ok(!ThemeSelectWallpaper(Path, Root, Current, L"Aurora.png", L""), "Empty target accepted\n");
    for (UINT i = 0; i < MAX_PATH - 1; i++)
        LongRoot[i] = 'a';
    LongRoot[MAX_PATH - 1] = 0;
    ok(!ThemeSelectWallpaper(Path, LongRoot, Current, L"Aurora.png", L"Daybreak.png"), "Overlong root\n");
    ok(ThemeRetainCaptionArtwork(192, S_OK), "Dropped the glass button sheet at 200%%\n");
    ok(ThemeRetainCaptionArtwork(144, S_OK), "Dropped the Basic button sheet at 150%%\n");
    ok(!ThemeRetainCaptionArtwork(144, E_FAIL), "Unspecified button style changed\n");
    ok(ThemeHasOpaqueMaterial(12, 255, FALSE), "Explicit Basic got a backdrop\n");
    ok(ThemeHasOpaqueMaterial(0, 255, FALSE), "Flat Metro got a backdrop\n");
    ok(!ThemeHasOpaqueMaterial(0, 120, FALSE), "Preview lost transparency\n");
    ok(ThemeHasOpaqueMaterial(0, 120, TRUE), "Disabled transparency still composed\n");
    ok(!ThemeHasOpaqueMaterial(-1, 255, TRUE), "Unrelated style selected Basic\n");
    ok(ThemeCaptionJoin(&Caption, &Join, 7, 96, 37, FALSE), "Missing continuous glass\n");
    ok_eq_int(Join.left, 7);
    ok_eq_int(Join.right, 791);
    ok_eq_int(Join.top, 25);
    ok_eq_int(Join.bottom, 27);
    ok(ThemeCaptionJoin(&Caption, &Join, 10, 144, 55, FALSE), "Missing scaled glass\n");
    ok_eq_int(Join.top, 24);
    ok(!ThemeCaptionJoin(&Caption, &Join, 7, 96, 37, TRUE), "Overpainted an alpha frame\n");
    ok(!ThemeCaptionJoin(&Caption, &Join, 7, 96, 1, FALSE), "Overpainted an ordinary frame\n");
    ok(!ThemeCaptionJoin(&Caption, &Join, 500, 96, 37, FALSE), "Invalid caption join\n");
}
