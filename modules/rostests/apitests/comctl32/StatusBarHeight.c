/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a status bar's height follows the caption button height
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

static LONG
StatusHeight(HWND Parent)
{
    HWND Status = CreateWindowExW(0, STATUSCLASSNAMEW, L"Ln 1, Col 1", WS_CHILD | WS_VISIBLE | CCS_BOTTOM, 0, 0, 0, 0,
                                  Parent, NULL, NULL, NULL);
    RECT Box = { 0 };

    if (!Status)
        return -1;
    SendMessageW(Status, WM_SIZE, 0, 0);
    GetWindowRect(Status, &Box);
    DestroyWindow(Status);
    return Box.bottom - Box.top;
}

static VOID
RestoreMetrics(const NONCLIENTMETRICSW *Saved, INT Minimum)
{
    NONCLIENTMETRICSW Metrics = *Saved;

    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    /* The reported caption width follows the caption height, only SM_CXMIN shows the stored one */
    Metrics.iCaptionWidth -= (GetSystemMetrics(SM_CXMIN) - Minimum) / 3;
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
}

static VOID
MeasureBoth(HWND Parent, const NONCLIENTMETRICSW *Saved, LONG *Normal, LONG *Taller)
{
    NONCLIENTMETRICSW Tall = *Saved;
    INT Minimum = GetSystemMetrics(SM_CXMIN);

    *Normal = StatusHeight(Parent);
    Tall.iCaptionHeight = Saved->iCaptionHeight + 20;
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Tall), &Tall, 0);
    *Taller = StatusHeight(Parent);
    RestoreMetrics(Saved, Minimum);
}

START_TEST(StatusBarHeight)
{
    NONCLIENTMETRICSW Saved = { sizeof(Saved) };
    HWND Parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    HANDLE ActCtx;
    ULONG_PTR Cookie;
    LONG Normal, Taller;
    INT Size = GetSystemMetrics(SM_CYSIZE);
    INT Minimum = GetSystemMetrics(SM_CXMIN);

    ok(Parent != NULL, "The parent window could not be created\n");
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0), "The metrics could not be read\n");
    if (!Parent)
        return;
    MeasureBoth(Parent, &Saved, &Normal, &Taller);
    trace("version 6: status %ld at SM_CYSIZE %d, %ld with a caption 20 pixels taller\n", Normal, Size, Taller);
    ok(Normal > 0 && Taller == Normal, "A version 6 status bar grows from %ld to %ld with the caption buttons\n", Normal,
       Taller);

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx != INVALID_HANDLE_VALUE && ActivateActCtx(ActCtx, &Cookie))
    {
        MeasureBoth(Parent, &Saved, &Normal, &Taller);
        trace("version 5: status %ld at SM_CYSIZE %d, %ld with a caption 20 pixels taller\n", Normal, Size, Taller);
        ok(Normal > 0 && Taller == Normal, "A version 5 status bar grows from %ld to %ld with the caption buttons\n",
           Normal, Taller);
        DeactivateActCtx(0, Cookie);
        ReleaseActCtx(ActCtx);
    }
    else
        skip("comctl32v5.manifest is not next to the test\n");
    ok(GetSystemMetrics(SM_CYSIZE) == Size, "The caption height was not restored\n");
    ok(GetSystemMetrics(SM_CXMIN) == Minimum, "The minimum window width is %d instead of %d after the test\n",
       GetSystemMetrics(SM_CXMIN), Minimum);
    DestroyWindow(Parent);
}
