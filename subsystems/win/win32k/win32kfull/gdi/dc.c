/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device contexts: attributes, selected objects, saved states and clipping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdip.h"
#include "../../include/w32kprint.h"

#define W32K_DC_ATTR_BUCKET_SIZE 0x10000UL
#define W32K_DC_ATTR_PER_BUCKET (W32K_DC_ATTR_BUCKET_SIZE / sizeof(W32K_DC_ATTR))

typedef struct _W32K_DC_ATTR_BUCKET
{
    LIST_ENTRY Link;
    PW32K_DC_ATTR Base;
    ULONG Used;
    RTL_BITMAP Map;
    ULONG MapBits[(W32K_DC_ATTR_PER_BUCKET + 31) / 32];
} W32K_DC_ATTR_BUCKET, *PW32K_DC_ATTR_BUCKET;

static ULONG_PTR W32kDcAttrLock;

static
VOID
W32kReleaseGdiProcess(
    _In_ PW32K_GDI_PROCESS GdiProcess)
{
    PW32K_DC_ATTR_BUCKET Bucket;
    LONG References;

    References = InterlockedDecrement(&GdiProcess->References);
    ASSERT(References >= 0);
    if (References != 0)
        return;

    ASSERT(GdiProcess->Exited);
    while (!IsListEmpty(&GdiProcess->Buckets))
    {
        Bucket = CONTAINING_RECORD(RemoveHeadList(&GdiProcess->Buckets), W32K_DC_ATTR_BUCKET, Link);
        ExFreePoolWithTag(Bucket, W32K_TAG_DCATTR);
    }
    ExFreePoolWithTag(GdiProcess, W32K_TAG_DCATTR);
}

static
PW32K_GDI_PROCESS
W32kCurrentGdiProcess(VOID)
{
    PW32K_PROCESS W32Process = PsGetCurrentProcessWin32Process();
    PW32K_GDI_PROCESS GdiProcess, Previous;

    PAGED_CODE();

    if (W32Process == NULL)
        return NULL;
    GdiProcess = ReadPointerAcquire(&W32Process->GdiState);
    if (GdiProcess != NULL)
        return GdiProcess;

    GdiProcess = ExAllocatePoolZero(PagedPool, sizeof(*GdiProcess), W32K_TAG_DCATTR);
    if (GdiProcess == NULL)
        return NULL;
    GdiProcess->References = 1;
    InitializeListHead(&GdiProcess->Buckets);
    Previous = InterlockedCompareExchangePointer(&W32Process->GdiState, GdiProcess, NULL);
    if (Previous != NULL)
    {
        ExFreePoolWithTag(GdiProcess, W32K_TAG_DCATTR);
        return Previous;
    }
    return GdiProcess;
}

static
PW32K_DC_ATTR
W32kAllocateDcAttr(
    _In_ PW32K_GDI_PROCESS GdiProcess)
{
    PW32K_DC_ATTR_BUCKET Bucket;
    PLIST_ENTRY Entry;
    PVOID Base = NULL;
    SIZE_T Size = W32K_DC_ATTR_BUCKET_SIZE;
    ULONG Slot;
    NTSTATUS Status;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&W32kDcAttrLock, 0);
    for (Entry = GdiProcess->Buckets.Flink; Entry != &GdiProcess->Buckets; Entry = Entry->Flink)
    {
        Bucket = CONTAINING_RECORD(Entry, W32K_DC_ATTR_BUCKET, Link);
        Slot = RtlFindClearBitsAndSet(&Bucket->Map, 1, 0);
        if (Slot != MAXULONG)
        {
            Bucket->Used++;
            ExReleasePushLockExclusiveEx(&W32kDcAttrLock, 0);
            KeLeaveCriticalRegion();
            return &Bucket->Base[Slot];
        }
    }
    ExReleasePushLockExclusiveEx(&W32kDcAttrLock, 0);
    KeLeaveCriticalRegion();

    Bucket = ExAllocatePoolZero(PagedPool, sizeof(*Bucket), W32K_TAG_DCATTR);
    if (Bucket == NULL)
        return NULL;
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Bucket, W32K_TAG_DCATTR);
        return NULL;
    }
    Bucket->Base = Base;
    RtlInitializeBitMap(&Bucket->Map, Bucket->MapBits, (ULONG)W32K_DC_ATTR_PER_BUCKET);
    RtlClearAllBits(&Bucket->Map);
    RtlSetBit(&Bucket->Map, 0);
    Bucket->Used = 1;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&W32kDcAttrLock, 0);
    InsertHeadList(&GdiProcess->Buckets, &Bucket->Link);
    ExReleasePushLockExclusiveEx(&W32kDcAttrLock, 0);
    KeLeaveCriticalRegion();
    return Bucket->Base;
}

static
VOID
W32kFreeDcAttr(
    _In_ PW32K_GDI_PROCESS GdiProcess,
    _In_ PW32K_DC_ATTR Attr)
{
    PW32K_DC_ATTR_BUCKET Bucket;
    PLIST_ENTRY Entry;
    ULONG Slot;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&W32kDcAttrLock, 0);
    for (Entry = GdiProcess->Buckets.Flink; Entry != &GdiProcess->Buckets; Entry = Entry->Flink)
    {
        Bucket = CONTAINING_RECORD(Entry, W32K_DC_ATTR_BUCKET, Link);
        if (Attr < Bucket->Base || Attr >= Bucket->Base + W32K_DC_ATTR_PER_BUCKET)
            continue;
        Slot = (ULONG)(Attr - Bucket->Base);
        ASSERT(RtlCheckBit(&Bucket->Map, Slot));
        ASSERT(Bucket->Used != 0);
        RtlClearBit(&Bucket->Map, Slot);
        Bucket->Used--;
        break;
    }
    ASSERT(Entry != &GdiProcess->Buckets);
    ExReleasePushLockExclusiveEx(&W32kDcAttrLock, 0);
    KeLeaveCriticalRegion();
}

VOID
W32kGdiProcessExit(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_GDI_PROCESS GdiProcess;

    PAGED_CODE();

    GdiProcess = InterlockedExchangePointer(&W32Process->GdiState, NULL);
    if (GdiProcess == NULL)
        return;
    ASSERT(!GdiProcess->Exited);
    GreRemoveProcessMemoryFonts(PsGetProcessId(W32Process->Process));
    W32kRemoveProcessType1Fonts(PsGetProcessId(W32Process->Process));
    GdiProcess->Exited = TRUE;
    W32kReleaseGdiProcess(GdiProcess);
}

static volatile LONG W32kVisRgnUniqueness;

static
VOID
W32kDefaultDcAttr(
    _Out_ PW32K_DC_ATTR Attr,
    _In_ HDC Handle)
{
    RtlZeroMemory(Attr, sizeof(*Attr));
    Attr->Hdc = HandleToUlong(Handle);
    Attr->WindowExtent.cx = 1;
    Attr->WindowExtent.cy = 1;
    Attr->ViewportExtent.cx = 1;
    Attr->ViewportExtent.cy = 1;
    Attr->MiterLimit = 0x41200000;
    Attr->Rop2 = R2_COPYPEN;
    Attr->FontCodePage = 0;
    Attr->PolyFillMode = ALTERNATE;
    Attr->StretchBltMode = BLACKONWHITE;
    Attr->RelAbsMode = ABSOLUTE;
    Attr->BackgroundMode = OPAQUE;
    Attr->BackgroundColor = RGB(255, 255, 255);
    Attr->BrushColor = RGB(255, 255, 255);
    Attr->PenColor = RGB(0, 0, 0);
    Attr->TextColor = RGB(0, 0, 0);
    Attr->TextAlign = TA_LEFT | TA_TOP | TA_NOUPDATECP;
    Attr->MapMode = MM_TEXT;
    Attr->GraphicsMode = GM_COMPATIBLE;
    Attr->ArcDirection = AD_COUNTERCLOCKWISE;
    Attr->IcmMode = ICM_OFF;
}

static
BOOLEAN
W32kDcAttrIsUser(
    _In_ PW32K_DC Dc)
{
    return Dc->Attr != &Dc->KernelAttr;
}

static
VOID
W32kFixIsotropic(
    _In_ PW32K_DC Dc,
    _Inout_ PW32K_DC_ATTR Attr);

static
BOOLEAN
W32kDcCopyAttr(
    _In_ PW32K_DC Dc,
    _Out_ PW32K_DC_ATTR Attr)
{
    BOOLEAN Read = TRUE;

    if (!W32kDcAttrIsUser(Dc))
    {
        *Attr = Dc->KernelAttr;
        return TRUE;
    }
    if (Dc->Header.OwnerProcessId != PsGetCurrentProcessId())
    {
        *Attr = Dc->KernelAttr;
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForRead(Dc->Attr, sizeof(*Attr), sizeof(ULONG));
        *Attr = *Dc->Attr;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Attr = Dc->KernelAttr;
        Read = FALSE;
    }
    _SEH2_END;
    return Read;
}

BOOLEAN
W32kDcReadAttr(
    _In_ PW32K_DC Dc,
    _Out_ PW32K_DC_ATTR Attr)
{
    BOOLEAN Read;

    ASSERT(Dc->Lock != 0);
    Read = W32kDcCopyAttr(Dc, Attr);
    if (!Dc->IsotropicFitPending)
        return Read;
    Dc->IsotropicFitPending = FALSE;
    if (Attr->MapMode == MM_ISOTROPIC)
    {
        /* FIXME: the pending fit runs on any attribute read, not only where the page transform or the viewport extent is used */
        W32kFixIsotropic(Dc, Attr);
        W32kDcWriteAttr(Dc, Attr);
    }
    ASSERT(!Dc->IsotropicFitPending);
    return Read;
}

