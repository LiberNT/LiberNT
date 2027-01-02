/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Redirection bitmaps: their life with the top-level window, resizes, the DCs they release and the damage of draws
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/redirect.c"
#include <hostrt.h>
#include "session.h"
#include <stdlib.h>
#include <string.h>

HANDLE NTAPI PsGetThreadProcessId(PETHREAD Thread) { (VOID)Thread; return (HANDLE)(ULONG_PTR)0x40; }

#define MAX_FAKES 32

typedef struct _FAKE_SECTION
{
    LONG References;
    BOOLEAN Inserted;
    SIZE_T Size;
} FAKE_SECTION, *PFAKE_SECTION;

typedef struct _FAKE_VIEW
{
    PVOID Bits;
    PFAKE_SECTION Section;
    BOOLEAN Mapped;
} FAKE_VIEW, *PFAKE_VIEW;

typedef struct _FAKE_SURFACE
{
    W32K_SURFACE Surface;
    BOOLEAN Deleted;
    BOOLEAN Freed;
} FAKE_SURFACE, *PFAKE_SURFACE;

static W32K_COMPOSE_SESSION ComposeState;
static FAKE_SECTION Sections[MAX_FAKES];
static ULONG SectionCount;
static ULONG OpenHandles;
static int SectionTypeObject;
POBJECT_TYPE MmSectionObjectType = (POBJECT_TYPE)&SectionTypeObject;
static FAKE_VIEW Views[MAX_FAKES];
static ULONG ViewCount;
static FAKE_SURFACE Surfaces[MAX_FAKES];
static ULONG SurfaceCount;

static LONG LockDepth;
static LONG DamageLocks;
static ULONG DamageCalls;
static ULONG FullDamageCalls;
static ULONG RectDamageCalls;
static RECTL DamageRect;

static ULONG ChangedCalls;
static PW32K_WINDOW ChangedTopLevel;
static ULONG ReleasedCalls;
static PW32K_SURFACE ReleasedSurface;
static BOOLEAN ReleasedWhileLive;
static ULONG MergeForgets;
static ULONG DxFrees;
static ULONG AttributeFrees;
static ULONG DxParks;
static BOOLEAN FlipFrame;
static ULONG PictureDrops;
static BOOLEAN ChildEntriesFull;

static int AppProcessObject, DwmProcessObject;
static PEPROCESS CurrentProcess;
static W32K_PROCESS AppProcess, DwmProcess;
static W32K_THREAD AppThread, DwmThread;
static W32K_WINDOW DesktopWindow, Top, Child, MessageParent, MessageWindow, DwmWindow;
static W32K_PDEV Pdev;
static W32K_SURFACE Primary;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PEPROCESS PsGetCurrentProcess(VOID) { return CurrentProcess; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &ComposeState; }

VOID W32kLockDamage(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == &ComposeState);
    HOST_CHECK_MSG(DamageLocks == 0, "the damage lock is taken twice");
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == &ComposeState);
    HOST_CHECK_MSG(DamageLocks == 1, "the damage lock is released while not held");
    DamageLocks--;
}

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION State, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(State == &ComposeState);
    HOST_CHECK_MSG(DamageLocks == 1, "damage is added without the damage lock");
    DamageCalls++;
    if (Full)
        FullDamageCalls++;
    if (Rect != NULL)
    {
        RectDamageCalls++;
        DamageRect = *Rect;
    }
}

VOID W32kChangeRedirectionParentInDces(PW32K_WINDOW TopLevel)
{
    HOST_CHECK(DamageLocks == 0);
    HOST_CHECK(TopLevel->Redirection != NULL);
    ChangedCalls++;
    ChangedTopLevel = TopLevel;
}

VOID W32kReleaseRedirectedDces(PW32K_SURFACE Surface)
{
    PFAKE_SURFACE Fake = CONTAINING_RECORD(Surface, FAKE_SURFACE, Surface);

    HOST_CHECK(DamageLocks == 0);
    ReleasedCalls++;
    ReleasedSurface = Surface;
    ReleasedWhileLive = !Fake->Deleted && !Fake->Freed;
}

VOID W32kFreeDxSurface(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(State == &ComposeState);
    HOST_CHECK_MSG(State->Surfaces[Redirection->SurfaceId] == Redirection,
                   "the client surfaces of an entry are released after it left its slot");
    HOST_CHECK_MSG(Redirection->Window->Redirection == Redirection, "the client surfaces are released after the window let go of its entry");
    HOST_CHECK(DamageLocks == 0);
    DxFrees++;
}

BOOLEAN W32kParkDxSurface(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(State == &ComposeState);
    HOST_CHECK(State->Surfaces[Redirection->SurfaceId] == Redirection);
    DxParks++;
    return FlipFrame;
}

static BOOLEAN LayerWanted;

BOOLEAN W32kWantsLayer(PW32K_WINDOW Window) { (VOID)Window; return LayerWanted; }
BOOLEAN W32kUpdateLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }

BOOLEAN W32kHasLayer(PW32K_WINDOW Window)
{
    return Window->Redirection != NULL && Window->Redirection->Child && Window->Redirection->Surface != NULL &&
           ComposeState.Compositor != NULL;
}

BOOLEAN W32kIsCompositorAttached(VOID) { return ComposeState.Compositor != NULL; }

BOOLEAN W32kMayAddChildFrame(PW32K_COMPOSE_SESSION State, PW32K_WINDOW TopLevel)
{
    HOST_CHECK(State == &ComposeState && TopLevel == &Top);
    return !ChildEntriesFull;
}

VOID W32kForgetMergedFrames(PW32K_COMPOSE_SESSION State, PW32K_WINDOW Window)
{
    HOST_CHECK(State == &ComposeState && Window->Redirection->Surface != NULL);
    MergeForgets++;
}

