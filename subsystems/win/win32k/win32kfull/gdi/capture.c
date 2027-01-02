/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Escapes to the display driver and the source of a blit that reads protected windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"
#include "../composep.h"

#define W32K_ESCAPE_FAILED (-1)

INT
W32kCallDriverEscape(
    _In_ PW32K_PDEV Pdev,
    _In_opt_ PEPROCESS Compositor,
    _In_ ULONG Escape,
    _In_ ULONG InputSize,
    _In_reads_bytes_opt_(InputSize) PVOID Input,
    _In_ ULONG OutputSize,
    _Out_writes_bytes_opt_(OutputSize) PVOID Output)
{
    PFN_DrvEscape DrvEscape;
    INT Result = 0;

    PAGED_CODE();

    W32kAcquireDynamicModeChangeLockShared();
    EngAcquireSemaphore(Pdev->Lock);
    DrvEscape = (PFN_DrvEscape)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEscape);
    /* The end of the compositor drops its copy under this lock: a copy it sent before must not come after that */
    if (DrvEscape != NULL && Pdev->PrimarySurface != NULL &&
        (Compositor == NULL || ReadPointerAcquire((PVOID volatile *)&W32kComposeState()->Compositor) == Compositor))
        Result = (INT)DrvEscape(&Pdev->PrimarySurface->SurfObj, Escape, InputSize, Input, OutputSize, Output);
    EngReleaseSemaphore(Pdev->Lock);
    W32kReleaseDynamicModeChangeLockShared();
    return Result;
}

static
BOOLEAN
W32kIsEscapeAllowed(
    _In_ INT Escape)
{
    BOOLEAN Allowed;

    if (Escape == CDD_ESCAPE_SUPPRESS_CURSOR || Escape == CDD_ESCAPE_PRESENT_SOURCE || Escape == DWM_ESCAPE_PRESENT_BITMAP)
        return FALSE;
    if (Escape != DWM_ESCAPE_MIRROR_FRAME)
        return TRUE;
    W32kEnterUserShared();
    Allowed = W32kIsCompositorCaller();
    W32kLeaveUser();
    return Allowed;
}

INT
W32kDisplayEscape(
    _In_opt_ HDC Handle,
    _In_ INT Escape,
    _In_ INT InputSize,
    _In_reads_bytes_opt_(InputSize) const char *Input,
    _In_ INT OutputSize,
    _Out_writes_bytes_opt_(OutputSize) char *Output)
{
    PVOID SafeInput = NULL;
    PVOID SafeOutput = NULL;
    PW32K_PDEV Pdev;
    PW32K_DC Dc;
    INT Result = W32K_ESCAPE_FAILED;

    PAGED_CODE();

    if (!W32kIsEscapeAllowed(Escape))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    if (InputSize < 0 || OutputSize < 0 || (Input == NULL && InputSize != 0))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return W32K_ESCAPE_FAILED;
    }
    if (Handle != NULL)
    {
        Dc = W32kLockDc(Handle);
        if (Dc == NULL)
            return W32K_ESCAPE_FAILED;
        Pdev = Dc->Pdev;
        if (Pdev != NULL)
            W32kReferencePdev(Pdev);
        W32kUnlockDc(Dc);
    }
    else
    {
        Pdev = W32kReferenceDisplayPdev(NULL, NULL);
    }
    if (Pdev == NULL)
        return 0;

    if (InputSize != 0)
    {
        SafeInput = ExAllocatePool2(POOL_FLAG_PAGED, (ULONG)InputSize, W32K_TAG_GDIFULL);
        if (SafeInput == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto Exit;
        }
    }
    if (OutputSize != 0 && Output != NULL)
    {
        SafeOutput = ExAllocatePool2(POOL_FLAG_PAGED, (ULONG)OutputSize, W32K_TAG_GDIFULL);
        if (SafeOutput == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto Exit;
        }
    }
    _SEH2_TRY
    {
        if (SafeInput != NULL)
        {
            ProbeForRead(Input, InputSize, 1);
            RtlCopyMemory(SafeInput, Input, InputSize);
        }
        if (SafeOutput != NULL)
            ProbeForWrite(Output, OutputSize, 1);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(goto Exit);
    }
    _SEH2_END;

    Result = W32kCallDriverEscape(Pdev, Escape == DWM_ESCAPE_MIRROR_FRAME ? PsGetCurrentProcess() : NULL, (ULONG)Escape, (ULONG)InputSize, SafeInput,
                                  SafeOutput != NULL ? (ULONG)OutputSize : 0, SafeOutput);
    if (Escape == DWM_ESCAPE_MIRROR_FRAME && Result > 0)
    {
        ASSERT(SafeInput != NULL);
        ASSERT((ULONG)InputSize >= sizeof(DWM_MIRROR_FRAME));
        W32kScreenCopyStored(((const DWM_MIRROR_FRAME *)SafeInput)->ReadRequest,
                             ((const DWM_MIRROR_FRAME *)SafeInput)->CaptureStamp);
    }
    if (SafeOutput != NULL)
    {
        _SEH2_TRY
        {
            RtlCopyMemory(Output, SafeOutput, OutputSize);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastError(ERROR_NOACCESS);
            Result = W32K_ESCAPE_FAILED;
        }
        _SEH2_END;
    }