VOID
W32kDcWriteAttr(
    _Inout_ PW32K_DC Dc,
    _In_ const W32K_DC_ATTR *Attr)
{
    Dc->KernelAttr = *Attr;
    if (!W32kDcAttrIsUser(Dc) || Dc->Header.OwnerProcessId != PsGetCurrentProcessId())
        return;

    _SEH2_TRY
    {
        ProbeForWrite(Dc->Attr, sizeof(*Attr), sizeof(ULONG));
        *Dc->Attr = *Attr;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

/* The documented identity values: no gamma correction, the full reference range and no adjustment */
static
VOID
W32kDefaultColorAdjustment(
    _Out_ PCOLORADJUSTMENT Adjustment)
{
    RtlZeroMemory(Adjustment, sizeof(*Adjustment));
    Adjustment->caSize = sizeof(*Adjustment);
    Adjustment->caIlluminantIndex = ILLUMINANT_DEVICE_DEFAULT;
    Adjustment->caRedGamma = 10000;
    Adjustment->caGreenGamma = 10000;
    Adjustment->caBlueGamma = 10000;
    Adjustment->caReferenceBlack = REFERENCE_BLACK_MIN;
    Adjustment->caReferenceWhite = REFERENCE_WHITE_MAX;
}

static
BOOLEAN
W32kValidColorAdjustment(
    _In_ const COLORADJUSTMENT *Adjustment)
{
    if (Adjustment->caSize != sizeof(*Adjustment) || (Adjustment->caFlags & ~(CA_NEGATIVE | CA_LOG_FILTER)) ||
        Adjustment->caIlluminantIndex > ILLUMINANT_MAX_INDEX)
        return FALSE;
    if (Adjustment->caRedGamma < RGB_GAMMA_MIN || Adjustment->caRedGamma > RGB_GAMMA_MAX ||
        Adjustment->caGreenGamma < RGB_GAMMA_MIN || Adjustment->caGreenGamma > RGB_GAMMA_MAX ||
        Adjustment->caBlueGamma < RGB_GAMMA_MIN || Adjustment->caBlueGamma > RGB_GAMMA_MAX)
        return FALSE;
    if (Adjustment->caReferenceBlack > REFERENCE_BLACK_MAX ||
        Adjustment->caReferenceWhite < REFERENCE_WHITE_MIN || Adjustment->caReferenceWhite > REFERENCE_WHITE_MAX)
        return FALSE;
    return Adjustment->caContrast >= COLOR_ADJ_MIN && Adjustment->caContrast <= COLOR_ADJ_MAX &&
           Adjustment->caBrightness >= COLOR_ADJ_MIN && Adjustment->caBrightness <= COLOR_ADJ_MAX &&
           Adjustment->caColorfulness >= COLOR_ADJ_MIN && Adjustment->caColorfulness <= COLOR_ADJ_MAX &&
           Adjustment->caRedGreenTint >= COLOR_ADJ_MIN && Adjustment->caRedGreenTint <= COLOR_ADJ_MAX;
}

static
BOOLEAN
W32kIsDefaultBitmap(
    _In_ const W32K_BITMAP *Bitmap)
{
    return W32K_GDI_HANDLE_INDEX(Bitmap->Surface.Header.Handle) == W32K_GDI_FIRST_STOCK_HANDLE + W32K_DEFAULT_BITMAP;
}

/* A bitmap other than the default one belongs to one DC, through its current and its saved selections */
static
VOID
W32kUnselectBitmap(
    _In_ PW32K_BITMAP Bitmap,
    _In_ HANDLE DcHandle)
{
    InterlockedIncrement(&Bitmap->Surface.Header.References);
    W32kUnselectGdiObject(Bitmap);
    if (!W32kIsDefaultBitmap(Bitmap) && ReadAcquire(&Bitmap->Surface.Header.Selections) == 0)
        InterlockedCompareExchangePointer((PVOID *)&Bitmap->SelectedDc, NULL, DcHandle);
    W32kDereferenceGdiObject(Bitmap);
}

static
VOID
W32kFreeSave(
    _In_ PW32K_DC_SAVE Save,
    _In_ HANDLE DcHandle)
{
    W32kUnselectGdiObject(Save->Brush);
    W32kUnselectGdiObject(Save->Pen);
    W32kUnselectGdiObject(Save->Font);
    W32kUnselectGdiObject(Save->Palette);
    if (Save->Bitmap != NULL)
        W32kUnselectBitmap(Save->Bitmap, DcHandle);
    W32kRgnFree(&Save->Clip);
    W32kRgnFree(&Save->Meta);
    W32kFreeGdiPath(Save->Path);
    ExFreePoolWithTag(Save, W32K_TAG_GDIFULL);
}

static
VOID
W32kReleasePrinterPdev(
    _In_opt_ PW32K_PRINTER_PDEV Printer)
{
    if (Printer != NULL && InterlockedDecrement(&Printer->References) == 0)
        ExFreePoolWithTag(Printer, W32K_TAG_GDIFULL);
}

static
const GDIINFO *
W32kDcGdiInfo(
    _In_ const W32K_DC *Dc)
{
    if (Dc->Printer != NULL)
        return &Dc->Printer->Info;
    return Dc->Pdev != NULL ? &Dc->Pdev->GdiInfo : NULL;
}

static
VOID
NTAPI
W32kCleanupDc(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_DC Dc = CONTAINING_RECORD(Object, W32K_DC, Header);
    PW32K_DC_SAVE Save;

    PAGED_CODE();

    while (!IsListEmpty(&Dc->Saves))
    {
        Save = CONTAINING_RECORD(RemoveHeadList(&Dc->Saves), W32K_DC_SAVE, Link);
        W32kFreeSave(Save, Dc->Header.Handle);
    }
    W32kFreeGdiPath(Dc->Path);
    Dc->Path = NULL;

    if (Dc->Kind == W32kDcPrinter && Dc->Surface != NULL)
    {
        InterlockedExchangePointer((PVOID volatile *)&Dc->Surface->PrinterDc, NULL);
        W32kDereferenceGdiObject(Dc->Surface);
    }
    W32kReleasePrinterPdev(Dc->Printer);
    if (Dc->ResetSurface != NULL)
    {
        InterlockedExchangePointer((PVOID volatile *)&Dc->ResetSurface->PrinterDc, NULL);
        W32kDereferenceGdiObject(Dc->ResetSurface);
    }
    W32kReleasePrinterPdev(Dc->ResetPrinter);

    if (Dc->Redirection != NULL)
    {
        W32kDereferenceGdiObject(Dc->Redirection);
        Dc->Redirection = NULL;
    }
    if (Dc->Bitmap != NULL)
    {
        W32kUnselectBitmap(Dc->Bitmap, Dc->Header.Handle);
    }
    if (Dc->Brush != NULL)
        W32kUnselectGdiObject(Dc->Brush);
    if (Dc->Pen != NULL)
        W32kUnselectGdiObject(Dc->Pen);
    W32kFontReleaseDc(Dc);
    if (Dc->Font != NULL)
        W32kUnselectGdiObject(Dc->Font);
    if (Dc->ColorSpace != NULL)
        W32kDereferenceGdiObject(Dc->ColorSpace);
    if (Dc->Palette != NULL)
        W32kUnselectGdiObject(Dc->Palette);
    W32kRgnFree(&Dc->Vis);
    W32kRgnFree(&Dc->Clip);
    W32kRgnFree(&Dc->Meta);
    W32kRgnFree(&Dc->Rao);

    if (Dc->Pdev != NULL)
    {
        W32kDereferencePdev(Dc->Pdev);
        Dc->Pdev = NULL;
    }
    if (Dc->AttrOwner != NULL)
    {
        if (!Dc->AttrOwner->Exited)
            W32kFreeDcAttr(Dc->AttrOwner, Dc->Attr);
        W32kReleaseGdiProcess(Dc->AttrOwner);
        Dc->AttrOwner = NULL;
    }
}

static
VOID
W32kDcResetVisible(
    _Inout_ PW32K_DC Dc)
{
    SURFOBJ *Surface;

    if (Dc->Surface == NULL)
    {
        W32kRgnSetRect(&Dc->Vis, 0, 0, 0, 0);
    }
    else
    {
        Surface = &Dc->Surface->SurfObj;
        W32kRgnSetRect(&Dc->Vis, 0, 0, Surface->sizlBitmap.cx, Surface->sizlBitmap.cy);
    }
    if (Dc->OffScreen)
        W32kRgnSetRect(&Dc->Vis, 0, 0, 0, 0);
    Dc->Origin.x = 0;
    Dc->Origin.y = 0;
    Dc->RaoDirty = TRUE;
}

/* A display DC reaches the screen only while the desktop it was created on is the input desktop */
static
VOID
W32kDcFollowDesktop(
    _Inout_ PW32K_DC Dc)
{
    BOOLEAN OffScreen;

    ASSERT(Dc->Lock != 0);

    if (Dc->Desktop == NULL)
        return;
    ASSERT(Dc->Kind == W32kDcDisplay);
    ASSERT(Dc->Dce == NULL);
    OffScreen = !W32kIsInputDesktop(Dc->Desktop);
    if (Dc->OffScreen == OffScreen)
        return;
    Dc->OffScreen = OffScreen;
    W32kDcResetVisible(Dc);
}

/* A DC of a display whose mode changed, or of the main display when that is another one, draws on the new primary surface.
   A DC without a window covers all of it; the region of a window's DC is cut to it until the window manager sets the new
   one. The DC of a display that left the desktop draws nowhere */
static
VOID
W32kDcFollowMode(
    _Inout_ PW32K_DC Dc)
{
    PW32K_PDEV Pdev = Dc->Pdev;
    PW32K_PDEV Previous = NULL;
    W32K_DC_ATTR Attr;
    W32K_RGN Cut;
    SURFOBJ *Surface;
    RECT Bounds;

    ASSERT(Pdev != NULL);
    ASSERT(Dc->Flags & W32K_DC_MODE_LOCKED);

    if ((Dc->Flags & W32K_DC_FOLLOWS_PRIMARY) && Pdev != W32kGetPrimaryPdev())
    {
        Previous = Pdev;
        Pdev = W32kGetPrimaryPdev();
        ASSERT(Pdev != NULL);
        W32kReferencePdev(Pdev);
        Dc->Pdev = Pdev;
        W32kDereferencePdev(Previous);
    }
    if (Previous == NULL && Dc->ModeGeneration == Pdev->ModeGeneration)
        return;
    Dc->ModeGeneration = Pdev->ModeGeneration;
    if (Dc->Kind != W32kDcDisplay || Dc->Redirection != NULL)
        return;
    ASSERT(Pdev->Enabled == (Pdev->PrimarySurface != NULL));
    Dc->Surface = Pdev->PrimarySurface;
    if (Dc->Surface == NULL)
    {
        W32kRgnSetRect(&Dc->Vis, 0, 0, 0, 0);
        Dc->RaoDirty = TRUE;
        return;
    }
    Surface = &Dc->Surface->SurfObj;
    Bounds.left = 0;
    Bounds.top = 0;
    Bounds.right = Surface->sizlBitmap.cx;
    Bounds.bottom = Surface->sizlBitmap.cy;
    if (Dc->Dce == NULL)
    {
        W32kDcResetVisible(Dc);
        W32kDcReadAttr(Dc, &Attr);
        Attr.VisRect = Bounds;
        W32kDcWriteAttr(Dc, &Attr);
        return;
    }
    W32kRgnInitialize(&Cut);
    if (!W32kRgnCombineRect(&Cut, &Dc->Vis, &Bounds, RGN_AND) || !W32kRgnCopy(&Dc->Vis, &Cut))
        W32kRgnSetRect(&Dc->Vis, 0, 0, 0, 0);
    W32kRgnFree(&Cut);
    Dc->RaoDirty = TRUE;
}

/* A DC of a display PDEV, or compatible with one, keeps the mode it reads until it is unlocked */
static
VOID
W32kDcEnterMode(
    _Inout_ PW32K_DC Dc)
{
    ASSERT(Dc->Lock != 0);
    ASSERT(!(Dc->Flags & W32K_DC_MODE_LOCKED));

    if (Dc->Pdev == NULL)
        return;
    W32kAcquireDynamicModeChangeLockShared();
    Dc->Flags |= W32K_DC_MODE_LOCKED;
    W32kDcFollowMode(Dc);
}

static
PW32K_DC
W32kCreateDcOfType(
    _In_ W32K_DC_KIND Kind,
    _In_ W32K_GDI_TYPE Type,
    _In_opt_ PW32K_PDEV Pdev,
    _In_ ULONG Flags,
    _In_ BOOLEAN Public,
    _Out_ HDC *Handle)
{
    PW32K_GDI_PROCESS GdiProcess = NULL;
    PW32K_DC_ATTR UserAttr = NULL;
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    HANDLE Object;

    PAGED_CODE();
    ASSERT((Flags & ~W32K_DC_FOLLOWS_PRIMARY) == 0);

    *Handle = NULL;
    if (!Public)
    {
        GdiProcess = W32kCurrentGdiProcess();
        if (GdiProcess == NULL)
            return NULL;
        UserAttr = W32kAllocateDcAttr(GdiProcess);
        if (UserAttr == NULL)
            return NULL;
    }

    ASSERT(Type == W32kGdiTypeDc || Type == W32kGdiTypeEnhMetaDc);
    ASSERT(Type != W32kGdiTypeEnhMetaDc || Kind == W32kDcInfo);
    Dc = W32kCreateGdiObject(Type, sizeof(*Dc), (Public ? W32K_GDI_CREATE_PUBLIC : 0) | (Kind == W32kDcMemory ? W32K_GDI_CREATE_MEMORY_DC : 0), &Object);
    if (Dc == NULL)
    {
        if (UserAttr != NULL)
            W32kFreeDcAttr(GdiProcess, UserAttr);
        return NULL;
    }

    Dc->Lock = 0;
    Dc->Kind = Kind;
    Dc->Flags = Flags;
    if (Pdev != NULL)
        W32kReferencePdev(Pdev);
    Dc->Pdev = Pdev;
    InitializeListHead(&Dc->Saves);
    W32kResetDcBounds(&Dc->Bounds);
    W32kRgnInitialize(&Dc->Vis);
    W32kRgnInitialize(&Dc->Clip);
    W32kRgnInitialize(&Dc->Meta);
    W32kRgnInitialize(&Dc->Rao);
    Dc->Brush = W32kReferenceStock(WHITE_BRUSH);
    Dc->Pen = W32kReferenceStock(BLACK_PEN);
    Dc->Font = W32kReferenceStock(SYSTEM_FONT);
    Dc->Palette = W32kReferenceStock(DEFAULT_PALETTE);
    W32kSelectGdiObject(Dc->Brush);
    W32kSelectGdiObject(Dc->Pen);
    W32kSelectGdiObject(Dc->Font);
    W32kSelectGdiObject(Dc->Palette);
    W32kXformIdentity(&Dc->World);
    if (Pdev != NULL)
    {
        W32kAcquireDynamicModeChangeLockShared();
        Dc->ModeGeneration = Pdev->ModeGeneration;
    }
    if (Kind == W32kDcMemory)
    {
        Dc->Bitmap = W32kReferenceStock(W32K_DEFAULT_BITMAP);
        W32kSelectGdiObject(Dc->Bitmap);
        Dc->Surface = &Dc->Bitmap->Surface;
    }
    else if (Kind == W32kDcDisplay && Pdev != NULL)
    {
        Dc->Surface = Pdev->PrimarySurface;
    }
    W32kDcResetVisible(Dc);
    if (Pdev != NULL)
        W32kReleaseDynamicModeChangeLockShared();

    W32kDefaultColorAdjustment(&Dc->ColorAdjustment);
    W32kDefaultDcAttr(&Attr, (HDC)Object);
    Attr.VisRect = Dc->Vis.Extents;
    if (UserAttr != NULL)
    {
        InterlockedIncrement(&GdiProcess->References);
        Dc->AttrOwner = GdiProcess;
        Dc->Attr = UserAttr;
    }
    else
    {
        Dc->Attr = &Dc->KernelAttr;
    }
    W32kDcWriteAttr(Dc, &Attr);
    if (UserAttr != NULL)
        W32kSetGdiUserPointer(Dc, UserAttr);

    *Handle = (HDC)Object;
    return Dc;
}

PW32K_DC
W32kCreateDc(
    _In_ W32K_DC_KIND Kind,
    _In_opt_ PW32K_PDEV Pdev,
    _In_ ULONG Flags,
    _In_ BOOLEAN Public,
    _Out_ HDC *Handle)
{
    return W32kCreateDcOfType(Kind, W32kGdiTypeDc, Pdev, Flags, Public, Handle);
}

PW32K_DC
W32kCreatePrimaryDc(
    _In_ W32K_DC_KIND Kind,
    _In_ BOOLEAN Public,
    _Out_ HDC *Handle)
{
    PW32K_PDEV Pdev = W32kReferenceDisplayPdev(NULL, NULL);
    PW32K_DC Dc;

    PAGED_CODE();

    Dc = W32kCreateDc(Kind, Pdev, W32K_DC_FOLLOWS_PRIMARY, Public, Handle);
    if (Pdev != NULL)
        W32kDereferencePdev(Pdev);
    return Dc;
}

PW32K_DC
W32kReferenceDc(
    _In_opt_ HDC Handle)
{
    PW32K_GDI_OBJECT Object;
    ULONG Type = W32K_GDI_HANDLE_TYPE(Handle);

    if (Type != W32kGdiTypeDc && Type != W32kGdiTypeEnhMetaDc)
        return NULL;
    Object = W32kReferenceGdiHandle(Handle, (W32K_GDI_TYPE)Type);
    return Object != NULL ? CONTAINING_RECORD(Object, W32K_DC, Header) : NULL;
}

static
VOID
W32kSetDcFont(
    _Inout_ PW32K_DC Dc,
    _In_ PW32K_GDI_FONT Font)
{
    ASSERT(Font != NULL);

    Dc->Font = Font;
    if (Dc->FontState.RealizedFor != Font)
        Dc->FontState.RealizedFor = NULL;
}

PW32K_DC
W32kLockDcQuiet(
    _In_opt_ HDC Handle)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);

    if (Dc == NULL)
        return NULL;
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    if (Dc->Flags & W32K_DC_DISABLED)
    {
        ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
        KeLeaveCriticalRegion();
        W32kDereferenceGdiObject(Dc);
        return NULL;
    }
    W32kDcEnterMode(Dc);
    W32kDcFollowDesktop(Dc);
    return Dc;
}

PW32K_DC
W32kLockDc(
    _In_opt_ HDC Handle)
{
    PW32K_DC Dc = W32kLockDcQuiet(Handle);

    if (Dc == NULL)
        W32kSetLastError(ERROR_INVALID_HANDLE);
    return Dc;
}

BOOLEAN
W32kIsDisplayDc(
    _In_opt_ HDC Handle,
    _Out_ PBOOLEAN Screen)
{
    PW32K_DC Dc = W32kLockDcQuiet(Handle);
    BOOLEAN Display;

    *Screen = FALSE;
    if (Dc == NULL)
        return FALSE;
    Display = Dc->Kind == W32kDcDisplay;
    /* After a display change the DC holds the old primary surface until it is next locked to draw */
    *Screen = Display && Dc->Pdev != NULL && Dc->Surface != NULL && Dc->Redirection == NULL;
    W32kUnlockDc(Dc);
    return Display;
}

BOOLEAN
W32kDcPointToSurface(
    _In_ HDC Handle,
    _Inout_ PPOINT Point)
{
    PW32K_DC Dc = W32kLockDcQuiet(Handle);
    W32K_DC_ATTR Attr;

    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    W32kDcLogicalToDevice(&Attr, &Dc->World, Point, 1);
    Point->x += Dc->Origin.x;
    Point->y += Dc->Origin.y;
    W32kUnlockDc(Dc);
    return TRUE;
}

static
BOOLEAN
W32kLockReferencedDc(
    _In_ PW32K_DC Dc)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    if (Dc->Flags & W32K_DC_DISABLED)
    {
        ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
        KeLeaveCriticalRegion();
        return FALSE;
    }
    W32kDcEnterMode(Dc);
    return TRUE;
}

