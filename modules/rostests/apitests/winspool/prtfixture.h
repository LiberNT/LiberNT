/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared asymmetric two-page print fixture for the printing output contract
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 *
 * The fixture generator renders two distinguishable pages through a printer DC.
 * It is compiled into both prtprobe.exe and winspool_apitest.exe and runs
 * unmodified on Windows 11 and LiberNT, as the SDD test protocol requires.
 *
 * Page 1: job nonce text, orientation arrow, black border, RGB patches,
 *         corner marks.
 * Page 2: different nonce, diagonal, generated bitmap, non-ASCII text in a
 *         pinned font.
 *
 * All geometry is expressed in per-mille of the page dimensions so the same
 * drawing scales with paper size and orientation. The metadata written next
 * to the output artifact lets the host-side independent verifier rasterize
 * the emitted PDF and find every marker within a written tolerance.
 */
#pragma once

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>

/* Per-mille geometry of the fixture, in thousandths of the page width/height.
 * These constants are part of the output contract: the host-side verifier
 * uses the same values. */
#define PRTF_BORDER_INSET_PM    50   /* border inset from each edge, per-mille of the smaller dimension */
#define PRTF_CORNER_MARK_PM     20   /* corner mark square size, per-mille of the smaller dimension */
#define PRTF_NONCE_X_PM        100   /* nonce text left edge, per-mille of width */
#define PRTF_NONCE_Y_PM        100   /* nonce text top edge, per-mille of height */
#define PRTF_NONCE_HEIGHT_PM    30   /* nonce font height, per-mille of height */
#define PRTF_ARROW_CX_PM       500   /* orientation arrow center x, per-mille of width */
#define PRTF_ARROW_CY_PM       350   /* orientation arrow center y, per-mille of height */
#define PRTF_ARROW_W_PM        200   /* arrow bounding box width, per-mille of width */
#define PRTF_ARROW_H_PM        150   /* arrow bounding box height, per-mille of height */
#define PRTF_PATCH_Y_PM        700   /* RGB patch row top edge, per-mille of height */
#define PRTF_PATCH_W_PM         80   /* RGB patch square width, per-mille of width */
#define PRTF_PATCH_H_PM         60   /* RGB patch square height, per-mille of height */
#define PRTF_PATCH_R_X_PM      200   /* red patch left edge, per-mille of width */
#define PRTF_PATCH_G_X_PM      400   /* green patch left edge, per-mille of width */
#define PRTF_PATCH_B_X_PM      600   /* blue patch left edge, per-mille of width */
#define PRTF_DIAG_INSET_PM      50   /* diagonal endpoints inset, page 2 */
#define PRTF_BITMAP_X_PM       350   /* bitmap left edge, page 2 */
#define PRTF_BITMAP_Y_PM       350   /* bitmap top edge, page 2 */
#define PRTF_BITMAP_W_PM       300   /* bitmap width, page 2 */
#define PRTF_BITMAP_H_PM       300   /* bitmap height, page 2 */
#define PRTF_UNI_X_PM          100   /* non-ASCII text left edge, page 2 */
#define PRTF_UNI_Y_PM          750   /* non-ASCII text top edge, page 2 */
#define PRTF_UNI_HEIGHT_PM      25   /* non-ASCII font height, page 2 */

#define PRTF_BITMAP_CELLS        8   /* checkerboard cells per axis in the generated bitmap */
#define PRTF_FONT_FACE         L"Courier New"

typedef struct _PRTF_PAGE_INFO
{
    int cxWidth;        /* device pixels per page width as drawn */
    int cyHeight;       /* device pixels per page height as drawn */
    int xDpi;
    int yDpi;
} PRTF_PAGE_INFO;

/* Render fixture page 1 or 2 into the printer DC between StartPage and EndPage.
 * nonce is the per-page unique string drawn into the page. */
BOOL PrtFixture_RenderPage1(HDC hdc, PCWSTR pwszNonce);
BOOL PrtFixture_RenderPage2(HDC hdc, PCWSTR pwszNonce);
void PrtFixture_QueryPageInfo(HDC hdc, PRTF_PAGE_INFO* pInfo);

/* Fill a DEVMODEW for a fixture print job: paper size (DMPAPER_A4/DMPAPER_LETTER
 * or 0 to leave the default) and orientation (DMORIENT_PORTRAIT/DMORIENT_LANDSCAPE
 * or 0 to leave the default). The caller passes a zeroed DEVMODEW of full size. */
void PrtFixture_SetupDevmode(PDEVMODEW pdm, WORD wPaperSize, SHORT sOrientation);