VOID W32kDropPicture(PW32K_COMPOSE_SESSION State, PW32K_WINDOW Window)
{
    UNREFERENCED_PARAMETER(State);
    HOST_CHECK(Window != NULL);
    PictureDrops++;
}

static BOOLEAN TreeAwaitsPaint;
PW32K_REDIRECTION W32kNextChildFrame(PW32K_WINDOW TopLevel, PW32K_REDIRECTION Previous) { (VOID)TopLevel; (VOID)Previous; return NULL; }
BOOLEAN W32kHasDxContent(PW32K_REDIRECTION Redirection) { (VOID)Redirection; return FALSE; }
BOOLEAN W32kTreeAwaitsPaint(PW32K_WINDOW Window) { HOST_CHECK(Window != NULL); return TreeAwaitsPaint; }
BOOLEAN W32kIsMinimizing(const W32K_REDIRECTION *Redirection) { (VOID)Redirection; return FALSE; }
VOID W32kEndMotion(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection) { (VOID)State; (VOID)Redirection; }

VOID W32kFreeDwmAttributes(PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(ComposeState.Surfaces[Redirection->SurfaceId] == Redirection,
                   "the window attributes of an entry are released after it left its slot");
    HOST_CHECK_MSG(Redirection->Child || Redirection->Dx.GlobalShare != 0 || DxFrees + DxParks > AttributeFrees, "the window attributes are released before the client surfaces");
    AttributeFrees++;
}

static VOID AddSection(PLARGE_INTEGER MaximumSize, ULONG SectionPageProtection, ULONG AllocationAttributes, BOOLEAN Inserted)
{
    PFAKE_SECTION Section;

    HOST_CHECK(SectionPageProtection == PAGE_READWRITE);
    HOST_CHECK(AllocationAttributes == SEC_COMMIT);
    HOST_CHECK(SectionCount < MAX_FAKES);
    Section = &Sections[SectionCount++];
    Section->References = 1;
    Section->Inserted = Inserted;
    Section->Size = (SIZE_T)MaximumSize->QuadPart;
}