BOOLEAN
W32kLockDcPair(
    _In_ HDC TargetHandle,
    _In_ HDC SourceHandle,
    _Out_ PW32K_DC *Target,
    _Out_ PW32K_DC *Source)
{
    PW32K_DC First, Second;

    *Target = NULL;
    *Source = NULL;
    First = W32kReferenceDc(TargetHandle);
    Second = W32kReferenceDc(SourceHandle);
    if (First == NULL || Second == NULL)
    {
        if (First != NULL)
            W32kDereferenceGdiObject(First);
        if (Second != NULL)
            W32kDereferenceGdiObject(Second);
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (First == Second)
    {
        W32kDereferenceGdiObject(Second);
        if (!W32kLockReferencedDc(First))
        {
            W32kDereferenceGdiObject(First);
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        *Target = First;
        *Source = First;
        return TRUE;
    }
    if ((ULONG_PTR)First > (ULONG_PTR)Second)
    {
        if (!W32kLockReferencedDc(Second))
        {
            W32kDereferenceGdiObject(First);
            W32kDereferenceGdiObject(Second);
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        if (!W32kLockReferencedDc(First))
        {
            W32kUnlockDc(Second);
            W32kDereferenceGdiObject(First);
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }
    else
    {
        if (!W32kLockReferencedDc(First))
        {
            W32kDereferenceGdiObject(First);
            W32kDereferenceGdiObject(Second);
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        if (!W32kLockReferencedDc(Second))
        {
            W32kUnlockDc(First);
            W32kDereferenceGdiObject(Second);
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }
    *Target = First;
    *Source = Second;
    return TRUE;
}

VOID
W32kUnlockDcPair(
    _In_ PW32K_DC Target,
    _In_ PW32K_DC Source)
{
    if (Source != Target)
        W32kUnlockDc(Source);
    W32kUnlockDc(Target);
}

VOID
W32kUnlockDc(
    _In_ PW32K_DC Dc)
{
    if (Dc->Flags & W32K_DC_MODE_LOCKED)
    {
        Dc->Flags &= ~W32K_DC_MODE_LOCKED;
        W32kReleaseDynamicModeChangeLockShared();
    }
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();
    W32kDereferenceGdiObject(Dc);
}

static
VOID
W32kSetDcVisibleRegionLocked(
    _Inout_ PW32K_DC Dc,
    _In_opt_ const W32K_RGN *Vis,
    _In_ const RECT *Device)
{
    W32K_DC_ATTR Attr;

    ASSERT(Dc->Lock != 0);

    if (Vis == NULL || !W32kRgnCopy(&Dc->Vis, Vis))
        W32kRgnSetRect(&Dc->Vis, 0, 0, 0, 0);
    Dc->Origin.x = Device->left;
    Dc->Origin.y = Device->top;
    Dc->RaoDirty = TRUE;
    W32kDcReadAttr(Dc, &Attr);
    Attr.VisRect = *Device;
    W32kDcWriteAttr(Dc, &Attr);
}

VOID
W32kSetDcVisibleRegion(
    _Inout_ PW32K_DC Dc,
    _In_opt_ const W32K_RGN *Vis,
    _In_ const RECT *Device)
{
    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kSetDcVisibleRegionLocked(Dc, Vis, Device);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();
    InterlockedIncrement(&W32kVisRgnUniqueness);
}

VOID
W32kRedirectDc(
    _Inout_ PW32K_DC Dc,
    _In_opt_ PW32K_SURFACE Surface,
    _In_opt_ const W32K_RGN *Vis,
    _In_ const RECT *Device,
    _In_ POINT ScreenOffset)
{
    PW32K_SURFACE Referenced = NULL;
    PW32K_SURFACE Previous;

    PAGED_CODE();
    ASSERT(Dc->Kind == W32kDcDisplay);

    if (Surface != NULL)
    {
        Referenced = W32kReferenceGdiHandle(Surface->Header.Handle, W32kGdiTypeSurface);
        ASSERT(Referenced == NULL || Referenced == Surface);
        if (Referenced == NULL)
            Vis = NULL;
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    Previous = Dc->Redirection;
    Dc->Redirection = Referenced;
    if (Referenced != NULL)
    {
        Dc->Surface = Referenced;
    }
    else if (Previous != NULL)
    {
        Dc->Surface = NULL;
        if (Dc->Pdev != NULL)
        {
            W32kAcquireDynamicModeChangeLockShared();
            Dc->Surface = Dc->Pdev->PrimarySurface;
            Dc->ModeGeneration = Dc->Pdev->ModeGeneration;
            W32kReleaseDynamicModeChangeLockShared();
        }
    }
    W32kSetDcVisibleRegionLocked(Dc, Vis, Device);
    Dc->ScreenOffset = ScreenOffset;
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();
    InterlockedIncrement(&W32kVisRgnUniqueness);

    if (Previous != NULL)
        W32kDereferenceGdiObject(Previous);
}

BOOLEAN
W32kIsDcRedirectedTo(
    _In_ PW32K_DC Dc,
    _In_ PW32K_SURFACE Surface)
{
    return Dc->Redirection == Surface;
}

VOID
W32kSetDcLayout(
    _Inout_ PW32K_DC Dc,
    _In_ DWORD Layout)
{
    W32K_DC_ATTR Attr;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kDcReadAttr(Dc, &Attr);
    if (Attr.Layout != Layout)
    {
        Attr.Layout = Layout;
        if (Layout & LAYOUT_RTL)
            Attr.MapMode = MM_ANISOTROPIC;
        W32kDcWriteAttr(Dc, &Attr);
    }
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();
}

VOID
W32kEnableDc(
    _Inout_ PW32K_DC Dc,
    _In_ BOOLEAN Enable)
{
    W32K_DC_ATTR Attr;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    if (Enable)
        Dc->Flags &= ~W32K_DC_DISABLED;
    else
        Dc->Flags |= W32K_DC_DISABLED;
    W32kDcReadAttr(Dc, &Attr);
    Attr.Disabled = Enable ? 0 : 1;
    W32kDcWriteAttr(Dc, &Attr);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();
}

BOOLEAN
W32kSetDcOwner(
    _Inout_ PW32K_DC Dc,
    _In_ BOOLEAN Current)
{
    PW32K_GDI_PROCESS GdiProcess = NULL;
    PW32K_DC_ATTR UserAttr = NULL;
    PW32K_GDI_PROCESS OldOwner;
    PW32K_DC_ATTR OldAttr;
    W32K_DC_ATTR Attr;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Current)
    {
        GdiProcess = W32kCurrentGdiProcess();
        if (GdiProcess == NULL)
            return FALSE;
        if (Dc->AttrOwner == GdiProcess)
            return TRUE;
        UserAttr = W32kAllocateDcAttr(GdiProcess);
        if (UserAttr == NULL)
            return FALSE;
    }
    else if (Dc->AttrOwner == NULL)
    {
        return TRUE;
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kDcReadAttr(Dc, &Attr);
    OldOwner = Dc->AttrOwner;
    OldAttr = Dc->Attr;
    if (UserAttr != NULL)
    {
        InterlockedIncrement(&GdiProcess->References);
        Dc->AttrOwner = GdiProcess;
        Dc->Attr = UserAttr;
    }
    else
    {
        Dc->AttrOwner = NULL;
        Dc->Attr = &Dc->KernelAttr;
    }
    W32kSetGdiOwner(Dc, Current ? PsGetCurrentProcessId() : NULL);
    W32kDcWriteAttr(Dc, &Attr);
    W32kSetGdiUserPointer(Dc, UserAttr);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();

    if (OldOwner != NULL)
    {
        ASSERT(OldAttr != &Dc->KernelAttr);
        if (!OldOwner->Exited)
            W32kFreeDcAttr(OldOwner, OldAttr);
        W32kReleaseGdiProcess(OldOwner);
    }
    return TRUE;
}

const W32K_RGN *
W32kDcClipRegion(
    _Inout_ PW32K_DC Dc)
{
    W32K_RGN Shifted;

    if (!Dc->RaoDirty)
        return &Dc->Rao;

    if (!W32kRgnCopy(&Dc->Rao, &Dc->Vis))
        W32kRgnSetRect(&Dc->Rao, 0, 0, 0, 0);
    W32kRgnInitialize(&Shifted);
    if (Dc->HasClip && W32kRgnCopy(&Shifted, &Dc->Clip))
    {
        W32kRgnOffset(&Shifted, Dc->Origin.x, Dc->Origin.y);
        if (!W32kRgnCombine(&Dc->Rao, &Dc->Rao, &Shifted, RGN_AND))
            W32kRgnSetRect(&Dc->Rao, 0, 0, 0, 0);
    }
    if (Dc->HasMeta && W32kRgnCopy(&Shifted, &Dc->Meta))
    {
        W32kRgnOffset(&Shifted, Dc->Origin.x, Dc->Origin.y);
        if (!W32kRgnCombine(&Dc->Rao, &Dc->Rao, &Shifted, RGN_AND))
            W32kRgnSetRect(&Dc->Rao, 0, 0, 0, 0);
    }
    W32kRgnFree(&Shifted);
    Dc->RaoDirty = FALSE;
    return &Dc->Rao;
}

static
LONG
W32kScale(
    _In_ LONG Value,
    _In_ LONG Numerator,
    _In_ LONG Denominator)
{
    LONGLONG Product, Divisor, Quotient, Remainder;

    if (Denominator == 0)
        return Value;
    Product = (LONGLONG)Value * Numerator;
    Divisor = Denominator;
    if (Divisor < 0)
    {
        Product = -Product;
        Divisor = -Divisor;
    }
    Quotient = Product / Divisor;
    Remainder = Product % Divisor;
    if (Remainder < 0)
    {
        Remainder += Divisor;
        Quotient--;
    }
    ASSERT(Remainder >= 0 && Remainder < Divisor);
    if (2 * Remainder >= Divisor)
        Quotient++;
    return (LONG)Quotient;
}

VOID
W32kDcLogicalToDevice(
    _In_ const W32K_DC_ATTR *Attr,
    _In_opt_ const XFORM *World,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    XFORM Page, Full;
    ULONG Index;
    LONG Height;

    if (!W32kXformIsIdentity(World) || (Attr->Layout & LAYOUT_RTL))
    {
        W32kXformPageToDevice(Attr, &Page);
        W32kXformCombine(&Full, World, &Page);
        W32kXformPoints(&Full, Points, Count);
        return;
    }
    Height = W32kXformViewportHeight(Attr);
    for (Index = 0; Index < Count; Index++)
    {
        Points[Index].x = W32kScale(Points[Index].x - Attr->WindowOrigin.x, Attr->ViewportExtent.cx,
                                    Attr->WindowExtent.cx) + Attr->ViewportOrigin.x;
        Points[Index].y = W32kScale(Points[Index].y - Attr->WindowOrigin.y, Height,
                                    Attr->WindowExtent.cy) + Attr->ViewportOrigin.y;
    }
}

VOID
W32kDcLogicalToDeviceFix(
    _In_ const W32K_DC_ATTR *Attr,
    _In_opt_ const XFORM *World,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    XFORM Page, Full;

    W32kXformPageToDevice(Attr, &Page);
    if (W32kXformIsIdentity(World))
        Full = Page;
    else
        W32kXformCombine(&Full, World, &Page);
    W32kXformPointsFix(&Full, Points, Count);
}

static
LONG
W32kDcMirroredToLogical(
    _In_ const W32K_DC_ATTR *Attr,
    _In_ LONG X)
{
    double Scale = (double)Attr->WindowExtent.cx / (double)Attr->ViewportExtent.cx;
    double Origin = (double)(W32kXformMirrorOrigin(Attr) + Attr->WindowOrigin.x) - Scale * Attr->ViewportOrigin.x;
    double Part = -Scale * X;

    /* The distance and the origin are rounded one after the other */
    return (LONG)(W32kXformFloor(Origin + 0.5) + (Part < 0 ? -(LONGLONG)(0.5 - Part) : (LONGLONG)(Part + 0.5)));
}

BOOLEAN
W32kDcDeviceToLogical(
    _In_ const W32K_DC_ATTR *Attr,
    _In_opt_ const XFORM *World,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    XFORM Page, Full, Inverse;
    ULONG Index;
    LONG Height;

    if (!W32kXformIsIdentity(World))
    {
        W32kXformPageToDevice(Attr, &Page);
        W32kXformCombine(&Full, World, &Page);
        if (!W32kXformInvert(&Full, &Inverse))
            return FALSE;
        W32kXformPoints(&Inverse, Points, Count);
        return TRUE;
    }
    Height = W32kXformViewportHeight(Attr);
    if (Attr->ViewportExtent.cx == 0 || Height == 0)
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        Points[Index].x = (Attr->Layout & LAYOUT_RTL) ?
                          W32kDcMirroredToLogical(Attr, Points[Index].x) :
                          W32kScale(Points[Index].x - Attr->ViewportOrigin.x, Attr->WindowExtent.cx,
                                    Attr->ViewportExtent.cx) + Attr->WindowOrigin.x;
        Points[Index].y = W32kScale(Points[Index].y - Attr->ViewportOrigin.y, Attr->WindowExtent.cy,
                                    Height) + Attr->WindowOrigin.y;
    }
    return TRUE;
}

static
VOID
W32kDcLogicalRectToDevice(
    _In_ const W32K_DC_ATTR *Attr,
    _In_opt_ const XFORM *World,
    _Inout_ PRECT Rect)
{
    POINT Points[2];
    LONG Swap;

    Points[0].x = Rect->left;
    Points[0].y = Rect->top;
    Points[1].x = Rect->right;
    Points[1].y = Rect->bottom;
    W32kDcLogicalToDevice(Attr, World, Points, 2);
    Rect->left = Points[0].x;
    Rect->top = Points[0].y;
    Rect->right = Points[1].x;
    Rect->bottom = Points[1].y;
    if (Rect->left > Rect->right)
    {
        Swap = Rect->left;
        Rect->left = Rect->right;
        Rect->right = Swap;
    }
    if (Rect->top > Rect->bottom)
    {
        Swap = Rect->top;
        Rect->top = Rect->bottom;
        Rect->bottom = Swap;
    }
    if (Attr->Layout & LAYOUT_RTL)
    {
        Rect->left++;
        Rect->right++;
    }
}

HGDIOBJ
W32kStockAwareHandle(
    _In_ PW32K_GDI_OBJECT Object)
{
    PW32K_GDI_OBJECT Stock;
    ULONG Index = W32K_GDI_HANDLE_INDEX(Object->Handle);

    if (Index >= W32K_GDI_FIRST_STOCK_HANDLE && Index < W32K_GDI_FIRST_STOCK_HANDLE + W32K_GDI_STOCK_COUNT)
    {
        Stock = W32kGetStockGdiObject(Index - W32K_GDI_FIRST_STOCK_HANDLE);
        if (Stock != NULL)
        {
            W32kDereferenceGdiObject(Stock);
            if (Stock == Object)
                return (HGDIOBJ)((ULONG_PTR)Object->Handle | W32K_GDI_HANDLE_STOCK);
        }
    }
    return Object->Handle;
}

HDC
APIENTRY
NtGdiCreateCompatibleDC(
    _In_opt_ HDC Handle)
{
    PW32K_PDEV Pdev = NULL;
    PW32K_PRINTER_PDEV Printer = NULL;
    PW32K_DC Source, Dc;
    W32K_DC_ATTR Attr;
    ULONG Follows = 0;
    DWORD Layout = 0;
    HDC Result;

    if (Handle != NULL)
    {
        Source = W32kLockDcQuiet(Handle);
        if (Source == NULL)
            return NULL;
        Pdev = Source->Pdev;
        Printer = Source->Printer;
        if (Printer != NULL)
            InterlockedIncrement(&Printer->References);
        if (Pdev != NULL)
            W32kReferencePdev(Pdev);
        Follows = Source->Flags & W32K_DC_FOLLOWS_PRIMARY;
        W32kDcReadAttr(Source, &Attr);
        Layout = Attr.Layout;
        W32kUnlockDc(Source);
        Dc = W32kCreateDc(W32kDcMemory, Pdev, Follows, FALSE, &Result);
        if (Pdev != NULL)
            W32kDereferencePdev(Pdev);
    }
    else
    {
        Dc = W32kCreatePrimaryDc(W32kDcMemory, FALSE, &Result);
    }
    if (Dc == NULL)
    {
        W32kReleasePrinterPdev(Printer);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Dc->Printer = Printer;
    if (Layout & LAYOUT_RTL)
        W32kSetDcLayout(Dc, Layout);
    W32kDereferenceGdiObject(Dc);
    return Result;
}

static
PW32K_PRINTER_PDEV
W32kCapturePrinterPdev(
    _In_ const GDIINFO *UserInfo)
{
    GDIINFO Info;
    BOOLEAN Captured = FALSE;
    PW32K_PRINTER_PDEV Printer;

    RtlZeroMemory(&Info, sizeof(Info));
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, W32K_PRINTER_INFO_SIZE, sizeof(ULONG));
        RtlCopyMemory(&Info, UserInfo, W32K_PRINTER_INFO_SIZE);
        Captured = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
    if (!Captured || Info.ulTechnology != DT_RASPRINTER ||
        !Info.ulHorzRes || Info.ulHorzRes > MAXLONG ||
        !Info.ulVertRes || Info.ulVertRes > MAXLONG ||
        !Info.ulHorzSize || Info.ulHorzSize > MAXLONG / 1000 ||
        !Info.ulVertSize || Info.ulVertSize > MAXLONG / 1000 ||
        !Info.ulLogPixelsX || Info.ulLogPixelsX > MAXLONG ||
        !Info.ulLogPixelsY || Info.ulLogPixelsY > MAXLONG ||
        Info.cPlanes != 1 || Info.cBitsPixel != 24)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Printer = ExAllocatePoolWithTag(PagedPool, sizeof(*Printer), W32K_TAG_GDIFULL);
    if (Printer == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Printer->References = 1;
    Printer->Info = Info;
    return Printer;
}

static
HDC
W32kOpenPrinterDc(
    _In_ ULONG Type,
    _In_ const GDIINFO *UserInfo)
{
    PW32K_PRINTER_PDEV Printer;
    PW32K_DC Dc;
    HDC Handle;

    Printer = W32kCapturePrinterPdev(UserInfo);
    if (Printer == NULL)
        return NULL;

    Dc = W32kCreateDc(Type == W32K_OPEN_DC_PRINTER ? W32kDcPrinter : W32kDcInfo,
                     NULL, 0, FALSE, &Handle);
    if (Dc == NULL)
    {
        W32kReleasePrinterPdev(Printer);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Dc->Printer = Printer;
    W32kDereferenceGdiObject(Dc);
    return Handle;
}

static
BOOLEAN
W32kResetDcState(
    _Inout_ PW32K_DC Dc,
    _In_ BOOLEAN ResetPrinter);

static
BOOL
W32kPreparePrinterReset(
    _In_ HDC Handle,
    _In_ const GDIINFO *UserInfo)
{
    PW32K_PRINTER_PDEV Printer;
    PW32K_DC Dc;

    Printer = W32kCapturePrinterPdev(UserInfo);
    if (Printer == NULL)
        return FALSE;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kReleasePrinterPdev(Printer);
        return FALSE;
    }
    if (Dc->Header.OwnerProcessId != PsGetCurrentProcessId() || Dc->Printer == NULL ||
        (Dc->Kind != W32kDcPrinter && Dc->Kind != W32kDcInfo) ||
        Dc->ResetPrinter != NULL || Dc->PrintPageOpen || Dc->PrintAborted)
    {
        W32kUnlockDc(Dc);
        W32kReleasePrinterPdev(Printer);
        W32kSetLastError(ERROR_INVALID_PRINTER_STATE);
        return FALSE;
    }

    ASSERT(Dc->ResetSurface == NULL);
    Dc->ResetPrinter = Printer;
    W32kUnlockDc(Dc);
    return TRUE;
}

static
BOOL
W32kCancelPrinterReset(
    _In_ HDC Handle)
{
    PW32K_PRINTER_PDEV Printer;
    PW32K_SURFACE Surface;
    PW32K_DC Dc = W32kLockDc(Handle);

    if (Dc == NULL)
        return FALSE;
    if (Dc->Header.OwnerProcessId != PsGetCurrentProcessId() || Dc->ResetPrinter == NULL)
    {
        W32kUnlockDc(Dc);
        return FALSE;
    }
    Printer = Dc->ResetPrinter;
    Surface = Dc->ResetSurface;
    Dc->ResetPrinter = NULL;
    Dc->ResetSurface = NULL;
    if (Surface != NULL)
        InterlockedExchangePointer((PVOID volatile *)&Surface->PrinterDc, NULL);
    W32kUnlockDc(Dc);

    if (Surface != NULL)
        W32kDereferenceGdiObject(Surface);
    W32kReleasePrinterPdev(Printer);
    return TRUE;
}

BOOL
W32kAssociatePrinterSurface(
    _In_ HDC Handle,
    _In_ HSURF SurfaceHandle,
    _In_ FLONG Hooks)
{
    PW32K_SURFACE Surface;
    PW32K_DC Dc;
    BOOL Result = FALSE;

    PAGED_CODE();
    /* This path uses the engine's software rendering, without user drawing hooks. */
    if (Hooks != 0)
        return FALSE;

    Surface = W32kReferenceGdiHandle((HANDLE)SurfaceHandle, W32kGdiTypeSurface);
    if (Surface == NULL)
        return FALSE;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc != NULL)
    {
        BOOLEAN Reset = Dc->ResetPrinter != NULL;
        PW32K_PRINTER_PDEV Printer = Reset ? Dc->ResetPrinter : Dc->Printer;
        PW32K_SURFACE *Target = Reset ? &Dc->ResetSurface : &Dc->Surface;

        if ((Dc->Kind == W32kDcPrinter || (Reset && Dc->Kind == W32kDcInfo)) &&
            Dc->Header.OwnerProcessId == PsGetCurrentProcessId() && Printer != NULL && *Target == NULL &&
            Surface->Header.OwnerProcessId == PsGetCurrentProcessId() &&
            Surface->SurfObj.iType == STYPE_BITMAP &&
            Surface->SurfObj.iBitmapFormat == BMF_24BPP &&
            Surface->SharedBitmap.Process == PsGetCurrentProcess() &&
            (Surface->SurfObj.fjBitmap & BMF_TOPDOWN) &&
            Surface->SurfObj.sizlBitmap.cx == (LONG)Printer->Info.ulHorzRes &&
            Surface->SurfObj.sizlBitmap.cy == (LONG)Printer->Info.ulVertRes &&
            InterlockedCompareExchangePointer((PVOID volatile *)&Surface->PrinterDc, Handle, NULL) == NULL)
        {
            *Target = Surface;
            if (!Reset)
            {
                W32K_DC_ATTR Attr;

                W32kDcResetVisible(Dc);
                W32kDcReadAttr(Dc, &Attr);
                Attr.VisRect = Dc->Vis.Extents;
                W32kDcWriteAttr(Dc, &Attr);
            }
            Result = TRUE;
        }
        W32kUnlockDc(Dc);
    }
    if (!Result)
        W32kDereferenceGdiObject(Surface);
    return Result;
}

static
BOOL
W32kQueryPrinterSurface(
    _In_ HDC Handle,
    _Out_ W32K_PRINTER_SURFACE *UserSurface,
    _In_ BOOLEAN Reset)
{
    W32K_PRINTER_SURFACE Info;
    PW32K_SURFACE Surface;
    PW32K_DC Dc;
    BOOL Result = FALSE;

    PAGED_CODE();

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return FALSE;
    Surface = Reset ? Dc->ResetSurface : Dc->Surface;
    if ((!Reset && Dc->Kind != W32kDcPrinter) || Surface == NULL ||
        Surface->SharedBitmap.Process != PsGetCurrentProcess())
    {
        W32kUnlockDc(Dc);
        return FALSE;
    }

    Info.UserBits = (ULONG_PTR)Surface->SharedBitmap.UserView;
    Info.Width = Surface->SurfObj.sizlBitmap.cx;
    Info.Height = Surface->SurfObj.sizlBitmap.cy;
    Info.Stride = Surface->SurfObj.lDelta;
    Info.Bytes = Surface->SurfObj.cjBits;

    _SEH2_TRY
    {
        ProbeForWrite(UserSurface, sizeof(Info), sizeof(ULONG));
        *UserSurface = Info;
        Result = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    W32kUnlockDc(Dc);
    return Result;
}

HDC
APIENTRY
NtGdiOpenDCW(
    _In_opt_ PUNICODE_STRING Device,
    _In_opt_ DEVMODEW *DevMode,
    _In_opt_ PUNICODE_STRING LogicalAddress,
    _In_ ULONG Type,
    _In_ BOOL Display,
    _In_ BOOL SkipRedirection,
    _In_opt_ HANDLE Spool,
    _In_opt_ PVOID DriverInfo,
    _Out_opt_ PVOID UserModePdev)
{
    WCHAR Buffer[CCHDEVICENAME];
    UNICODE_STRING Local, Name;
    W32K_DC_KIND Kind;
    BOOLEAN Follows;
    PW32K_PDEV Pdev;
    PW32K_DC Dc;
    HDC Result;
    BOOLEAN Captured = TRUE;

    UNREFERENCED_PARAMETER(DevMode);
    UNREFERENCED_PARAMETER(LogicalAddress);
    UNREFERENCED_PARAMETER(UserModePdev);

    if (!Display && (Type == W32K_QUERY_DC_PRINTER_SURFACE || Type == W32K_QUERY_DC_RESET_SURFACE))
        return W32kQueryPrinterSurface((HDC)Spool, DriverInfo, Type == W32K_QUERY_DC_RESET_SURFACE) ? (HDC)Spool : NULL;
    if (!Display && Type == W32K_PREPARE_DC_PRINTER_RESET)
        return W32kPreparePrinterReset((HDC)Spool, DriverInfo) ? (HDC)Spool : NULL;
    if (!Display && Type == W32K_CANCEL_DC_PRINTER_RESET)
        return W32kCancelPrinterReset((HDC)Spool) ? (HDC)Spool : NULL;
    if (!Display && Type == W32K_COMMIT_DC_PRINTER_RESET)
    {
        Dc = W32kReferenceDc((HDC)Spool);
        if (Dc == NULL)
            return NULL;
        Result = W32kResetDcState(Dc, TRUE) ? (HDC)Spool : NULL;
        W32kDereferenceGdiObject(Dc);
        return Result;
    }
    if (!Display && (Type == W32K_OPEN_DC_PRINTER || Type == W32K_OPEN_DC_PRINTER_INFO))
        return W32kOpenPrinterDc(Type, DriverInfo);
    /* TODO: a DC that skips the redirection of its window once redirection surfaces exist */
    UNREFERENCED_PARAMETER(SkipRedirection);
    if (Device == NULL && Type > W32K_OPEN_DC_INFO)
        return NULL;

    RtlZeroMemory(&Name, sizeof(Name));
    if (Device != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Device, sizeof(*Device), sizeof(ULONG_PTR));
            Local = *Device;
            if (Local.Length > sizeof(Buffer) || (Local.Length & 1))
                ExRaiseStatus(STATUS_INVALID_PARAMETER);
            ProbeForRead(Local.Buffer, Local.Length, sizeof(WCHAR));
            RtlCopyMemory(Buffer, Local.Buffer, Local.Length);
            Name.Buffer = Buffer;
            Name.Length = Local.Length;
            Name.MaximumLength = sizeof(Buffer);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Captured = FALSE;
        }
        _SEH2_END;
        if (!Captured)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
    }

    /* FIXME: the DISPLAY DC covers the primary display, not the whole virtual screen */
    Pdev = W32kReferenceDisplayPdev(Device != NULL ? &Name : NULL, &Follows);
    if (Pdev == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Device != NULL || Type == W32K_OPEN_DC_DIRECT)
        Kind = W32kDcDisplay;
    else if (Type == W32K_OPEN_DC_MEMORY)
        Kind = W32kDcMemory;
    else
        Kind = W32kDcInfo;
    Dc = W32kCreateDc(Kind, Pdev, Follows ? W32K_DC_FOLLOWS_PRIMARY : 0, FALSE, &Result);
    W32kDereferencePdev(Pdev);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (Kind == W32kDcDisplay && W32kGetCurrentThread() != NULL)
        Dc->Desktop = W32kGetCurrentThread()->Desktop;
    W32kDereferenceGdiObject(Dc);
    return Result;
}

HDC
APIENTRY
NtGdiCreateMetafileDC(
    _In_opt_ HDC Reference)
{
    W32K_RGN Visible;
    PW32K_PDEV Pdev;
    PW32K_PRINTER_PDEV Printer = NULL;
    const GDIINFO *Info;
    BOOLEAN Follows = TRUE;
    RECT Device;
    PW32K_DC Dc;
    HDC Result;

    if (Reference != NULL)
    {
        Dc = W32kLockDc(Reference);
        if (Dc == NULL)
            return NULL;
        /* FIXME: the device capabilities come from the device of the reference DC, not from its selected bitmap */
        Pdev = Dc->Pdev;
        Printer = Dc->Printer;
        if (Printer != NULL)
            InterlockedIncrement(&Printer->References);
        if (Pdev != NULL)
            W32kReferencePdev(Pdev);
        Follows = (Dc->Flags & W32K_DC_FOLLOWS_PRIMARY) != 0;
        W32kUnlockDc(Dc);
    }
    else
    {
        Pdev = W32kReferenceDisplayPdev(NULL, NULL);
    }
    if (Pdev == NULL && Printer == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Dc = W32kCreateDcOfType(W32kDcInfo, W32kGdiTypeEnhMetaDc, Pdev, Follows ? W32K_DC_FOLLOWS_PRIMARY : 0, FALSE, &Result);
    if (Dc == NULL)
    {
        W32kReleasePrinterPdev(Printer);
        if (Pdev != NULL)
            W32kDereferencePdev(Pdev);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Dc->Printer = Printer;
    Info = W32kDcGdiInfo(Dc);
    Device.left = 0;
    Device.top = 0;
    Device.right = (LONG)min(Info->ulHorzRes, (ULONG)MAXLONG);
    Device.bottom = (LONG)min(Info->ulVertRes, (ULONG)MAXLONG);
    if (Pdev != NULL)
        W32kDereferencePdev(Pdev);
    W32kRgnInitialize(&Visible);
    W32kRgnSetRect(&Visible, Device.left, Device.top, Device.right, Device.bottom);
    W32kSetDcVisibleRegion(Dc, &Visible, &Device);
    W32kRgnFree(&Visible);
    W32kDereferenceGdiObject(Dc);
    return Result;
}

DWORD
APIENTRY
NtGdiSetLayout(
    _In_ HDC hdc,
    _In_ LONG wox,
    _In_ DWORD dwLayout)
{
    W32K_DC_ATTR Attr;
    DWORD Previous;
    PW32K_DC Dc;

    /* TODO: the window origin argument; gdi32 passes -1 */
    UNREFERENCED_PARAMETER(wox);
    Dc = W32kLockDc(hdc);
    if (Dc == NULL)
        return GDI_ERROR;
    W32kDcReadAttr(Dc, &Attr);
    Previous = Attr.Layout;
    Attr.Layout = dwLayout;
    if (dwLayout != Previous && (dwLayout & LAYOUT_RTL))
        Attr.MapMode = MM_ANISOTROPIC;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return Previous;
}

BOOL
APIENTRY
NtGdiMakeInfoDC(
    _In_ HDC hdc,
    _In_ BOOL bSet)
{
    PW32K_DC Dc;

    UNREFERENCED_PARAMETER(bSet);
    Dc = W32kLockDcQuiet(hdc);
    if (Dc == NULL)
        return FALSE;
    /* TODO: printer DCs, the only DCs Windows 11 switches to and from information contexts */
    W32kUnlockDc(Dc);
    return FALSE;
}

HGDIOBJ
APIENTRY
NtGdiSelectBrush(
    _In_ HDC Handle,
    _In_ HBRUSH BrushHandle)
{
    PW32K_GDI_BRUSH Brush, Previous;
    HGDIOBJ Result;
    PW32K_DC Dc;

    Brush = W32kReferenceBrush(BrushHandle);
    if (Brush == NULL)
        return NULL;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Brush);
        return NULL;
    }
    Previous = Dc->Brush;
    W32kSelectGdiObject(Brush);
    Dc->Brush = Brush;
    Result = W32kStockAwareHandle(&Previous->Header);
    W32kUnlockDc(Dc);
    W32kUnselectGdiObject(Previous);
    return Result;
}

HGDIOBJ
APIENTRY
NtGdiSelectPen(
    _In_ HDC Handle,
    _In_ HPEN PenHandle)
{
    PW32K_GDI_PEN Pen, Previous;
    HGDIOBJ Result;
    PW32K_DC Dc;

    Pen = W32kReferencePen(PenHandle);
    if (Pen == NULL)
        return NULL;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Pen);
        return NULL;
    }
    Previous = Dc->Pen;
    W32kSelectGdiObject(Pen);
    Dc->Pen = Pen;
    Result = W32kStockAwareHandle(&Previous->Header);
    W32kUnlockDc(Dc);
    W32kUnselectGdiObject(Previous);
    return Result;
}

HGDIOBJ
APIENTRY
NtGdiSelectFont(
    _In_ HDC Handle,
    _In_ HFONT FontHandle)
{
    PW32K_GDI_FONT Font, Previous;
    HGDIOBJ Result;
    PW32K_DC Dc;

    Font = W32kReferenceFont(FontHandle);
    if (Font == NULL)
        return NULL;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Font);
        return NULL;
    }
    Previous = Dc->Font;
    W32kSelectGdiObject(Font);
    W32kSetDcFont(Dc, Font);
    Result = W32kStockAwareHandle(&Previous->Header);
    W32kUnlockDc(Dc);
    W32kUnselectGdiObject(Previous);
    GreSelectFont(Handle, FontHandle);
    return Result;
}

/* Selects a bitmap into a locked memory DC; the DC takes the caller's reference and the caller drops the one of *Previous */
static
BOOLEAN
W32kSelectBitmapLocked(
    _Inout_ PW32K_DC Dc,
    _In_ PW32K_BITMAP Bitmap,
    _Out_ PW32K_BITMAP *Previous)
{
    W32K_DC_ATTR Attr;
    PW32K_BITMAP Replaced;
    ULONG DeviceBits;
    PVOID Selected;

    ASSERT(Dc->Kind == W32kDcMemory);
    ASSERT(Dc->Bitmap != NULL);
    ASSERT(Bitmap != Dc->Bitmap);

    *Previous = NULL;
    DeviceBits = Dc->Pdev != NULL ? Dc->Pdev->GdiInfo.cBitsPixel * Dc->Pdev->GdiInfo.cPlanes : 32;
    /* A display runs at 32 bpp whatever depth it reports, so its DCs take only 1 and 32 bpp DDBs */
    if (W32kDcGetDeviceCaps(Dc, TECHNOLOGY) == DT_RASDISPLAY)
        DeviceBits = 32;
    if (!Bitmap->Dib.Present && Bitmap->Palette == NULL && Bitmap->Info.bmBitsPixel != 1 &&
        Bitmap->Info.bmBitsPixel != DeviceBits)
    {
        return FALSE;
    }
    if (!W32kIsDefaultBitmap(Bitmap))
    {
        Selected = InterlockedCompareExchangePointer((PVOID *)&Bitmap->SelectedDc, Dc->Header.Handle, NULL);
        if (Selected != NULL && Selected != Dc->Header.Handle)
            return FALSE;
    }
    W32kSelectGdiObject(Bitmap);

    Replaced = Dc->Bitmap;
    Dc->Bitmap = Bitmap;
    Dc->Surface = &Bitmap->Surface;
    W32kDcResetVisible(Dc);
    W32kDcReadAttr(Dc, &Attr);
    Attr.VisRect = Dc->Vis.Extents;
    W32kDcWriteAttr(Dc, &Attr);
    *Previous = Replaced;
    return TRUE;
}

HGDIOBJ
APIENTRY
NtGdiSelectBitmap(
    _In_ HDC Handle,
    _In_ HBITMAP BitmapHandle)
{
    PW32K_BITMAP Bitmap, Previous;
    HGDIOBJ Result;
    PW32K_DC Dc;

    Bitmap = W32kReferenceBitmap(BitmapHandle);
    if (Bitmap == NULL)
        return NULL;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    if (Dc->Kind != W32kDcMemory)
    {
        W32kUnlockDc(Dc);
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    if (Bitmap == Dc->Bitmap)
    {
        Result = W32kStockAwareHandle(&Bitmap->Surface.Header);
        W32kUnlockDc(Dc);
        W32kDereferenceGdiObject(Bitmap);
        return Result;
    }
    if (!W32kSelectBitmapLocked(Dc, Bitmap, &Previous))
    {
        W32kUnlockDc(Dc);
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    ASSERT(Previous != NULL);
    if (Dc->HasClip)
    {
        W32kRgnFree(&Dc->Clip);
        Dc->HasClip = FALSE;
    }
    Result = W32kStockAwareHandle(&Previous->Surface.Header);
    W32kUnselectBitmap(Previous, Dc->Header.Handle);
    W32kUnlockDc(Dc);
    return Result;
}

HANDLE
APIENTRY
NtGdiGetDCObject(
    _In_ HDC Handle,
    _In_ INT Type)
{
    PW32K_GDI_OBJECT Object = NULL, Stock = NULL;
    HANDLE Result = NULL;
    PW32K_DC Dc;

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return NULL;
    switch ((ULONG)Type)
    {
        case W32kGdiTypeBrush << 16:
            Object = &Dc->Brush->Header;
            break;
        case W32kGdiTypePen << 16:
        case W32kGdiTypeExtPen << 16:
            Object = &Dc->Pen->Header;
            break;
        case W32kGdiTypeFont << 16:
            Object = &Dc->Font->Header;
            break;
        case W32kGdiTypeBitmap << 16:
            if (Dc->Bitmap != NULL)
                Object = &Dc->Bitmap->Surface.Header;
            else if (Dc->Surface != NULL && Dc->Surface->Header.Handle != NULL)
                Object = &Dc->Surface->Header;
            break;
        case W32kGdiTypePalette << 16:
            Object = &Dc->Palette->Header;
            break;
        case W32kGdiTypeColorSpace << 16:
            if (Dc->ColorSpace != NULL)
                Object = &Dc->ColorSpace->Header;
            else
                Object = Stock = W32kGetStockGdiObject(STOCK_LAST + 1);
            break;
        default:
            break;
    }
    if (Object != NULL)
        Result = W32kStockAwareHandle(Object);
    W32kUnlockDc(Dc);
    if (Stock != NULL)
        W32kDereferenceGdiObject(Stock);
    return Result;
}

static
BOOLEAN
W32kCopyResult(
    _Out_ PVOID Target,
    _In_ const VOID *Source,
    _In_ SIZE_T Size)
{
    BOOLEAN Copied = TRUE;

    _SEH2_TRY
    {
        ProbeForWrite(Target, Size, sizeof(ULONG));
        RtlCopyMemory(Target, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    return Copied;
}

BOOL
APIENTRY
NtGdiGetDCDword(
    _In_ HDC Handle,
    _In_ UINT Method,
    _Out_ PULONG Result)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    ULONG Value;
    BOOL Known = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    switch (Method)
    {
        case 0:
            Value = (ULONG)Attr.ArcDirection;
            break;
        case 1:
            Value = Attr.BackgroundColor;
            break;
        case 2:
            Value = Attr.BackgroundMode;
            break;
        case 3:
            Value = Attr.BrushColor;
            break;
        case 4:
            Value = Attr.PenColor;
            break;
        case 5:
            Value = (ULONG)Attr.GraphicsMode;
            break;
        case 6:
            Value = Attr.Layout;
            break;
        case 7:
            Value = Attr.PolyFillMode;
            break;
        case 8:
            Value = Attr.Rop2;
            break;
        case 9:
            Value = Attr.TextColor;
            break;
        case 10:
            Value = Dc->Kind == W32kDcMemory;
            break;
        case 11:
            /* TODO: OpenGL on DCs */
            Value = FALSE;
            break;
        default:
            Value = 0;
            Known = FALSE;
            break;
    }
    W32kUnlockDc(Dc);
    if (!Known)
        return FALSE;
    return W32kCopyResult(Result, &Value, sizeof(Value));
}

BOOL
APIENTRY
NtGdiGetDCPoint(
    _In_ HDC Handle,
    _In_ UINT Method,
    _Out_ PPOINT Result)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    POINT Value;
    BOOL Known = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    switch (Method)
    {
        case 0:
            Value = Attr.BrushOrigin;
            break;
        case 1:
            Value = Attr.CurrentPosition;
            break;
        case 2:
            Value.x = Dc->Origin.x + Dc->ScreenOffset.x;
            Value.y = Dc->Origin.y + Dc->ScreenOffset.y;
            if (Dc->FrameDpi != 0)
                W32kDpiPointToLogical(&Value, Dc->FrameDpi);
            break;
        case 3:
            Value.x = Attr.ViewportExtent.cx;
            Value.y = Attr.ViewportExtent.cy;
            break;
        default:
            Value.x = Value.y = 0;
            Known = FALSE;
            break;
    }
    W32kUnlockDc(Dc);
    if (!Known)
        return FALSE;
    return W32kCopyResult(Result, &Value, sizeof(Value));
}

static
LONG
W32kDeviceMicrometres(
    _In_ LONG Size)
{
    LONGLONG Micrometres = Size < 0 ? -(LONGLONG)Size : (LONGLONG)Size * 1000;

    ASSERT(Micrometres >= 0);
    return Micrometres > MAXLONG ? MAXLONG : (LONG)Micrometres;
}

static
LONG
W32kMillimetresToMicrometres(
    _In_ LONG Millimetres)
{
    LONGLONG Micrometres = (LONGLONG)Millimetres * 1000;

    if (Micrometres > MAXLONG)
        return MAXLONG;
    if (Micrometres < -(LONGLONG)MAXLONG)
        return -MAXLONG;
    return (LONG)Micrometres;
}

static
LONG
W32kMicrometresToMillimetres(
    _In_ LONG Micrometres)
{
    LONGLONG Magnitude = Micrometres < 0 ? -(LONGLONG)Micrometres : (LONGLONG)Micrometres;

    Magnitude = (Magnitude + 500) / 1000;
    ASSERT(Magnitude <= MAXLONG);
    return Micrometres < 0 ? -(LONG)Magnitude : (LONG)Magnitude;
}

static
VOID
W32kDcMetrics(
    _In_ PW32K_DC Dc,
    _In_ const W32K_DC_ATTR *Attr,
    _Out_ PSIZE Size,
    _Out_ PSIZE Resolution)
{
    const GDIINFO *Info = W32kDcGdiInfo(Dc);

    Size->cx = Size->cy = 0;
    Resolution->cx = Resolution->cy = 1;
    if (Info != NULL)
    {
        Size->cx = W32kDeviceMicrometres((LONG)Info->ulHorzSize);
        Size->cy = W32kDeviceMicrometres((LONG)Info->ulVertSize);
        Resolution->cx = (LONG)Info->ulHorzRes;
        Resolution->cy = (LONG)Info->ulVertRes;
    }
    if (Attr->VirtualResolution.cx != 0 && Attr->VirtualSize.cx != 0)
    {
        *Resolution = Attr->VirtualResolution;
        Size->cx = W32kMillimetresToMicrometres(Attr->VirtualSize.cx);
        Size->cy = W32kMillimetresToMicrometres(Attr->VirtualSize.cy);
    }
}

static
LONG
W32kRoundExtent(
    _In_ double Value)
{
    LONGLONG Result = (LONGLONG)(Value + 0.5);

    if ((double)Result > Value + 0.5)
        Result--;
    return (LONG)Result;
}

static
VOID
W32kFixIsotropic(
    _In_ PW32K_DC Dc,
    _Inout_ PW32K_DC_ATTR Attr)
{
    SIZE Size, Resolution;
    double X, Y;

    ASSERT(Attr->MapMode == MM_ISOTROPIC);
    W32kDcMetrics(Dc, Attr, &Size, &Resolution);
    if (Attr->WindowExtent.cx == 0 || Attr->WindowExtent.cy == 0 || Resolution.cx == 0 || Resolution.cy == 0)
        return;
    X = (double)Attr->ViewportExtent.cx * Size.cx / ((double)Resolution.cx * Attr->WindowExtent.cx);
    Y = (double)Attr->ViewportExtent.cy * Size.cy / ((double)Resolution.cy * Attr->WindowExtent.cy);
    X = X < 0 ? -X : X;
    Y = Y < 0 ? -Y : Y;
    if (X > Y)
        Attr->ViewportExtent.cx = W32kRoundExtent(Attr->ViewportExtent.cx * Y / X);
    else if (Y > X)
        Attr->ViewportExtent.cy = W32kRoundExtent(Attr->ViewportExtent.cy * X / Y);
}

static
VOID
W32kSetMapMode(
    _Inout_ PW32K_DC Dc,
    _Inout_ PW32K_DC_ATTR Attr,
    _In_ ULONG Mode)
{
    SIZE Size, Resolution;
    LONG HorzSize, VertSize, HorzRes, VertRes;

    if (Mode == MM_ISOTROPIC && Attr->MapMode == MM_ISOTROPIC)
        return;

    W32kDcMetrics(Dc, Attr, &Size, &Resolution);
    HorzSize = W32kMicrometresToMillimetres(Size.cx);
    VertSize = W32kMicrometresToMillimetres(Size.cy);
    HorzRes = Resolution.cx;
    VertRes = Resolution.cy;

    switch (Mode)
    {
        case MM_TEXT:
            Attr->WindowExtent.cx = Attr->WindowExtent.cy = 1;
            Attr->ViewportExtent.cx = Attr->ViewportExtent.cy = 1;
            break;
        case MM_LOMETRIC:
        case MM_ISOTROPIC:
            Attr->WindowExtent.cx = HorzSize * 10;
            Attr->WindowExtent.cy = VertSize * 10;
            Attr->ViewportExtent.cx = HorzRes;
            Attr->ViewportExtent.cy = -VertRes;
            break;
        case MM_HIMETRIC:
            Attr->WindowExtent.cx = HorzSize * 100;
            Attr->WindowExtent.cy = VertSize * 100;
            Attr->ViewportExtent.cx = HorzRes;
            Attr->ViewportExtent.cy = -VertRes;
            break;
        case MM_LOENGLISH:
            Attr->WindowExtent.cx = W32kScale(HorzSize, 1000, 254);
            Attr->WindowExtent.cy = W32kScale(VertSize, 1000, 254);
            Attr->ViewportExtent.cx = HorzRes;
            Attr->ViewportExtent.cy = -VertRes;
            break;
        case MM_HIENGLISH:
            Attr->WindowExtent.cx = W32kScale(HorzSize, 10000, 254);
            Attr->WindowExtent.cy = W32kScale(VertSize, 10000, 254);
            Attr->ViewportExtent.cx = HorzRes;
            Attr->ViewportExtent.cy = -VertRes;
            break;
        case MM_TWIPS:
            Attr->WindowExtent.cx = W32kScale(HorzSize, 14400, 254);
            Attr->WindowExtent.cy = W32kScale(VertSize, 14400, 254);
            Attr->ViewportExtent.cx = HorzRes;
            Attr->ViewportExtent.cy = -VertRes;
            break;
        case MM_ANISOTROPIC:
            break;
        default:
            return;
    }
    Attr->MapMode = (Attr->Layout & LAYOUT_RTL) ? MM_ANISOTROPIC : (LONG)Mode;
    Dc->IsotropicFitPending = (Attr->MapMode == MM_ISOTROPIC);
}

BOOL
APIENTRY
NtGdiGetAndSetDCDword(
    _In_ HDC Handle,
    _In_ UINT Method,
    _In_ ULONG Value,
    _Out_ PULONG Result)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    ULONG Previous;
    BOOL Valid = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    switch (Method)
    {
        case 8:
            Previous = (ULONG)Attr.MapMode;
            if (Value < MM_MIN || Value > MM_MAX)
            {
                Valid = FALSE;
                break;
            }
            W32kSetMapMode(Dc, &Attr, Value);
            break;
        case 100:
            Previous = Attr.BackgroundColor;
            Attr.BackgroundColor = Value;
            break;
        case 101:
            Previous = Attr.BackgroundMode;
            if (Value != TRANSPARENT && Value != OPAQUE)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                Valid = FALSE;
                break;
            }
            Attr.BackgroundMode = (USHORT)Value;
            break;
        case 102:
            Previous = Attr.TextColor;
            Attr.TextColor = Value;
            break;
        case 103:
            Previous = Attr.BrushColor;
            Attr.BrushColor = Value;
            break;
        case 104:
            Previous = Attr.PenColor;
            Attr.PenColor = Value;
            break;
        case 105:
            Previous = (ULONG)Attr.GraphicsMode;
            if (Value != GM_COMPATIBLE && Value != GM_ADVANCED)
            {
                Valid = FALSE;
                break;
            }
            Attr.GraphicsMode = (LONG)Value;
            break;
        case 106:
            Previous = Attr.Rop2;
            if (Value < R2_BLACK || Value > R2_WHITE)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                Valid = FALSE;
                break;
            }
            Attr.Rop2 = (USHORT)Value;
            break;
        case 107:
            Previous = Attr.TextAlign;
            Attr.TextAlign = (USHORT)Value;
            break;
        default:
            Previous = 0;
            Valid = FALSE;
            break;
    }
    if (Valid)
        W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (!Valid)
        return FALSE;
    return W32kCopyResult(Result, &Previous, sizeof(Previous));
}