Exit:
    if (SafeOutput != NULL)
        ExFreePoolWithTag(SafeOutput, W32K_TAG_GDIFULL);
    if (SafeInput != NULL)
        ExFreePoolWithTag(SafeInput, W32K_TAG_GDIFULL);
    W32kDereferencePdev(Pdev);
    return Result;
}

/* The display driver answers screen reads from the desktop again, not from the copy it holds */
VOID
W32kDropScreenCopy(VOID)
{
    PW32K_PDEV Pdev = W32kGetPrimaryPdev();
    DWM_MIRROR_FRAME None;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&None, sizeof(None));
    if (Pdev != NULL)
        (VOID)W32kCallDriverEscape(Pdev, NULL, DWM_ESCAPE_MIRROR_FRAME, sizeof(None), &None, 0, NULL);
}

static
BOOLEAN
W32kClipToSurface(
    _In_ const RECT *Rect,
    _In_ const RECTL *Whole,
    _Out_ PRECTL Part)
{
    Part->left = max(Rect->left, Whole->left);
    Part->top = max(Rect->top, Whole->top);
    Part->right = min(Rect->right, Whole->right);
    Part->bottom = min(Rect->bottom, Whole->bottom);
    return Part->left < Part->right && Part->top < Part->bottom;
}

VOID
W32kBeginCapture(
    _Out_ PW32K_CAPTURE Capture,
    _In_opt_ HDC Source)
{
    RtlZeroMemory(Capture, sizeof(*Capture));
    W32kRgnInitialize(&Capture->Covered);
    (VOID)W32kPrepareScreenRead(Source, &Capture->Hidden);
}

/* Reads a window DC as it is on screen: with the frame the compositor draws and the frames that GDI can read. Pixel, in
 * logical coordinates, tells that the caller needs that one alone */
VOID
W32kBeginWindowCapture(
    _Out_ PW32K_CAPTURE Capture,
    _In_ HDC Source,
    _In_opt_ const POINT *Pixel)
{
    POINT Device;

    RtlZeroMemory(Capture, sizeof(*Capture));
    W32kRgnInitialize(&Capture->Covered);
    if (!W32kPrepareScreenRead(Source, &Capture->Hidden))
        return;
    if (Pixel != NULL)
    {
        Device = *Pixel;
        if (!W32kDcPointToSurface(Source, &Device))
            return;
    }
    W32kReadWindowPicture(Source, Pixel != NULL ? &Device : NULL, Capture);
}

/* Reads the source from a copy with the picture of the window in it and the protected windows blacked out, so no blit
 * ever holds their pixels */
static
BOOLEAN
W32kReplaceSource(
    _Inout_ PW32K_CAPTURE Capture,
    _Inout_ PW32K_DRAW Source)
{
    BOOLEAN HasPicture = W32kIsPictureOf(Capture, Source->Surface);
    RECTL Whole, Part;
    POINTL Origin = { 0, 0 };
    const RECT *Rects;
    ULONG Index;

    ASSERT(Source->Active);
    ASSERT(Capture->Surface == NULL);

    if (Capture->Hidden.Count == 0 && !HasPicture)
        return TRUE;
    Whole.left = 0;
    Whole.top = 0;
    Whole.right = Source->Surface->sizlBitmap.cx;
    Whole.bottom = Source->Surface->sizlBitmap.cy;
    Capture->Handle = (HSURF)EngCreateBitmap(Source->Surface->sizlBitmap,
                                             (LONG)W32kEngStride(Source->Surface->iBitmapFormat, Whole.right),
                                             Source->Surface->iBitmapFormat, BMF_TOPDOWN, NULL);
    Capture->Surface = Capture->Handle != NULL ? EngLockSurface(Capture->Handle) : NULL;
    if (Capture->Surface == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!W32kEngSurfaceBitBlt(Capture->Surface, Source->Surface, NULL, NULL, NULL, &Whole, &Origin, NULL, NULL, NULL,
                              0xCCCC))
    {
        return FALSE;
    }
    if (HasPicture)
    {
        W32kDrawCapturedPicture(Capture, Capture->Surface);
        Rects = W32kRgnRects(&Capture->Covered);
        for (Index = 0; Index < Capture->Covered.Count; Index++)
        {
            if (!W32kClipToSurface(&Rects[Index], &Whole, &Part))
                continue;
            Origin.x = Part.left;
            Origin.y = Part.top;
            if (!W32kEngSurfaceBitBlt(Capture->Surface, Source->Surface, NULL, NULL, NULL, &Part, &Origin, NULL, NULL,
                                      NULL, 0xCCCC))
            {
                return FALSE;
            }
        }
    }
    Rects = W32kRgnRects(&Capture->Hidden);
    for (Index = 0; Index < Capture->Hidden.Count; Index++)
    {
        if (W32kClipToSurface(&Rects[Index], &Whole, &Part) &&
            !W32kEngSurfaceBitBlt(Capture->Surface, NULL, NULL, NULL, NULL, &Part, NULL, NULL, NULL, NULL, 0x0000))
        {
            return FALSE;
        }
    }
    Source->Surface = Capture->Surface;
    return TRUE;
}

