/*
 * The clipboard of the window stations
 *
 * Copyright 2002 Ulrich Czekalla
 * Copyright 2016 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"

#define W32K_CLIP_HAS_FORMAT(Map, Id) ((Map) & (1u << (Id)))
#define W32K_CLIP_WIN32_ERROR(Error) ((NTSTATUS)(0xC0070000 | (Error)))
#define W32K_CLIP_DESTROY_TIMEOUT 5000

typedef struct _W32K_CLIP_FORMAT
{
    LIST_ENTRY Link;
    UINT Id;
    UINT From;
    UINT Seqno;
    SIZE_T Size;
    PVOID Data;
} W32K_CLIP_FORMAT, *PW32K_CLIP_FORMAT;

typedef struct _W32K_CLIPBOARD
{
    PW32K_THREAD OpenThread;
    HWND OpenWindow;
    HWND Owner;
    HWND Viewer;
    LCID Lcid;
    UINT Seqno;
    UINT OpenSeqno;
    UINT Rendering;
    LIST_ENTRY Formats;
    UINT FormatCount;
    UINT FormatMap;
    UINT ListenSize;
    UINT ListenCount;
    HWND *Listeners;
} W32K_CLIPBOARD, *PW32K_CLIPBOARD;

/* A clipboard data handle a process made or got, kept for the format it came from */
typedef struct _W32K_CLIP_CACHE
{
    LIST_ENTRY Link;
    UINT Format;
    UINT Seqno;
    HANDLE Handle;
} W32K_CLIP_CACHE, *PW32K_CLIP_CACHE;

static
PW32K_CLIPBOARD
W32kFindClipboard(
    _In_ PW32K_WINSTA WindowStation)
{
    ASSERT(W32kIsUserLocked());

    return *W32kWindowStationFullState(WindowStation);
}

static
PW32K_CLIPBOARD
W32kCallerClipboard(
    _In_opt_ PW32K_PROCESS W32Process)
{
    ASSERT(W32kIsUserLocked());

    if (W32Process == NULL || W32Process->WindowStation == NULL || !W32kHasWindowStationAccess(WINSTA_ACCESSCLIPBOARD))
        return NULL;
    return W32kFindClipboard(W32Process->WindowStation);
}

static
PW32K_CLIPBOARD
W32kWindowStationClipboard(
    _In_ PW32K_WINSTA WindowStation)
{
    PVOID *Slot = W32kWindowStationFullState(WindowStation);
    PW32K_CLIPBOARD Clipboard;

    ASSERT(W32kIsUserLockedExclusive());

    if (*Slot != NULL)
        return *Slot;
    Clipboard = ExAllocatePoolZero(PagedPool, sizeof(*Clipboard), W32K_TAG_CLIPBOARD);
    if (Clipboard == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    InitializeListHead(&Clipboard->Formats);
    *Slot = Clipboard;
    return Clipboard;
}

static
PW32K_CLIPBOARD
W32kProcessClipboard(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Process == NULL || W32Process->WindowStation == NULL || !W32kHasWindowStationAccess(WINSTA_ACCESSCLIPBOARD))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return W32kWindowStationClipboard(W32Process->WindowStation);
}

static
PW32K_CLIP_FORMAT
W32kGetFormat(
    _In_ PW32K_CLIPBOARD Clipboard,
    _In_ UINT Id)
{
    PW32K_CLIP_FORMAT Format;
    PLIST_ENTRY Link;

    for (Link = Clipboard->Formats.Flink; Link != &Clipboard->Formats; Link = Link->Flink)
    {
        Format = CONTAINING_RECORD(Link, W32K_CLIP_FORMAT, Link);
        if (Format->Id == Id)
            return Format;
    }
    return NULL;
}

static
PW32K_CLIP_FORMAT
W32kAddFormat(
    _Inout_ PW32K_CLIPBOARD Clipboard,
    _In_ UINT Id)
{
    PW32K_CLIP_FORMAT Format;

    Format = ExAllocatePoolZero(PagedPool, sizeof(*Format), W32K_TAG_CLIPBOARD);
    if (Format == NULL)
        return NULL;
    Format->Id = Id;
    InsertTailList(&Clipboard->Formats, &Format->Link);
    Clipboard->FormatCount++;
    if (Id < CF_MAX)
        Clipboard->FormatMap |= 1u << Id;
    return Format;
}

static
VOID
W32kFreeFormat(
    _In_ _Post_invalid_ PW32K_CLIP_FORMAT Format)
{
    if (Format->Data != NULL)
        ExFreePoolWithTag(Format->Data, W32K_TAG_CLIPBOARD);
    ExFreePoolWithTag(Format, W32K_TAG_CLIPBOARD);
}

static
VOID
W32kFreeClipboardFormats(
    _Inout_ PW32K_CLIPBOARD Clipboard)
{
    while (!IsListEmpty(&Clipboard->Formats))
        W32kFreeFormat(CONTAINING_RECORD(RemoveHeadList(&Clipboard->Formats), W32K_CLIP_FORMAT, Link));
    Clipboard->FormatCount = 0;
    Clipboard->FormatMap = 0;
}

VOID
NTAPI
W32kClipboardWindowStationDelete(
    _Inout_ PW32K_WINSTA WindowStation)
{
    PVOID *Slot = W32kWindowStationFullState(WindowStation);
    PW32K_CLIPBOARD Clipboard = *Slot;

    ASSERT(W32kIsUserLockedExclusive());

    if (Clipboard == NULL)
        return;
    W32kFreeClipboardFormats(Clipboard);
    if (Clipboard->Listeners != NULL)
        ExFreePoolWithTag(Clipboard->Listeners, W32K_TAG_CLIPBOARD);
    ExFreePoolWithTag(Clipboard, W32K_TAG_CLIPBOARD);
    *Slot = NULL;
}

