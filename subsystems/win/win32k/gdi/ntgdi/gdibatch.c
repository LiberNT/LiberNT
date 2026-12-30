
#include <win32k.h>

#define NDEBUG
#include <debug.h>

BOOL FASTCALL IntPatBlt( PDC,INT,INT,INT,INT,DWORD,PEBRUSHOBJ);
BOOL APIENTRY IntExtTextOutW(IN PDC,IN INT,IN INT,IN UINT,IN OPTIONAL PRECTL,IN LPCWSTR,IN INT,IN OPTIONAL const INT *,IN DWORD);


//
// Gdi Batch Flush support functions.
//

//
// DoDeviceSync
//
// based on IntEngEnter from eng/engmisc.c
//
VOID
FASTCALL
DoDeviceSync(
    _Inout_ SURFOBJ *Surface,
    _In_opt_ PRECTL Rect,
    _In_ FLONG Flags)
{
    PPDEVOBJ Device = (PDEVOBJ*)Surface->hdev;
    PSURFACE SurfaceObject = CONTAINING_RECORD(Surface, SURFACE, SurfObj);

    if (Device == NULL || (Device->flFlags & PDEV_DRIVER_PUNTED_CALL) || !(SurfaceObject->flags & HOOK_SYNCHRONIZE))
        return;

    if (Device->DriverFunctions.SynchronizeSurface)
        Device->DriverFunctions.SynchronizeSurface(Surface, Rect, Flags);
    else if (Device->DriverFunctions.Synchronize)
        Device->DriverFunctions.Synchronize(Surface->dhpdev, Rect);
}

static
VOID
SynchronizeDevice(
    _In_ PPDEVOBJ Device,
    _In_ FLONG Flags,
    _In_ FLONG Event)
{
    if (!(Device->devinfo.flGraphicsCaps2 & Flags))
        return;

    /* The periodic callback runs on the raw input thread. It must not wait
     * behind a present while mouse/button packets are waiting to be read.
     * Dirty pixels remain pending for the next tick or explicit GdiFlush. */
    if (Event == DSS_TIMER_EVENT)
    {
        if (!EngAcquireSemaphoreNoWait(Device->hsemDevLock))
            return;
    }
    else
    {
        EngAcquireSemaphore(Device->hsemDevLock);
    }
    if (!(Device->flFlags & PDEV_DISABLED) && Device->pSurface != NULL)
        DoDeviceSync(&Device->pSurface->SurfObj, NULL, Event);
    EngReleaseSemaphore(Device->hsemDevLock);
}

VOID
FASTCALL
SynchronizeDriver(FLONG Flags)
{
    PPDEVOBJ Device;
    FLONG Event;

    if (Flags & GCAPS2_SYNCFLUSH)
        Event = DSS_FLUSH_EVENT;
    else if (Flags & GCAPS2_SYNCTIMER)
        Event = DSS_TIMER_EVENT;
    else
        return;

    /* Native GDI gives one device the periodic callback. The global PDEV is
     * the primary device and EngpGetPDEV keeps it alive across the call. */
    Device = EngpGetPDEV(NULL);
    if (Device != NULL)
    {
        SynchronizeDevice(Device, Flags, Event);
        PDEVOBJ_vRelease(Device);
    }

    if (Event == DSS_FLUSH_EVENT && (Device = EngpGetDetachedPDEV()) != NULL)
    {
        SynchronizeDevice(Device, Flags, Event);
        PDEVOBJ_vRelease(Device);
    }
}

static BOOL
FASTCALL
GreGetDisplayAreaRect(
    _In_ PPDEVOBJ ppdev,
    _In_opt_ PRECTL prcl,
    _Out_ PRECTL prclDevice)
{
    RECTL DeviceRect;
    SIZEL DeviceSize;

    PDEVOBJ_sizl(ppdev, &DeviceSize);
    RECTL_vSetRect(&DeviceRect,
                   ppdev->ptlOrigion.x,
                   ppdev->ptlOrigion.y,
                   ppdev->ptlOrigion.x + DeviceSize.cx,
                   ppdev->ptlOrigion.y + DeviceSize.cy);

    if (prcl != NULL)
    {
        if (!RECTL_bIntersectRect(prclDevice, prcl, &DeviceRect))
            return FALSE;
    }
    else
    {
        *prclDevice = DeviceRect;
    }

    RECTL_vOffsetRect(prclDevice,
                      -ppdev->ptlOrigion.x,
                      -ppdev->ptlOrigion.y);
    return TRUE;
}

