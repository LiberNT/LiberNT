/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for EndBufferedPaint when the exclusion cannot be applied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>

#define CX 40
#define CY 40
#define BACKGROUND 0x000000FF
#define PAINTED 0x00FFFFFF

typedef enum _FAILURE
{
    FailNothing,
    FailSaveDC,
    FailExcludeClipRect
} FAILURE;

static const RECT Target = { 0, 0, CX, CY };
static const RECT Exclude = { 8, 8, 16, 16 };
static const RECT CallerClip = { 4, 4, 30, 30 };

static FAILURE Failure;
static UINT Failed;

static INT WINAPI
HookSaveDC(HDC Dc)
{
    if (Failure != FailSaveDC)
        return SaveDC(Dc);
    Failed++;
    return 0;
}

static INT WINAPI
HookExcludeClipRect(HDC Dc, INT Left, INT Top, INT Right, INT Bottom)
{
    if (Failure != FailExcludeClipRect)
        return ExcludeClipRect(Dc, Left, Top, Right, Bottom);
    Failed++;
    return ERROR;
}

static PULONG_PTR
FindImport(_In_ PCSTR Name)
{
    PBYTE Base = (PBYTE)GetModuleHandleW(L"uxtheme.dll");
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PIMAGE_THUNK_DATA Names, Functions;

    Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base +
             Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; Import->Name != 0; Import++)
    {
        Names = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        Functions = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);
        for (; Names->u1.AddressOfData != 0; Names++, Functions++)
        {
            if (!IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal) &&
                strcmp((PCSTR)((PIMAGE_IMPORT_BY_NAME)(Base + Names->u1.AddressOfData))->Name, Name) == 0)
            {
                return (PULONG_PTR)&Functions->u1.Function;
            }
        }
    }
    return NULL;
}

static ULONG_PTR
ReplaceImport(_In_opt_ PULONG_PTR Import, _In_ ULONG_PTR Function)
{
    ULONG_PTR Old;
    DWORD Protect;

    if (Import == NULL || !VirtualProtect(Import, sizeof(*Import), PAGE_READWRITE, &Protect))
        return 0;
    Old = *Import;
    *Import = Function;
    VirtualProtect(Import, sizeof(*Import), Protect, &Protect);
    return Old;
}

static VOID
TestFailure(_In_ FAILURE Fail, _In_ BOOL UseExclude, _In_ BOOL UseBlend, _In_ BOOL UseClip)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), CX, -CY, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, 0 };
    BP_PAINTPARAMS Params = { sizeof(Params), 0, UseExclude ? &Exclude : NULL, UseBlend ? &Blend : NULL };
    HDC Dc, BufferDc = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HRGN Clip, Region;
    HPAINTBUFFER Buffer;
    HRESULT Result;
    DWORD *Bits, Expected;
    POINT Point;
    UINT Hole = 0, Wrong = 0, i;
    INT Clipped;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Dc == NULL || Bitmap == NULL)
    {
        skip("no surface\n");
        DeleteObject(Bitmap);
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    for (i = 0; i < CX * CY; i++)
        Bits[i] = BACKGROUND;
    Clip = CreateRectRgnIndirect(&CallerClip);
    Region = CreateRectRgn(0, 0, 0, 0);
    if (UseClip)
        SelectClipRgn(Dc, Clip);

    Buffer = BeginBufferedPaint(Dc, &Target, BPBF_TOPDOWNDIB, &Params, &BufferDc);
    ok(Buffer != NULL, "failure %d, exclude %d, blend %d, clip %d: no buffer\n", Fail, UseExclude, UseBlend, UseClip);
    FillRect(BufferDc, &Target, GetStockObject(WHITE_BRUSH));

    Failed = 0;
    Failure = Fail;
    Result = EndBufferedPaint(Buffer, TRUE);
    Failure = FailNothing;
    ok(Result == S_OK, "failure %d, exclude %d, blend %d, clip %d: EndBufferedPaint returned %#lx\n",
       Fail, UseExclude, UseBlend, UseClip, Result);

    GdiFlush();
    for (Point.y = 0; Point.y < CY; Point.y++)
    {
        for (Point.x = 0; Point.x < CX; Point.x++)
        {
            Expected = Failed || (UseClip && !PtInRect(&CallerClip, Point)) ? BACKGROUND : PAINTED;
            if (UseExclude && PtInRect(&Exclude, Point))
                Hole += (Bits[Point.y * CX + Point.x] & 0xFFFFFF) != BACKGROUND;
            else
                Wrong += (Bits[Point.y * CX + Point.x] & 0xFFFFFF) != Expected;
        }
    }
    ok(Hole == 0, "failure %d, exclude %d, blend %d, clip %d: %u excluded pixels changed\n",
       Fail, UseExclude, UseBlend, UseClip, Hole);
    ok(Wrong == 0, "failure %d, exclude %d, blend %d, clip %d: %u wrong pixels\n",
       Fail, UseExclude, UseBlend, UseClip, Wrong);

    Clipped = GetClipRgn(Dc, Region);
    ok(Clipped == UseClip, "failure %d, exclude %d, blend %d, clip %d: GetClipRgn returned %d\n",
       Fail, UseExclude, UseBlend, UseClip, Clipped);
    if (UseClip)
        ok(EqualRgn(Region, Clip), "failure %d, exclude %d, blend %d: the clip region changed\n", Fail, UseExclude, UseBlend);

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    DeleteObject(Clip);
    DeleteObject(Region);
}

START_TEST(BufferedPaintFailure)
{
    PULONG_PTR SaveImport, ExcludeImport;
    ULONG_PTR OldSave, OldExclude;
    DWORD Objects;
    INT i;

    BufferedPaintInit();

    SaveImport = FindImport("SaveDC");
    ExcludeImport = FindImport("ExcludeClipRect");
    OldSave = ReplaceImport(SaveImport, (ULONG_PTR)HookSaveDC);
    OldExclude = ReplaceImport(ExcludeImport, (ULONG_PTR)HookExcludeClipRect);
    ok(OldExclude != 0, "ExcludeClipRect is not hooked\n");

    for (i = 0; i < 8; i++)
    {
        TestFailure(FailNothing, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0);
        TestFailure(FailSaveDC, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0);
    }
    /* Windows 11 leaves a clip region in a target that had none */
    TestFailure(FailExcludeClipRect, TRUE, FALSE, TRUE);
    ok(Failed == 1, "ExcludeClipRect failed %u times\n", Failed);
    TestFailure(FailExcludeClipRect, TRUE, TRUE, TRUE);
    ok(Failed == 1, "ExcludeClipRect failed %u times\n", Failed);

    Objects = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (i = 0; i < 10; i++)
    {
        TestFailure(FailSaveDC, TRUE, FALSE, TRUE);
        TestFailure(FailExcludeClipRect, TRUE, FALSE, TRUE);
    }
    ok_eq_ulong(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), Objects);

    if (OldSave != 0)
        ReplaceImport(SaveImport, OldSave);
    if (OldExclude != 0)
        ReplaceImport(ExcludeImport, OldExclude);
    BufferedPaintUnInit();
}