static
UINT
W32kSynthesizeFormats(
    _Inout_ PW32K_CLIPBOARD Clipboard)
{
    static const UINT Formats[][3] =
    {
        { CF_TEXT, CF_OEMTEXT, CF_UNICODETEXT },
        { CF_OEMTEXT, CF_UNICODETEXT, CF_TEXT },
        { CF_UNICODETEXT, CF_TEXT, CF_OEMTEXT },
        { CF_METAFILEPICT, CF_ENHMETAFILE },
        { CF_ENHMETAFILE, CF_METAFILEPICT },
        { CF_BITMAP, CF_DIB, CF_DIBV5 },
        { CF_DIB, CF_BITMAP, CF_DIBV5 },
        { CF_DIBV5, CF_BITMAP, CF_DIB }
    };
    UINT Map = Clipboard->FormatMap;
    PW32K_CLIP_FORMAT Format;
    PVOID Data;
    UINT Total = 0;
    UINT From;
    ULONG Index;

    if (!W32K_CLIP_HAS_FORMAT(Map, CF_LOCALE) &&
        (W32K_CLIP_HAS_FORMAT(Map, CF_TEXT) || W32K_CLIP_HAS_FORMAT(Map, CF_OEMTEXT) ||
         W32K_CLIP_HAS_FORMAT(Map, CF_UNICODETEXT)))
    {
        Data = ExAllocatePoolZero(PagedPool, sizeof(Clipboard->Lcid), W32K_TAG_CLIPBOARD);
        Format = (Data != NULL) ? W32kAddFormat(Clipboard, CF_LOCALE) : NULL;
        if (Format != NULL)
        {
            RtlCopyMemory(Data, &Clipboard->Lcid, sizeof(Clipboard->Lcid));
            Format->Seqno = Clipboard->Seqno++;
            Format->Data = Data;
            Format->Size = sizeof(Clipboard->Lcid);
        }
        else if (Data != NULL)
        {
            ExFreePoolWithTag(Data, W32K_TAG_CLIPBOARD);
        }
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Formats); Index++)
    {
        if (W32K_CLIP_HAS_FORMAT(Map, Formats[Index][0]))
            continue;
        if (W32K_CLIP_HAS_FORMAT(Map, Formats[Index][1]))
            From = Formats[Index][1];
        else if (Formats[Index][2] != 0 && W32K_CLIP_HAS_FORMAT(Map, Formats[Index][2]))
            From = Formats[Index][2];
        else
            continue;
        Format = W32kAddFormat(Clipboard, Formats[Index][0]);
        if (Format == NULL)
            continue;
        Format->From = From;
        Format->Seqno = Clipboard->Seqno;
        Total++;
    }
    return Total;
}

static
HWND
W32kNotifyListeners(
    _In_ PW32K_CLIPBOARD Clipboard)
{
    PW32K_WINDOW Window;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < Clipboard->ListenCount; Index++)
    {
        Window = W32kValidateWindow(Clipboard->Listeners[Index]);
        if (Window != NULL && W32kWindowQueue(Window) != NULL)
            W32kPostMessage(W32kWindowQueue(Window), Clipboard->Listeners[Index], WM_CLIPBOARDUPDATE, 0, 0);
    }
    return Clipboard->Viewer;
}

static
HWND
W32kCloseClipboardState(
    _Inout_ PW32K_CLIPBOARD Clipboard)
{
    Clipboard->OpenWindow = NULL;
    Clipboard->OpenThread = NULL;
    if (Clipboard->Seqno == Clipboard->OpenSeqno)
        return NULL;
    if (W32kSynthesizeFormats(Clipboard) != 0)
        Clipboard->Seqno++;
    return W32kNotifyListeners(Clipboard);
}

static
HWND
W32kReleaseClipboardState(
    _Inout_ PW32K_CLIPBOARD Clipboard)
{
    PW32K_CLIP_FORMAT Format;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;
    BOOLEAN Changed = FALSE;

    Clipboard->Owner = NULL;
    for (Link = Clipboard->Formats.Flink; Link != &Clipboard->Formats; Link = Next)
    {
        Next = Link->Flink;
        Format = CONTAINING_RECORD(Link, W32K_CLIP_FORMAT, Link);
        if (Format->Data != NULL)
            continue;
        if (Format->From != 0 && W32K_CLIP_HAS_FORMAT(Clipboard->FormatMap, Format->From))
            continue;
        RemoveEntryList(&Format->Link);
        if (Format->Id < CF_MAX)
            Clipboard->FormatMap &= ~(1u << Format->Id);
        ASSERT(Clipboard->FormatCount != 0);
        Clipboard->FormatCount--;
        W32kFreeFormat(Format);
        Changed = TRUE;
    }
    if (!Changed)
        return NULL;
    Clipboard->Seqno++;
    return W32kNotifyListeners(Clipboard);
}

static
BOOLEAN
W32kRemoveListener(
    _Inout_ PW32K_CLIPBOARD Clipboard,
    _In_ HWND Window)
{
    UINT Index;

    for (Index = 0; Index < Clipboard->ListenCount; Index++)
    {
        if (Clipboard->Listeners[Index] != Window)
            continue;
        RtlMoveMemory(&Clipboard->Listeners[Index], &Clipboard->Listeners[Index + 1],
                      (Clipboard->ListenCount - Index - 1) * sizeof(HWND));
        Clipboard->ListenCount--;
        return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kHandlesDrawClipboard(
    _In_ PW32K_QUEUE Queue,
    _In_ HWND Viewer)
{
    PW32K_SENT_MESSAGE Sent;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue->DrawingViewer == Viewer)
        return TRUE;
    for (Entry = Queue->Receiving.Flink; Entry != &Queue->Receiving; Entry = Entry->Flink)
    {
        Sent = CONTAINING_RECORD(Entry, W32K_SENT_MESSAGE, Link);
        if (Sent->Message == WM_DRAWCLIPBOARD && Sent->Window == Viewer)
            return TRUE;
    }
    return FALSE;
}

/* A viewer that changes the clipboard while it handles WM_DRAWCLIPBOARD does not get the message again */
static
VOID
W32kNotifyViewer(
    _In_opt_ HWND Viewer,
    _In_opt_ HWND Owner)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    HWND Outer;

    ASSERT(W32kIsUserLockedExclusive());

    if (Viewer == NULL)
        return;
    if (Queue == NULL)
    {
        W32kSendNotifyMessage(Viewer, WM_DRAWCLIPBOARD, (WPARAM)Owner, 0);
        return;
    }
    if (W32kHandlesDrawClipboard(Queue, Viewer))
        return;
    Outer = Queue->DrawingViewer;
    Queue->DrawingViewer = Viewer;
    W32kSendNotifyMessage(Viewer, WM_DRAWCLIPBOARD, (WPARAM)Owner, 0);
    ASSERT(Queue->DrawingViewer == Viewer);
    Queue->DrawingViewer = Outer;
}