NTSTATUS NTAPI MmCreateSection(PVOID *SectionObject, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG SectionPageProtection, ULONG AllocationAttributes,
                               HANDLE FileHandle, PFILE_OBJECT File)
{
    (VOID)DesiredAccess;
    HOST_CHECK(ObjectAttributes == NULL);
    HOST_CHECK_MSG(FileHandle == NULL && File == NULL, "a redirection bitmap is backed by the paging file");
    AddSection(MaximumSize, SectionPageProtection, AllocationAttributes, FALSE);
    *SectionObject = &Sections[SectionCount - 1];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG SectionPageProtection, ULONG AllocationAttributes,
                               HANDLE FileHandle)
{
    (VOID)DesiredAccess;
    HOST_CHECK_MSG(ObjectAttributes != NULL && (ObjectAttributes->Attributes & OBJ_KERNEL_HANDLE), "the drawing process gets a handle to the section");
    HOST_CHECK_MSG(FileHandle == NULL, "a redirection bitmap is backed by the paging file");
    AddSection(MaximumSize, SectionPageProtection, AllocationAttributes, TRUE);
    *SectionHandle = (HANDLE)&Sections[SectionCount - 1];
    OpenHandles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    (VOID)DesiredAccess;
    HOST_CHECK(ObjectType == MmSectionObjectType);
    HOST_CHECK(AccessMode == KernelMode && HandleInformation == NULL);
    ((PFAKE_SECTION)Handle)->References++;
    *Object = (PVOID)Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK_MSG(OpenHandles == 1, "a section handle is closed that is not open");
    OpenHandles--;
    ObfDereferenceObject((PVOID)Handle);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MmMapViewInSessionSpace(PVOID Section, PVOID *MappedBase, PSIZE_T ViewSize)
{
    PFAKE_VIEW View;

    HOST_CHECK(ViewCount < MAX_FAKES);
    HOST_CHECK(*ViewSize == ((PFAKE_SECTION)Section)->Size);
    View = &Views[ViewCount++];
    View->Bits = calloc(1, *ViewSize);
    HOST_CHECK(View->Bits != NULL);
    View->Section = Section;
    View->Mapped = TRUE;
    *MappedBase = View->Bits;
    return STATUS_SUCCESS;
}

static PFAKE_VIEW FindView(PVOID Bits)
{
    ULONG Index;

    for (Index = 0; Index < ViewCount; Index++)
    {
        if (Views[Index].Bits == Bits)
            return &Views[Index];
    }
    return NULL;
}

NTSTATUS NTAPI MmUnmapViewInSessionSpace(PVOID MappedBase)
{
    PFAKE_VIEW View = FindView(MappedBase);

    HOST_CHECK_MSG(View != NULL && View->Mapped, "a view that is not mapped is unmapped");
    if (View != NULL)
        View->Mapped = FALSE;
    return STATUS_SUCCESS;
}

LONG_PTR ObfDereferenceObject(PVOID Object)
{
    PFAKE_SECTION Section = Object;

    HOST_CHECK(Section >= &Sections[0] && Section < &Sections[MAX_FAKES]);
    HOST_CHECK_MSG(Section->References > 0, "a section is dereferenced once too often");
    return --Section->References;
}

static PFAKE_SURFACE FindSurface(HANDLE Handle)
{
    ULONG Index;

    for (Index = 0; Index < SurfaceCount; Index++)
    {
        if (Surfaces[Index].Surface.Header.Handle == Handle && !Surfaces[Index].Deleted)
            return &Surfaces[Index];
    }
    return NULL;
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL sizl, LONG lWidth, ULONG iFormat, FLONG fl, PVOID pvBits)
{
    PFAKE_SURFACE Fake;
    SURFOBJ *Object;

    HOST_CHECK(iFormat == BMF_32BPP);
    HOST_CHECK(fl == (BMF_TOPDOWN | BMF_NOZEROINIT));
    HOST_CHECK(pvBits != NULL);
    HOST_CHECK(SurfaceCount < MAX_FAKES);
    Fake = &Surfaces[SurfaceCount++];
    Fake->Surface.Header.Handle = (HANDLE)(ULONG_PTR)(0x1000 + SurfaceCount * 4);
    Fake->Surface.Header.References = 1;
    Object = &Fake->Surface.SurfObj;
    Object->hsurf = (HSURF)Fake->Surface.Header.Handle;
    Object->sizlBitmap = sizl;
    Object->iBitmapFormat = iFormat;
    Object->pvBits = pvBits;
    Object->pvScan0 = pvBits;
    Object->lDelta = lWidth;
    Object->cjBits = (ULONG)lWidth * (ULONG)sizl.cy;
    return (HBITMAP)Fake->Surface.Header.Handle;
}

static VOID ReleaseSurface(PFAKE_SURFACE Fake)
{
    HOST_CHECK_MSG(Fake->Surface.Header.References > 0, "a surface is released once too often");
    if (--Fake->Surface.Header.References != 0)
        return;
    if (Fake->Surface.BitmapCleanup != NULL)
        Fake->Surface.BitmapCleanup(&Fake->Surface.Header);
    Fake->Freed = TRUE;
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    PFAKE_SURFACE Fake = FindSurface((HANDLE)hsurf);

    HOST_CHECK_MSG(Fake != NULL, "a surface handle is deleted twice");
    if (Fake == NULL)
        return FALSE;
    Fake->Deleted = TRUE;
    ReleaseSurface(Fake);
    return TRUE;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PFAKE_SURFACE Fake = FindSurface(Handle);

    HOST_CHECK(Type == W32kGdiTypeSurface);
    if (Fake == NULL)
        return NULL;
    Fake->Surface.Header.References++;
    return &Fake->Surface;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PFAKE_SURFACE Fake = CONTAINING_RECORD(Object, FAKE_SURFACE, Surface);

    HOST_CHECK(Fake >= &Surfaces[0] && Fake < &Surfaces[MAX_FAKES]);
    ReleaseSurface(Fake);
}

static VOID ResetCalls(VOID)
{
    DamageCalls = 0;
    FullDamageCalls = 0;
    RectDamageCalls = 0;
    RtlZeroMemory(&DamageRect, sizeof(DamageRect));
    ChangedCalls = 0;
    ChangedTopLevel = NULL;
    ReleasedCalls = 0;
    ReleasedSurface = NULL;
    ReleasedWhileLive = FALSE;
    DxFrees = 0;
    DxParks = 0;
    AttributeFrees = 0;
}

static VOID SetWindowRect(PW32K_WINDOW Window, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Window->WindowRect.left = Left;
    Window->WindowRect.top = Top;
    Window->WindowRect.right = Right;
    Window->WindowRect.bottom = Bottom;
    Window->ClientRect = Window->WindowRect;
}

static BOOLEAN RectEquals(const RECTL *Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == Top && Rect->right == Right && Rect->bottom == Bottom;
}

static PULONG Pixel(PW32K_SURFACE Surface, LONG X, LONG Y)
{
    return (PULONG)((PUCHAR)Surface->SurfObj.pvBits + (SIZE_T)Y * (ULONG)Surface->SurfObj.lDelta) + X;
}

static VOID DrawInto(PW32K_REDIRECTION Redirection, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECTL Drawn = { Left, Top, Right, Bottom };

    W32kCompositionSurfaceDrawn(&W32kRedirectionSurface(Redirection)->SurfObj, &Drawn);
}

/* A browser answers WM_PAINT at once and another thread draws the new content later */
static VOID TestLateContent(PW32K_REDIRECTION Redirection)
{
    ULONGLONG Since;
    PVOID Finished;

    Redirection->Shown = TRUE;
    Redirection->UpdateId = 7;
    Redirection->ShownRect = Top.WindowRect;
    TreeAwaitsPaint = TRUE;
    SetWindowRect(&Top, 8, 18, 90, 60);
    Top.ClientRect.left += 4;
    Top.ClientRect.right -= 4;
    Top.ClientRect.bottom -= 4;
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section != NULL);
    Since = Redirection->Held.Since;
    TreeAwaitsPaint = FALSE;
    W32kCompositionPaintOpened(&Top);
    W32kCompositionPaintClosed(&Top);
    HOST_CHECK_MSG(W32kRefreshHeldPicture(Redirection, Since), "a WM_PAINT that drew nothing ends the held picture");
    DrawInto(Redirection, 0, 0, 4, 42);
    HOST_CHECK_MSG(W32kRefreshHeldPicture(Redirection, Since), "the border of the window ends the held picture");

    TreeAwaitsPaint = TRUE;
    SetWindowRect(&Top, 6, 16, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection);
    TreeAwaitsPaint = FALSE;
    HOST_CHECK_MSG(Redirection->Held.Section != NULL && Redirection->Held.Since == Since,
                   "the next size drops the picture that waits for the content");
    W32kCompositionPaintOpened(&Top);
    W32kCompositionPaintClosed(&Top);
    HOST_CHECK(W32kRefreshHeldPicture(Redirection, Since));
    DrawInto(Redirection, 0, 0, 84, 44);
    Finished = Redirection->Section;
    TreeAwaitsPaint = TRUE;
    SetWindowRect(&Top, 5, 15, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection);
    HOST_CHECK_MSG(Redirection->Held.Section == Finished && Redirection->Held.Width == 84 && Redirection->Held.Height == 44,
                   "the next size drops a finished picture that no frame showed yet");
    HOST_CHECK(Redirection->Held.WindowRect.left == 6 && Redirection->Held.WindowRect.top == 16 &&
               Redirection->Held.WindowRect.right == 90 && Redirection->Held.WindowRect.bottom == 60);
    HOST_CHECK(W32kRefreshHeldPicture(Redirection, Redirection->Held.Since));
    TreeAwaitsPaint = FALSE;
    W32kCompositionPaintOpened(&Top);
    W32kCompositionPaintClosed(&Top);
    DrawInto(Redirection, 0, 0, 85, 45);
    HOST_CHECK_MSG(!W32kRefreshHeldPicture(Redirection, Redirection->Held.Since) && Redirection->Held.Section == NULL,
                   "the new content does not end the held picture");

    Redirection->ShownRect = Top.WindowRect;
    TreeAwaitsPaint = TRUE;
    SetWindowRect(&Top, 4, 14, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section != NULL);
    TreeAwaitsPaint = FALSE;
    W32kCompositionPaintOpened(&Top);
    W32kCompositionPaintClosed(&Top);
    HOST_CHECK_MSG(!W32kRefreshHeldPicture(Redirection, Redirection->Held.Since + W32K_HELD_PICTURE_TIME / 2),
                   "a window that has nothing new to draw keeps its old picture for long");

    Redirection->ShownRect = Top.WindowRect;
    SetWindowRect(&Top, 2, 12, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section != NULL);
    HOST_CHECK_MSG(!W32kRefreshHeldPicture(Redirection, Redirection->Held.Since), "a window without a WM_PAINT waits for content");
}