BOOL
APIENTRY
NtGdiComputeXformCoefficients(
    _In_ HDC Handle)
{
    PW32K_DC Dc = W32kLockDc(Handle);

    if (Dc == NULL)
        return FALSE;
    Dc->IsotropicFitPending = TRUE;
    /* TODO: cache the transform; it is derived from the attributes on every use */
    W32kUnlockDc(Dc);
    return TRUE;
}

static
BOOL
W32kScaleExtent(
    _In_ HDC Handle,
    _In_ BOOLEAN Viewport,
    _In_ INT XNum,
    _In_ INT XDenom,
    _In_ INT YNum,
    _In_ INT YDenom,
    _Out_opt_ LPSIZE UserSize)
{
    W32K_DC_ATTR Attr;
    PSIZE Extent;
    SIZE Previous;
    BOOL Result = TRUE;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    Extent = Viewport ? &Attr.ViewportExtent : &Attr.WindowExtent;
    Previous = *Extent;
    if (Attr.MapMode == MM_ISOTROPIC || Attr.MapMode == MM_ANISOTROPIC)
    {
        if (XNum == 0 || XDenom == 0 || YNum == 0 || YDenom == 0)
        {
            Result = FALSE;
        }
        else
        {
            Extent->cx = (LONG)(((LONGLONG)Extent->cx * XNum) / XDenom);
            Extent->cy = (LONG)(((LONGLONG)Extent->cy * YNum) / YDenom);
            if (Extent->cx == 0)
                Extent->cx = 1;
            if (Extent->cy == 0)
                Extent->cy = 1;
            if (Attr.MapMode == MM_ISOTROPIC)
                W32kFixIsotropic(Dc, &Attr);
            W32kDcWriteAttr(Dc, &Attr);
        }
    }
    W32kUnlockDc(Dc);

    if (UserSize != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserSize, sizeof(*UserSize), sizeof(ULONG));
            *UserSize = Previous;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

BOOL
APIENTRY
NtGdiScaleViewportExtEx(
    _In_ HDC Handle,
    _In_ INT XNum,
    _In_ INT XDenom,
    _In_ INT YNum,
    _In_ INT YDenom,
    _Out_opt_ LPSIZE Size)
{
    return W32kScaleExtent(Handle, TRUE, XNum, XDenom, YNum, YDenom, Size);
}

BOOL
APIENTRY
NtGdiScaleWindowExtEx(
    _In_ HDC Handle,
    _In_ INT XNum,
    _In_ INT XDenom,
    _In_ INT YNum,
    _In_ INT YDenom,
    _Out_opt_ LPSIZE Size)
{
    return W32kScaleExtent(Handle, FALSE, XNum, XDenom, YNum, YDenom, Size);
}

BOOL
APIENTRY
NtGdiSetVirtualResolution(
    _In_ HDC Handle,
    _In_ INT HorzResolution,
    _In_ INT VertResolution,
    _In_ INT HorzSize,
    _In_ INT VertSize)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    if ((HorzResolution == 0 || VertResolution == 0 || HorzSize == 0 || VertSize == 0) &&
        (HorzResolution != 0 || VertResolution != 0 || HorzSize != 0 || VertSize != 0))
        return FALSE;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    Attr.VirtualResolution.cx = HorzResolution;
    Attr.VirtualResolution.cy = VertResolution;
    Attr.VirtualSize.cx = HorzSize;
    Attr.VirtualSize.cy = VertSize;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return TRUE;
}