static
VOID
W32kNotifyViewerInTeardown(
    _In_opt_ HWND Viewer,
    _In_opt_ HWND Owner,
    _In_opt_ PW32K_WINDOW Gone)
{
    PW32K_WINDOW Window = (Viewer != NULL) ? W32kValidateWindow(Viewer) : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL || Window == Gone || Window->Thread == NULL || W32kThreadQueue(Window->Thread) == NULL)
        return;
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kSendNotifyMessage(Viewer, WM_DRAWCLIPBOARD, (WPARAM)Owner, 0);
        return;
    }
    /* FIXME: a viewer of the thread being torn down gets WM_DRAWCLIPBOARD posted, not sent */
    if (!PsIsThreadTerminating(PsGetCurrentThread()))
        W32kPostMessage(W32kThreadQueue(Window->Thread), Viewer, WM_DRAWCLIPBOARD, (WPARAM)Owner, 0);
}

VOID
W32kClipboardWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_CLIPBOARD Clipboard;
    HWND Handle = W32kWindowHandle(Window);
    HWND Viewer;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL || Window->Thread->Process == NULL || Window->Thread->Process->WindowStation == NULL)
        return;
    Clipboard = W32kFindClipboard(Window->Thread->Process->WindowStation);
    if (Clipboard == NULL)
        return;
    W32kRemoveListener(Clipboard, Handle);
    if (Clipboard->Viewer == Handle)
        Clipboard->Viewer = NULL;
    if (Clipboard->Owner == Handle)
        W32kReleaseClipboardState(Clipboard);
    if (Clipboard->OpenWindow != Handle)
        return;
    Viewer = W32kCloseClipboardState(Clipboard);
    W32kNotifyViewerInTeardown(Viewer, Clipboard->Owner, Window);
}

VOID
W32kClipboardThreadExit(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_CLIPBOARD Clipboard;
    HWND Viewer;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread->Process == NULL || W32Thread->Process->WindowStation == NULL)
        return;
    Clipboard = W32kFindClipboard(W32Thread->Process->WindowStation);
    if (Clipboard == NULL || Clipboard->OpenThread != W32Thread)
        return;
    Viewer = W32kCloseClipboardState(Clipboard);
    W32kNotifyViewerInTeardown(Viewer, Clipboard->Owner, NULL);
}

static
PW32K_FULL_PROCESS
W32kClipboardProcess(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || !NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
        return NULL;
    return W32kFullProcess(W32Thread->Process);
}

static
PW32K_CLIP_CACHE
W32kGetCachedFormat(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ UINT Format)
{
    PW32K_CLIP_CACHE Cache;
    PLIST_ENTRY Link;

    for (Link = FullProcess->ClipboardCache.Flink; Link != &FullProcess->ClipboardCache; Link = Link->Flink)
    {
        Cache = CONTAINING_RECORD(Link, W32K_CLIP_CACHE, Link);
        if (Cache->Format == Format)
            return Cache;
    }
    return NULL;
}

/* A bitmap or palette the clipboard holds survives DeleteObject, which reports success, until the clipboard frees it */
static
VOID
W32kProtectCachedObject(
    _In_ PW32K_CLIP_CACHE Cache,
    _In_ BOOLEAN Protect)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Cache->Handle == NULL || (Cache->Format != CF_BITMAP && Cache->Format != CF_PALETTE))
        return;
    W32kMarkGdiUndeletable(Cache->Handle, (Cache->Format == CF_PALETTE) ? W32kGdiTypePalette : W32kGdiTypeBitmap,
                           Protect);
}

static
VOID
W32kReleaseCachedData(
    _In_ PW32K_CLIP_CACHE Cache,
    _In_ BOOLEAN CallClient)
{
    W32K_FREE_CACHED_DATA_PARAMS Params;

    ASSERT(W32kIsUserLockedExclusive());

    switch (Cache->Format)
    {
        case CF_BITMAP:
        case CF_PALETTE:
        case CF_DSPBITMAP:
            if (Cache->Handle == NULL)
                break;
            W32kProtectCachedObject(Cache, FALSE);
            W32kDeleteGdiHandle(Cache->Handle, (Cache->Format == CF_PALETTE) ? W32kGdiTypePalette : W32kGdiTypeBitmap);
            break;
        default:
            if (Cache->Handle == NULL || !CallClient)
                break;
            Params.Format = Cache->Format;
            Params.Handle = Cache->Handle;
            W32kCallClient(W32kCallbackFreeCachedClipboardData, &Params, sizeof(Params), NULL, NULL);
            break;
    }
}

static
VOID
NTAPI
W32kDropCachedList(
    _In_ PVOID Object)
{
    PLIST_ENTRY List = Object;
    PW32K_CLIP_CACHE Cache;

    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(List))
    {
        Cache = CONTAINING_RECORD(RemoveHeadList(List), W32K_CLIP_CACHE, Link);
        /* FIXME: the client data of a cache dropped by a thread that died freeing it stays in its process */
        W32kReleaseCachedData(Cache, FALSE);
        ExFreePoolWithTag(Cache, W32K_TAG_CLIPBOARD);
    }
}

static
VOID
W32kFreeCachedList(
    _Inout_ PLIST_ENTRY List)
{
    W32K_POOL_LOCK ListLock;
    PW32K_CLIP_CACHE Cache;

    ASSERT(W32kIsUserLockedExclusive());

    W32kPushReleaseLock(List, W32kDropCachedList, &ListLock);
    while (!IsListEmpty(List))
    {
        Cache = CONTAINING_RECORD(List->Flink, W32K_CLIP_CACHE, Link);
        W32kReleaseCachedData(Cache, TRUE);
        RemoveEntryList(&Cache->Link);
        ExFreePoolWithTag(Cache, W32K_TAG_CLIPBOARD);
    }
    W32kPopAndFreePoolLock(&ListLock);
}