static VOID TestTopLevel(VOID)
{
    HOST_CHECK(W32kRedirectionTopLevel(&Child) == &Top);
    HOST_CHECK(W32kRedirectionTopLevel(&Top) == &Top);
    HOST_CHECK_MSG(W32kRedirectionTopLevel(&DesktopWindow) == NULL, "the desktop window has a redirection");
    HOST_CHECK_MSG(W32kRedirectionTopLevel(&MessageWindow) == NULL, "a message-only window has a redirection");

    ComposeState.Compositor = NULL;
    HOST_CHECK_MSG(!W32kIsRedirectedTopLevel(&Top), "a window is redirected without a compositor");
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == NULL);
    HOST_CHECK(SectionCount == 0 && Top.Redirection == NULL);

    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(W32kIsRedirectedTopLevel(&Top) && W32kIsComposedTopLevel(&Top));
    HOST_CHECK_MSG(!W32kIsRedirectedTopLevel(&DwmWindow), "a window of the compositor is redirected");
    HOST_CHECK_MSG(!W32kIsComposedTopLevel(&DwmWindow), "a window of the compositor is composed");
    Top.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    HOST_CHECK_MSG(!W32kIsRedirectedTopLevel(&Top), "a WS_EX_NOREDIRECTIONBITMAP window is redirected");
    HOST_CHECK_MSG(W32kIsComposedTopLevel(&Top), "a WS_EX_NOREDIRECTIONBITMAP window is not composed");
    Top.ExStyle &= ~WS_EX_NOREDIRECTIONBITMAP;
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK_MSG(!W32kIsRedirectedTopLevel(&Top), "a destroyed window is redirected");
    HOST_CHECK_MSG(!W32kIsComposedTopLevel(&Top), "a destroyed window is composed");
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
}

static VOID TestPaintSince(PW32K_REDIRECTION Redirection)
{
    ULONGLONG Since = KeQueryInterruptTime() + 1;

    HOST_CHECK(Redirection->OpenPaints == 0);
    Redirection->PaintSince = 0;
    HostSetInterruptTime(Since);
    W32kCompositionPaintOpened(&Top);
    HOST_CHECK_MSG(Redirection->PaintSince == Since, "nothing tells when a WM_PAINT began");
    HostSetInterruptTime(Since + 1);
    W32kCompositionPaintOpened(&Top);
    W32kCompositionPaintClosed(&Top);
    W32kCompositionPaintClosed(&Top);
    HOST_CHECK(Redirection->OpenPaints == 0);
    W32kCompositionPaintOpened(&Top);
    HOST_CHECK_MSG(Redirection->PaintSince == Since, "the next WM_PAINT begins the wait for a finished picture again");
    W32kCompositionPaintClosed(&Top);
    Redirection->PaintSince = 0;
}