BOOL
APIENTRY
NtGdiCancelDC(
    _In_ HDC Handle)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);

    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    /* TODO: abort the drawing or print job another thread runs on the DC */
    W32kDereferenceGdiObject(Dc);
    return TRUE;
}

INT
APIENTRY
NtGdiDescribePixelFormat(
    _In_ HDC Handle,
    _In_ INT Format,
    _In_ UINT Size,
    _Out_writes_bytes_opt_(Size) PPIXELFORMATDESCRIPTOR UserDescriptor)
{
    PW32K_DC Dc;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(UserDescriptor);

    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }
    W32kDereferenceGdiObject(Dc);
    /* TODO: the pixel formats of a display driver (DrvDescribePixelFormat); WDDM display drivers have none and opengl32 describes the ICD and generic formats */
    return 0;
}

BOOL
APIENTRY
NtGdiSwapBuffers(
    _In_ HDC Handle)
{
    PW32K_DC Dc;

    PAGED_CODE();

    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kDereferenceGdiObject(Dc);
    /* TODO: the buffer swap of a display driver (DrvSwapBuffers); WDDM ICDs present through D3DKMT and opengl32 swaps the generic formats */
    /* FIXME: the last error of a DC with no display driver swap stands in until measured */
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

DWORD
APIENTRY
NtGdiInitSpool(VOID)
{
    /* TODO: connect the process to the spooler for print DCs */
    return TRUE;
}

BOOL
APIENTRY
NtGdiGetColorAdjustment(
    _In_ HDC Handle,
    _Out_ PCOLORADJUSTMENT UserAdjustment)
{
    COLORADJUSTMENT Adjustment;
    BOOL Result = TRUE;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    Adjustment = Dc->ColorAdjustment;
    W32kUnlockDc(Dc);

    _SEH2_TRY
    {
        ProbeForWrite(UserAdjustment, sizeof(*UserAdjustment), sizeof(USHORT));
        *UserAdjustment = Adjustment;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;
    return Result;
}

BOOL
APIENTRY
NtGdiSetColorAdjustment(
    _In_ HDC Handle,
    _In_ PCOLORADJUSTMENT UserAdjustment)
{
    COLORADJUSTMENT Adjustment;
    BOOL Captured = TRUE;
    PW32K_DC Dc;

    _SEH2_TRY
    {
        ProbeForRead(UserAdjustment, sizeof(*UserAdjustment), sizeof(USHORT));
        Adjustment = *UserAdjustment;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Captured = FALSE;
    }
    _SEH2_END;
    if (!Captured || !W32kValidColorAdjustment(&Adjustment))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    /* TODO: apply the adjustment to HALFTONE stretches */
    Dc->ColorAdjustment = Adjustment;
    W32kUnlockDc(Dc);
    return TRUE;
}

INT
APIENTRY
NtGdiSaveDC(
    _In_ HDC Handle)
{
    PW32K_DC_SAVE Save;
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    INT Level;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;

    Save = ExAllocatePoolZero(PagedPool, sizeof(*Save), W32K_TAG_GDIFULL);
    if (Save == NULL)
    {
        W32kUnlockDc(Dc);
        return 0;
    }
    W32kRgnInitialize(&Save->Clip);
    W32kRgnInitialize(&Save->Meta);
    if ((Dc->HasClip && !W32kRgnCopy(&Save->Clip, &Dc->Clip)) || (Dc->HasMeta && !W32kRgnCopy(&Save->Meta, &Dc->Meta)))
    {
        W32kRgnFree(&Save->Clip);
        W32kRgnFree(&Save->Meta);
        ExFreePoolWithTag(Save, W32K_TAG_GDIFULL);
        W32kUnlockDc(Dc);
        return 0;
    }

    if (Dc->Path != NULL)
    {
        Save->Path = W32kCopyGdiPath(Dc->Path);
        if (Save->Path == NULL)
        {
            W32kRgnFree(&Save->Clip);
            W32kRgnFree(&Save->Meta);
            ExFreePoolWithTag(Save, W32K_TAG_GDIFULL);
            W32kUnlockDc(Dc);
            return 0;
        }
        Save->PathOpen = Dc->PathOpen;
    }
    W32kDcReadAttr(Dc, &Attr);
    Save->Attr = Attr;
    Save->HasClip = Dc->HasClip;
    Save->HasMeta = Dc->HasMeta;
    Save->Brush = Dc->Brush;
    InterlockedIncrement(&Dc->Brush->Header.References);
    W32kSelectGdiObject(Dc->Brush);
    Save->Pen = Dc->Pen;
    InterlockedIncrement(&Dc->Pen->Header.References);
    W32kSelectGdiObject(Dc->Pen);
    Save->Font = Dc->Font;
    InterlockedIncrement(&Dc->Font->Header.References);
    W32kSelectGdiObject(Dc->Font);
    Save->Palette = Dc->Palette;
    InterlockedIncrement(&Dc->Palette->Header.References);
    W32kSelectGdiObject(Dc->Palette);
    Save->World = Dc->World;
    Save->Bitmap = Dc->Bitmap;
    if (Save->Bitmap != NULL)
    {
        InterlockedIncrement(&Save->Bitmap->Surface.Header.References);
        W32kSelectGdiObject(Save->Bitmap);
    }
    InsertHeadList(&Dc->Saves, &Save->Link);
    Dc->SaveCount++;
    Level = (INT)Dc->SaveCount;
    Attr.SaveLevel = Level;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return Level;
}

static
BOOLEAN
W32kResetDcState(
    _Inout_ PW32K_DC Dc,
    _In_ BOOLEAN ResetPrinter)
{
    PW32K_GDI_BRUSH Brush = W32kReferenceStock(WHITE_BRUSH);
    PW32K_GDI_PEN Pen = W32kReferenceStock(BLACK_PEN);
    PW32K_GDI_FONT Font = W32kReferenceStock(SYSTEM_FONT);
    PW32K_PALETTE Palette = W32kReferenceStock(DEFAULT_PALETTE);
    PW32K_GDI_BRUSH OldBrush;
    PW32K_GDI_PEN OldPen;
    PW32K_GDI_FONT OldFont;
    PW32K_PALETTE OldPalette;
    PW32K_COLORSPACE OldColorSpace;
    PW32K_PRINTER_PDEV OldPrinter = NULL;
    PW32K_SURFACE OldSurface = NULL;
    struct _W32K_GDI_PATH *OldPath;
    W32K_DC_ATTR Attr, Reset;
    LIST_ENTRY Saves;

    PAGED_CODE();
    ASSERT(Brush != NULL);
    ASSERT(Pen != NULL);
    ASSERT(Font != NULL);
    ASSERT(Palette != NULL);

    W32kSelectGdiObject(Brush);
    W32kSelectGdiObject(Pen);
    W32kSelectGdiObject(Font);
    W32kSelectGdiObject(Palette);
    InitializeListHead(&Saves);
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
    W32kDcReadAttr(Dc, &Attr);
    W32kDefaultDcAttr(&Reset, Dc->Header.Handle);
    if (ResetPrinter)
    {
        if (Dc->Header.OwnerProcessId != PsGetCurrentProcessId() || Dc->ResetPrinter == NULL ||
            Dc->ResetSurface == NULL || Dc->PrintPageOpen || Dc->PrintAborted)
        {
            ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
            KeLeaveCriticalRegion();
            W32kDereferenceGdiObject(Brush);
            W32kDereferenceGdiObject(Pen);
            W32kDereferenceGdiObject(Font);
            W32kDereferenceGdiObject(Palette);
            W32kSetLastError(ERROR_INVALID_PRINTER_STATE);
            return FALSE;
        }

        OldPrinter = Dc->Printer;
        OldSurface = Dc->Surface;
        Dc->Printer = Dc->ResetPrinter;
        Dc->Surface = Dc->ResetSurface;
        Dc->ResetPrinter = NULL;
        Dc->ResetSurface = NULL;
        Dc->Kind = W32kDcPrinter;
        if (OldSurface != NULL)
            InterlockedExchangePointer((PVOID volatile *)&OldSurface->PrinterDc, NULL);
        W32kDcResetVisible(Dc);
        Attr.VisRect = Dc->Vis.Extents;
        Reset.Print = Attr.Print;
        Reset.AbortProc = Attr.AbortProc;
    }
    W32kDefaultColorAdjustment(&Dc->ColorAdjustment);
    ASSERT(Dc->Bitmap == NULL);
    Reset.VisRect = Attr.VisRect;
    Reset.Disabled = Attr.Disabled;
    OldBrush = Dc->Brush;
    OldPen = Dc->Pen;
    OldFont = Dc->Font;
    OldPalette = Dc->Palette;
    OldColorSpace = Dc->ColorSpace;
    Dc->ColorSpace = NULL;
    Dc->Brush = Brush;
    Dc->Pen = Pen;
    W32kSetDcFont(Dc, Font);
    Dc->Palette = Palette;
    W32kXformIdentity(&Dc->World);
    if (!IsListEmpty(&Dc->Saves))
    {
        Saves = Dc->Saves;
        Saves.Flink->Blink = &Saves;
        Saves.Blink->Flink = &Saves;
        InitializeListHead(&Dc->Saves);
    }
    Dc->SaveCount = 0;
    Dc->HasClip = FALSE;
    Dc->HasMeta = FALSE;
    W32kRgnSetRect(&Dc->Clip, 0, 0, 0, 0);
    W32kRgnSetRect(&Dc->Meta, 0, 0, 0, 0);
    Dc->RaoDirty = TRUE;
    OldPath = Dc->Path;
    Dc->Path = NULL;
    Dc->PathOpen = FALSE;
    Dc->BoundsEnabled = FALSE;
    W32kResetDcBounds(&Dc->Bounds);
    W32kDcWriteAttr(Dc, &Reset);
    ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
    KeLeaveCriticalRegion();

    W32kFreeGdiPath(OldPath);
    W32kUnselectGdiObject(OldBrush);
    W32kUnselectGdiObject(OldPen);
    W32kUnselectGdiObject(OldFont);
    W32kUnselectGdiObject(OldPalette);
    if (OldColorSpace != NULL)
        W32kDereferenceGdiObject(OldColorSpace);
    while (!IsListEmpty(&Saves))
        W32kFreeSave(CONTAINING_RECORD(RemoveHeadList(&Saves), W32K_DC_SAVE, Link), Dc->Header.Handle);
    if (OldSurface != NULL)
        W32kDereferenceGdiObject(OldSurface);
    W32kReleasePrinterPdev(OldPrinter);
    return TRUE;
}

VOID
W32kResetDc(
    _Inout_ PW32K_DC Dc)
{
    W32kResetDcState(Dc, FALSE);
}

/* Gives a DC the coordinates and the clip region of a new one; the caller saved the DC */
BOOLEAN
W32kResetDcSpace(
    _In_ HDC Handle)
{
    W32K_DC_ATTR Attr, Reset;
    PW32K_DC Dc;

    PAGED_CODE();

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    ASSERT(!IsListEmpty(&Dc->Saves));
    W32kDcReadAttr(Dc, &Attr);
    W32kDefaultDcAttr(&Reset, Handle);
    Attr.GraphicsMode = Reset.GraphicsMode;
    Attr.Layout = Reset.Layout;
    Attr.MapMode = Reset.MapMode;
    Attr.WindowOrigin = Reset.WindowOrigin;
    Attr.WindowExtent = Reset.WindowExtent;
    Attr.ViewportOrigin = Reset.ViewportOrigin;
    Attr.ViewportExtent = Reset.ViewportExtent;
    W32kDcWriteAttr(Dc, &Attr);
    W32kXformIdentity(&Dc->World);
    Dc->HasClip = FALSE;
    Dc->HasMeta = FALSE;
    W32kRgnSetRect(&Dc->Clip, 0, 0, 0, 0);
    W32kRgnSetRect(&Dc->Meta, 0, 0, 0, 0);
    Dc->RaoDirty = TRUE;
    W32kUnlockDc(Dc);
    return TRUE;
}

BOOL
APIENTRY
NtGdiRestoreDC(
    _In_ HDC Handle,
    _In_ INT Level)
{
    PW32K_DC_SAVE Save;
    W32K_DC_ATTR Attr;
    PVOID Previous;
    PW32K_BITMAP Replaced;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (Level < 0)
        Level = (INT)Dc->SaveCount + Level + 1;
    if (Level <= 0 || (ULONG)Level > Dc->SaveCount)
    {
        W32kUnlockDc(Dc);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    while (Dc->SaveCount > (ULONG)Level)
    {
        Save = CONTAINING_RECORD(RemoveHeadList(&Dc->Saves), W32K_DC_SAVE, Link);
        Dc->SaveCount--;
        W32kFreeSave(Save, Dc->Header.Handle);
    }
    ASSERT(!IsListEmpty(&Dc->Saves));
    Save = CONTAINING_RECORD(RemoveHeadList(&Dc->Saves), W32K_DC_SAVE, Link);
    Dc->SaveCount--;

    Attr = Save->Attr;
    Attr.SaveLevel = (LONG)Dc->SaveCount;
    W32kDcWriteAttr(Dc, &Attr);

    Previous = Dc->Brush;
    Dc->Brush = Save->Brush;
    Save->Brush = Previous;
    Previous = Dc->Pen;
    Dc->Pen = Save->Pen;
    Save->Pen = Previous;
    Previous = Dc->Font;
    W32kSetDcFont(Dc, Save->Font);
    Save->Font = Previous;
    Previous = Dc->Palette;
    Dc->Palette = Save->Palette;
    Save->Palette = Previous;
    Dc->World = Save->World;
    if (Dc->Kind == W32kDcMemory && Save->Bitmap != NULL && Save->Bitmap != Dc->Bitmap)
    {
        InterlockedIncrement(&Save->Bitmap->Surface.Header.References);
        if (W32kSelectBitmapLocked(Dc, Save->Bitmap, &Replaced))
            W32kUnselectBitmap(Replaced, Dc->Header.Handle);
        else
            W32kDereferenceGdiObject(Save->Bitmap);
    }

    W32kRgnFree(&Dc->Clip);
    Dc->Clip = Save->Clip;
    Dc->HasClip = Save->HasClip;
    W32kRgnInitialize(&Save->Clip);
    W32kRgnFree(&Dc->Meta);
    Dc->Meta = Save->Meta;
    Dc->HasMeta = Save->HasMeta;
    W32kRgnInitialize(&Save->Meta);
    Previous = Dc->Path;
    Dc->Path = Save->Path;
    Save->Path = Previous;
    Dc->PathOpen = Save->PathOpen;
    Dc->RaoDirty = TRUE;
    W32kFreeSave(Save, Dc->Header.Handle);
    W32kUnlockDc(Dc);
    return TRUE;
}

static
INT
W32kDcClipComplexity(
    _Inout_ PW32K_DC Dc)
{
    W32K_RGN Region;
    INT Result;

    if (!Dc->HasClip)
        return SIMPLEREGION;
    W32kRgnInitialize(&Region);
    if (!W32kRgnCopy(&Region, &Dc->Clip))
        return ERROR;
    Result = W32kRgnComplexity(&Region);
    W32kRgnFree(&Region);
    return Result;
}

static
INT
W32kSelectClip(
    _Inout_ PW32K_DC Dc,
    _In_opt_ const W32K_RGN *Region,
    _In_ INT Mode)
{
    W32K_RGN Device;
    SURFOBJ *Surface;

    if (Mode == RGN_COPY && Region == NULL)
    {
        W32kRgnFree(&Dc->Clip);
        Dc->HasClip = FALSE;
        Dc->RaoDirty = TRUE;
        return W32kRgnComplexity(W32kDcClipRegion(Dc));
    }
    if (Region == NULL)
        return ERROR;
    if (Mode < RGN_MIN || Mode > RGN_MAX)
        return ERROR;

    /* Without a clip region an intersection takes the whole new one, also outside the surface */
    if (!Dc->HasClip && Mode == RGN_AND)
        Mode = RGN_COPY;
    if (!Dc->HasClip && Mode != RGN_COPY)
    {
        W32kRgnInitialize(&Device);
        if (Dc->Surface != NULL)
        {
            Surface = &Dc->Surface->SurfObj;
            W32kRgnSetRect(&Device, 0, 0, Surface->sizlBitmap.cx, Surface->sizlBitmap.cy);
        }
        else
        {
            W32kRgnSetRect(&Device, Dc->Vis.Extents.left, Dc->Vis.Extents.top, Dc->Vis.Extents.right,
                           Dc->Vis.Extents.bottom);
            W32kRgnOffset(&Device, -Dc->Origin.x, -Dc->Origin.y);
        }
        W32kRgnFree(&Dc->Clip);
        Dc->Clip = Device;
        Dc->HasClip = TRUE;
    }

    if (Mode == RGN_COPY)
    {
        if (!W32kRgnCopy(&Dc->Clip, Region))
            return ERROR;
    }
    else if (!W32kRgnCombine(&Dc->Clip, &Dc->Clip, Region, Mode))
    {
        return ERROR;
    }
    Dc->HasClip = TRUE;
    Dc->RaoDirty = TRUE;
    return W32kRgnComplexity(W32kDcClipRegion(Dc));
}

INT
W32kSelectDcClipRegion(
    _In_ HDC Handle,
    _In_opt_ const W32K_RGN *Region,
    _In_ INT Mode)
{
    PW32K_DC Dc;
    INT Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return ERROR;
    Result = W32kSelectClip(Dc, Region, Mode);
    W32kUnlockDc(Dc);
    return Result;
}

INT
APIENTRY
NtGdiExtSelectClipRgn(
    _In_ HDC Handle,
    _In_opt_ HRGN RegionHandle,
    _In_ INT Mode)
{
    PW32K_REGION Region = NULL;
    W32K_DC_ATTR Attr;
    W32K_RGN Copy;
    PW32K_DC Dc;
    INT Result;

    W32kRgnInitialize(&Copy);
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return ERROR;
    }
    W32kDereferenceGdiObject(Dc);
    if (RegionHandle != NULL)
    {
        Region = W32kReferenceRegion(RegionHandle);
        if (Region == NULL)
        {
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return ERROR;
        }
        W32kLockRegions();
        if (!W32kRgnCopy(&Copy, &Region->Rgn))
        {
            W32kUnlockRegions();
            W32kDereferenceGdiObject(Region);
            return ERROR;
        }
        W32kUnlockRegions();
        W32kDereferenceGdiObject(Region);
    }
    else if (Mode != RGN_COPY)
    {
        return ERROR;
    }

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kRgnFree(&Copy);
        return ERROR;
    }
    W32kDcReadAttr(Dc, &Attr);
    if (Region != NULL && (Attr.Layout & LAYOUT_RTL))
        W32kRgnMirror(&Copy, Attr.VisRect.right - Attr.VisRect.left);
    Result = W32kSelectClip(Dc, Region != NULL ? &Copy : NULL, Mode);
    W32kUnlockDc(Dc);
    W32kRgnFree(&Copy);
    return Result;
}

static
INT
W32kClipToRect(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom,
    _In_ INT Mode)
{
    W32K_DC_ATTR Attr;
    W32K_RGN Region;
    RECT Rect;
    PW32K_DC Dc;
    INT Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return ERROR;
    W32kDcReadAttr(Dc, &Attr);
    Rect.left = Left;
    Rect.top = Top;
    Rect.right = Right;
    Rect.bottom = Bottom;
    W32kDcLogicalRectToDevice(&Attr, &Dc->World, &Rect);
    W32kRgnInitialize(&Region);
    W32kRgnSetRect(&Region, Rect.left, Rect.top, Rect.right, Rect.bottom);
    Result = W32kSelectClip(Dc, &Region, Mode);
    W32kRgnFree(&Region);
    if (Result != ERROR)
    {
        ASSERT(Dc->HasClip);
        /* A clip rectangle that leaves any area is reported as COMPLEXREGION, even when one rectangle is left */
        Result = W32kDcClipComplexity(Dc);
        if (Result == SIMPLEREGION)
            Result = COMPLEXREGION;
    }
    W32kUnlockDc(Dc);
    return Result;
}

INT
APIENTRY
NtGdiIntersectClipRect(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    return W32kClipToRect(Handle, Left, Top, Right, Bottom, RGN_AND);
}

INT
APIENTRY
NtGdiExcludeClipRect(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Right,
    _In_ INT Bottom)
{
    return W32kClipToRect(Handle, Left, Top, Right, Bottom, RGN_DIFF);
}

INT
APIENTRY
NtGdiOffsetClipRgn(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y)
{
    W32K_DC_ATTR Attr;
    POINT Delta[2] = { { 0, 0 }, { X, Y } };
    PW32K_DC Dc;
    INT Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return ERROR;
    if (!Dc->HasClip)
    {
        W32kUnlockDc(Dc);
        return SIMPLEREGION;
    }
    W32kDcReadAttr(Dc, &Attr);
    W32kDcLogicalToDevice(&Attr, &Dc->World, Delta, 2);
    W32kRgnOffset(&Dc->Clip, Delta[1].x - Delta[0].x, Delta[1].y - Delta[0].y);
    Dc->RaoDirty = TRUE;
    Result = W32kDcClipComplexity(Dc);
    W32kUnlockDc(Dc);
    return Result;
}

INT
W32kGetAppClipBox(
    _In_ HDC Handle,
    _Out_ PRECT Result,
    _Out_opt_ PRECT VisRect)
{
    const W32K_RGN *Clip;
    W32K_DC_ATTR Attr;
    POINT Points[2];
    POINT Origin;
    XFORM World;
    RECT Box;
    PW32K_DC Dc;
    INT Complexity;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return ERROR;
    Clip = W32kDcClipRegion(Dc);
    Complexity = W32kRgnComplexity(Clip);
    Box = Clip->Extents;
    Origin = Dc->Origin;
    World = Dc->World;
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    if (VisRect != NULL)
        *VisRect = Attr.VisRect;

    Points[0].x = Box.left - Origin.x;
    Points[0].y = Box.top - Origin.y;
    Points[1].x = Box.right - Origin.x;
    Points[1].y = Box.bottom - Origin.y;
    if (Complexity == NULLREGION)
    {
        Points[0].x = Points[0].y = Points[1].x = Points[1].y = 0;
    }
    else
    {
        if (Attr.Layout & LAYOUT_RTL)
        {
            LONG Left = Points[0].x;

            Points[0].x = Points[1].x - 1;
            Points[1].x = Left - 1;
        }
        W32kDcDeviceToLogical(&Attr, &World, Points, 2);
    }
    Result->left = min(Points[0].x, Points[1].x);
    Result->top = min(Points[0].y, Points[1].y);
    Result->right = max(Points[0].x, Points[1].x);
    Result->bottom = max(Points[0].y, Points[1].y);
    return Complexity;
}

INT
APIENTRY
NtGdiGetAppClipBox(
    _In_ HDC Handle,
    _Out_ LPRECT Result)
{
    RECT Box;
    INT Complexity;

    Complexity = W32kGetAppClipBox(Handle, &Box, NULL);
    if (Complexity == ERROR)
        return ERROR;
    if (!W32kCopyResult(Result, &Box, sizeof(Box)))
        return ERROR;
    return Complexity;
}

BOOLEAN
NTAPI
W32kGetDcEnumClip(
    _In_ HDC Handle,
    _Out_ PPOINT Origin,
    _Out_ PRECT Clip)
{
    RECT VisRect;

    PAGED_CODE();

    if (W32kGetAppClipBox(Handle, Clip, &VisRect) == ERROR)
        return FALSE;
    Origin->x = VisRect.left;
    Origin->y = VisRect.top;
    return TRUE;
}

BOOLEAN
W32kIsDc(
    _In_opt_ HDC Handle)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);

    PAGED_CODE();

    if (Dc == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Dc);
    return TRUE;
}

