/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which cooperative level changes lose the DirectDraw surfaces
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <ddraw.h>

#define NORMAL DDSCL_NORMAL
#define EXCLUSIVE (DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN)

static IDirectDraw7 *DirectDraw;
static IDirectDrawSurface7 *Surfaces[3];
static const char *const Names[3] = {"primary", "video memory", "system memory"};

static void PumpMessages(void)
{
    MSG Message;

    while (PeekMessageA(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Message);
}

static void CheckLost(const char *Step, HRESULT Expected)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Surfaces); ++Index)
    {
        HRESULT Wanted = Index == 2 ? DD_OK : Expected, Result = IDirectDrawSurface7_IsLost(Surfaces[Index]);

        ok(Result == Wanted, "%s: the %s surface gives %08lx, expected %08lx\n", Step, Names[Index], Result, Wanted);
    }
}

static void Restore(const char *Step)
{
    UINT Index;

    for (Index = 0; Index < 2; ++Index)
    {
        HRESULT Result = IDirectDrawSurface7_Restore(Surfaces[Index]);

        ok(Result == DD_OK, "%s: restoring the %s surface gives %08lx\n", Step, Names[Index], Result);
    }
}

static void SetLevel(const char *Step, HWND Window, DWORD Level, BOOL Lost)
{
    HRESULT Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, Level);

    ok(Result == DD_OK, "%s: SetCooperativeLevel gives %08lx\n", Step, Result);
    CheckLost(Step, Lost ? DDERR_SURFACELOST : DD_OK);
    PumpMessages();
    CheckLost(Step, Lost ? DDERR_SURFACELOST : DD_OK);
    Restore(Step);
    CheckLost(Step, DD_OK);
}

/* A refused request changes nothing, so the next one finds the exclusive mode it left */
static void RefuseLevel(const char *Step, HWND Window, DWORD Level, HRESULT Expected)
{
    HRESULT Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, Level);

    ok(Result == Expected, "%s: SetCooperativeLevel gives %08lx, expected %08lx\n", Step, Result, Expected);
    CheckLost(Step, DD_OK);
    PumpMessages();
    CheckLost(Step, DD_OK);
}

static void Activate(HWND Window)
{
    DWORD Thread = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
    BOOL Attached = Thread && Thread != GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(), Thread, TRUE);

    SetForegroundWindow(Window);
    if (Attached)
        AttachThreadInput(GetCurrentThreadId(), Thread, FALSE);
    PumpMessages();
    ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");
}

static BOOL CreateSurfaces(void)
{
    static const DWORD Caps[3] = {DDSCAPS_PRIMARYSURFACE, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY,
                                  DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY};
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Surfaces); ++Index)
    {
        DDSURFACEDESC2 Desc = {sizeof(Desc)};
        HRESULT Result;

        Desc.dwFlags = DDSD_CAPS;
        Desc.ddsCaps.dwCaps = Caps[Index];
        if (Index != 0)
        {
            Desc.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
            Desc.dwWidth = Desc.dwHeight = 64;
        }
        Result = IDirectDraw7_CreateSurface(DirectDraw, &Desc, &Surfaces[Index], NULL);
        ok(Result == DD_OK, "Creating the %s surface gives %08lx\n", Names[Index], Result);
        if (FAILED(Result))
            return FALSE;
    }
    return TRUE;
}

START_TEST(LostSurfaces)
{
    HRESULT Result;
    HWND Windows[2];
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Windows); ++Index)
    {
        Windows[Index] = CreateWindowA("static", "Lost surfaces", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50 * Index,
                                       50 * Index, 640, 480, NULL, NULL, NULL, NULL);
        ok(Windows[Index] != NULL, "CreateWindowA failed: %lu\n", GetLastError());
    }
    Activate(Windows[0]);
    Result = DirectDrawCreateEx(NULL, (void **)&DirectDraw, &IID_IDirectDraw7, NULL);
    ok(Result == DD_OK, "DirectDrawCreateEx gives %08lx\n", Result);
    if (FAILED(Result))
        return;
    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Windows[0], NORMAL);
    ok(Result == DD_OK, "SetCooperativeLevel gives %08lx\n", Result);
    if (CreateSurfaces())
    {
        SetLevel("normal", Windows[0], NORMAL, FALSE);
        SetLevel("normal to exclusive", Windows[0], EXCLUSIVE, TRUE);
        SetLevel("exclusive again", Windows[0], EXCLUSIVE, FALSE);
        SetLevel("exclusive to normal", Windows[0], NORMAL, FALSE);
        SetLevel("second time to exclusive", Windows[0], EXCLUSIVE, TRUE);
        SetLevel("exclusive without window changes", Windows[0], EXCLUSIVE | DDSCL_NOWINDOWCHANGES, FALSE);
        SetLevel("exclusive to normal again", Windows[0], NORMAL, FALSE);
        SetLevel("third time to exclusive", Windows[0], EXCLUSIVE, TRUE);
        SetLevel("back to normal", Windows[0], NORMAL, FALSE);
        SetLevel("exclusive on another window", Windows[1], EXCLUSIVE, TRUE);
        SetLevel("another window to normal", Windows[1], NORMAL, FALSE);
        SetLevel("exclusive on the first window", Windows[0], EXCLUSIVE, TRUE);
        RefuseLevel("no level", Windows[0], 0, DDERR_INVALIDPARAMS);
        SetLevel("exclusive after no level", Windows[0], EXCLUSIVE, FALSE);
        RefuseLevel("normal with a device window", Windows[0], NORMAL | DDSCL_CREATEDEVICEWINDOW, DDERR_INVALIDPARAMS);
        SetLevel("exclusive after a device window", Windows[0], EXCLUSIVE, FALSE);
        RefuseLevel("normal and exclusive", Windows[0], NORMAL | DDSCL_EXCLUSIVE, DDERR_INVALIDPARAMS);
        SetLevel("exclusive after both", Windows[0], EXCLUSIVE, FALSE);
        RefuseLevel("focus window", Windows[1], DDSCL_SETFOCUSWINDOW, DDERR_HWNDALREADYSET);
        SetLevel("exclusive after a focus window", Windows[0], EXCLUSIVE, FALSE);
        RefuseLevel("normal on no window", (HWND)(ULONG_PTR)0x1234, NORMAL, DDERR_INVALIDPARAMS);
        SetLevel("exclusive after no window", Windows[0], EXCLUSIVE, FALSE);
        RefuseLevel("exclusive on no window", (HWND)(ULONG_PTR)0x1234, EXCLUSIVE, DDERR_INVALIDPARAMS);
        SetLevel("exclusive again after no window", Windows[0], EXCLUSIVE, FALSE);
        SetLevel("normal at the end", Windows[0], NORMAL, FALSE);
        SetLevel("exclusive after the end", Windows[0], EXCLUSIVE, TRUE);
    }
    for (Index = 0; Index < ARRAYSIZE(Surfaces); ++Index)
    {
        if (Surfaces[Index] != NULL)
            IDirectDrawSurface7_Release(Surfaces[Index]);
    }
    IDirectDraw7_Release(DirectDraw);
    for (Index = 0; Index < ARRAYSIZE(Windows); ++Index)
        DestroyWindow(Windows[Index]);
}