static VOID TestLifetime(VOID)
{
    PW32K_REDIRECTION Redirection;
    PW32K_REDIRECTION Again;
    PW32K_SURFACE Surface;
    PW32K_SURFACE Resized;
    PVOID Shown;
    ULONG Count;
    RECTL Drawn;
    ULONG Frees;

    ResetCalls();
    SetWindowRect(&Top, 10, 20, 110, 70);
    Redirection = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK(Redirection != NULL);
    if (Redirection == NULL)
        return;
    Surface = W32kRedirectionSurface(Redirection);
    HOST_CHECK(Top.Redirection == Redirection && Redirection->Window == &Top);
    HOST_CHECK(Redirection->Width == 100 && Redirection->Height == 50);
    HOST_CHECK_MSG(Redirection->Stride == 400, "stride %lu", (unsigned long)Redirection->Stride);
    HOST_CHECK(Surface->SurfObj.sizlBitmap.cx == 100 && Surface->SurfObj.sizlBitmap.cy == 50);
    HOST_CHECK(Sections[0].Size == 100 * 50 * 4);
    HOST_CHECK_MSG(Sections[0].Inserted, "the compositor cannot open the section of a redirection bitmap: it is not in the object manager");
    HOST_CHECK_MSG(Sections[0].References == 1 && OpenHandles == 0, "a new section keeps the handle it was created with");
    HOST_CHECK(Redirection->SurfaceId == 0 && ComposeState.Surfaces[0] == Redirection);
    HOST_CHECK_MSG(Redirection->Generation == 1, "a first backing has generation %lu", (unsigned long)Redirection->Generation);
    HOST_CHECK(ComposeState.Redirections.Flink == &Redirection->Link);
    HOST_CHECK(Surface->Redirection == Redirection);
    HOST_CHECK(Surface->BitmapCleanup != NULL);
    HOST_CHECK_MSG(Surface->Header.References == 2, "the handle and the redirection hold %ld references",
                   (long)Surface->Header.References);
    HOST_CHECK_MSG(Redirection->Dirty.right <= Redirection->Dirty.left, "a new backing is dirty before any draw");
    HOST_CHECK_MSG(Redirection->UpdateId == 0, "a new backing is published before any draw");
    HOST_CHECK(DamageCalls == 1 && FullDamageCalls == 0 && RectDamageCalls == 0);
    HOST_CHECK(ChangedCalls == 0 && ReleasedCalls == 0);
    HOST_CHECK(DamageLocks == 0);

    ResetCalls();
    Again = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK_MSG(Again == Redirection && SectionCount == 1, "an unchanged size makes a new backing");
    HOST_CHECK(Redirection->Generation == 1 && DamageCalls == 0);

    ResetCalls();
    Drawn.left = -5;
    Drawn.top = 10;
    Drawn.right = 30;
    Drawn.bottom = 80;
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    W32kCompositionSurfaceDrawn(&Surface->SurfObj, &Drawn);
    HOST_CHECK_MSG(RectEquals(&Redirection->Dirty, 0, 10, 30, 50), "a draw dirties %ld,%ld,%ld,%ld",
                   (long)Redirection->Dirty.left, (long)Redirection->Dirty.top, (long)Redirection->Dirty.right,
                   (long)Redirection->Dirty.bottom);
    HOST_CHECK(DamageCalls == 1 && FullDamageCalls == 0 && RectDamageCalls == 0);
    Drawn.left = 60;
    Drawn.top = 0;
    Drawn.right = 70;
    Drawn.bottom = 5;
    W32kCompositionSurfaceDrawn(&Surface->SurfObj, &Drawn);
    HOST_CHECK(RectEquals(&Redirection->Dirty, 0, 0, 70, 50));

    *Pixel(Surface, 0, 0) = 0x11223344;
    *Pixel(Surface, 99, 49) = 0x55667788;
    ResetCalls();
    SetWindowRect(&Top, 10, 20, 130, 80);
    Again = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK_MSG(Again == Redirection, "a resize makes a new redirection");
    Resized = W32kRedirectionSurface(Redirection);
    HOST_CHECK(Resized != Surface && SectionCount == 2);
    HOST_CHECK(Redirection->Width == 120 && Redirection->Height == 60 && Redirection->Stride == 480);
    HOST_CHECK_MSG(Redirection->Generation == 2, "a resize keeps generation %lu", (unsigned long)Redirection->Generation);
    HOST_CHECK(Redirection->SurfaceId == 0 && ComposeState.Surfaces[0] == Redirection);
    HOST_CHECK_MSG(Redirection->Held.Section == NULL && Sections[0].References == 0,
                   "a window that was never on the screen keeps its old bitmap");
    HOST_CHECK_MSG(*Pixel(Resized, 0, 0) == 0x11223344 && *Pixel(Resized, 99, 49) == 0x55667788,
                   "a resize loses the kept pixels");
    HOST_CHECK_MSG(RectEquals(&Redirection->Dirty, 0, 0, 120, 60), "a resized backing is not dirty as a whole");
    HOST_CHECK(Resized->Redirection == Redirection && Surface->Redirection == NULL);
    HOST_CHECK_MSG(ChangedCalls == 1 && ChangedTopLevel == &Top, "the DCs of the window are not retargeted");
    HOST_CHECK_MSG(ReleasedCalls == 1 && ReleasedSurface == Surface && ReleasedWhileLive,
                   "the DCs drawing into the old bitmap are not released before it goes");
    HOST_CHECK(CONTAINING_RECORD(Surface, FAKE_SURFACE, Surface)->Freed);
    HOST_CHECK_MSG(!Views[0].Mapped, "the old view stays mapped");
    HOST_CHECK(Views[1].Mapped);

    ResetCalls();
    SetWindowRect(&Top, 10, 20, 90, 60);
    Again = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK(Again == Redirection && Redirection->Generation == 3);
    HOST_CHECK(Sections[1].References == 0);

    /* The screen keeps the picture of the old size until the window has painted the new one */
    Shown = Redirection->Section;
    Redirection->Shown = TRUE;
    Redirection->UpdateId = 7;
    Redirection->ShownRect = Top.WindowRect;
    Top.Style |= WS_VISIBLE;
    TreeAwaitsPaint = TRUE;
    SetWindowRect(&Top, 10, 20, 210, 120);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Generation == 4);
    HOST_CHECK_MSG(Redirection->Held.Section == Shown && Redirection->Held.Generation == 3 && Redirection->Held.UpdateId == 7 &&
                   Redirection->Held.Width == 80 && Redirection->Held.Height == 40, "a resize drops the picture on the screen");
    SetWindowRect(&Top, 10, 20, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Generation == 5);
    HOST_CHECK_MSG(Redirection->Held.Section == Shown && Redirection->Held.Generation == 3,
                   "a second size replaces the picture on the screen");
    HOST_CHECK(W32kRefreshHeldPicture(Redirection, Redirection->Held.Since));
    HOST_CHECK_MSG(W32kRefreshHeldPicture(Redirection, Redirection->Held.Since - 1), "a picture held after the frame began is dropped");
    TreeAwaitsPaint = FALSE;
    W32kCompositionPaintOpened(&Top);
    HOST_CHECK_MSG(W32kRefreshHeldPicture(Redirection, Redirection->Held.Since), "the held picture ends inside of the WM_PAINT");
    DrawInto(Redirection, 0, 0, 80, 40);
    W32kCompositionPaintClosed(&Top);
    W32kCompositionPaintClosed(&Top);
    HOST_CHECK(Redirection->OpenPaints == 0);
    TestPaintSince(Redirection);
    HOST_CHECK(!W32kRefreshHeldPicture(Redirection, Redirection->Held.Since));
    HOST_CHECK_MSG(Redirection->Held.Section == NULL && Sections[2].References == 0, "a painted window keeps its old picture");
    TreeAwaitsPaint = TRUE;
    Redirection->Width = 80;
    SetWindowRect(&Top, 10, 20, 210, 120);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section != NULL);
    HOST_CHECK_MSG(!W32kRefreshHeldPicture(Redirection, Redirection->Held.Since + W32K_HELD_PICTURE_TIME),
                   "a window that never paints keeps its old picture for good");
    TreeAwaitsPaint = FALSE;
    Redirection->Shown = FALSE;
    Redirection->UpdateId = 0;
    SetWindowRect(&Top, 10, 20, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section == NULL);
    HOST_CHECK(*Pixel(W32kRedirectionSurface(Redirection), 0, 0) == 0x11223344);

    TestLateContent(Redirection);
    Redirection->Shown = FALSE;
    Redirection->UpdateId = 0;
    SetWindowRect(&Top, 10, 20, 90, 60);
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Held.Section == NULL);

    ResetCalls();
    SetWindowRect(&Top, 10, 20, 10, 60);
    HOST_CHECK_MSG(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && Redirection->Width == 80,
                   "an empty window rectangle replaces the backing");
    SetWindowRect(&Top, 10, 20, 90, 60);

    ResetCalls();
    Surface = W32kRedirectionSurface(Redirection);
    Frees = HostPoolFrees;
    Top.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    HOST_CHECK_MSG(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection, "a WS_EX_NOREDIRECTIONBITMAP window loses its composition entry");
    HOST_CHECK(Top.Redirection == Redirection && ComposeState.Surfaces[0] == Redirection);
    HOST_CHECK_MSG(W32kRedirectionSurface(Redirection) == NULL && Redirection->Section == NULL &&
                   Redirection->Held.Section == NULL && Redirection->Generation == 0 && Redirection->Stride == 0,
                   "a WS_EX_NOREDIRECTIONBITMAP window keeps its bitmap");
    HOST_CHECK(ReleasedCalls == 1 && ReleasedSurface == Surface && ReleasedWhileLive);
    HOST_CHECK(CONTAINING_RECORD(Surface, FAKE_SURFACE, Surface)->Freed);
    HOST_CHECK_MSG(Sections[SectionCount - 2].References == 0 && Sections[SectionCount - 1].References == 0, "a dropped bitmap keeps its sections");
    HOST_CHECK(!Views[SectionCount - 2].Mapped && !Views[SectionCount - 1].Mapped);
    HOST_CHECK(HostPoolFrees == Frees);
    HOST_CHECK_MSG(RectDamageCalls == 0, "a backing never shown damages the screen");
    HOST_CHECK_MSG(DxFrees == 0, "dropping the bitmap releases the client surfaces");
    Count = SectionCount;
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == Redirection && SectionCount == Count);

    ResetCalls();
    ComposeState.Compositor = NULL;
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == NULL);
    HOST_CHECK_MSG(Top.Redirection == Redirection, "a paint without a compositor drops what waits for the next one");
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK(W32kCreateOrGetRedirectionBitmap(&Top) == NULL);
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK_MSG(Top.Redirection == NULL && ComposeState.Surfaces[0] == NULL, "a window no longer composed keeps its entry");
    HOST_CHECK(IsListEmpty(&ComposeState.Redirections));
    HOST_CHECK(HostPoolFrees == Frees + 1);
    HOST_CHECK_MSG(DxFrees == 1, "the client surfaces of a deleted entry are not released");
    HOST_CHECK_MSG(AttributeFrees == 1, "the window attributes of a deleted entry are not released");
    HOST_CHECK(ReleasedCalls == 0);
    Top.ExStyle &= ~WS_EX_NOREDIRECTIONBITMAP;
    HOST_CHECK(DamageLocks == 0);
}

