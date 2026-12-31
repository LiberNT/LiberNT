/*
 * Cursor and icon support
 *
 * Copyright 1995 Alexandre Julliard
 * Copyright 1996 Martin Von Loewis
 * Copyright 1997 Alex Korobka
 * Copyright 1998 Turchanov Sergey
 * Copyright 2007 Henri Verbeet
 * Copyright 2009 Vincent Povirk for CodeWeavers
 * Copyright 2016 Dmitry Timoshkov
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

#include "gdi/gdip.h"
#include "dpivirt.h"

#define W32K_TAG_CURSOR 'rC3W'

typedef struct _W32K_DPI_CURSOR
{
    struct _W32K_DPI_CURSOR *Next;
    UINT Dpi;
    struct _W32K_CURSOR *Cursor;
} W32K_DPI_CURSOR, *PW32K_DPI_CURSOR;

typedef struct _W32K_CURSOR
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY CacheLink;
    UNICODE_STRING Module;
    PWSTR ResName;
    HANDLE Rsrc;
    BOOLEAN Shared;
    BOOLEAN Cached;
    BOOLEAN IsIcon;
    BOOLEAN IsAni;
    BOOLEAN Initialized;
    BOOLEAN DpiLinked;
    UINT Dpi;
    PW32K_DPI_CURSOR DpiCursors;
    ULONG Delay;
    W32K_CURSOR_FRAME Frame;
    ULONG NumFrames;
    ULONG NumSteps;
    HICON *Frames;
} W32K_CURSOR, *PW32K_CURSOR;

typedef struct _W32K_CURSOR_DATA
{
    UINT Flags;
    UINT NumSteps;
    UINT NumFrames;
    UINT Delay;
    HANDLE Rsrc;
    W32K_CURSOR_FRAME *Frames;
    DWORD *FrameSeq;
    DWORD *FrameRates;
} W32K_CURSOR_DATA, *PW32K_CURSOR_DATA;

typedef struct _W32K_CURSOR_QUERY
{
    BOOL Icon;
    LONG Width;
    LONG Height;
} W32K_CURSOR_QUERY, *PW32K_CURSOR_QUERY;

typedef struct _W32K_ICON_CACHE_SESSION
{
    LIST_ENTRY W32kIconCache;
} W32K_ICON_CACHE_SESSION;

W32K_DEFINE_SESSION_PART(W32kIconCacheSession, W32K_ICON_CACHE_SESSION, NULL);

#define W32kIconCacheSessionOf() W32K_FULL_SESSION(W32kIconCacheSession, W32K_ICON_CACHE_SESSION)
#define W32kIconCache (W32kIconCacheSessionOf()->W32kIconCache)

static
VOID
W32kFreeCursorData(
    _Inout_ PW32K_CURSOR_DATA Data)
{
    if (Data->Frames != NULL)
        ExFreePoolWithTag(Data->Frames, W32K_TAG_CURSOR);
    if (Data->FrameSeq != NULL)
        ExFreePoolWithTag(Data->FrameSeq, W32K_TAG_CURSOR);
    if (Data->FrameRates != NULL)
        ExFreePoolWithTag(Data->FrameRates, W32K_TAG_CURSOR);
    RtlZeroMemory(Data, sizeof(*Data));
}

static
PVOID
W32kCaptureArray(
    _In_opt_ const VOID *User,
    _In_ ULONG Count,
    _In_ SIZE_T Element)
{
    PVOID Copy;
    SIZE_T Size;

    if (User == NULL || Count == 0)
        return NULL;
    if (Count > MAXULONG / Element)
        ExRaiseStatus(STATUS_INVALID_PARAMETER);
    Size = (SIZE_T)Count * Element;
    ProbeForRead(User, Size, sizeof(ULONG));
    Copy = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_CURSOR);
    if (Copy == NULL)
        ExRaiseStatus(STATUS_NO_MEMORY);
    RtlCopyMemory(Copy, User, Size);
    return Copy;
}

static
BOOLEAN
W32kCaptureCursorData(
    _In_ const W32K_CURSOR_DESC *User,
    _Out_ PW32K_CURSOR_DATA Data)
{
    W32K_CURSOR_DESC Desc;
    BOOLEAN Captured = TRUE;

    RtlZeroMemory(Data, sizeof(*Data));
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(*User), sizeof(ULONG));
        Desc = *User;
        Data->Flags = Desc.Flags;
        Data->NumSteps = Desc.NumSteps;
        Data->NumFrames = Desc.NumSteps != 0 ? Desc.NumFrames : 1;
        Data->Delay = Desc.Delay;
        Data->Rsrc = Desc.Rsrc;
        if (Data->NumFrames == 0)
            ExRaiseStatus(STATUS_INVALID_PARAMETER);
        Data->Frames = W32kCaptureArray(Desc.Frames, Data->NumFrames, sizeof(*Data->Frames));
        if (Data->Frames == NULL)
            ExRaiseStatus(STATUS_INVALID_PARAMETER);
        Data->FrameSeq = W32kCaptureArray(Desc.FrameSeq, Data->NumSteps, sizeof(DWORD));
        Data->FrameRates = W32kCaptureArray(Desc.FrameRates, Data->NumSteps, sizeof(DWORD));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Captured = FALSE;
    }
    _SEH2_END;
    if (!Captured)
        W32kFreeCursorData(Data);
    return Captured;
}

static
BOOLEAN
W32kCaptureName(
    _In_opt_ const UNICODE_STRING *User,
    _In_ BOOLEAN Resource,
    _Out_ PUNICODE_STRING Name,
    _Out_opt_ PWSTR *ResName)
{
    UNICODE_STRING Local;
    BOOLEAN Captured = TRUE;

    RtlZeroMemory(Name, sizeof(*Name));
    if (ResName != NULL)
        *ResName = NULL;
    if (User == NULL)
        return TRUE;
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(*User), sizeof(ULONG_PTR));
        Local = *User;
        if (Resource && Local.Length == 0)
        {
            ASSERT(ResName != NULL);
            *ResName = MAKEINTRESOURCEW(LOWORD((ULONG_PTR)Local.Buffer));
        }
        else if (Local.Length != 0)
        {
            Local.Length &= ~1;
            ProbeForRead(Local.Buffer, Local.Length, sizeof(WCHAR));
            Name->Buffer = ExAllocatePoolWithTag(PagedPool, Local.Length + sizeof(WCHAR), W32K_TAG_CURSOR);
            if (Name->Buffer == NULL)
                ExRaiseStatus(STATUS_NO_MEMORY);
            RtlCopyMemory(Name->Buffer, Local.Buffer, Local.Length);
            Name->Buffer[Local.Length / sizeof(WCHAR)] = UNICODE_NULL;
            Name->Length = Local.Length;
            Name->MaximumLength = Local.Length + sizeof(WCHAR);
            if (ResName != NULL)
                *ResName = Name->Buffer;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Captured = FALSE;
    }
    _SEH2_END;
    if (!Captured && Name->Buffer != NULL)
    {
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_CURSOR);
        RtlZeroMemory(Name, sizeof(*Name));
        if (ResName != NULL)
            *ResName = NULL;
    }
    return Captured;
}

static
PW32K_CURSOR
W32kValidateCursor(
    _In_opt_ HCURSOR Handle)
{
    ASSERT(W32kIsUserLocked());
    return W32kValidateUserHandle(Handle, W32kUserCursor);
}

BOOLEAN
W32kAdoptSystemCursor(
    _Inout_ PW32K_CURSOR Cursor)
{
    PW32K_CURSOR Frame;
    UINT Step;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Cursor->Header.Flags & W32K_USER_OBJECT_DESTROYED));

    if (!Cursor->Shared || !Cursor->Initialized)
        return FALSE;
    W32kDisownUserObject(Cursor);
    if (!Cursor->IsAni)
        return TRUE;
    ASSERT(Cursor->Frames != NULL);
    for (Step = 0; Step < Cursor->NumSteps; Step++)
    {
        Frame = W32kValidateCursor(Cursor->Frames[Step]);
        if (Frame != NULL && Frame->Header.Owner != NULL)
            W32kDisownUserObject(Frame);
    }
    return TRUE;
}

/* LoadImage does not find the image any more */
VOID
W32kForgetSharedImage(
    _Inout_ PW32K_CURSOR Cursor)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Cursor->Shared);

    if (!Cursor->Cached)
        return;
    RemoveEntryList(&Cursor->CacheLink);
    Cursor->Cached = FALSE;
}

