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

#define PRTF_BORDER_INSET_PM    50
#define PRTF_CORNER_MARK_PM     20
#define PRTF_NONCE_X_PM        100
#define PRTF_NONCE_Y_PM        100
#define PRTF_NONCE_HEIGHT_PM    30
#define PRTF_ARROW_CX_PM       500
#define PRTF_ARROW_CY_PM       350
#define PRTF_ARROW_W_PM        200
#define PRTF_ARROW_H_PM        150
#define PRTF_PATCH_Y_PM        700
#define PRTF_PATCH_W_PM         80
#define PRTF_PATCH_H_PM         60
#define PRTF_PATCH_R_X_PM      200
#define PRTF_PATCH_G_X_PM      400
#define PRTF_PATCH_B_X_PM      600
#define PRTF_DIAG_INSET_PM      50
#define PRTF_BITMAP_X_PM       350
#define PRTF_BITMAP_Y_PM       350
#define PRTF_BITMAP_W_PM       300
#define PRTF_BITMAP_H_PM       300
#define PRTF_UNI_X_PM          100
#define PRTF_UNI_Y_PM          750
#define PRTF_UNI_HEIGHT_PM      25

#define PRTF_BITMAP_CELLS        8
#define PRTF_FONT_FACE         L"Courier New"

typedef struct _PRTF_PAGE_INFO
{
    int cxWidth;
    int cyHeight;
    int xDpi;
    int yDpi;
} PRTF_PAGE_INFO;

BOOL PrtFixture_RenderPage1(HDC hdc, PCWSTR pwszNonce);
BOOL PrtFixture_RenderPage2(HDC hdc, PCWSTR pwszNonce);
void PrtFixture_QueryPageInfo(HDC hdc, PRTF_PAGE_INFO* pInfo);

void PrtFixture_SetupDevmode(PDEVMODEW pdm, WORD wPaperSize, SHORT sOrientation);