/* Windows 7 routes display-area serialization through the MDEV and invokes
 * the canonical display driver's per-PDEV entry point with device-relative
 * coordinates. This lock is intentionally distinct from hsemDevLock: the
 * driver owns the presentation transaction and GDI drawing remains free to
 * make progress inside it. */
VOID
FASTCALL
GreLockDisplayArea(
    _In_ PMDEVOBJ pmdev,
    _In_opt_ PRECTL prcl)
{
    RECTL DeviceRect;
    PPDEVOBJ ppdev;
    ULONG Index;

    if (pmdev == NULL)
        return;

    for (Index = 0; Index < pmdev->cDev; ++Index)
    {
        ppdev = pmdev->dev[Index].ppdev;
        if (ppdev == NULL ||
            (ppdev->flFlags & PDEV_DISABLED) ||
            ppdev->DriverFunctions.LockDisplayArea == NULL ||
            !GreGetDisplayAreaRect(ppdev, prcl, &DeviceRect))
        {
            continue;
        }

        ppdev->DriverFunctions.LockDisplayArea(ppdev->dhpdev, &DeviceRect);
    }
}

VOID
FASTCALL
GreUnlockDisplayArea(
    _In_ PMDEVOBJ pmdev,
    _In_opt_ PRECTL prcl)
{
    RECTL DeviceRect;
    PPDEVOBJ ppdev;
    ULONG Index;

    if (pmdev == NULL)
        return;

    for (Index = 0; Index < pmdev->cDev; ++Index)
    {
        ppdev = pmdev->dev[Index].ppdev;
        if (ppdev == NULL ||
            (ppdev->flFlags & PDEV_DISABLED) ||
            ppdev->DriverFunctions.UnlockDisplayArea == NULL ||
            !GreGetDisplayAreaRect(ppdev, prcl, &DeviceRect))
        {
            continue;
        }

        ppdev->DriverFunctions.UnlockDisplayArea(ppdev->dhpdev, &DeviceRect);
    }
}

LONG
FASTCALL
GreSynchronizeRedirectionBitmaps(
    _In_ PMDEVOBJ pmdev,
    _Out_ UINT64 *puiFenceId)
{
    UINT64 DeviceFence;
    LONG Result = 0;
    LONG DeviceResult;
    PPDEVOBJ ppdev;
    ULONG Index;

    if (pmdev == NULL || puiFenceId == NULL)
        return -1;

    *puiFenceId = 0;
    for (Index = 0; Index < pmdev->cDev; ++Index)
    {
        ppdev = pmdev->dev[Index].ppdev;
        if (ppdev == NULL ||
            (ppdev->flFlags & PDEV_DISABLED) ||
            ppdev->DriverFunctions.SynchronizeRedirectionBitmaps == NULL)
        {
            continue;
        }

        DeviceFence = 0;
        DeviceResult = ppdev->DriverFunctions.SynchronizeRedirectionBitmaps(
            ppdev->dhpdev, &DeviceFence);
        if (DeviceResult != 0 && Result == 0)
            Result = DeviceResult;
        if (DeviceFence > *puiFenceId)
            *puiFenceId = DeviceFence;
    }

    return Result;
}

BOOLEAN
NTAPI
DxgkEngAddRedirBitmapD3DDirtyRgn(
    _In_ ULONG_PTR SurfaceHandle,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount)
{
    CDDDXGK_REDIRBITMAPPRESENTINFO DirtyInfo;
    PFN_DrvAccumulateD3DDirtyRect pfnAccumulate;
    PSURFACE psurf;
    BOOLEAN Result = FALSE;

    if (SurfaceHandle == 0 ||
        (DirtyRectCount != 0 && DirtyRects == NULL) ||
        (ContextCount != 0 && Contexts == NULL) ||
        ContextCount > WINDDI_MAX_BROADCAST_CONTEXT + 1)
    {
        return FALSE;
    }

    psurf = SURFACE_ShareLockSurface((HBITMAP)SurfaceHandle);
    if (psurf == NULL)
        return FALSE;

    pfnAccumulate = SURFACE_pfnAccumulateDirtyRect(psurf);
    if (pfnAccumulate != NULL)
    {
        RtlZeroMemory(&DirtyInfo, sizeof(DirtyInfo));
        DirtyInfo.NumDirtyRects = DirtyRectCount;
        DirtyInfo.DirtyRect = (PRECT)DirtyRects;
        DirtyInfo.NumContexts = ContextCount;
        if (ContextCount != 0)
        {
            RtlCopyMemory(DirtyInfo.hContext,
                          Contexts,
                          ContextCount * sizeof(Contexts[0]));
        }
        Result = pfnAccumulate(&psurf->SurfObj, &DirtyInfo);
    }

    SURFACE_ShareUnlockSurface(psurf);
    return Result;
}