BOOL
W32kReplaceSystemCursor(
    _Inout_ PW32K_CURSOR System,
    _In_ HCURSOR SourceHandle)
{
    W32K_CURSOR_FRAME Frame;
    PW32K_CURSOR Source, Step;
    HICON *Frames;
    ULONG NumFrames, NumSteps, Delay, Index;
    BOOLEAN IsAni;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(System->Header.Owner == NULL);
    ASSERT(!(System->Header.Flags & W32K_USER_OBJECT_DESTROYED));
    ASSERT(System->Shared);
    ASSERT(System->Initialized);

    Source = W32kValidateCursor(SourceHandle);
    /* FIXME: the last error of a refused source cursor stands in until measured */
    if (Source == NULL || Source == System || Source->Shared || !Source->Initialized ||
        Source->Header.Owner != W32kGetCurrentProcess())
    {
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    if (Source->IsAni)
    {
        ASSERT(Source->Frames != NULL);
        for (Index = 0; Index < Source->NumSteps; Index++)
        {
            Step = W32kValidateCursor(Source->Frames[Index]);
            if (Step != NULL && Step->Header.Owner != NULL)
                W32kDisownUserObject(Step);
        }
    }

    Frame = System->Frame;
    Frames = System->Frames;
    NumFrames = System->NumFrames;
    NumSteps = System->NumSteps;
    Delay = System->Delay;
    IsAni = System->IsAni;
    System->Frame = Source->Frame;
    System->Frames = Source->Frames;
    System->NumFrames = Source->NumFrames;
    System->NumSteps = Source->NumSteps;
    System->Delay = Source->Delay;
    System->IsAni = Source->IsAni;
    Source->Frame = Frame;
    Source->Frames = Frames;
    Source->NumFrames = NumFrames;
    Source->NumSteps = NumSteps;
    Source->Delay = Delay;
    Source->IsAni = IsAni;
    ASSERT(!System->IsAni || System->Frames != NULL);
    ASSERT(!Source->IsAni || Source->Frames != NULL);

    W32kDestroyUserObject(Source);
    return TRUE;
}

static
PW32K_CURSOR
W32kCursorFrame(
    _In_ PW32K_CURSOR Cursor,
    _In_ UINT Step)
{
    ASSERT(W32kIsUserLocked());
    if (!Cursor->IsAni)
        return Cursor;
    if (Step >= Cursor->NumSteps)
        return NULL;
    return W32kValidateCursor(Cursor->Frames[Step]);
}

/* The image of one step of a cursor and how long that step shows, in jiffies */
BOOLEAN
W32kGetCursorImage(
    _In_ PVOID Object,
    _In_ UINT Step,
    _Out_ PW32K_CURSOR_FRAME Image,
    _Out_ PULONG Delay,
    _Out_ PUINT Steps)
{
    PW32K_CURSOR Cursor = Object;
    PW32K_CURSOR Frame;

    ASSERT(W32kIsUserLocked());
    ASSERT(Cursor != NULL);

    *Steps = Cursor->IsAni ? Cursor->NumSteps : 1;
    *Delay = 0;
    RtlZeroMemory(Image, sizeof(*Image));
    Frame = W32kCursorFrame(Cursor, Step);
    if (Frame == NULL || !Frame->Initialized || Frame->IsAni || Frame->Frame.Mask == NULL)
        return FALSE;
    *Image = Frame->Frame;
    *Delay = Cursor->IsAni ? Frame->Delay : 0;
    return TRUE;
}

static
HBITMAP
W32kAdoptFrameBitmap(
    _In_opt_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap, Copy;
    HBITMAP CopyHandle;
    SURFOBJ *Source, *Target;
    ULONG Row, RowBytes;
    BOOLEAN Copied = TRUE;

    if (Handle == NULL)
        return NULL;
    Bitmap = W32kReferenceBitmap(Handle);
    if (Bitmap == NULL)
        return NULL;
    if (!Bitmap->Dib.Present)
    {
        W32kSetGdiOwner(&Bitmap->Surface.Header, NULL);
        W32kDereferenceGdiObject(Bitmap);
        return Handle;
    }

    /* FIXME: a DIB section frame keeps its pixels but not its color table or bit field masks */
    Copy = W32kCreateBitmapObject(Bitmap->Info.bmWidth, Bitmap->Info.bmHeight, Bitmap->Info.bmBitsPixel,
                                  W32K_GDI_CREATE_PUBLIC, &CopyHandle);
    if (Copy == NULL)
    {
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    Source = &Bitmap->Surface.SurfObj;
    Target = &Copy->Surface.SurfObj;
    ASSERT(Source->sizlBitmap.cx == Target->sizlBitmap.cx);
    ASSERT(Source->sizlBitmap.cy == Target->sizlBitmap.cy);
    RowBytes = ((ULONG)Target->sizlBitmap.cx * Bitmap->Info.bmBitsPixel + 7) / 8;
    _SEH2_TRY
    {
        for (Row = 0; Row < (ULONG)Target->sizlBitmap.cy; Row++)
        {
            RtlCopyMemory((PUCHAR)Target->pvScan0 + (LONG_PTR)Row * Target->lDelta,
                          (PUCHAR)Source->pvScan0 + (LONG_PTR)Row * Source->lDelta, RowBytes);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    W32kDereferenceGdiObject(Copy);
    W32kDereferenceGdiObject(Bitmap);
    if (!Copied)
    {
        W32kDeleteGdiHandle(CopyHandle, W32kGdiTypeBitmap);
        return NULL;
    }
    W32kDeleteGdiHandle(Handle, W32kGdiTypeBitmap);
    return CopyHandle;
}

static
VOID
W32kDeleteFrameBitmaps(
    _Inout_ W32K_CURSOR_FRAME *Frame)
{
    if (Frame->Alpha != NULL)
        W32kDeleteGdiHandle(Frame->Alpha, W32kGdiTypeBitmap);
    if (Frame->Color != NULL)
        W32kDeleteGdiHandle(Frame->Color, W32kGdiTypeBitmap);
    if (Frame->Mask != NULL)
        W32kDeleteGdiHandle(Frame->Mask, W32kGdiTypeBitmap);
    Frame->Alpha = Frame->Color = Frame->Mask = NULL;
}

static
VOID
NTAPI
W32kCursorCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_CURSOR Cursor = CONTAINING_RECORD(Object, W32K_CURSOR, Header);
    PW32K_DPI_CURSOR Link;
    PW32K_CURSOR Frame;
    ULONG Step, Other;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Cursor->Cached)
        RemoveEntryList(&Cursor->CacheLink);
    while (Cursor->DpiCursors != NULL)
    {
        Link = Cursor->DpiCursors;
        Cursor->DpiCursors = Link->Next;
        ASSERT(Link->Cursor != NULL && Link->Cursor->DpiLinked);
        W32kDestroyUserObject(Link->Cursor);
        W32kDereferenceUserObject(Link->Cursor);
        ExFreePoolWithTag(Link, W32K_TAG_CURSOR);
    }
    if (!Cursor->IsAni)
    {
        W32kDeleteFrameBitmaps(&Cursor->Frame);
    }
    else if (Cursor->Frames != NULL)
    {
        for (Step = 0; Step < Cursor->NumSteps; Step++)
        {
            if (Cursor->Frames[Step] == NULL)
                continue;
            Frame = W32kValidateCursor(Cursor->Frames[Step]);
            for (Other = Step + 1; Other < Cursor->NumSteps; Other++)
            {
                if (Cursor->Frames[Other] == Cursor->Frames[Step])
                    Cursor->Frames[Other] = NULL;
            }
            Cursor->Frames[Step] = NULL;
            if (Frame != NULL)
                W32kDestroyUserObject(Frame);
        }
        ExFreePoolWithTag(Cursor->Frames, W32K_TAG_CURSOR);
        Cursor->Frames = NULL;
    }
    if (Cursor->Module.Buffer != NULL)
        ExFreePoolWithTag(Cursor->Module.Buffer, W32K_TAG_CURSOR);
    if (!IS_INTRESOURCE(Cursor->ResName))
        ExFreePoolWithTag(Cursor->ResName, W32K_TAG_CURSOR);
    Cursor->Module.Buffer = NULL;
    Cursor->ResName = NULL;
}

NTSTATUS
W32kInitializeCursors(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    InitializeListHead(&W32kIconCache);
    W32kRegisterUserCleanup(W32kUserCursor, W32kCursorCleanup);
    return STATUS_SUCCESS;
}

static
HICON
W32kCreateCursorObject(
    _In_ BOOLEAN IsIcon)
{
    PW32K_CURSOR Cursor;
    HANDLE Handle;

    ASSERT(W32kIsUserLockedExclusive());
    Cursor = W32kCreateUserObject(W32kUserCursor, sizeof(*Cursor), W32kGetCurrentProcess(), &Handle);
    if (Cursor == NULL)
        return NULL;
    Cursor->IsIcon = IsIcon;
    return (HICON)Handle;
}

HANDLE
APIENTRY
NtUserCreateEmptyCursorObject(
    _In_ BOOL IsIcon)
{
    HICON Handle;

    W32kEnterUserExclusive();
    Handle = W32kCreateCursorObject(IsIcon != FALSE);
    W32kLeaveUser();
    return Handle;
}

static
BOOL
W32kSetCursorData(
    _Inout_ PW32K_CURSOR Cursor,
    _In_ const W32K_CURSOR_DATA *Data,
    _In_ ULONG Step)
{
    W32K_CURSOR_DATA FrameData;
    PW32K_CURSOR Frame;
    DWORD FrameId;
    ULONG Index, Other;

    ASSERT(W32kIsUserLockedExclusive());
    if (Cursor->Initialized)
    {
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }

    Cursor->Delay = Data->Delay;
    if (Data->NumSteps == 0)
    {
        ASSERT(Step < Data->NumFrames);
        Cursor->Frame = Data->Frames[Step];
        Cursor->Frame.Alpha = W32kAdoptFrameBitmap(Cursor->Frame.Alpha);
        Cursor->Frame.Color = W32kAdoptFrameBitmap(Cursor->Frame.Color);
        Cursor->Frame.Mask = W32kAdoptFrameBitmap(Cursor->Frame.Mask);
        Cursor->Initialized = TRUE;
        return Cursor->Frame.Mask != NULL;
    }

    Cursor->Frames = ExAllocatePoolZero(PagedPool, (SIZE_T)Data->NumSteps * sizeof(HICON), W32K_TAG_CURSOR);
    if (Cursor->Frames == NULL)
        return FALSE;
    Cursor->IsAni = TRUE;
    Cursor->Initialized = TRUE;
    Cursor->NumSteps = Data->NumSteps;
    Cursor->NumFrames = Data->NumFrames;

    RtlZeroMemory(&FrameData, sizeof(FrameData));
    FrameData.Frames = Data->Frames;
    FrameData.NumFrames = Data->NumFrames;
    for (Index = 0; Index < Data->NumSteps; Index++)
    {
        if (Cursor->Frames[Index] != NULL)
            continue;
        FrameId = Data->FrameSeq != NULL ? Data->FrameSeq[Index] : Index;
        if (FrameId >= Cursor->NumFrames)
            FrameId = Cursor->NumFrames - 1;
        FrameData.Delay = Data->FrameRates != NULL ? Data->FrameRates[Index] : Data->Delay;
        Cursor->Frames[Index] = W32kCreateCursorObject(Cursor->IsIcon);
        Frame = Cursor->Frames[Index] != NULL ? W32kValidateCursor(Cursor->Frames[Index]) : NULL;
        if (Frame == NULL || !W32kSetCursorData(Frame, &FrameData, FrameId))
            return FALSE;
        if (Data->FrameSeq != NULL)
        {
            for (Other = Index + 1; Other < Cursor->NumSteps; Other++)
            {
                if (Data->FrameSeq[Other] == FrameId)
                    Cursor->Frames[Other] = Cursor->Frames[Index];
            }
        }
    }
    return TRUE;
}

static
BOOL
W32kSetCursorIconData(
    _In_ HCURSOR Handle,
    _In_opt_ PUNICODE_STRING Module,
    _In_opt_ PUNICODE_STRING ResName,
    _In_ PW32K_CURSOR_DESC Desc,
    _In_ UINT Dpi)
{
    W32K_CURSOR_DATA Data;
    UNICODE_STRING ModuleCopy, ResCopy;
    PWSTR Resource;
    PW32K_CURSOR Cursor;
    BOOL Result;

    /* FIXME: the data is user32's W32K_CURSOR_DESC, not the Windows tagCURSORDATA */
    if (Desc == NULL || !W32kCaptureCursorData(Desc, &Data))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!W32kCaptureName(Module, FALSE, &ModuleCopy, NULL) || !W32kCaptureName(ResName, TRUE, &ResCopy, &Resource))
    {
        if (ModuleCopy.Buffer != NULL)
            ExFreePoolWithTag(ModuleCopy.Buffer, W32K_TAG_CURSOR);
        W32kFreeCursorData(&Data);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Cursor = W32kValidateCursor(Handle);
    if (Cursor == NULL || Cursor->Header.Owner != W32kGetCurrentProcess() || Cursor->Initialized)
    {
        W32kLeaveUser();
        if (ModuleCopy.Buffer != NULL)
            ExFreePoolWithTag(ModuleCopy.Buffer, W32K_TAG_CURSOR);
        if (ResCopy.Buffer != NULL)
            ExFreePoolWithTag(ResCopy.Buffer, W32K_TAG_CURSOR);
        W32kFreeCursorData(&Data);
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    ASSERT(Cursor->Module.Buffer == NULL);
    ASSERT(Cursor->ResName == NULL);
    Cursor->Module = ModuleCopy;
    Cursor->ResName = Resource;
    Cursor->Dpi = Dpi;
    Result = W32kSetCursorData(Cursor, &Data, 0);
    if (Result && (Data.Flags & LR_SHARED))
    {
        Cursor->Shared = TRUE;
        if (Cursor->Module.Length != 0)
        {
            Cursor->Rsrc = Data.Rsrc;
            InsertHeadList(&W32kIconCache, &Cursor->CacheLink);
            Cursor->Cached = TRUE;
        }
    }
    W32kLeaveUser();
    W32kFreeCursorData(&Data);
    return Result;
}

BOOL
APIENTRY
NtUserSetCursorIconData(
    _In_ HCURSOR Handle,
    _In_opt_ PUNICODE_STRING Module,
    _In_opt_ PUNICODE_STRING ResName,
    _In_ PW32K_CURSOR_DESC Desc)
{
    return W32kSetCursorIconData(Handle, Module, ResName, Desc, 0);
}

/* FIXME: the fifth argument is taken as the DPI the images were made for until measured */
BOOL
APIENTRY
NtUserSetCursorIconDataEx(
    _In_ HCURSOR Handle,
    _In_opt_ PUNICODE_STRING Module,
    _In_opt_ PUNICODE_STRING ResName,
    _In_ PW32K_CURSOR_DESC Desc,
    _In_ UINT Dpi)
{
    return W32kSetCursorIconData(Handle, Module, ResName, Desc, Dpi);
}

/* The cursor the screen shows for a cursor: the variant linked for the DPI of the display, else the cursor itself */
PVOID
W32kCursorForDpi(
    _In_opt_ PVOID Object,
    _In_ UINT Dpi)
{
    PW32K_CURSOR Cursor = Object;
    PW32K_DPI_CURSOR Link;

    ASSERT(W32kIsUserLocked());

    if (Cursor == NULL || Cursor->Dpi == Dpi)
        return Cursor;
    for (Link = Cursor->DpiCursors; Link != NULL; Link = Link->Next)
    {
        ASSERT(Link->Cursor->DpiLinked);
        if (Link->Dpi == Dpi && !(Link->Cursor->Header.Flags & W32K_USER_OBJECT_DESTROYED))
            return Link->Cursor;
    }
    return Cursor;
}

/* user32 makes a cursor for each DPI it needs and links each one to the cursor it scales */
BOOL
APIENTRY
NtUserLinkDpiCursor(
    _In_ HCURSOR Handle,
    _In_ HCURSOR DpiHandle,
    _In_ UINT Dpi)
{
    PW32K_PROCESS Process = W32kGetCurrentProcess();
    PW32K_DPI_CURSOR Link, New;
    PW32K_CURSOR Cursor, Variant, Old = NULL;

    PAGED_CODE();

    if (Dpi == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    New = ExAllocatePoolZero(PagedPool, sizeof(*New), W32K_TAG_CURSOR);
    if (New == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Cursor = W32kValidateCursor(Handle);
    Variant = W32kValidateCursor(DpiHandle);
    /* FIXME: the last error of a refused link stands in until measured */
    if (Cursor == NULL || Variant == NULL || Cursor == Variant || Cursor->Header.Owner != Process ||
        Variant->Header.Owner != Process || !Variant->Initialized || Cursor->DpiLinked || Variant->DpiLinked ||
        Variant->DpiCursors != NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(New, W32K_TAG_CURSOR);
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    for (Link = Cursor->DpiCursors; Link != NULL; Link = Link->Next)
    {
        if (Link->Dpi == Dpi)
            break;
    }
    W32kReferenceUserObject(Variant);
    Variant->DpiLinked = TRUE;
    if (Link != NULL)
    {
        Old = Link->Cursor;
        Link->Cursor = Variant;
    }
    else
    {
        New->Dpi = Dpi;
        New->Cursor = Variant;
        New->Next = Cursor->DpiCursors;
        Cursor->DpiCursors = New;
        New = NULL;
    }
    if (Old != NULL)
    {
        ASSERT(Old != Variant);
        W32kDestroyUserObject(Old);
        W32kDereferenceUserObject(Old);
    }
    W32kRefreshScreenPointer(FALSE);
    W32kLeaveUser();
    if (New != NULL)
        ExFreePoolWithTag(New, W32K_TAG_CURSOR);
    return TRUE;
}

/* FIXME: the shape, an array of sizes and its count, stands in until measured */
BOOL
APIENTRY
NtUserGetRequiredCursorSizes(
    _Out_writes_opt_(*UserCount) PUINT UserSizes,
    _Inout_ PUINT UserCount)
{
    UINT Count = 0;
    UINT Size;

    PAGED_CODE();

    W32kEnterUserShared();
    /* TODO: the CursorBaseSize of the cursor scheme, and one size for each DPI once the displays have their own */
    Size = (UINT)W32kGetSystemMetric(SM_CXCURSOR);
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(UINT));
        Count = *UserCount;
        *UserCount = 1;
        if (UserSizes != NULL && Count >= 1)
        {
            ProbeForWrite(UserSizes, sizeof(*UserSizes), sizeof(UINT));
            UserSizes[0] = Size;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (UserSizes != NULL && Count < 1)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
W32kIsSameResource(
    _In_opt_ PCWSTR First,
    _In_opt_ PCWSTR Second)
{
    if (IS_INTRESOURCE(First) || IS_INTRESOURCE(Second))
        return First == Second;
    return _wcsicmp(First, Second) == 0;
}

/* A system image matches whatever its size */
static
BOOLEAN
W32kIsCursorOfSize(
    _In_ PW32K_CURSOR Cursor,
    _In_ const W32K_CURSOR_QUERY *Query)
{
    PW32K_CURSOR Frame;

    ASSERT(W32kIsUserLocked());

    if (Cursor->Header.Owner == NULL)
        return TRUE;
    Frame = W32kCursorFrame(Cursor, 0);
    return Frame != NULL && (Query->Width == 0 || Frame->Frame.Width == Query->Width) &&
           (Query->Height == 0 || Frame->Frame.Height == Query->Height);
}

HICON
APIENTRY
NtUserFindExistingCursorIcon(
    _In_ PUNICODE_STRING Module,
    _In_opt_ PUNICODE_STRING ResName,
    _In_opt_ PVOID Desc)
{
    W32K_CURSOR_QUERY Query;
    UNICODE_STRING Name = {0}, ResCopy = {0};
    NTSTATUS Status = STATUS_SUCCESS;
    PLIST_ENTRY Entry;
    PW32K_CURSOR Cursor;
    PWSTR Resource = NULL;
    HICON Result = NULL;

    _SEH2_TRY
    {
        ProbeForRead(Desc, sizeof(Query), sizeof(ULONG));
        Query = *(volatile W32K_CURSOR_QUERY *)Desc;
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
    if (Module == NULL || !W32kCaptureName(Module, FALSE, &Name, NULL) || Name.Buffer == NULL)
        return NULL;
    if (!W32kCaptureName(ResName, TRUE, &ResCopy, &Resource))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_CURSOR);
        return NULL;
    }

    W32kEnterUserShared();
    for (Entry = W32kIconCache.Flink; Entry != &W32kIconCache; Entry = Entry->Flink)
    {
        Cursor = CONTAINING_RECORD(Entry, W32K_CURSOR, CacheLink);
        ASSERT(Cursor->Cached);
        if (Cursor->Header.Owner != NULL && Cursor->Header.Owner != W32kGetCurrentProcess())
            continue;
        if (!Cursor->IsIcon != !Query.Icon || !W32kIsSameResource(Cursor->ResName, Resource) ||
            !RtlEqualUnicodeString(&Cursor->Module, &Name, TRUE) || !W32kIsCursorOfSize(Cursor, &Query))
        {
            continue;
        }
        Result = (HICON)Cursor->Header.Handle;
        break;
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Name.Buffer, W32K_TAG_CURSOR);
    if (ResCopy.Buffer != NULL)
        ExFreePoolWithTag(ResCopy.Buffer, W32K_TAG_CURSOR);
    if (Result == NULL)
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
    return Result;
}

BOOL
APIENTRY
NtUserDestroyCursor(
    _In_ HCURSOR Handle,
    _In_ ULONG Argument)
{
    PW32K_CURSOR Cursor;
    BOOLEAN InUse;

    UNREFERENCED_PARAMETER(Argument);
    W32kEnterUserExclusive();
    Cursor = W32kValidateCursor(Handle);
    if (Cursor == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    if (Cursor->Shared && Cursor->Header.Owner == NULL)
    {
        W32kLeaveUser();
        return TRUE;
    }
    if (Cursor->Header.Owner != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Cursor->Shared)
    {
        W32kLeaveUser();
        return TRUE;
    }
    /* a cursor a queue still holds is destroyed when the queue lets it go, and the call fails */
    InUse = Cursor->Header.References > 1;
    W32kDestroyUserObject(Cursor);
    W32kLeaveUser();
    return !InUse;
}

/* The shared images of the system have the size of the display; an unaware program is shown them at 96 DPI */
static
BOOLEAN
W32kIsCallerScaledCursor(
    _In_ PW32K_CURSOR Cursor)
{
    return Cursor->Shared && Cursor->Header.Owner == NULL && W32kCallerVirtualDpi() != 0;
}

static
VOID
W32kCallerCursorSize(
    _In_ PW32K_CURSOR Cursor,
    _Inout_ PLONG Width,
    _Inout_ PLONG Height)
{
    ULONG Dpi = W32kCallerVirtualDpi();

    ASSERT(Dpi != 0);

    if (!Cursor->IsIcon && *Width == W32kGetSystemMetric(SM_CXCURSOR) && *Height == W32kGetSystemMetric(SM_CYCURSOR))
    {
        *Width = W32kGetSystemMetricForDpi(SM_CXCURSOR, W32K_DEFAULT_DPI);
        *Height = W32kGetSystemMetricForDpi(SM_CYCURSOR, W32K_DEFAULT_DPI);
        return;
    }
    *Width = max(W32kDpiToLogical(*Width, Dpi), 1);
    *Height = max(W32kDpiToLogical(*Height, Dpi), 1);
}

BOOL
APIENTRY
NtUserGetIconSize(
    _In_ HICON Handle,
    _In_ UINT Step,
    _Out_ LONG *Width,
    _Out_ LONG *Height)
{
    PW32K_CURSOR Cursor, Frame;
    LONG FrameWidth, FrameHeight;
    BOOL Result = TRUE;

    W32kEnterUserShared();
    Cursor = W32kValidateCursor(Handle);
    Frame = Cursor != NULL ? W32kCursorFrame(Cursor, Step) : NULL;
    if (Frame == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    FrameWidth = (LONG)Frame->Frame.Width;
    FrameHeight = (LONG)Frame->Frame.Height;
    if (W32kIsCallerScaledCursor(Cursor))
        W32kCallerCursorSize(Cursor, &FrameWidth, &FrameHeight);
    FrameHeight *= 2;
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(Width, sizeof(*Width), sizeof(LONG));
        ProbeForWrite(Height, sizeof(*Height), sizeof(LONG));
        *Width = FrameWidth;
        *Height = FrameHeight;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;
    return Result;
}

HCURSOR
APIENTRY
NtUserGetCursorFrameInfo(
    _In_ HCURSOR Handle,
    _In_ DWORD Step,
    _Out_ DWORD *RateJiffies,
    _Out_ DWORD *NumSteps)
{
    PW32K_CURSOR Cursor, Frame;
    HCURSOR Result = NULL;
    DWORD Rate = 0, Steps = 0;
    ULONG IconSteps, IconFrames;

    if (RateJiffies == NULL || NumSteps == NULL)
        return NULL;
    W32kEnterUserShared();
    Cursor = W32kValidateCursor(Handle);
    if (Cursor != NULL)
    {
        IconSteps = Cursor->IsAni ? Cursor->NumSteps : 1;
        if (Step < IconSteps || !Cursor->IsAni)
        {
            IconFrames = Cursor->IsAni ? Cursor->NumFrames : 1;
            Result = Cursor->IsAni && IconFrames > 1 ? Cursor->Frames[Step] : Handle;
            if (IconFrames == 1)
            {
                Rate = 0;
                Steps = 1;
            }
            else if (IconSteps == 1)
            {
                Steps = ~0UL;
                Rate = Cursor->Delay;
            }
            else
            {
                Frame = W32kValidateCursor(Cursor->Frames[Step]);
                Steps = Cursor->NumSteps == 1 ? ~0UL : Cursor->NumSteps;
                Rate = Frame != NULL ? Frame->Delay : 0;
            }
        }
    }
    W32kLeaveUser();
    if (Result == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForWrite(RateJiffies, sizeof(*RateJiffies), sizeof(DWORD));
        ProbeForWrite(NumSteps, sizeof(*NumSteps), sizeof(DWORD));
        *RateJiffies = Rate;
        *NumSteps = Steps;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = NULL;
    }
    _SEH2_END;
    return Result;
}

/* Nearest pixels, in the format of the bitmap */
static
VOID
W32kShrinkBitmapRow(
    _Out_ PUCHAR Target,
    _In_ const UCHAR *Source,
    _In_ LONG TargetWidth,
    _In_ LONG SourceWidth,
    _In_ ULONG BitsPerPixel)
{
    ULONG Bytes = BitsPerPixel / 8;
    ULONG Mask = (1UL << (BitsPerPixel & 7)) - 1;
    ULONG Shift;
    ULONG Value;
    ULONG Bit;
    LONG From;
    LONG X;

    for (X = 0; X < TargetWidth; X++)
    {
        From = (LONG)((LONGLONG)X * SourceWidth / TargetWidth);
        ASSERT(From >= 0 && From < SourceWidth);
        if (Bytes != 0)
        {
            RtlCopyMemory(Target + (SIZE_T)X * Bytes, Source + (SIZE_T)From * Bytes, Bytes);
            continue;
        }
        Bit = (ULONG)From * BitsPerPixel;
        Shift = 8 - BitsPerPixel - (Bit & 7);
        Value = ((ULONG)Source[Bit / 8] >> Shift) & Mask;
        Bit = (ULONG)X * BitsPerPixel;
        Shift = 8 - BitsPerPixel - (Bit & 7);
        Target[Bit / 8] = (UCHAR)((Target[Bit / 8] & ~(Mask << Shift)) | (Value << Shift));
    }
}

static
HBITMAP
W32kCopyBitmapForCaller(
    _In_opt_ HBITMAP Handle,
    _In_ const SIZE *Original,
    _In_ const SIZE *Scaled)
{
    PW32K_BITMAP Bitmap, Copy;
    HBITMAP CopyHandle;
    SURFOBJ *Source, *Target;
    LONG Width, Height, Row, From;

    if (Handle == NULL)
        return NULL;
    Bitmap = W32kReferenceBitmap(Handle);
    if (Bitmap == NULL)
        return NULL;
    if (Bitmap->Surface.SurfObj.pvScan0 == NULL)
    {
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    Width = Bitmap->Info.bmWidth;
    Height = Bitmap->Info.bmHeight;
    /* The mask of an image without colors is twice as high */
    if (Scaled->cx != Original->cx || Scaled->cy != Original->cy)
    {
        Width = max(W32kDpiMulDiv(Width, Scaled->cx, Original->cx), 1);
        Height = max(W32kDpiMulDiv(Height, Scaled->cy, Original->cy), 1);
    }
    Copy = W32kCreateBitmapObject(Width, Height, Bitmap->Info.bmBitsPixel, 0, &CopyHandle);
    if (Copy != NULL)
    {
        Source = &Bitmap->Surface.SurfObj;
        Target = &Copy->Surface.SurfObj;
        for (Row = 0; Row < Height; Row++)
        {
            From = (LONG)((LONGLONG)Row * Bitmap->Info.bmHeight / Height);
            ASSERT(From >= 0 && From < Bitmap->Info.bmHeight);
            W32kShrinkBitmapRow((PUCHAR)Target->pvScan0 + (LONG_PTR)Row * Target->lDelta,
                                (const UCHAR *)Source->pvScan0 + (LONG_PTR)From * Source->lDelta, Width,
                                Bitmap->Info.bmWidth, Bitmap->Info.bmBitsPixel);
        }
        W32kDereferenceGdiObject(Copy);
    }
    W32kDereferenceGdiObject(Bitmap);
    return Copy != NULL ? CopyHandle : NULL;
}

BOOL
APIENTRY
NtUserGetIconInfo(
    _In_ HICON Handle,
    _Out_ PICONINFO Info,
    _Inout_opt_ PUNICODE_STRING Module,
    _Inout_opt_ PUNICODE_STRING ResName,
    _Out_opt_ LPDWORD Bpp,
    _In_ BOOL Unknown)
{
    PW32K_CURSOR Cursor, Frame;
    ICONINFO Local;
    SIZE Original;
    SIZE Scaled;
    UNICODE_STRING UserName;
    PWSTR Resource = NULL;
    UNICODE_STRING ModuleCopy = {0};
    SIZE_T Size;
    BOOLEAN HasColor;
    BOOL Result = TRUE;

    /* TODO: the color depth through Bpp */
    UNREFERENCED_PARAMETER(Bpp);
    UNREFERENCED_PARAMETER(Unknown);
    RtlZeroMemory(&Local, sizeof(Local));
    W32kEnterUserShared();
    Cursor = W32kValidateCursor(Handle);
    Frame = Cursor != NULL ? W32kCursorFrame(Cursor, 0) : NULL;
    if (Frame == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    Local.fIcon = Cursor->IsIcon;
    Local.xHotspot = (DWORD)Frame->Frame.Hotspot.x;
    Local.yHotspot = (DWORD)Frame->Frame.Hotspot.y;
    HasColor = Frame->Frame.Color != NULL;
    Original.cx = Scaled.cx = (LONG)Frame->Frame.Width;
    Original.cy = Scaled.cy = (LONG)Frame->Frame.Height;
    if (W32kIsCallerScaledCursor(Cursor))
    {
        W32kCallerCursorSize(Cursor, &Scaled.cx, &Scaled.cy);
        Local.xHotspot = (DWORD)W32kDpiMulDiv(Frame->Frame.Hotspot.x, Scaled.cx, Original.cx);
        Local.yHotspot = (DWORD)W32kDpiMulDiv(Frame->Frame.Hotspot.y, Scaled.cy, Original.cy);
    }
    Local.hbmColor = W32kCopyBitmapForCaller(Frame->Frame.Color, &Original, &Scaled);
    Local.hbmMask = W32kCopyBitmapForCaller(Frame->Frame.Mask, &Original, &Scaled);
    if (Cursor->Module.Length != 0)
    {
        ModuleCopy.Buffer = ExAllocatePoolWithTag(PagedPool, Cursor->Module.Length, W32K_TAG_CURSOR);
        if (ModuleCopy.Buffer != NULL)
        {
            RtlCopyMemory(ModuleCopy.Buffer, Cursor->Module.Buffer, Cursor->Module.Length);
            ModuleCopy.Length = Cursor->Module.Length;
        }
        Resource = Cursor->ResName;
        if (!IS_INTRESOURCE(Resource))
        {
            Size = wcslen(Resource) * sizeof(WCHAR);
            Resource = ExAllocatePoolWithTag(PagedPool, Size + sizeof(WCHAR), W32K_TAG_CURSOR);
            if (Resource != NULL)
                RtlCopyMemory(Resource, Cursor->ResName, Size + sizeof(WCHAR));
        }
    }
    W32kLeaveUser();

    if (Local.hbmMask == NULL || (Local.hbmColor == NULL && HasColor))
        Result = FALSE;
    _SEH2_TRY
    {
        if (Result)
        {
            ProbeForWrite(Info, sizeof(*Info), sizeof(ULONG_PTR));
            *Info = Local;
        }
        if (Result && Module != NULL)
        {
            ProbeForWrite(Module, sizeof(*Module), sizeof(ULONG_PTR));
            UserName = *Module;
            Size = min(UserName.MaximumLength, ModuleCopy.Length);
            if (Size != 0)
            {
                ProbeForWrite(UserName.Buffer, Size, sizeof(WCHAR));
                RtlCopyMemory(UserName.Buffer, ModuleCopy.Buffer, Size);
            }
            Module->Length = (USHORT)(Size / sizeof(WCHAR));
        }
        if (Result && ResName != NULL)
        {
            ProbeForWrite(ResName, sizeof(*ResName), sizeof(ULONG_PTR));
            UserName = *ResName;
            if (Resource == NULL || IS_INTRESOURCE(Resource))
            {
                ResName->Buffer = Resource;
                ResName->Length = 0;
            }
            else
            {
                Size = min(UserName.MaximumLength, wcslen(Resource) * sizeof(WCHAR));
                if (Size != 0)
                {
                    ProbeForWrite(UserName.Buffer, Size, sizeof(WCHAR));
                    RtlCopyMemory(UserName.Buffer, Resource, Size);
                }
                ResName->Length = (USHORT)(Size / sizeof(WCHAR));
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;

    if (!Result)
    {
        if (Local.hbmMask != NULL)
            W32kDeleteGdiHandle(Local.hbmMask, W32kGdiTypeBitmap);
        if (Local.hbmColor != NULL)
            W32kDeleteGdiHandle(Local.hbmColor, W32kGdiTypeBitmap);
    }
    if (ModuleCopy.Buffer != NULL)
        ExFreePoolWithTag(ModuleCopy.Buffer, W32K_TAG_CURSOR);
    if (Resource != NULL && !IS_INTRESOURCE(Resource))
        ExFreePoolWithTag(Resource, W32K_TAG_CURSOR);
    return Result;
}

static
VOID
W32kReleaseIconFrame(
    _Inout_ PW32K_ICON_FRAME Frame)
{
    if (Frame->Mask != NULL)
        W32kDereferenceGdiObject(Frame->Mask);
    if (Frame->Color != NULL)
        W32kDereferenceGdiObject(Frame->Color);
    if (Frame->Alpha != NULL)
        W32kDereferenceGdiObject(Frame->Alpha);
    RtlZeroMemory(Frame, sizeof(*Frame));
}

BOOL
W32kDrawIcon(
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ HICON Handle,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Step,
    _In_opt_ HBRUSH Brush,
    _In_ UINT Flags)
{
    W32K_ICON_FRAME Frame;
    PW32K_CURSOR Cursor, Current;
    PW32K_GDI_BRUSH BrushObject = NULL;
    BOOL Result;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(&Frame, sizeof(Frame));
    Cursor = W32kValidateCursor(Handle);
    Current = Cursor != NULL ? W32kCursorFrame(Cursor, Step) : NULL;
    if (Current == NULL || Current->Frame.Width == 0 || Current->Frame.Width > MAXLONG ||
        Current->Frame.Height == 0 || Current->Frame.Height > MAXLONG)
    {
        return FALSE;
    }
    Frame.Width = (LONG)Current->Frame.Width;
    Frame.Height = (LONG)Current->Frame.Height;
    Frame.Mask = W32kReferenceBitmap(Current->Frame.Mask);
    Frame.Color = W32kReferenceBitmap(Current->Frame.Color);
    Frame.Alpha = W32kReferenceBitmap(Current->Frame.Alpha);
    if (Frame.Mask == NULL)
    {
        W32kReleaseIconFrame(&Frame);
        return FALSE;
    }

    if (Width == 0)
        Width = (Flags & DI_DEFAULTSIZE) ? W32kGetSystemMetric(SM_CXICON) : Frame.Width;
    if (Height == 0)
        Height = (Flags & DI_DEFAULTSIZE) ? W32kGetSystemMetric(SM_CYICON) : Frame.Height;
    if (Brush != NULL)
        BrushObject = W32kReferenceBrush(Brush);
    Result = W32kDrawIconFrame(Dc, X, Y, Width, Height, &Frame, BrushObject, Flags);
    if (BrushObject != NULL)
        W32kDereferenceGdiObject(BrushObject);
    W32kReleaseIconFrame(&Frame);
    return Result;
}

BOOL
APIENTRY
NtUserDrawIconEx(
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ HICON Handle,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Step,
    _In_opt_ HBRUSH Brush,
    _In_ UINT Flags,
    _In_ ULONG_PTR Argument10,
    _In_ ULONG_PTR Argument11)
{
    PW32K_CURSOR Cursor;
    PW32K_CURSOR Frame;
    SIZE Size;
    BOOL Result;

    /* FIXME: the tenth and eleventh arguments are not measured and are ignored */
    UNREFERENCED_PARAMETER(Argument10);
    UNREFERENCED_PARAMETER(Argument11);
    W32kMergeFramesUnder(Dc, NULL);
    W32kEnterUserShared();
    /* The default size is the one the program sees */
    Cursor = (Width == 0 || Height == 0) && W32kCallerVirtualDpi() != 0 ? W32kValidateCursor(Handle) : NULL;
    if (Cursor != NULL && (Flags & DI_DEFAULTSIZE))
    {
        Width = Width != 0 ? Width : W32kGetSystemMetricForDpi(SM_CXICON, W32K_DEFAULT_DPI);
        Height = Height != 0 ? Height : W32kGetSystemMetricForDpi(SM_CYICON, W32K_DEFAULT_DPI);
    }
    else if (Cursor != NULL && W32kIsCallerScaledCursor(Cursor) && (Frame = W32kCursorFrame(Cursor, Step)) != NULL)
    {
        Size.cx = (LONG)Frame->Frame.Width;
        Size.cy = (LONG)Frame->Frame.Height;
        W32kCallerCursorSize(Cursor, &Size.cx, &Size.cy);
        Width = Width != 0 ? Width : Size.cx;
        Height = Height != 0 ? Height : Size.cy;
    }
    Result = W32kDrawIcon(Dc, X, Y, Handle, Width, Height, Step, Brush, Flags);
    W32kLeaveUser();
    return Result;
}
