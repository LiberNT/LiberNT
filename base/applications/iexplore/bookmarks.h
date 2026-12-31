/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bookmarks, kept as shortcuts in the Favorites folder, and the bar that shows them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _BOOKMARKS_HOST
{
    void (*Open)(PCWSTR Url);
    void (*Hover)(PCWSTR Url);
    void (*Changed)(void);
} BOOKMARKS_HOST;

HWND BookmarksCreate(HINSTANCE Module, HWND Main, int Id, HFONT Font, int Dpi, const BOOKMARKS_HOST *Host);
void BookmarksDestroy(void);
void BookmarksRefresh(void);
BOOL BookmarksContain(PCWSTR Url);
BOOL BookmarksAdd(PCWSTR Title, PCWSTR Url);
void BookmarksEdit(PCWSTR Url, const RECT *Button);
int BookmarksHeight(void);
void BookmarksToggleBar(void);
void BookmarksFillMenu(HMENU Menu);
BOOL BookmarksCommand(UINT Command);