NTSTATUS
NTAPI
DxgkEngQueryWindowPresentState(_In_ ULONG_PTR WindowHandle)
{
    PWND Window;
    BOOL Entered;
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    Entered = UserIsEntered();
    if (!Entered)
        UserEnterShared();
    Window = ValidateHwndNoErr((HWND)WindowHandle);
    if (Window == NULL)
        Status = STATUS_INVALID_HANDLE;
    else if (!IntIsWindowVisible(Window) ||
             (Window->style & WS_MINIMIZE) ||
             RECTL_bIsEmptyRect(&Window->rcClient))
        Status = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    else
        Status = STATUS_SUCCESS;
    if (!Entered)
        UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngIssueWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _Out_ PDXGKRNL_WINDOW_BLT_TARGET Target)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterExclusive();
    Status = IntCompositionIssueWindowBltTarget((HWND)WindowHandle, Target);
    UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngCancelWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _In_ ULONGLONG UpdateId)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterExclusive();
    Status = IntCompositionCancelWindowBltTarget((HWND)WindowHandle, UpdateId);
    UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngAdmitRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterExclusive();
    Status = IntCompositionAdmitRedirectedBltPresent(Present);
    UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngQueryRedirectedBltClient(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ RECT *ClientRect)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterShared();
    Status = IntCompositionQueryRedirectedBltClient(Present, ClientRect);
    UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngCancelRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterExclusive();
    Status = IntCompositionCancelRedirectedBltPresent(Present);
    UserLeave();
    return Status;
}

NTSTATUS
NTAPI
DxgkEngCompleteRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount)
{
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;

    UserEnterExclusive();
    Status = IntCompositionValidateRedirectedBltPresent(Present);
    if (NT_SUCCESS(Status) &&
        !DxgkEngAddRedirBitmapD3DDirtyRgn(Present->SurfaceHandle,
                                          DirtyRects,
                                          DirtyRectCount,
                                          Contexts,
                                          ContextCount))
    {
        Status = STATUS_UNSUCCESSFUL;
    }
    if (NT_SUCCESS(Status))
    {
        Status = IntCompositionCompleteRedirectedBltPresent(
                     Present, DirtyRects, DirtyRectCount,
                     Contexts, ContextCount);
    }
    UserLeave();
    return Status;
}

C_ASSERT(GDIBATCHBUFSIZE == RTL_FIELD_SIZE(GDI_TEB_BATCH, Buffer));

static
ULONG
GdiBatchCommandSize(ULONG Cmd)
{
  switch (Cmd)
  {
     case GdiBCPatBlt: return sizeof(GDIBSPATBLT);
     case GdiBCPolyPatBlt: return sizeof(GDIBSPPATBLT);
     case GdiBCTextOut: return sizeof(GDIBSTEXTOUT);
     case GdiBCExtTextOut: return sizeof(GDIBSEXTTEXTOUT);
     case GdiBCSetBrushOrg: return sizeof(GDIBSSETBRHORG);
     case GdiBCExtSelClipRgn: return sizeof(GDIBSEXTSELCLPRGN);
     case GdiBCSelObj:
     case GdiBCDelRgn:
     case GdiBCDelObj: return sizeof(GDIBSOBJECT);
     default: return sizeof(GDIBATCHHDR);
  }
}