static VOID TestShownDelete(VOID)
{
    PW32K_REDIRECTION Redirection;

    ResetCalls();
    SetWindowRect(&Top, 10, 20, 110, 70);
    Redirection = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK(Redirection != NULL);
    if (Redirection == NULL)
        return;
    HOST_CHECK_MSG(Redirection->SurfaceId == 0, "a freed surface slot is not reused");
    Redirection->Shown = TRUE;
    Redirection->ShownRect = Top.WindowRect;

    ResetCalls();
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    W32kCleanupWindowRedirection(&Top);
    HOST_CHECK(Top.Redirection == NULL && IsListEmpty(&ComposeState.Redirections));
    HOST_CHECK_MSG(RectDamageCalls == 1 && RectEquals(&DamageRect, 10, 20, 110, 70),
                   "the screen under a destroyed shown window is not damaged");
    W32kCleanupWindowRedirection(&Top);
    HOST_CHECK(Top.Redirection == NULL);
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
}

static VOID TestPark(VOID)
{
    PW32K_REDIRECTION Redirection;
    PW32K_SURFACE Surface;
    ULONG Generation;
    ULONG Frees = HostPoolFrees;

    /* What a window drew itself is drawn again */
    SetWindowRect(&Top, 10, 20, 110, 70);
    Redirection = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK(Redirection != NULL);
    if (Redirection == NULL)
        return;
    ComposeState.Compositor = NULL;
    ResetCalls();
    W32kParkRedirection(&ComposeState, Redirection);
    HOST_CHECK(DxParks == 1 && AttributeFrees == 1);
    HOST_CHECK_MSG(Top.Redirection == NULL && HostPoolFrees == Frees + 1, "an ordinary window keeps its bitmap");
    HOST_CHECK_MSG(W32kCreateOrGetRedirectionBitmap(&Top) == NULL && Top.Redirection == NULL,
                   "a window gets a bitmap without a compositor");

    /* The picture of UpdateLayeredWindow waits for the next compositor */
    Top.Flags |= W32K_WINDOW_LAYERED_DRAWN;
    Surface = W32kReferenceLayerSurface(&Top);
    HOST_CHECK_MSG(Surface != NULL && Top.Redirection != NULL, "a layered window has no place for a picture without a compositor");
    if (Surface == NULL)
        return;
    W32kDereferenceGdiObject(Surface);
    *Pixel(Surface, 3, 4) = 0x80112233;
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    W32kAdoptRedirections(&ComposeState);
    Redirection = Top.Redirection;
    HOST_CHECK(Redirection != NULL && W32kRedirectionSurface(Redirection) == Surface);
    if (Redirection == NULL)
        return;
    Redirection->Shown = TRUE;
    Redirection->Revealed = TRUE;
    Redirection->UpdateId = 7;
    Redirection->FrameSequence = 9;
    Redirection->WholeDamaged = FALSE;
    RtlZeroMemory(&Redirection->Dirty, sizeof(Redirection->Dirty));
    Generation = Redirection->Generation;
    ComposeState.Compositor = NULL;
    ResetCalls();
    W32kParkRedirection(&ComposeState, Redirection);
    HOST_CHECK_MSG(Top.Redirection == Redirection && W32kRedirectionSurface(Redirection) == Surface &&
                   *Pixel(Surface, 3, 4) == 0x80112233, "the picture of a layered window ends with the compositor");
    HOST_CHECK_MSG(ReleasedCalls == 1 && ReleasedSurface == Surface && ReleasedWhileLive,
                   "DCs keep drawing into a bitmap nobody shows");
    HOST_CHECK_MSG(Redirection->Generation > Generation, "the next compositor takes the kept bitmap for one it knows");
    HOST_CHECK(Redirection->UpdateId == 0 && Redirection->FrameSequence == 0 && !Redirection->Shown && !Redirection->Revealed);
    HOST_CHECK_MSG(RectEquals(&Redirection->Dirty, 0, 0, 100, 50) && Redirection->WholeDamaged,
                   "the next compositor does not read the whole kept picture");
    HOST_CHECK(AttributeFrees == 1 && DamageLocks == 0);
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    W32kAdoptRedirections(&ComposeState);
    HOST_CHECK_MSG(Top.Redirection == Redirection && *Pixel(W32kRedirectionSurface(Redirection), 3, 4) == 0x80112233,
                   "the next compositor does not get the kept picture");

    /* Without a compositor nothing hides a protected picture from other programs */
    Top.DisplayAffinity = WDA_EXCLUDEFROMCAPTURE;
    ComposeState.Compositor = NULL;
    W32kParkRedirection(&ComposeState, Redirection);
    HOST_CHECK_MSG(Top.Redirection == NULL, "a protected picture is kept without a compositor");
    HOST_CHECK_MSG(W32kReferenceLayerSurface(&Top) == NULL && Top.Redirection == NULL,
                   "a protected picture is stored without a compositor");
    Top.DisplayAffinity = WDA_NONE;
    Top.Flags &= ~W32K_WINDOW_LAYERED_DRAWN;

    /* The last flip frame stays, the bitmap beside it goes */
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    Redirection = W32kCreateOrGetRedirectionBitmap(&Top);
    HOST_CHECK(Redirection != NULL);
    if (Redirection == NULL)
        return;
    ComposeState.Compositor = NULL;
    FlipFrame = TRUE;
    PictureDrops = 0;
    W32kParkRedirection(&ComposeState, Redirection);
    FlipFrame = FALSE;
    HOST_CHECK_MSG(Top.Redirection == Redirection && ComposeState.Surfaces[Redirection->SurfaceId] == Redirection,
                   "the last flip frame goes with the compositor");
    HOST_CHECK(W32kRedirectionSurface(Redirection) == NULL && Redirection->Section == NULL && PictureDrops != 0);
    HOST_CHECK_MSG(!W32kIsComposedTopLevel(&Top) && W32kIsComposableTopLevel(&Top), "a window is composed without a compositor");
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    W32kAdoptRedirections(&ComposeState);
    HOST_CHECK_MSG(Top.Redirection == Redirection && W32kRedirectionSurface(Redirection) != NULL,
                   "a window with a kept frame has no bitmap to draw into");
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    W32kCleanupWindowRedirection(&Top);
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK(Top.Redirection == NULL && IsListEmpty(&ComposeState.Redirections));
}