/* The caller dereferences the PDEV of a success */
NTSTATUS
NTAPI
W32kDcPdev(
    _In_ HDC Handle,
    _Outptr_ PVOID *Pdev)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);
    W32K_DC_KIND Kind;

    PAGED_CODE();

    *Pdev = NULL;
    if (Dc == NULL)
        return STATUS_INVALID_PARAMETER;
    Kind = Dc->Kind;
    if (Kind == W32kDcDisplay)
    {
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusiveEx(&Dc->Lock, 0);
        if (Dc->Pdev != NULL)
            W32kReferencePdev(Dc->Pdev);
        *Pdev = Dc->Pdev;
        ExReleasePushLockExclusiveEx(&Dc->Lock, 0);
        KeLeaveCriticalRegion();
    }
    W32kDereferenceGdiObject(Dc);
    return *Pdev != NULL ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

INT
APIENTRY
NtGdiGetRandomRgn(
    _In_ HDC Handle,
    _In_ HRGN RegionHandle,
    _In_ INT Code)
{
    PW32K_REGION Region;
    W32K_DC_ATTR Attr;
    W32K_RGN Source;
    BOOLEAN Present = TRUE;
    BOOLEAN Mirror = (Code & W32K_RANDOM_RGN_MIRROR_RTL) != 0;
    PW32K_DC Dc;
    INT Result = 1;

    /* TODO: NTGDI_RGN_MONITOR_DPI */
    Code &= 0x0FFFFFFF;
    W32kRgnInitialize(&Source);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return -1;
    W32kDcReadAttr(Dc, &Attr);
    switch (Code)
    {
        case W32K_RANDOM_RGN_CLIP:
            Present = Dc->HasClip && W32kRgnCopy(&Source, &Dc->Clip);
            break;
        case W32K_RANDOM_RGN_META:
            Present = Dc->HasMeta && W32kRgnCopy(&Source, &Dc->Meta);
            break;
        case W32K_RANDOM_RGN_API:
            if (Dc->HasClip && Dc->HasMeta)
                Present = W32kRgnCombine(&Source, &Dc->Clip, &Dc->Meta, RGN_AND);
            else if (Dc->HasClip)
                Present = W32kRgnCopy(&Source, &Dc->Clip);
            else if (Dc->HasMeta)
                Present = W32kRgnCopy(&Source, &Dc->Meta);
            else
                Present = FALSE;
            break;
        case SYSRGN:
            Present = W32kRgnCopy(&Source, &Dc->Vis);
            if (Present)
                W32kRgnOffset(&Source, Dc->ScreenOffset.x, Dc->ScreenOffset.y);
            break;
        default:
            Present = FALSE;
            break;
    }
    W32kUnlockDc(Dc);
    if (!Present)
    {
        W32kRgnFree(&Source);
        Region = W32kReferenceRegion(RegionHandle);
        if (Region == NULL)
            return -1;
        W32kDereferenceGdiObject(Region);
        return 0;
    }
    if (Mirror && (Attr.Layout & LAYOUT_RTL))
        W32kRgnMirror(&Source, Attr.VisRect.right - Attr.VisRect.left);

    Region = W32kReferenceRegion(RegionHandle);
    if (Region == NULL)
    {
        W32kRgnFree(&Source);
        return -1;
    }
    W32kLockRegions();
    if (!W32kRgnCopy(&Region->Rgn, &Source))
        Result = -1;
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    W32kRgnFree(&Source);
    return Result;
}