//
// Process the batch.
//
ULONG
FASTCALL
GdiFlushUserBatch(PDC dc, PGDIBATCHHDR pHdr, ULONG cjAvailable)
{
  ULONG Cmd, Size;
  PDC_ATTR pdcattr = NULL;

  ASSERT(cjAvailable >= sizeof(GDIBATCHHDR));

  if (dc)
  {
     pdcattr = dc->pdcattr;
  }

  Cmd = (USHORT)pHdr->Cmd;
  Size = (USHORT)pHdr->Size; // Return the full size of the structure.
  if (Size < GdiBatchCommandSize(Cmd) || Size > cjAvailable)
  {
     DPRINT1("WARNING! GdiBatch command %lu has invalid size %lu\n", Cmd, Size);
     return 0;
  }

  switch(Cmd)
  {
     case GdiBCPatBlt:
     {
        PGDIBSPATBLT pgDPB;
        DWORD dwRop, flags;
        HBRUSH hOrgBrush;
        COLORREF crColor, crBkColor = 0, crBrushClr;
        ULONG ulForegroundClr, ulBackgroundClr = 0, ulBrushClr;
        if (!dc) break;
        pgDPB = (PGDIBSPATBLT) pHdr;
        /* Convert the ROP3 to a ROP4 */
        dwRop = pgDPB->dwRop;
        dwRop = MAKEROP4(dwRop & 0xFF0000, dwRop);
        /* Check if the rop uses a source */
        if (WIN32_ROP4_USES_SOURCE(dwRop))
        {
           /* This is not possible */
           break;
        }
        /* Check if the DC has no surface (empty mem or info DC) */
        if (dc->dclevel.pSurface == NULL)
        {
           /* Nothing to do */
           break;
        }
        // Save current attributes and flags
        crColor         = dc->pdcattr->crForegroundClr;
        crBkColor       = dc->pdcattr->ulBackgroundClr;
        crBrushClr      = dc->pdcattr->crBrushClr;
        ulForegroundClr = dc->pdcattr->ulForegroundClr;
        ulBackgroundClr = dc->pdcattr->ulBackgroundClr;
        ulBrushClr      = dc->pdcattr->ulBrushClr;
        hOrgBrush       = dc->pdcattr->hbrush;
        flags = dc->pdcattr->ulDirty_ & (DIRTY_BACKGROUND | DIRTY_TEXT | DIRTY_FILL | DC_BRUSH_DIRTY);
        // Set the attribute snapshot
        dc->pdcattr->hbrush          = pgDPB->hbrush; 
        dc->pdcattr->crForegroundClr = pgDPB->crForegroundClr;
        dc->pdcattr->crBackgroundClr = pgDPB->crBackgroundClr;
        dc->pdcattr->crBrushClr      = pgDPB->crBrushClr;
        dc->pdcattr->ulForegroundClr = pgDPB->ulForegroundClr;
        dc->pdcattr->ulBackgroundClr = pgDPB->ulBackgroundClr;
        dc->pdcattr->ulBrushClr      = pgDPB->ulBrushClr;
        // Process dirty attributes if any.
        if (dc->pdcattr->ulDirty_ & (DIRTY_FILL | DC_BRUSH_DIRTY))
            DC_vUpdateFillBrush(dc);
        if (dc->pdcattr->ulDirty_ & DIRTY_TEXT)
            DC_vUpdateTextBrush(dc);
        if (pdcattr->ulDirty_ & DIRTY_BACKGROUND)
            DC_vUpdateBackgroundBrush(dc);
        /* Call the internal function */
        IntPatBlt(dc, pgDPB->nXLeft, pgDPB->nYLeft, pgDPB->nWidth, pgDPB->nHeight, dwRop, &dc->eboFill);
        // Restore attributes and flags
        dc->pdcattr->hbrush          = hOrgBrush;
        dc->pdcattr->crForegroundClr = crColor;
        dc->pdcattr->crBackgroundClr = crBkColor;
        dc->pdcattr->crBrushClr      = crBrushClr;
        dc->pdcattr->ulForegroundClr = ulForegroundClr;
        dc->pdcattr->ulBackgroundClr = ulBackgroundClr;
        dc->pdcattr->ulBrushClr      = ulBrushClr;
        dc->pdcattr->ulDirty_ |= flags;
        break;
     }

     case GdiBCPolyPatBlt:
     {
        PGDIBSPPATBLT pgDPB;
        EBRUSHOBJ eboFill;
        PBRUSH pbrush;
        PPATRECT pRects;
        INT i;
        DWORD dwRop, flags;
        COLORREF crColor, crBkColor = 0, crBrushClr;
        ULONG ulForegroundClr, ulBackgroundClr = 0, ulBrushClr;
        if (!dc) break;
        pgDPB = (PGDIBSPPATBLT) pHdr;
        if (pgDPB->Count > (Size - FIELD_OFFSET(GDIBSPPATBLT, pRect)) / sizeof(PATRECT)) break;
        /* Convert the ROP3 to a ROP4 */
        dwRop = pgDPB->rop4;
        dwRop = MAKEROP4(dwRop & 0xFF0000, dwRop);
        /* Check if the rop uses a source */
        if (WIN32_ROP4_USES_SOURCE(dwRop))
        {
           /* This is not possible */
           break;
        }
        /* Check if the DC has no surface (empty mem or info DC) */
        if (dc->dclevel.pSurface == NULL)
        {
           /* Nothing to do */
           break;
        }
        // Save current attributes and flags
        crColor         = dc->pdcattr->crForegroundClr;
        crBkColor       = dc->pdcattr->ulBackgroundClr;
        crBrushClr      = dc->pdcattr->crBrushClr;
        ulForegroundClr = dc->pdcattr->ulForegroundClr;
        ulBackgroundClr = dc->pdcattr->ulBackgroundClr;
        ulBrushClr      = dc->pdcattr->ulBrushClr;
        flags = dc->pdcattr->ulDirty_ & (DIRTY_BACKGROUND | DIRTY_TEXT | DIRTY_FILL | DC_BRUSH_DIRTY);
        // Set the attribute snapshot
        dc->pdcattr->crForegroundClr = pgDPB->crForegroundClr;
        dc->pdcattr->crBackgroundClr = pgDPB->crBackgroundClr;
        dc->pdcattr->crBrushClr      = pgDPB->crBrushClr;
        dc->pdcattr->ulForegroundClr = pgDPB->ulForegroundClr;
        dc->pdcattr->ulBackgroundClr = pgDPB->ulBackgroundClr;
        dc->pdcattr->ulBrushClr      = pgDPB->ulBrushClr;
        // Process dirty attributes if any
        if (dc->pdcattr->ulDirty_ & DIRTY_TEXT)
            DC_vUpdateTextBrush(dc);
        if (pdcattr->ulDirty_ & DIRTY_BACKGROUND)
            DC_vUpdateBackgroundBrush(dc);

        pRects = &pgDPB->pRect[0];

        for (i = 0; i < pgDPB->Count; i++)
        {
            pbrush = BRUSH_ShareLockBrush(pRects->hBrush);

            /* Check if we could lock the brush */
            if (pbrush != NULL)
            {
                /* Initialize a brush object */
                EBRUSHOBJ_vInitFromDC(&eboFill, pbrush, dc);
                if (pRects->hBrush == StockObjects[DC_BRUSH])
                    EBRUSHOBJ_vSetSolidRGBColor(&eboFill, dc->pdcattr->crBrushClr);

                IntPatBlt(
                    dc,
                    pRects->r.left,
                    pRects->r.top,
                    pRects->r.right,
                    pRects->r.bottom,
                    dwRop,
                    &eboFill);

                /* Cleanup the brush object and unlock the brush */
                EBRUSHOBJ_vCleanup(&eboFill);
                BRUSH_ShareUnlockBrush(pbrush);
            }
            pRects++;
        }

        // Restore attributes and flags
        dc->pdcattr->crForegroundClr = crColor;
        dc->pdcattr->crBackgroundClr = crBkColor;
        dc->pdcattr->crBrushClr      = crBrushClr;
        dc->pdcattr->ulForegroundClr = ulForegroundClr;
        dc->pdcattr->ulBackgroundClr = ulBackgroundClr;
        dc->pdcattr->ulBrushClr      = ulBrushClr;
        dc->pdcattr->ulDirty_ |= flags;
        break;
     }

     case GdiBCTextOut:
     {
        PGDIBSTEXTOUT pgO;
        COLORREF crColor = -1, crBkColor = 0;
        ULONG ulForegroundClr, ulBackgroundClr = 0;
        DWORD flags = 0, flXform = 0, saveflags, saveflXform = 0;
        FLONG flTextAlign = -1;
        HANDLE hlfntNew = NULL;
        PRECTL lprc;
        USHORT jBkMode;
        LONG lBkMode;
        POINTL ptlViewportOrg;
        ULONG cjData;
        if (!dc) break;
        pgO = (PGDIBSTEXTOUT) pHdr;

        cjData = Size - FIELD_OFFSET(GDIBSTEXTOUT, String);
        if (pgO->Size > cjData ||
            pgO->cbCount > (cjData - pgO->Size) / sizeof(WCHAR) ||
            (pgO->Size != 0 && pgO->Size < pgO->cbCount * sizeof(INT) * ((pgO->Options & ETO_PDY) ? 2 : 1)) ||
            ((pgO->Options & ETO_PDY) && pgO->cbCount != 0 && pgO->Size == 0))
        {
            break;
        }

        // Save current attributes, flags and Set the attribute snapshots
        saveflags = dc->pdcattr->ulDirty_ & (DIRTY_BACKGROUND|DIRTY_LINE|DIRTY_TEXT|DIRTY_FILL|DC_BRUSH_DIRTY|DIRTY_CHARSET);

        // In this instance check for differences and set the appropriate dirty flags.
        if ( dc->pdcattr->crForegroundClr != pgO->crForegroundClr)
        {
            crColor = dc->pdcattr->crForegroundClr;
            dc->pdcattr->crForegroundClr = pgO->crForegroundClr;
            ulForegroundClr = dc->pdcattr->ulForegroundClr;
            dc->pdcattr->ulForegroundClr = pgO->ulForegroundClr;
            flags |= (DIRTY_FILL|DIRTY_LINE|DIRTY_TEXT);
        }
        if (dc->pdcattr->crBackgroundClr != pgO->crBackgroundClr)
        {
            crBkColor = dc->pdcattr->ulBackgroundClr;
            dc->pdcattr->crBackgroundClr = pgO->crBackgroundClr;
            ulBackgroundClr = dc->pdcattr->ulBackgroundClr;
            dc->pdcattr->ulBackgroundClr = pgO->ulBackgroundClr;
            flags |= (DIRTY_FILL|DIRTY_LINE|DIRTY_TEXT|DIRTY_BACKGROUND);
        }
        if (dc->pdcattr->flTextAlign != pgO->flTextAlign)
        {
            flTextAlign = dc->pdcattr->flTextAlign;
            dc->pdcattr->flTextAlign = pgO->flTextAlign;
        }
        if (dc->pdcattr->hlfntNew != pgO->hlfntNew)
        {
            hlfntNew = dc->pdcattr->hlfntNew;
            dc->pdcattr->hlfntNew = pgO->hlfntNew;
            dc->pdcattr->ulDirty_ &= ~SLOW_WIDTHS;
            flags |= DIRTY_CHARSET;
        }

        if ( dc->pdcattr->ptlViewportOrg.x != pgO->ptlViewportOrg.x ||
             dc->pdcattr->ptlViewportOrg.y != pgO->ptlViewportOrg.y )
        {
            saveflXform = dc->pdcattr->flXform & (PAGE_XLATE_CHANGED|WORLD_XFORM_CHANGED|DEVICE_TO_WORLD_INVALID);
            ptlViewportOrg = dc->pdcattr->ptlViewportOrg;
            dc->pdcattr->ptlViewportOrg = pgO->ptlViewportOrg;
            flXform = (PAGE_XLATE_CHANGED|WORLD_XFORM_CHANGED|DEVICE_TO_WORLD_INVALID);
        }

        dc->pdcattr->flXform  |= flXform;
        dc->pdcattr->ulDirty_ |= flags;

        jBkMode = dc->pdcattr->jBkMode;
        dc->pdcattr->jBkMode = pgO->lBkMode;
        lBkMode = dc->pdcattr->lBkMode;
        dc->pdcattr->lBkMode = pgO->lBkMode;

        lprc = (pgO->Options & GDIBS_NORECT) ? NULL : &pgO->Rect;
        pgO->Options &= ~GDIBS_NORECT;

        IntExtTextOutW( dc,
                        pgO->x,
                        pgO->y,
                        pgO->Options,
                        lprc,
                        (LPCWSTR)((PUCHAR)pgO + FIELD_OFFSET(GDIBSTEXTOUT, String) + pgO->Size),
                        pgO->cbCount,
                        pgO->Size ? (const INT *)&pgO->Buffer : NULL,
                        pgO->iCS_CP );

        // Restore attributes and flags
        dc->pdcattr->jBkMode = jBkMode;
        dc->pdcattr->lBkMode = lBkMode;

        if (saveflXform)
        {
            dc->pdcattr->ptlViewportOrg = ptlViewportOrg;
            dc->pdcattr->flXform |= saveflXform|flXform;
        }

        if (flags & DIRTY_TEXT && crColor != -1)
        {
            dc->pdcattr->crForegroundClr = crColor;
            dc->pdcattr->ulForegroundClr = ulForegroundClr;
        }
        if (flags & DIRTY_BACKGROUND)
        {
            dc->pdcattr->crBackgroundClr = crBkColor;
            dc->pdcattr->ulBackgroundClr = ulBackgroundClr;
        }
        if (flTextAlign != -1)
        {
            dc->pdcattr->flTextAlign = flTextAlign;
        }

        if (flags & DIRTY_CHARSET)
        {
           dc->pdcattr->hlfntNew = hlfntNew;
           dc->pdcattr->ulDirty_ &= ~SLOW_WIDTHS;
        }
        dc->pdcattr->ulDirty_ |= saveflags | flags;
        dc->pdcattr->flXform  |= saveflXform | flXform;
        break;
     }

     case GdiBCExtTextOut:
     {
        PGDIBSEXTTEXTOUT pgO;
        COLORREF crBkColor = 0;
        ULONG ulBackgroundClr = 0;
        POINTL ptlViewportOrg;
        DWORD flags = 0, flXform = 0, saveflags, saveflXform = 0;
        if (!dc) break;
        pgO = (PGDIBSEXTTEXTOUT) pHdr;
        if (pgO->Count != 0) break;

        saveflags = dc->pdcattr->ulDirty_ & (DIRTY_BACKGROUND|DIRTY_TEXT|DIRTY_FILL|DC_BRUSH_DIRTY|DIRTY_CHARSET);

        if (dc->pdcattr->crBackgroundClr != pgO->ulBackgroundClr)
        {
            crBkColor = dc->pdcattr->crBackgroundClr;
            ulBackgroundClr = dc->pdcattr->ulBackgroundClr;
            dc->pdcattr->crBackgroundClr = pgO->ulBackgroundClr;
            dc->pdcattr->ulBackgroundClr = pgO->ulBackgroundClr;
            flags |= (DIRTY_BACKGROUND|DIRTY_LINE|DIRTY_FILL);
        }

        if ( dc->pdcattr->ptlViewportOrg.x != pgO->ptlViewportOrg.x ||
             dc->pdcattr->ptlViewportOrg.y != pgO->ptlViewportOrg.y )
        {
            saveflXform = dc->pdcattr->flXform & (PAGE_XLATE_CHANGED|WORLD_XFORM_CHANGED|DEVICE_TO_WORLD_INVALID);
            ptlViewportOrg = dc->pdcattr->ptlViewportOrg;
            dc->pdcattr->ptlViewportOrg = pgO->ptlViewportOrg;
            flXform = (PAGE_XLATE_CHANGED|WORLD_XFORM_CHANGED|DEVICE_TO_WORLD_INVALID);
        }

        dc->pdcattr->flXform  |= flXform;
        dc->pdcattr->ulDirty_ |= flags;

        IntExtTextOutW( dc,
                        0,
                        0,
                        pgO->Options,
                       &pgO->Rect,
                        NULL,
                        pgO->Count,
                        NULL,
                        0 );

        if (saveflXform)
        {
            dc->pdcattr->ptlViewportOrg = ptlViewportOrg;
            dc->pdcattr->flXform |= saveflXform|flXform;
        }

        if (flags & DIRTY_BACKGROUND)
        {
            dc->pdcattr->crBackgroundClr = crBkColor;
            dc->pdcattr->ulBackgroundClr = ulBackgroundClr;
        }
        dc->pdcattr->ulDirty_ |= saveflags | flags;
        dc->pdcattr->flXform  |= saveflXform | flXform;
        break;
     }

     case GdiBCSetBrushOrg:
     {
        PGDIBSSETBRHORG pgSBO;
        if (!dc) break;
        pgSBO = (PGDIBSSETBRHORG) pHdr;
        pdcattr->ptlBrushOrigin = pgSBO->ptlBrushOrigin;
        DC_vSetBrushOrigin(dc, pgSBO->ptlBrushOrigin.x, pgSBO->ptlBrushOrigin.y);
        break;
     }

     case GdiBCExtSelClipRgn:
     {
        PGDIBSEXTSELCLPRGN pgO;
        if (!dc) break;
        pgO = (PGDIBSEXTSELCLPRGN) pHdr;
        IntGdiExtSelectClipRect( dc, &pgO->rcl, pgO->fnMode);
        break;
     }

     case GdiBCSelObj:
     {
        PGDIBSOBJECT pgO;

        if (!dc) break;
        pgO = (PGDIBSOBJECT) pHdr;

        DC_hSelectFont(dc, (HFONT)pgO->hgdiobj);
        break;
     }

     case GdiBCDelRgn:
        DPRINT("Delete Region Object!\n");
        /* Fall through */
     case GdiBCDelObj:
     {
        PGDIBSOBJECT pgO = (PGDIBSOBJECT) pHdr;
        if (GDI_HANDLE_GET_TYPE(pgO->hgdiobj) == GDI_OBJECT_TYPE_DC ||
            GreIsObjectUndeletable(pgO->hgdiobj))
        {
            break;
        }
        GreDeleteObject( pgO->hgdiobj );
        break;
     }

     default:
        break;
  }

  return Size;
}

