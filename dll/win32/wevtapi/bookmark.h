/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bookmarks that remember an event of a query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

typedef struct _BOOKMARK BOOKMARK, *PBOOKMARK;

DWORD
CreateBookmark(
    _In_ BOOL Backward,
    _Outptr_ PBOOKMARK *Bookmark);

DWORD
AddBookmarkEntry(
    _Inout_ PBOOKMARK Bookmark,
    _In_ PCWSTR Channel,
    _In_ INT64 RecordId,
    _In_ BOOL Current);

DWORD
ParseBookmark(
    _In_ PCWSTR Text,
    _Outptr_ PBOOKMARK *Bookmark);

DWORD
RenderBookmark(
    _In_ const BOOKMARK *Bookmark,
    _Outptr_ PWSTR *Text);

BOOL
BookmarkHasCurrent(
    _In_ const BOOKMARK *Bookmark);

BOOL
FindBookmarkEntry(
    _In_ const BOOKMARK *Bookmark,
    _In_ PCWSTR Channel,
    _In_ BOOL Current,
    _Out_ PINT64 RecordId);

PBOOKMARK
ReferenceBookmark(
    _In_ PBOOKMARK Bookmark);

VOID
ReleaseBookmark(
    _In_opt_ PBOOKMARK Bookmark);