INT
APIENTRY
NtGdiSetMetaRgn(
    _In_ HDC Handle)
{
    PW32K_DC Dc;
    INT Result;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return ERROR;
    if (Dc->HasClip)
    {
        if (Dc->HasMeta)
        {
            if (!W32kRgnCombine(&Dc->Meta, &Dc->Meta, &Dc->Clip, RGN_AND))
            {
                W32kUnlockDc(Dc);
                return ERROR;
            }
            W32kRgnFree(&Dc->Clip);
        }
        else
        {
            Dc->Meta = Dc->Clip;
            W32kRgnInitialize(&Dc->Clip);
        }
        Dc->HasMeta = TRUE;
        Dc->HasClip = FALSE;
        Dc->RaoDirty = TRUE;
    }
    Result = Dc->HasMeta ? W32kRgnComplexity(&Dc->Meta) : SIMPLEREGION;
    W32kUnlockDc(Dc);
    return Result;
}

INT
W32kDcGetDeviceCaps(
    _In_ PW32K_DC Dc,
    _In_ INT Index)
{
    const GDIINFO *Info = W32kDcGdiInfo(Dc);
    INT Result = 0;

    ASSERT(Dc->Lock != 0);
    if (Info == NULL)
        return 0;
    switch (Index)
    {
        case DRIVERVERSION:
            Result = (INT)Info->ulVersion;
            break;
        case TECHNOLOGY:
            Result = (INT)Info->ulTechnology;
            break;
        case HORZSIZE:
            Result = W32kMicrometresToMillimetres(W32kDeviceMicrometres((LONG)Info->ulHorzSize));
            break;
        case VERTSIZE:
            Result = W32kMicrometresToMillimetres(W32kDeviceMicrometres((LONG)Info->ulVertSize));
            break;
        case HORZRES:
            Result = (INT)Info->ulHorzRes;
            break;
        case VERTRES:
            Result = (INT)Info->ulVertRes;
            break;
        case BITSPIXEL:
            Result = (INT)Info->cBitsPixel;
            break;
        case PLANES:
            Result = (INT)Info->cPlanes;
            break;
        case NUMBRUSHES:
            Result = -1;
            break;
        case NUMPENS:
            Result = -1;
            break;
        case NUMCOLORS:
            Result = Info->cBitsPixel > 8 ? -1 : (INT)Info->ulNumColors;
            break;
        case ASPECTX:
            Result = (INT)Info->ulAspectX;
            break;
        case ASPECTY:
            Result = (INT)Info->ulAspectY;
            break;
        case ASPECTXY:
            Result = (INT)Info->ulAspectXY;
            break;
        case LOGPIXELSX:
            Result = (INT)Info->ulLogPixelsX;
            break;
        case LOGPIXELSY:
            Result = (INT)Info->ulLogPixelsY;
            break;
        case SIZEPALETTE:
            Result = Info->flRaster & RC_PALETTE ? (INT)Info->ulNumPalReg : 0;
            break;
        case NUMRESERVED:
            Result = 20;
            break;
        case COLORRES:
            Result = (INT)Info->ulDACRed + (INT)Info->ulDACGreen + (INT)Info->ulDACBlue;
            break;
        case RASTERCAPS:
            Result = (INT)Info->flRaster;
            break;
        case CURVECAPS:
            Result = CC_CIRCLES | CC_PIE | CC_CHORD | CC_ELLIPSES | CC_WIDE | CC_STYLED | CC_WIDESTYLED |
                     CC_INTERIORS | CC_ROUNDRECT;
            break;
        case LINECAPS:
            Result = LC_POLYLINE | LC_MARKER | LC_POLYMARKER | LC_WIDE | LC_STYLED | LC_WIDESTYLED | LC_INTERIORS;
            break;
        case POLYGONALCAPS:
            Result = PC_POLYGON | PC_RECTANGLE | PC_WINDPOLYGON | PC_SCANLINE | PC_WIDE | PC_STYLED | PC_WIDESTYLED |
                     PC_INTERIORS;
            break;
        case TEXTCAPS:
            Result = (INT)Info->flTextCaps;
            break;
        case CLIPCAPS:
            Result = CP_RECTANGLE;
            break;
        case PHYSICALWIDTH:
            Result = Dc->Printer != NULL ? Info->szlPhysSize.cx : 0;
            break;
        case PHYSICALHEIGHT:
            Result = Dc->Printer != NULL ? Info->szlPhysSize.cy : 0;
            break;
        case PHYSICALOFFSETX:
            Result = Dc->Printer != NULL ? Info->ptlPhysOffset.x : 0;
            break;
        case PHYSICALOFFSETY:
            Result = Dc->Printer != NULL ? Info->ptlPhysOffset.y : 0;
            break;
        case SCALINGFACTORX:
        case SCALINGFACTORY:
            Result = 0;
            break;
        case VREFRESH:
            Result = (INT)Info->ulVRefresh;
            break;
        case DESKTOPVERTRES:
            Result = (INT)Info->ulVertRes;
            break;
        case DESKTOPHORZRES:
            Result = (INT)Info->ulHorzRes;
            break;
        case BLTALIGNMENT:
            Result = (INT)Info->ulBltAlignment;
            break;
        case SHADEBLENDCAPS:
            Result = (INT)Info->flShadeBlend;
            break;
        case COLORMGMTCAPS:
            Result = CM_GAMMA_RAMP;
            break;
        default:
            Result = 0;
            break;
    }
    return Result;
}