/*
 * NtGdiFlush
 *
 * Flushes the calling thread's current batch.
 */
__kernel_entry
NTSTATUS
APIENTRY
NtGdiFlush(
    VOID)
{
    SynchronizeDriver(GCAPS2_SYNCFLUSH);
    IntCompositionBatchComplete();
    return STATUS_SUCCESS;
}

static VOID
GdiAddPatBltBounds(INT x, INT y, INT cx, INT cy, PRECTL prclBounds)
{
  RECTL Rect = {x, y, x + cx, y + cy};

  RECTL_vMakeWellOrdered(&Rect);
  RECTL_bUnionRect(prclBounds, prclBounds, &Rect);
}

/* Tells the compositor what a batch is about to draw over */
static VOID
GdiMergeFrameForBatch(HDC hDC, PVOID Batch, ULONG Count)
{
  RECTL Bounds = {0, 0, 0, 0};
  BOOLEAN Draws = FALSE, Known = TRUE, NewClip = FALSE;
  ULONG Offset = 0, Size, Index;

  for (; Count > 0 && Offset + sizeof(GDIBATCHHDR) <= GDIBATCHBUFSIZE; Count--)
  {
     PGDIBATCHHDR pHdr = (PGDIBATCHHDR)((PUCHAR)Batch + Offset);

     Size = pHdr->Size;
     if (Size < sizeof(GDIBATCHHDR) || Size > GDIBATCHBUFSIZE - Offset || Size < GdiBatchCommandSize(pHdr->Cmd)) break;
     switch (pHdr->Cmd)
     {
        case GdiBCPatBlt:
        {
           PGDIBSPATBLT pgDPB = (PGDIBSPATBLT)pHdr;

           Draws = TRUE;
           GdiAddPatBltBounds(pgDPB->nXLeft, pgDPB->nYLeft, pgDPB->nWidth, pgDPB->nHeight, &Bounds);
           break;
        }
        case GdiBCPolyPatBlt:
        {
           PGDIBSPPATBLT pgDPB = (PGDIBSPPATBLT)pHdr;

           if (pgDPB->Count > (Size - FIELD_OFFSET(GDIBSPPATBLT, pRect)) / sizeof(PATRECT)) break;
           Draws = TRUE;
           for (Index = 0; Index < pgDPB->Count; ++Index)
           {
              const RECT *r = &pgDPB->pRect[Index].r;

              GdiAddPatBltBounds(r->left, r->top, r->right, r->bottom, &Bounds);
           }
           break;
        }
        case GdiBCTextOut:
        case GdiBCExtTextOut:
           Draws = TRUE;
           Known = FALSE;
           break;
        case GdiBCExtSelClipRgn:
           NewClip = TRUE;
           break;
        default:
           break;
     }
     Offset += Size;
  }
  if (Draws)
     IntCompositionMergeFrameEx(hDC, Known ? &Bounds : NULL, NewClip);
}

