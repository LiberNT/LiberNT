/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exported functions for bookmarks and for moving through query results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "wevtapi_private.h"

#define NDEBUG
#include <libernt/debug.h>

static SRWLOCK BookmarkLock = SRWLOCK_INIT;

PBOOKMARK
AcquireHandleBookmark(
    _In_ struct channel_handle *Handle)
{
    PBOOKMARK Bookmark;

    ASSERT(Handle->kind == CHANNEL_BOOKMARK);

    AcquireSRWLockShared(&BookmarkLock);
    ASSERT(Handle->bookmark != NULL);
    Bookmark = ReferenceBookmark(Handle->bookmark);
    ReleaseSRWLockShared(&BookmarkLock);
    return Bookmark;
}

EVT_HANDLE
WINAPI
EvtCreateBookmark(
    _In_opt_ LPCWSTR BookmarkXml)
{
    struct channel_handle *Handle = alloc_channel(CHANNEL_BOOKMARK);
    DWORD Error;

    if (Handle == NULL)
        return NULL;
    if (BookmarkXml != NULL)
        Error = ParseBookmark(BookmarkXml, &Handle->bookmark);
    else
        Error = CreateBookmark(FALSE, &Handle->bookmark);
    if (Error != ERROR_SUCCESS)
    {
        release_channel(Handle);
        SetLastError(Error);
        return NULL;
    }
    return register_channel(Handle);
}

BOOL
WINAPI
EvtUpdateBookmark(
    _In_ EVT_HANDLE Bookmark,
    _In_ EVT_HANDLE Event)
{
    struct channel_handle *Target, *Source;
    PBOOKMARK Old;

    Target = acquire_channel(Bookmark, CHANNEL_BOOKMARK);
    if (Target == NULL)
        return FALSE;
    Source = acquire_channel(Event, CHANNEL_EVENT);
    if (Source == NULL)
    {
        release_channel(Target);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    ASSERT(Source->bookmark != NULL);
    AcquireSRWLockExclusive(&BookmarkLock);
    Old = Target->bookmark;
    Target->bookmark = ReferenceBookmark(Source->bookmark);
    ReleaseSRWLockExclusive(&BookmarkLock);
    ReleaseBookmark(Old);
    release_channel(Source);
    release_channel(Target);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL
WINAPI
EvtSeek(
    _In_ EVT_HANDLE ResultSet,
    _In_ LONGLONG Position,
    _In_opt_ EVT_HANDLE Bookmark,
    _In_ DWORD Timeout,
    _In_ DWORD Flags)
{
    const DWORD Origin = Flags & EvtSeekOriginMask;
    struct channel_handle *Query, *Mark = NULL;
    PBOOKMARK Snapshot = NULL;
    DWORD Error;

    if (Timeout != 0 || (Flags & ~(EvtSeekOriginMask | EvtSeekStrict)) != 0 || Origin < EvtSeekRelativeToFirst ||
        Origin > EvtSeekRelativeToBookmark || (Bookmark != NULL && Origin != EvtSeekRelativeToBookmark))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Query = acquire_channel(ResultSet, CHANNEL_QUERY);
    if (Query == NULL)
        return FALSE;
    if (Origin == EvtSeekRelativeToBookmark)
    {
        Mark = acquire_channel(Bookmark, CHANNEL_BOOKMARK);
        if (Mark == NULL)
        {
            release_channel(Query);
            SetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        Snapshot = AcquireHandleBookmark(Mark);
        release_channel(Mark);
    }
    Error = SeekEventQuery(Query->query, Position, Snapshot, Origin, (Flags & EvtSeekStrict) != 0);
    ReleaseBookmark(Snapshot);
    release_channel(Query);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