static
VOID
W32kMoveList(
    _Inout_ PLIST_ENTRY Target,
    _Inout_ PLIST_ENTRY Source)
{
    while (!IsListEmpty(Source))
        InsertTailList(Target, RemoveHeadList(Source));
}

VOID
W32kClipboardProcessExit(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&FullProcess->ClipboardCache))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&FullProcess->ClipboardCache), W32K_CLIP_CACHE, Link),
                          W32K_TAG_CLIPBOARD);
    while (!IsListEmpty(&FullProcess->ClipboardStale))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&FullProcess->ClipboardStale), W32K_CLIP_CACHE, Link),
                          W32K_TAG_CLIPBOARD);
}

static
BOOLEAN
W32kIsProcessWindow(
    _In_opt_ HWND Handle)
{
    PW32K_WINDOW Window = (Handle != NULL) ? W32kValidateWindow(Handle) : NULL;

    return Window != NULL && Window->Thread != NULL && Window->Thread->Process == W32kGetCurrentProcess();
}

static
VOID
W32kInvalidateMemoryFormats(
    _Inout_ PW32K_FULL_PROCESS FullProcess,
    _Inout_ PLIST_ENTRY FreeList)
{
    PW32K_CLIP_CACHE Cache;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    for (Link = FullProcess->ClipboardCache.Flink; Link != &FullProcess->ClipboardCache; Link = Next)
    {
        Next = Link->Flink;
        Cache = CONTAINING_RECORD(Link, W32K_CLIP_CACHE, Link);
        switch (Cache->Format)
        {
            case CF_BITMAP:
            case CF_DSPBITMAP:
            case CF_PALETTE:
            case CF_ENHMETAFILE:
            case CF_DSPENHMETAFILE:
            case CF_METAFILEPICT:
            case CF_DSPMETAFILEPICT:
                continue;
            default:
                RemoveEntryList(&Cache->Link);
                InsertTailList(FreeList, &Cache->Link);
                break;
        }
    }
}

static
BOOLEAN
W32kClipboardOpenedByCaller(
    _In_ PW32K_CLIPBOARD Clipboard)
{
    if (Clipboard->OpenThread == W32kGetCurrentThread())
        return TRUE;
    W32kSetLastError(ERROR_CLIPBOARD_NOT_OPEN);
    return FALSE;
}

BOOL
NTAPI
NtUserOpenClipboard(
    _In_opt_ HWND Handle,
    _In_ ULONG Unknown)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLIPBOARD Clipboard;
    LIST_ENTRY FreeList;
    HWND Owner;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Unknown);

    InitializeListHead(&FreeList);
    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    FullProcess = (Clipboard != NULL) ? W32kClipboardProcess() : NULL;
    if (FullProcess == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Handle != NULL && W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Clipboard->OpenThread != NULL && Clipboard->OpenWindow != Handle)
    {
        W32kLeaveUser();
        W32kSetLastNtError(STATUS_INVALID_LOCK_SEQUENCE);
        return FALSE;
    }
    if (Clipboard->OpenThread == NULL)
        Clipboard->OpenSeqno = Clipboard->Seqno;
    if (Clipboard->OpenThread != W32kGetCurrentThread())
        Clipboard->Rendering = 0;
    Clipboard->OpenWindow = Handle;
    Clipboard->OpenThread = W32kGetCurrentThread();
    Owner = Clipboard->Owner;
    if (!W32kIsProcessWindow(Owner))
        W32kInvalidateMemoryFormats(FullProcess, &FreeList);
    W32kFreeCachedList(&FreeList);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserCloseClipboard(VOID)
{
    PW32K_CLIPBOARD Clipboard;
    HWND Viewer;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL || !W32kClipboardOpenedByCaller(Clipboard))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Viewer = W32kCloseClipboardState(Clipboard);
    W32kNotifyViewer(Viewer, Clipboard->Owner);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserEmptyClipboard(VOID)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLIPBOARD Clipboard;
    LIST_ENTRY FreeList;
    BOOLEAN Delivered;
    HWND Owner;

    PAGED_CODE();

    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_WRITECLIPBOARD))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    InitializeListHead(&FreeList);
    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Owner = Clipboard->Owner;
    if (Owner != NULL)
    {
        W32kSendMessageTimeout(Owner, WM_DESTROYCLIPBOARD, 0, 0, SMTO_ABORTIFHUNG, W32K_CLIP_DESTROY_TIMEOUT,
                               &Delivered);
        /* An owner that did not answer in time still learns of its loss once it reads its messages */
        if (!Delivered && W32kValidateWindow(Owner) != NULL)
            W32kSendNotifyMessage(Owner, WM_DESTROYCLIPBOARD, 0, 0);
    }
    FullProcess = W32kClipboardProcess();
    if (FullProcess == NULL || !W32kClipboardOpenedByCaller(Clipboard))
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kFreeClipboardFormats(Clipboard);
    Clipboard->Owner = Clipboard->OpenWindow;
    Clipboard->Seqno++;
    W32kMoveList(&FreeList, &FullProcess->ClipboardStale);
    W32kMoveList(&FreeList, &FullProcess->ClipboardCache);
    W32kFreeCachedList(&FreeList);
    W32kLeaveUser();
    return TRUE;
}

INT
NTAPI
NtUserCountClipboardFormats(VOID)
{
    PW32K_PROCESS W32Process;
    PW32K_CLIPBOARD Clipboard;
    INT Count = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    Clipboard = W32kCallerClipboard(W32Process);
    if (Clipboard != NULL)
        Count = (INT)Clipboard->FormatCount;
    W32kLeaveUser();
    return Count;
}

static
BOOLEAN
W32kFormatAvailable(
    _In_ UINT Format)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_CLIPBOARD Clipboard;

    ASSERT(W32kIsUserLocked());

    Clipboard = W32kCallerClipboard(W32Process);
    return Clipboard != NULL && W32kGetFormat(Clipboard, Format) != NULL;
}