static VOID TestParentChange(VOID)
{
    PW32K_REDIRECTION Redirection;
    ULONG SurfaceId;

    ResetCalls();
    SetWindowRect(&Top, 10, 20, 110, 70);
    SetWindowRect(&Child, 20, 30, 60, 50);
    Child.Parent = &DesktopWindow;
    Redirection = W32kCreateOrGetRedirectionBitmap(&Child);
    HOST_CHECK(Redirection != NULL && !Redirection->Child && Redirection->Surface != NULL);
    if (Redirection == NULL)
        return;
    SurfaceId = Redirection->SurfaceId;
    Redirection->Dx.GlobalShare = 0x40;
    Redirection->Shown = TRUE;
    Redirection->ShownRect = Child.WindowRect;

    Child.Parent = &Top;
    ResetCalls();
    W32kUpdateRedirectionParent(&ComposeState, Redirection);
    HOST_CHECK_MSG(Child.Redirection == Redirection && Redirection->SurfaceId == SurfaceId && DxFrees == 0,
                   "a window that becomes a child loses its frame");
    HOST_CHECK_MSG(Redirection->Child && Redirection->Surface == NULL && Redirection->Generation == 0,
                   "a window that becomes a child keeps its bitmap");
    HOST_CHECK(RectDamageCalls == 1 && RectEquals(&DamageRect, 20, 30, 60, 50) && !Redirection->Shown);
    HOST_CHECK(W32kGetChildFrameEntry(&Child, &Top) == Redirection);
    ResetCalls();
    W32kUpdateRedirectionParent(&ComposeState, Redirection);
    HOST_CHECK(DamageCalls == 0 && Child.Redirection == Redirection);

    Child.Parent = &DesktopWindow;
    HOST_CHECK_MSG(W32kCreateOrGetRedirectionBitmap(&Child) == Redirection && !Redirection->Child &&
                   Redirection->Surface != NULL && DxFrees == 0,
                   "a child that becomes a top-level window loses its frame");

    Child.Parent = &Top;
    ChildEntriesFull = TRUE;
    W32kUpdateRedirectionParent(&ComposeState, Redirection);
    HOST_CHECK_MSG(Child.Redirection == NULL && DxFrees == 1, "a frame stays without a free surface for a child");
    HOST_CHECK(W32kGetChildFrameEntry(&Child, &Top) == NULL);
    ChildEntriesFull = FALSE;

    Child.Parent = &DesktopWindow;
    Redirection = W32kCreateOrGetRedirectionBitmap(&Child);
    HOST_CHECK(Redirection != NULL);
    Child.Parent = &Top;
    if (Redirection != NULL)
        W32kUpdateRedirectionParent(&ComposeState, Redirection);
    HOST_CHECK_MSG(Child.Redirection == NULL, "a child without a frame keeps an entry");

    Redirection = W32kGetChildFrameEntry(&Child, &Top);
    HOST_CHECK(Redirection != NULL && Redirection->Child && Redirection->Window == &Child);
    ComposeState.Compositor = NULL;
    if (Redirection != NULL)
        W32kUpdateRedirectionParent(&ComposeState, Redirection);
    HOST_CHECK_MSG(Child.Redirection == Redirection, "a child frame does not wait for the next compositor");
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    if (Child.Redirection != NULL)
        W32kUpdateRedirectionParent(&ComposeState, Redirection);
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK(Child.Redirection == NULL && IsListEmpty(&ComposeState.Redirections));
}