VOID
W32kSetDcFrameDpi(
    _In_ HDC Handle,
    _In_ ULONG Dpi)
{
    PW32K_DC Dc = W32kLockDc(Handle);

    PAGED_CODE();

    if (Dc == NULL)
        return;
    Dc->FrameDpi = Dpi;
    W32kUnlockDc(Dc);
}

/* Adds a scale to a DC in the units of its surface */
BOOLEAN
W32kScaleDc(
    _In_ HDC Handle,
    _In_ ULONG FromDpi,
    _In_ ULONG ToDpi)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    BOOLEAN Read;

    PAGED_CODE();
    ASSERT(FromDpi != 0 && FromDpi <= MAXLONG);
    ASSERT(ToDpi != 0 && ToDpi <= MAXLONG);

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    Read = W32kDcReadAttr(Dc, &Attr) && Attr.MapMode == MM_TEXT;
    if (Read)
    {
        Attr.MapMode = MM_ANISOTROPIC;
        Attr.WindowExtent.cx = Attr.WindowExtent.cy = (LONG)FromDpi;
        Attr.ViewportExtent.cx = Attr.ViewportExtent.cy = (LONG)ToDpi;
        W32kDcWriteAttr(Dc, &Attr);
    }
    W32kUnlockDc(Dc);
    return Read;
}

INT
APIENTRY
NtGdiGetDeviceCaps(
    _In_ HDC Handle,
    _In_ INT Index)
{
    PW32K_DC Dc;
    BOOLEAN Unaware = FALSE;
    ULONG VirtualDpi;
    INT Result;

    if (Index == LOGPIXELSX || Index == LOGPIXELSY || Index == HORZRES || Index == VERTRES)
        Unaware = W32kCurrentThreadDpiUnaware();
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    Result = W32kDcGetDeviceCaps(Dc, Index);
    if (Unaware && W32kDcGetDeviceCaps(Dc, TECHNOLOGY) == DT_RASDISPLAY)
    {
        /* DESKTOPHORZRES and DESKTOPVERTRES tell every program the pixels of the display */
        if (Index == LOGPIXELSX || Index == LOGPIXELSY)
            Result = USER_DEFAULT_SCREEN_DPI;
        else if ((VirtualDpi = W32kGetVirtualDpi()) != 0)
            Result = W32kDpiToLogical(Result, VirtualDpi);
    }
    W32kUnlockDc(Dc);
    return Result;
}

NTSTATUS
W32kInitializeDcs(VOID)
{
    PAGED_CODE();

    W32kDcAttrLock = 0;
    W32kRegisterGdiCleanup(W32kGdiTypeDc, W32kCleanupDc);
    W32kRegisterGdiCleanup(W32kGdiTypeEnhMetaDc, W32kCleanupDc);
    return STATUS_SUCCESS;
}

LONG
APIENTRY
NtGdiGetDeviceWidth(
    _In_ HDC Handle)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    /* The program can write the rectangle */
    return (Attr.VisRect.right > Attr.VisRect.left) ? (INT)((ULONG)Attr.VisRect.right - (ULONG)Attr.VisRect.left) : 0;
}

INT
APIENTRY
NtGdiDrawEscape(
    _In_ HDC Handle,
    _In_ INT Escape,
    _In_ INT Size,
    _In_reads_bytes_opt_(Size) LPSTR Data)
{
    PW32K_DC Dc;

    UNREFERENCED_PARAMETER(Escape);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Data);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return -1;
    /* TODO: the draw escapes of printer drivers; until then no escape is implemented */
    W32kUnlockDc(Dc);
    return 0;
}

ULONG
APIENTRY
NtGdiDdQueryVisRgnUniqueness(VOID)
{
    return (ULONG)ReadAcquire(&W32kVisRgnUniqueness);
}

BOOL
APIENTRY
NtGdiUpdateTransform(
    _In_ HDC Handle)
{
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    /* The transforms are computed from the DC attributes each time they are used, so none is stale */
    W32kUnlockDc(Dc);
    return TRUE;
}

/* FIXME: the results and units of the services below stand in until measured */
BOOL
APIENTRY
NtGdiSetSizeDevice(
    _In_ HDC Handle,
    _In_ INT Width,
    _In_ INT Height)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    if (Width <= 0 || Height <= 0)
        return FALSE;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    Attr.VirtualSize.cx = Width;
    Attr.VirtualSize.cy = Height;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return TRUE;
}

LONG
APIENTRY
NtGdiMirrorWindowOrg(
    _In_ HDC Handle)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    LONG Width;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kDcReadAttr(Dc, &Attr);
    if (Attr.Layout & LAYOUT_RTL)
    {
        Width = Attr.VisRect.right - Attr.VisRect.left;
        Attr.WindowOrigin.x = Width - 1 - Attr.WindowOrigin.x;
        W32kDcWriteAttr(Dc, &Attr);
    }
    W32kUnlockDc(Dc);
    return Attr.WindowOrigin.x;
}

LONG
APIENTRY
NtGdiConvertMetafileRect(
    _In_ HDC Handle,
    _Inout_ PRECTL UserRect)
{
    W32K_DC_ATTR Attr;
    POINT Points[2];
    PW32K_DC Dc;
    INT HorzSize, VertSize, HorzRes, VertRes;
    LONG Result = 0;

    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        Points[0].x = UserRect->left;
        Points[0].y = UserRect->top;
        Points[1].x = UserRect->right;
        Points[1].y = UserRect->bottom;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kDcReadAttr(Dc, &Attr);
    W32kDcLogicalToDevice(&Attr, &Dc->World, Points, 2);
    HorzSize = W32kDcGetDeviceCaps(Dc, HORZSIZE);
    VertSize = W32kDcGetDeviceCaps(Dc, VERTSIZE);
    HorzRes = W32kDcGetDeviceCaps(Dc, HORZRES);
    VertRes = W32kDcGetDeviceCaps(Dc, VERTRES);
    W32kUnlockDc(Dc);
    if (HorzRes <= 0 || VertRes <= 0)
        return 0;
    _SEH2_TRY
    {
        UserRect->left = (LONG)(((LONGLONG)Points[0].x * HorzSize * 100) / HorzRes);
        UserRect->top = (LONG)(((LONGLONG)Points[0].y * VertSize * 100) / VertRes);
        UserRect->right = (LONG)(((LONGLONG)Points[1].x * HorzSize * 100) / HorzRes);
        UserRect->bottom = (LONG)(((LONGLONG)Points[1].y * VertSize * 100) / VertRes);
        Result = 1;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = 0;
    }
    _SEH2_END;
    return Result;
}

BOOL
APIENTRY
NtGdiScaleValues(
    _In_ HDC Handle,
    _Inout_updates_(Count) LPLONG UserValues,
    _In_ UINT Count)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    LONG WindowExtent;
    LONG ViewportExtent;
    UINT Index;
    BOOL Done = TRUE;

    if (Count == 0)
        return TRUE;
    if (Count > MAXULONG / sizeof(LONG))
        return FALSE;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    WindowExtent = Attr.WindowExtent.cx;
    ViewportExtent = Attr.ViewportExtent.cx;
    if (WindowExtent == 0)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(UserValues, Count * sizeof(LONG), sizeof(LONG));
        for (Index = 0; Index < Count; Index++)
            UserValues[Index] = (LONG)(((LONGLONG)UserValues[Index] * ViewportExtent) / WindowExtent);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Done = FALSE;
    }
    _SEH2_END;
    return Done;
}

/* FIXME: the services below stand in until measured */
BOOL
APIENTRY
NtGdiSetFontXform(
    _In_ HDC Handle,
    _In_ DWORD XScale,
    _In_ DWORD YScale)
{
    PW32K_DC Dc = W32kLockDc(Handle);

    /* TODO: scale the fonts of a metafile played back at another resolution */
    UNREFERENCED_PARAMETER(XScale);
    UNREFERENCED_PARAMETER(YScale);
    if (Dc == NULL)
        return FALSE;
    W32kUnlockDc(Dc);
    return TRUE;
}

BOOL
APIENTRY
NtGdiScaleRgn(
    _In_ HDC Handle,
    _In_ HRGN Region)
{
    PW32K_DC Dc = W32kLockDc(Handle);
    PVOID Object;

    /* TODO: scale the region by the DC's GDI DPI scaling, which LiberNT does not apply */
    if (Dc == NULL)
        return FALSE;
    W32kUnlockDc(Dc);
    Object = W32kReferenceGdiHandle(Region, W32kGdiTypeRegion);
    if (Object == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Object);
    return TRUE;
}

BOOL
APIENTRY
NtGdiGetDeviceCapsAll(
    _In_opt_ HDC Handle,
    _Out_ PVOID Caps)
{
    /* TODO: DEVCAPS has no published layout */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Caps);
    return FALSE;
}

BOOL
APIENTRY
NtGdiGetMonitorID(
    _In_ HDC Handle,
    _In_ DWORD Size,
    _Out_writes_bytes_(Size) LPWSTR MonitorId)
{
    /* TODO: the device id of the monitor a display DC shows on */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(MonitorId);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiFullscreenControl(
    _In_ ULONG Command,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ DWORD InputLength,
    _Out_writes_bytes_opt_(*OutputLength) PVOID Output,
    _Inout_opt_ PULONG OutputLength)
{
    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(InputLength);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(OutputLength);
    /* TODO: full-screen text mode does not exist on WDDM */
    return STATUS_NOT_SUPPORTED;
}

/* TODO: the logical surfaces of redirected windows and the full-screen sprites of DWM */
BOOL
APIENTRY
NtGdiHLSurfGetInformation(
    _In_ HANDLE Surface,
    _In_ ULONG InformationClass,
    _In_reads_bytes_opt_(*Length) PVOID Information,
    _Inout_ PULONG Length)
{
    UNREFERENCED_PARAMETER(Surface);
    UNREFERENCED_PARAMETER(InformationClass);
    UNREFERENCED_PARAMETER(Information);
    UNREFERENCED_PARAMETER(Length);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL
APIENTRY
NtGdiHLSurfSetInformation(
    _In_ HANDLE Surface,
    _In_ ULONG InformationClass,
    _In_reads_bytes_opt_(Length) PVOID Information,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(Surface);
    UNREFERENCED_PARAMETER(InformationClass);
    UNREFERENCED_PARAMETER(Information);
    UNREFERENCED_PARAMETER(Length);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiDdCreateFullscreenSprite(
    _In_ HDC Handle,
    _In_ COLORREF Key,
    _Out_ HANDLE *Sprite,
    _Out_ HDC *SpriteDc)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Key);
    UNREFERENCED_PARAMETER(Sprite);
    UNREFERENCED_PARAMETER(SpriteDc);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiDdDestroyFullscreenSprite(
    _In_ HDC Handle,
    _In_ HANDLE Sprite)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Sprite);
    return STATUS_INVALID_HANDLE;
}

NTSTATUS
APIENTRY
NtGdiDdNotifyFullscreenSpriteUpdate(
    _In_ HDC Handle,
    _In_ HANDLE Sprite)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Sprite);
    return STATUS_INVALID_HANDLE;
}