BOOLEAN
W32kDrawBeginCapture(
    _Inout_ PW32K_CAPTURE Capture,
    _In_ PW32K_DC Dc,
    _Out_ PW32K_DRAW Source)
{
    if (!W32kDrawBeginSource(Dc, Source))
        return FALSE;
    if (W32kReplaceSource(Capture, Source))
        return TRUE;
    W32kDrawEnd(Source);
    return FALSE;
}

BITMAP *
W32kCopyScreenPicture(
    _In_ const RECT *Area,
    _Out_ PSIZE_T Size)
{
    SIZE_T Width = (SIZE_T)max(0, (LONGLONG)Area->right - Area->left);
    SIZE_T Height = (SIZE_T)max(0, (LONGLONG)Area->bottom - Area->top);
    PW32K_BITMAP Bitmap = NULL;
    BITMAP *Picture = NULL;
    W32K_CAPTURE Capture;
    W32K_DRAW Source, Target;
    W32K_XLATE Xlate;
    HBITMAP Copy = NULL;
    HDC Handle = NULL;
    PW32K_DC Dc;
    RECTL Rect;
    POINTL Origin;
    BOOLEAN Copied = FALSE;
    SIZE_T Row;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    *Size = 0;
    if (Width == 0 || Height == 0 || Width > MAXSHORT || Height > MAXSHORT)
        return NULL;
    RtlZeroMemory(&Capture, sizeof(Capture));
    W32kRgnInitialize(&Capture.Covered);
    W32kPrepareScreenPicture(&Capture.Hidden);

    Dc = W32kCreatePrimaryDc(W32kDcDisplay, FALSE, &Handle);
    if (Dc != NULL)
        W32kDereferenceGdiObject(Dc);
    Copy = Dc != NULL ? NtGdiCreateBitmap((INT)Width, (INT)Height, 1, 32, NULL) : NULL;
    Bitmap = Copy != NULL ? W32kReferenceBitmap(Copy) : NULL;
    Dc = Bitmap != NULL ? W32kLockDc(Handle) : NULL;
    if (Dc != NULL)
    {
        if (W32kDrawBeginCapture(&Capture, Dc, &Source))
        {
            W32kDrawBeginBitmap(Bitmap, &Target);
            W32kDrawInitXlate(&Target, &Source, &Xlate);
            Origin.x = max(Area->left, 0);
            Origin.y = max(Area->top, 0);
            Rect.left = Origin.x - Area->left;
            Rect.top = Origin.y - Area->top;
            Rect.right = min(Area->right, Source.Surface->sizlBitmap.cx) - Area->left;
            Rect.bottom = min(Area->bottom, Source.Surface->sizlBitmap.cy) - Area->top;
            Copied = Rect.left < Rect.right && Rect.top < Rect.bottom &&
                     W32kEngSurfaceBitBlt(Target.Surface, Source.Surface, NULL, NULL, &Xlate.XlateObj, &Rect, &Origin,
                                          NULL, NULL, NULL, 0xCCCC);
            W32kDrawEnd(&Target);
            W32kDrawEnd(&Source);
        }
        W32kUnlockDc(Dc);
    }

    if (Copied)
        Picture = ExAllocatePoolZero(PagedPool, sizeof(*Picture) + Width * Height * sizeof(ULONG), W32K_TAG_CLIPBOARD);
    if (Picture != NULL)
    {
        Picture->bmWidth = (LONG)Width;
        Picture->bmHeight = (LONG)Height;
        Picture->bmWidthBytes = (LONG)(Width * sizeof(ULONG));
        Picture->bmPlanes = 1;
        Picture->bmBitsPixel = 32;
        for (Row = 0; Row < Height; Row++)
        {
            RtlCopyMemory((PULONG)(Picture + 1) + Row * Width,
                          (PUCHAR)Bitmap->Surface.SurfObj.pvScan0 + (LONG_PTR)Row * Bitmap->Surface.SurfObj.lDelta,
                          Width * sizeof(ULONG));
        }
        *Size = sizeof(*Picture) + Width * Height * sizeof(ULONG);
    }
    if (Bitmap != NULL)
        W32kDereferenceGdiObject(Bitmap);
    if (Copy != NULL)
        NtGdiDeleteObjectApp(Copy);
    if (Handle != NULL)
        NtGdiDeleteObjectApp(Handle);
    W32kEndCapture(&Capture);
    return Picture;
}

VOID
W32kEndCapture(
    _Inout_ PW32K_CAPTURE Capture)
{
    if (Capture->Surface != NULL)
        EngUnlockSurface(Capture->Surface);
    if (Capture->Handle != NULL)
        EngDeleteSurface(Capture->Handle);
    Capture->Surface = NULL;
    Capture->Handle = NULL;
    W32kEndPictureRead(Capture);
    W32kRgnFree(&Capture->Hidden);
}