static VOID TestPrimaryDraw(VOID)
{
    RECTL Drawn;

    Drawn.left = 1;
    Drawn.top = 2;
    Drawn.right = 3;
    Drawn.bottom = 4;

    ResetCalls();
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    W32kCompositionSurfaceDrawn(&Primary.SurfObj, &Drawn);
    HOST_CHECK_MSG(DamageCalls == 1 && FullDamageCalls == 1 && RectDamageCalls == 1 && RectEquals(&DamageRect, 1, 2, 3, 4),
                   "a draw on the primary surface under the compositor does not refresh the frame");

    ResetCalls();
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    W32kCompositionSurfaceDrawn(&Primary.SurfObj, &Drawn);
    HOST_CHECK_MSG(DamageCalls == 0, "the compositor's own draws on the primary surface damage its frame");

    ResetCalls();
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    ComposeState.Compositor = NULL;
    W32kCompositionSurfaceDrawn(&Primary.SurfObj, &Drawn);
    HOST_CHECK(DamageCalls == 0);
    ComposeState.Compositor = (PEPROCESS)&DwmProcessObject;

    ResetCalls();
    Primary.Pdev = NULL;
    W32kCompositionSurfaceDrawn(&Primary.SurfObj, &Drawn);
    HOST_CHECK_MSG(DamageCalls == 0, "a draw on a bitmap that is not redirected damages the frame");
    Primary.Pdev = &Pdev;

    ResetCalls();
    HostSessionDetached = TRUE;
    W32kCompositionSurfaceDrawn(&Primary.SurfObj, &Drawn);
    HostSessionDetached = FALSE;
    HOST_CHECK_MSG(DamageCalls == 0, "a draw outside a session reaches the compositor state");
    HOST_CHECK(DamageLocks == 0);
}

int main(void)
{
    HostSessionState.FullState = &ComposeState;
    InitializeListHead(&ComposeState.Redirections);
    ComposeState.NextGeneration = 1;

    AppProcess.Process = (PEPROCESS)&AppProcessObject;
    DwmProcess.Process = (PEPROCESS)&DwmProcessObject;
    AppThread.Process = &AppProcess;
    DwmThread.Process = &DwmProcess;

    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    SetWindowRect(&DesktopWindow, 0, 0, 640, 480);
    Top.Parent = &DesktopWindow;
    Top.Thread = &AppThread;
    Top.Style = WS_VISIBLE;
    Child.Parent = &Top;
    Child.Thread = &AppThread;
    Child.Style = WS_CHILD | WS_VISIBLE;
    MessageParent.Flags = W32K_WINDOW_MESSAGE;
    MessageWindow.Parent = &MessageParent;
    MessageWindow.Thread = &AppThread;
    DwmWindow.Parent = &DesktopWindow;
    DwmWindow.Thread = &DwmThread;

    Pdev.PrimarySurface = &Primary;
    Primary.Pdev = &Pdev;
    Primary.SurfObj.iBitmapFormat = BMF_32BPP;

    LockDepth = 1;
    TestTopLevel();
    TestLifetime();
    TestShownDelete();
    TestPark();
    TestParentChange();
    TestPrimaryDraw();
    LockDepth = 0;
    return HOST_CHECK_DONE();
}