BOOL
NTAPI
NtUserIsClipboardFormatAvailable(
    _In_ UINT Format)
{
    BOOLEAN Available;

    PAGED_CODE();

    if (Format == 0)
        return FALSE;
    W32kEnterUserShared();
    Available = W32kFormatAvailable(Format);
    W32kLeaveUser();
    return Available;
}

BOOL
NTAPI
NtUserGetUpdatedClipboardFormats(
    _Out_writes_opt_(Size) PUINT Formats,
    _In_ UINT Size,
    _Out_ PUINT OutSize)
{
    PW32K_PROCESS W32Process;
    PW32K_CLIPBOARD Clipboard;
    PW32K_CLIP_FORMAT Format;
    PLIST_ENTRY Link;
    NTSTATUS Status = STATUS_SUCCESS;
    PUINT Copy = NULL;
    UINT Count = 0;
    UINT Index = 0;

    PAGED_CODE();

    if (OutSize == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    Clipboard = W32kCallerClipboard(W32Process);
    if (Clipboard != NULL)
        Count = Clipboard->FormatCount;
    if (Formats != NULL && Count != 0 && Count <= Size)
    {
        Copy = ExAllocatePoolZero(PagedPool, Count * sizeof(UINT), W32K_TAG_CLIPBOARD);
        for (Link = Clipboard->Formats.Flink; Copy != NULL && Link != &Clipboard->Formats; Link = Link->Flink)
        {
            Format = CONTAINING_RECORD(Link, W32K_CLIP_FORMAT, Link);
            ASSERT(Index < Count);
            Copy[Index++] = Format->Id;
        }
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(OutSize, sizeof(*OutSize), sizeof(ULONG));
        *OutSize = Count;
        if (Copy != NULL)
        {
            ProbeForWrite(Formats, Count * sizeof(UINT), sizeof(ULONG));
            RtlCopyMemory(Formats, Copy, Count * sizeof(UINT));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (Count == 0)
        return TRUE;
    if (Formats == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    if (Count > Size)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    return TRUE;
}

INT
NTAPI
NtUserGetPriorityClipboardFormat(
    _In_reads_(Count) PUINT List,
    _In_ INT Count)
{
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Format = 0;
    INT Result = -1;
    INT Index;

    PAGED_CODE();

    if (NtUserCountClipboardFormats() == 0)
        return 0;
    for (Index = 0; Index < Count && Result == -1; Index++)
    {
        _SEH2_TRY
        {
            ProbeForRead(&List[Index], sizeof(UINT), sizeof(ULONG));
            Format = List[Index];
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return -1;
        }
        if (NtUserIsClipboardFormatAvailable(Format))
            Result = (INT)Format;
    }
    return Result;
}

INT
NTAPI
NtUserGetClipboardFormatName(
    _In_ UINT Format,
    _Out_writes_(MaxLength) PWSTR Buffer,
    _In_ INT MaxLength)
{
    PAGED_CODE();

    if (Format < MAXINTATOM || Format > 0xFFFF)
        return 0;
    return (INT)W32kCopyAtomNameToUser((RTL_ATOM)Format, Buffer, (MaxLength > 0) ? (ULONG)MaxLength : 0);
}

static
ULONG_PTR
W32kClipboardInfo(
    _In_ ULONG Field)
{
    PW32K_PROCESS W32Process;
    PW32K_CLIPBOARD Clipboard;
    ULONG_PTR Result = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    Clipboard = W32kCallerClipboard(W32Process);
    if (Clipboard != NULL)
    {
        switch (Field)
        {
            case 0:
                Result = (ULONG_PTR)Clipboard->OpenWindow;
                break;
            case 1:
                Result = (ULONG_PTR)Clipboard->Owner;
                break;
            case 2:
                Result = (ULONG_PTR)Clipboard->Viewer;
                break;
            default:
                Result = Clipboard->Seqno;
                break;
        }
    }
    W32kLeaveUser();
    return Result;
}

HWND
NTAPI
NtUserGetOpenClipboardWindow(VOID)
{
    return (HWND)W32kClipboardInfo(0);
}

HWND
NTAPI
NtUserGetClipboardOwner(VOID)
{
    return (HWND)W32kClipboardInfo(1);
}

HWND
NTAPI
NtUserGetClipboardViewer(VOID)
{
    return (HWND)W32kClipboardInfo(2);
}

DWORD
NTAPI
NtUserGetClipboardSequenceNumber(VOID)
{
    return (DWORD)W32kClipboardInfo(3);
}

HWND
NTAPI
NtUserSetClipboardViewer(
    _In_opt_ HWND Handle)
{
    PW32K_CLIPBOARD Clipboard;
    HWND Previous;
    HWND Owner;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
    {
        W32kLeaveUser();
        return NULL;
    }
    if (Handle != NULL && W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    Previous = Clipboard->Viewer;
    Owner = Clipboard->Owner;
    Clipboard->Viewer = Handle;
    W32kNotifyViewer(Handle, Owner);
    W32kLeaveUser();
    return Previous;
}

BOOL
NTAPI
NtUserChangeClipboardChain(
    _In_ HWND Handle,
    _In_opt_ HWND Next)
{
    PW32K_CLIPBOARD Clipboard;
    PW32K_WINDOW Viewer;
    BOOL Result;

    PAGED_CODE();

    if (Handle == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kValidateWindow(Handle) == NULL || (Next != NULL && W32kValidateWindow(Next) == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Clipboard->Viewer == Handle)
    {
        Clipboard->Viewer = Next;
        W32kLeaveUser();
        return TRUE;
    }
    Viewer = (Clipboard->Viewer != NULL) ? W32kValidateWindow(Clipboard->Viewer) : NULL;
    Result = (Viewer == NULL) || !W32kSendMessage(Viewer, WM_CHANGECBCHAIN, (WPARAM)Handle, (LPARAM)Next, FALSE);
    W32kLeaveUser();
    return Result;
}

UINT
NTAPI
NtUserEnumClipboardFormats(
    _In_ UINT Previous)
{
    PW32K_CLIPBOARD Clipboard;
    PW32K_CLIP_FORMAT Format;
    PLIST_ENTRY Link;
    UINT Result = 0;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL || !W32kClipboardOpenedByCaller(Clipboard))
    {
        W32kLeaveUser();
        return 0;
    }
    Link = Clipboard->Formats.Flink;
    if (Previous != 0)
    {
        while (Link != &Clipboard->Formats && CONTAINING_RECORD(Link, W32K_CLIP_FORMAT, Link)->Id != Previous)
            Link = Link->Flink;
        if (Link != &Clipboard->Formats)
            Link = Link->Flink;
    }
    if (Link != &Clipboard->Formats)
    {
        Format = CONTAINING_RECORD(Link, W32K_CLIP_FORMAT, Link);
        Result = Format->Id;
    }
    W32kLeaveUser();
    W32kSetLastError(ERROR_SUCCESS);
    return Result;
}

BOOL
NTAPI
NtUserAddClipboardFormatListener(
    _In_ HWND Handle)
{
    PW32K_CLIPBOARD Clipboard;
    HWND *Grown;
    UINT Size;
    UINT Index;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    for (Index = 0; Index < Clipboard->ListenCount; Index++)
    {
        if (Clipboard->Listeners[Index] == Handle)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }
    if (Clipboard->ListenCount == Clipboard->ListenSize)
    {
        Size = max(8, Clipboard->ListenSize * 2);
        Grown = ExAllocatePoolZero(PagedPool, Size * sizeof(HWND), W32K_TAG_CLIPBOARD);
        if (Grown == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        if (Clipboard->Listeners != NULL)
        {
            RtlCopyMemory(Grown, Clipboard->Listeners, Clipboard->ListenCount * sizeof(HWND));
            ExFreePoolWithTag(Clipboard->Listeners, W32K_TAG_CLIPBOARD);
        }
        Clipboard->Listeners = Grown;
        Clipboard->ListenSize = Size;
    }
    Clipboard->Listeners[Clipboard->ListenCount++] = Handle;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserRemoveClipboardFormatListener(
    _In_ HWND Handle)
{
    PW32K_CLIPBOARD Clipboard;
    BOOLEAN Removed;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Removed = W32kRemoveListener(Clipboard, Handle);
    W32kLeaveUser();
    if (!Removed)
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    return Removed;
}

/* PrintScreen replaces the content of the clipboard of the input desktop; a program that has it open keeps it */
VOID
W32kSetClipboardPicture(
    _In_ __drv_aliasesMem PVOID Picture,
    _In_ SIZE_T Size)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();
    PW32K_CLIPBOARD Clipboard = NULL;
    PW32K_CLIP_FORMAT Format;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Size > sizeof(BITMAP));

    if (Desktop != NULL)
        Clipboard = W32kWindowStationClipboard(Desktop->WindowStation);
    if (Clipboard == NULL || Clipboard->OpenThread != NULL)
    {
        ExFreePoolWithTag(Picture, W32K_TAG_CLIPBOARD);
        return;
    }
    if (Clipboard->Owner != NULL)
        W32kSendNotifyMessage(Clipboard->Owner, WM_DESTROYCLIPBOARD, 0, 0);
    ASSERT(Clipboard->OpenThread == NULL);
    W32kFreeClipboardFormats(Clipboard);
    Clipboard->Owner = NULL;
    Clipboard->Rendering = 0;
    Clipboard->OpenSeqno = Clipboard->Seqno++;
    Format = W32kAddFormat(Clipboard, CF_BITMAP);
    if (Format != NULL)
    {
        Format->Seqno = Clipboard->Seqno++;
        Format->Data = Picture;
        Format->Size = Size;
    }
    else
    {
        ExFreePoolWithTag(Picture, W32K_TAG_CLIPBOARD);
    }
    W32kNotifyViewer(W32kCloseClipboardState(Clipboard), NULL);
}

VOID
W32kReleaseClipboardOwner(
    _In_ PW32K_WINDOW Window)
{
    PW32K_CLIPBOARD Clipboard;
    HWND Handle = W32kWindowHandle(Window);
    HWND Viewer;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL || Window->Thread->Process == NULL || Window->Thread->Process->WindowStation == NULL)
        return;
    Clipboard = W32kFindClipboard(Window->Thread->Process->WindowStation);
    if (Clipboard == NULL || Clipboard->Owner != Handle)
        return;
    W32kSendMessage(Window, WM_RENDERALLFORMATS, 0, 0, FALSE);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;
    Clipboard = W32kFindClipboard(Window->Thread->Process->WindowStation);
    if (Clipboard == NULL || Clipboard->Owner != Handle)
        return;
    Viewer = W32kReleaseClipboardState(Clipboard);
    W32kNotifyViewer(Viewer, Clipboard->Owner);
}

/*
 * A process that changes to another window station leaves nothing of its own on the clipboard of the one it leaves: its
 * owner may still render, then its open clipboard closes and its viewer and its listeners are forgotten.
 */
VOID
NTAPI
W32kClipboardStationLeaving(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_CLIPBOARD Clipboard;
    PW32K_WINDOW Owner;
    HWND Viewer = NULL;
    UINT Seqno;
    UINT Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Process == W32kGetCurrentProcess());

    if (W32Process->WindowStation == NULL)
        return;
    Clipboard = W32kFindClipboard(W32Process->WindowStation);
    if (Clipboard == NULL)
        return;
    Seqno = Clipboard->Seqno;
    Owner = W32kIsProcessWindow(Clipboard->Owner) ? W32kValidateWindow(Clipboard->Owner) : NULL;
    if (Owner != NULL)
        W32kReleaseClipboardOwner(Owner);

    /* The owner ran meanwhile */
    Clipboard = (W32Process->WindowStation != NULL) ? W32kFindClipboard(W32Process->WindowStation) : NULL;
    if (Clipboard == NULL)
        return;
    if (Clipboard->OpenThread != NULL && Clipboard->OpenThread->Process == W32Process)
    {
        if (Clipboard->Seqno == Seqno)
        {
            Viewer = W32kCloseClipboardState(Clipboard);
        }
        else
        {
            Clipboard->OpenWindow = NULL;
            Clipboard->OpenThread = NULL;
            W32kSynthesizeFormats(Clipboard);
        }
    }
    ASSERT(Clipboard->OpenThread == NULL || Clipboard->OpenThread->Process != W32Process);
    if (W32kIsProcessWindow(Clipboard->Viewer))
        Clipboard->Viewer = NULL;
    for (Index = Clipboard->ListenCount; Index-- > 0;)
    {
        if (W32kIsProcessWindow(Clipboard->Listeners[Index]))
            W32kRemoveListener(Clipboard, Clipboard->Listeners[Index]);
    }
    W32kNotifyViewer(Viewer, Clipboard->Owner);
}

NTSTATUS
NTAPI
NtUserSetClipboardData(
    _In_ UINT FormatId,
    _In_opt_ HANDLE Data,
    _In_ W32K_SET_CLIPBOARD_PARAMS *UserParams)
{
    W32K_SET_CLIPBOARD_PARAMS Params;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLIPBOARD Clipboard;
    PW32K_CLIP_FORMAT Format;
    PW32K_CLIP_CACHE Cache = NULL;
    PW32K_CLIP_CACHE Previous;
    LIST_ENTRY FreeList;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Copy = NULL;
    LCID Lcid = 0;

    PAGED_CODE();

    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_WRITECLIPBOARD))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForRead(UserParams, sizeof(*UserParams), sizeof(ULONG_PTR));
        Params = *UserParams;
        if (!Params.CacheOnly && Params.Data != NULL && Params.Size != 0)
        {
            if (Params.Size > MAXULONG)
                ExRaiseStatus(STATUS_INVALID_PARAMETER);
            Copy = ExAllocatePoolZero(PagedPool, Params.Size, W32K_TAG_CLIPBOARD);
            if (Copy == NULL)
                ExRaiseStatus(STATUS_NO_MEMORY);
            ProbeForRead(Params.Data, Params.Size, sizeof(UCHAR));
            RtlCopyMemory(Copy, Params.Data, Params.Size);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
        return Status;
    }

    InitializeListHead(&FreeList);
    W32kEnterUserExclusive();
    FullProcess = W32kClipboardProcess();
    if (FullProcess == NULL)
    {
        W32kLeaveUser();
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
        return STATUS_NO_MEMORY;
    }
    if (Params.CacheOnly)
    {
        Cache = W32kGetCachedFormat(FullProcess, FormatId);
        if (Cache != NULL && Cache->Seqno == Params.Seqno && Cache->Handle == NULL)
        {
            Cache->Handle = Data;
            W32kProtectCachedObject(Cache, TRUE);
        }
        else
        {
            Status = STATUS_UNSUCCESSFUL;
        }
        W32kLeaveUser();
        return Status;
    }

    if (Params.Data != NULL && Data != NULL)
    {
        Cache = ExAllocatePoolZero(PagedPool, sizeof(*Cache), W32K_TAG_CLIPBOARD);
        if (Cache == NULL)
        {
            W32kLeaveUser();
            if (Copy != NULL)
                ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
            return STATUS_NO_MEMORY;
        }
        Cache->Format = FormatId;
        Cache->Handle = Data;
    }
    ZwQueryDefaultLocale(TRUE, &Lcid);

    Clipboard = W32kProcessClipboard();
    if (Clipboard == NULL)
        Status = STATUS_ACCESS_DENIED;
    else if (FormatId == 0 || Clipboard->OpenThread == NULL)
        Status = W32K_CLIP_WIN32_ERROR(ERROR_CLIPBOARD_NOT_OPEN);
    if (NT_SUCCESS(Status))
    {
        Format = W32kGetFormat(Clipboard, FormatId);
        if (Format == NULL)
            Format = W32kAddFormat(Clipboard, FormatId);
        if (Format == NULL)
            Status = STATUS_NO_MEMORY;
    }
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
        if (Cache != NULL)
            ExFreePoolWithTag(Cache, W32K_TAG_CLIPBOARD);
        return Status;
    }

    if (Format->Data != NULL)
        ExFreePoolWithTag(Format->Data, W32K_TAG_CLIPBOARD);
    Format->From = 0;
    Format->Seqno = Clipboard->Seqno;
    Format->Size = (Copy != NULL) ? Params.Size : 0;
    Format->Data = Copy;
    if (Clipboard->Rendering == 0)
        Clipboard->Seqno++;
    if (FormatId == CF_TEXT || FormatId == CF_OEMTEXT || FormatId == CF_UNICODETEXT)
        Clipboard->Lcid = Lcid;

    Previous = W32kGetCachedFormat(FullProcess, FormatId);
    if (Previous != NULL)
    {
        RemoveEntryList(&Previous->Link);
        InsertTailList(&FreeList, &Previous->Link);
    }
    if (Cache != NULL)
    {
        Cache->Seqno = Format->Seqno;
        InsertTailList(&FullProcess->ClipboardCache, &Cache->Link);
        W32kProtectCachedObject(Cache, TRUE);
    }
    W32kFreeCachedList(&FreeList);
    W32kLeaveUser();
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kReadClipboardData(
    _In_ PW32K_CLIPBOARD Clipboard,
    _In_ UINT FormatId,
    _In_ BOOLEAN Render,
    _In_ BOOLEAN Cached,
    _In_ UINT CachedSeqno,
    _Out_writes_bytes_opt_(Capacity) PVOID UserData,
    _In_ SIZE_T Capacity,
    _Out_ PUINT From,
    _Out_ PSIZE_T Total,
    _Out_ PUINT Seqno,
    _Out_ HWND *Owner)
{
    PW32K_CLIP_FORMAT Format;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());

    *From = 0;
    *Total = 0;
    *Seqno = 0;
    *Owner = NULL;
    if (Clipboard->OpenThread != W32kGetCurrentThread())
        return W32K_CLIP_WIN32_ERROR(ERROR_CLIPBOARD_NOT_OPEN);
    Format = W32kGetFormat(Clipboard, FormatId);
    if (Format == NULL)
    {
        if (!Render)
            Clipboard->Rendering--;
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    *From = Format->From;
    *Total = Format->Size;
    *Seqno = Format->Seqno;
    *Owner = Clipboard->Owner;

    if (Format->Data == NULL && Render)
    {
        if (Format->From != 0 || Clipboard->Owner != NULL)
            Clipboard->Rendering++;
        return STATUS_SUCCESS;
    }
    if (!(Cached && CachedSeqno == Format->Seqno) && Format->Data != NULL)
    {
        if (Format->Size > Capacity)
            return STATUS_BUFFER_OVERFLOW;
        _SEH2_TRY
        {
            ProbeForWrite(UserData, Format->Size, sizeof(UCHAR));
            RtlCopyMemory(UserData, Format->Data, Format->Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (!Render)
        Clipboard->Rendering--;
    return STATUS_SUCCESS;
}

static
BOOLEAN
W32kWriteGetParams(
    _Inout_ W32K_GET_CLIPBOARD_PARAMS *UserParams,
    _In_ SIZE_T Size,
    _In_ BOOLEAN SetDataSize,
    _In_ SIZE_T DataSize,
    _In_ BOOLEAN SetSeqno,
    _In_ UINT Seqno)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(UserParams, sizeof(*UserParams), sizeof(ULONG_PTR));
        UserParams->Size = Size;
        if (SetDataSize)
            UserParams->DataSize = DataSize;
        if (SetSeqno)
            UserParams->Seqno = Seqno;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        return TRUE;
    W32kSetLastNtError(Status);
    return FALSE;
}

HANDLE
NTAPI
NtUserGetClipboardData(
    _In_ UINT FormatId,
    _Inout_ W32K_GET_CLIPBOARD_PARAMS *UserParams)
{
    W32K_RENDER_SYNTHESIZED_PARAMS Render;
    W32K_GET_CLIPBOARD_PARAMS Params;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLIPBOARD Clipboard;
    PW32K_CLIP_CACHE Cache;
    PW32K_WINDOW OwnerWindow;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Rendering = TRUE;
    HANDLE Result;
    SIZE_T Total;
    HWND Owner;
    UINT From;
    UINT Seqno;

    PAGED_CODE();

    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_READCLIPBOARD))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    _SEH2_TRY
    {
        ProbeForRead(UserParams, sizeof(*UserParams), sizeof(ULONG_PTR));
        Params = *UserParams;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    for (;;)
    {
        Clipboard = W32kProcessClipboard();
        FullProcess = (Clipboard != NULL) ? W32kClipboardProcess() : NULL;
        if (FullProcess == NULL)
        {
            W32kLeaveUser();
            return NULL;
        }
        Cache = Params.DataOnly ? NULL : W32kGetCachedFormat(FullProcess, FormatId);
        Status = W32kReadClipboardData(Clipboard, FormatId, Rendering, Cache != NULL && Cache->Handle != NULL,
                                       (Cache != NULL) ? Cache->Seqno : 0, Params.Data, Params.Size, &From, &Total,
                                       &Seqno, &Owner);
        if (!W32kWriteGetParams(UserParams, Total, FALSE, 0, FALSE, 0))
        {
            W32kLeaveUser();
            return NULL;
        }

        if (NT_SUCCESS(Status) && Total != 0)
        {
            if (Cache != NULL)
            {
                if (Cache->Handle != NULL && Seqno == Cache->Seqno)
                {
                    Result = Cache->Handle;
                    W32kLeaveUser();
                    return Result;
                }
                RemoveEntryList(&Cache->Link);
                InsertTailList(&FullProcess->ClipboardStale, &Cache->Link);
            }
            if (Params.DataOnly)
            {
                W32kLeaveUser();
                return Params.Data;
            }
            Cache = ExAllocatePoolZero(PagedPool, sizeof(*Cache), W32K_TAG_CLIPBOARD);
            if (Cache == NULL)
            {
                W32kLeaveUser();
                W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return NULL;
            }
            Cache->Format = FormatId;
            Cache->Seqno = Seqno;
            InsertTailList(&FullProcess->ClipboardCache, &Cache->Link);
            W32kLeaveUser();
            W32kWriteGetParams(UserParams, Total, TRUE, (SIZE_T)~0, TRUE, Seqno);
            return NULL;
        }

        if (Status == STATUS_BUFFER_OVERFLOW)
        {
            W32kLeaveUser();
            W32kWriteGetParams(UserParams, Total, TRUE, Total, FALSE, 0);
            return NULL;
        }
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_FOUND);
            return NULL;
        }
        if (!NT_SUCCESS(Status))
        {
            W32kLeaveUser();
            W32kSetLastNtError(Status);
            return NULL;
        }
        if (!Rendering)
            break;
        Rendering = FALSE;
        if (From != 0)
        {
            Render.Format = FormatId;
            Render.From = From;
            W32kCallClient(W32kCallbackRenderSynthesizedFormat, &Render, sizeof(Render), NULL, NULL);
            continue;
        }
        if (Owner == NULL)
            break;
        OwnerWindow = W32kValidateWindow(Owner);
        if (OwnerWindow != NULL)
            W32kSendMessage(OwnerWindow, WM_RENDERFORMAT, FormatId, 0, FALSE);
    }
    W32kLeaveUser();
    return NULL;
}

BOOL
NTAPI
NtUserGetClipboardMetadata(
    _In_ UINT FormatId,
    _Inout_ PGETCLIPBMETADATA Metadata)
{
    PW32K_PROCESS W32Process;
    PW32K_CLIPBOARD Clipboard;
    PW32K_CLIP_FORMAT Format;
    GETCLIPBMETADATA Result;
    UINT Version;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(Metadata, sizeof(*Metadata), sizeof(ULONG));
        Version = Metadata->Version;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    /* FIXME: the last errors of a version other than 1 and of a format the clipboard lacks stand in until measured */
    if (Version != 1)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    RtlZeroMemory(&Result, sizeof(Result));
    Result.Version = 1;
    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    Clipboard = W32kCallerClipboard(W32Process);
    Format = (Clipboard != NULL && FormatId != 0) ? W32kGetFormat(Clipboard, FormatId) : NULL;
    if (Format != NULL)
    {
        Result.IsSynthetic = Format->From != 0;
        Result.IsDelayRendered = Format->Data == NULL && Format->From == 0;
    }
    W32kLeaveUser();
    if (Format == NULL)
    {
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    _SEH2_TRY
    {
        *Metadata = Result;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}