/*
 * NtGdiFlushUserBatch
 *
 * Callback for thread batch flush routine.
 *
 * Think small & fast!
 */
NTSTATUS
APIENTRY
NtGdiFlushUserBatch(VOID)
{
  PTEB pTeb = NtCurrentTeb();
  ULONG GdiBatchCount = pTeb->GdiBatchCount;

  if( (GdiBatchCount > 0) && (GdiBatchCount <= (GDIBATCHBUFSIZE/4)))
  {
    HDC hDC = (HDC) pTeb->GdiTebBatch.HDC;

    /*  If hDC is zero and the buffer fills up with delete objects we need
        to run anyway.
     */
    if (hDC || GdiBatchCount)
    {
      ULONG Batch[GDIBATCHBUFSIZE / sizeof(ULONG)];
      ULONG Offset = 0;
      PDC pDC = NULL;

      _SEH2_TRY
      {
          RtlCopyMemory(Batch, pTeb->GdiTebBatch.Buffer, sizeof(Batch));
      }
      _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
      {
          DPRINT1("WARNING! GdiBatch Fault!\n");
          GdiBatchCount = 0;
      }
      _SEH2_END;

      if ((GDI_HANDLE_GET_TYPE(hDC) == GDILoObjType_LO_DC_TYPE ||
           GDI_HANDLE_GET_TYPE(hDC) == GDILoObjType_LO_ALTDC_TYPE) &&
          GreIsHandleValid(hDC))
      {
          GdiMergeFrameForBatch(hDC, Batch, GdiBatchCount);
          pDC = DC_LockDc(hDC);
      }

       if (pDC)
           IntCompositionBatchBegin(pDC->dclevel.pSurface);

       // No need to init anything, just go!
       for (; GdiBatchCount > 0 && Offset + sizeof(GDIBATCHHDR) <= sizeof(Batch); GdiBatchCount--)
       {
           ULONG Size;
           // Process Gdi Batch!
           Size = GdiFlushUserBatch(pDC, (PGDIBATCHHDR)((PUCHAR)Batch + Offset), sizeof(Batch) - Offset);
           if (!Size) break;
           Offset += Size;
       }

       if (pDC)
       {
           IntCompositionBatchEnd(pDC->dclevel.pSurface);
           DC_UnlockDc(pDC);
       }

       // Exit and clear out for the next round.
       pTeb->GdiTebBatch.Offset = 0;
       pTeb->GdiBatchCount = 0;
       pTeb->GdiTebBatch.HDC = 0;
    }
  }

  // FIXME: On Windows XP the function returns &pTeb->RealClientId, maybe VOID?
  return STATUS_SUCCESS;
}
