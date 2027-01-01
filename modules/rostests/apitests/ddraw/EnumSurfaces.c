/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirectDraw7::EnumSurfaces checks its flags and refuses colour keys and memory in a creatable description
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

static HRESULT WINAPI CountSurface(IDirectDrawSurface7 *surface, DDSURFACEDESC2 *desc, void *context)
{
    ++*(ULONG *)context;
    if (surface)
        IDirectDrawSurface7_Release(surface);
    return DDENUMRET_OK;
}

static HRESULT WINAPI CountSurface1(IDirectDrawSurface *surface, DDSURFACEDESC *desc, void *context)
{
    ++*(ULONG *)context;
    if (surface)
        IDirectDrawSurface_Release(surface);
    return DDENUMRET_OK;
}

static HRESULT WINAPI CountSurface4(IDirectDrawSurface4 *surface, DDSURFACEDESC2 *desc, void *context)
{
    ++*(ULONG *)context;
    if (surface)
        IDirectDrawSurface4_Release(surface);
    return DDENUMRET_OK;
}

static void TestDescriptions(IDirectDraw7 *ddraw)
{
    static const struct
    {
        const char *name;
        DWORD flags;
        DWORD desc_flags;
        DWORD size;
        DWORD width;
        HRESULT expected;
        ULONG count;
    }
    tests[] =
    {
        { "existing, same size", DDENUMSURFACES_DOESEXIST, DDSD_WIDTH | DDSD_HEIGHT, sizeof(DDSURFACEDESC2), 8, DD_OK, 1 },
        { "existing, other size", DDENUMSURFACES_DOESEXIST, DDSD_WIDTH | DDSD_HEIGHT, sizeof(DDSURFACEDESC2), 9, DD_OK, 0 },
        { "existing, anything", DDENUMSURFACES_DOESEXIST, 0, sizeof(DDSURFACEDESC2), 8, DD_OK, 1 },
        { "existing, width", DDENUMSURFACES_DOESEXIST, DDSD_WIDTH, sizeof(DDSURFACEDESC2), 8, DDERR_INVALIDPARAMS, 0 },
        { "all, width", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, DDSD_WIDTH, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "all, height", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, DDSD_HEIGHT, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "all, memory", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, DDSD_LPSURFACE, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "all, short", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, 0, sizeof(DDSURFACEDESC2) - 1, 8,
          DDERR_INVALIDPARAMS, 0 },
        { "all, long", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, 0, sizeof(DDSURFACEDESC2) + 1, 8,
          DDERR_INVALIDPARAMS, 0 },
        { "matching, width", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_MATCH, DDSD_WIDTH, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "other, width", DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_NOMATCH, DDSD_WIDTH, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "creatable, width", DDENUMSURFACES_CANBECREATED | DDENUMSURFACES_MATCH, DDSD_WIDTH, sizeof(DDSURFACEDESC2), 8,
          DDERR_INVALIDPARAMS, 0 },
        { "creatable, short", DDENUMSURFACES_CANBECREATED | DDENUMSURFACES_MATCH, 0, sizeof(DDSURFACEDESC2) - 1, 8,
          DDERR_INVALIDPARAMS, 0 },
        { "creatable and existing", DDENUMSURFACES_CANBECREATED | DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_MATCH,
          DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT, sizeof(DDSURFACEDESC2), 9, DD_OK, 1 },
    };
    IDirectDrawSurface7 *surface = NULL;
    IDirectDraw *ddraw1 = NULL;
    IDirectDraw2 *ddraw2 = NULL;
    IDirectDraw4 *ddraw4 = NULL;
    DDSURFACEDESC2 desc;
    DDSURFACEDESC desc1;
    ULONG count;
    HRESULT hr;
    UINT i;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    desc.dwWidth = desc.dwHeight = 8;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &surface, NULL);
    ok(hr == DD_OK, "CreateSurface: %#lx\n", hr);
    if (!surface)
        return;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        desc.dwSize = tests[i].size;
        desc.dwFlags = tests[i].desc_flags;
        desc.dwWidth = tests[i].width;
        count = 0;
        hr = IDirectDraw7_EnumSurfaces(ddraw, tests[i].flags, &desc, &count, CountSurface);
        ok(hr == tests[i].expected, "%s: %#lx\n", tests[i].name, hr);
        ok(count == tests[i].count, "%s: %lu surfaces\n", tests[i].name, count);
    }
    count = 0;
    hr = IDirectDraw7_EnumSurfaces(ddraw, DDENUMSURFACES_DOESEXIST, NULL, &count, CountSurface);
    ok(hr == DDERR_INVALIDPARAMS, "existing, no description: %#lx\n", hr);

    hr = IDirectDraw7_QueryInterface(ddraw, &IID_IDirectDraw, (void **)&ddraw1);
    ok(hr == S_OK, "QueryInterface: %#lx\n", hr);
    if (ddraw1)
    {
        for (i = 0; i < 3; i++)
        {
            memset(&desc1, 0, sizeof(desc1));
            desc1.dwSize = sizeof(desc1) + i - 1;
            count = 0;
            hr = IDirectDraw_EnumSurfaces(ddraw1, DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, &desc1, &count,
                                          CountSurface1);
            ok(hr == (i == 1 ? DD_OK : DDERR_INVALIDPARAMS), "version 1, size %lu: %#lx\n", desc1.dwSize, hr);
            ok(count == (i == 1), "version 1, size %lu: %lu surfaces\n", desc1.dwSize, count);
        }
        IDirectDraw_Release(ddraw1);
    }
    hr = IDirectDraw7_QueryInterface(ddraw, &IID_IDirectDraw2, (void **)&ddraw2);
    ok(hr == S_OK, "QueryInterface: %#lx\n", hr);
    if (ddraw2)
    {
        for (i = 0; i < 3; i++)
        {
            memset(&desc1, 0, sizeof(desc1));
            desc1.dwSize = sizeof(desc1) + i - 1;
            count = 0;
            hr = IDirectDraw2_EnumSurfaces(ddraw2, DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_ALL, &desc1, &count,
                                           CountSurface1);
            ok(hr == (i == 1 ? DD_OK : DDERR_INVALIDPARAMS), "version 2, size %lu: %#lx\n", desc1.dwSize, hr);
            ok(count == (i == 1), "version 2, size %lu: %lu surfaces\n", desc1.dwSize, count);
        }
        IDirectDraw2_Release(ddraw2);
    }
    hr = IDirectDraw7_QueryInterface(ddraw, &IID_IDirectDraw4, (void **)&ddraw4);
    ok(hr == S_OK, "QueryInterface: %#lx\n", hr);
    if (ddraw4)
    {
        for (i = 0; i < ARRAYSIZE(tests); i++)
        {
            desc.dwSize = tests[i].size;
            desc.dwFlags = tests[i].desc_flags;
            desc.dwWidth = tests[i].width;
            count = 0;
            hr = IDirectDraw4_EnumSurfaces(ddraw4, tests[i].flags, &desc, &count, CountSurface4);
            ok(hr == tests[i].expected, "version 4, %s: %#lx\n", tests[i].name, hr);
            ok(count == tests[i].count, "version 4, %s: %lu surfaces\n", tests[i].name, count);
        }
        IDirectDraw4_Release(ddraw4);
    }
    IDirectDrawSurface7_Release(surface);
}

START_TEST(EnumSurfaces)
{
    static const struct
    {
        const char *name;
        DWORD flags;
        DWORD caps;
        HRESULT expected;
    }
    tests[] =
    {
        { "caps and size", DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT, DDSCAPS_OFFSCREENPLAIN, DD_OK },
        { "caps", DDSD_CAPS, DDSCAPS_OFFSCREENPLAIN, DD_OK },
        { "size", DDSD_WIDTH | DDSD_HEIGHT, 0, DD_OK },
        { "nothing", 0, 0, DD_OK },
        { "pitch", DDSD_PITCH, 0, DD_OK },
        { "source blit key", DDSD_CKSRCBLT, 0, DDERR_INVALIDPARAMS },
        { "caps and source blit key", DDSD_CAPS | DDSD_CKSRCBLT, DDSCAPS_OFFSCREENPLAIN, DDERR_INVALIDPARAMS },
        { "destination blit key", DDSD_CKDESTBLT, 0, DDERR_INVALIDPARAMS },
        { "source overlay key", DDSD_CKSRCOVERLAY, 0, DDERR_INVALIDPARAMS },
        { "destination overlay key", DDSD_CKDESTOVERLAY, 0, DDERR_INVALIDPARAMS },
        { "surface memory", DDSD_LPSURFACE, 0, DDERR_INVALIDPARAMS },
    };
    static const struct
    {
        DWORD flags;
        BOOL with_desc;
        HRESULT expected;
    }
    flag_tests[] =
    {
        { DDENUMSURFACES_ALL | DDENUMSURFACES_DOESEXIST, FALSE, DD_OK },
        { 0x20 | DDENUMSURFACES_ALL | DDENUMSURFACES_DOESEXIST, FALSE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_ALL | DDENUMSURFACES_MATCH | DDENUMSURFACES_DOESEXIST, FALSE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_MATCH | DDENUMSURFACES_DOESEXIST, FALSE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_MATCH | DDENUMSURFACES_NOMATCH | DDENUMSURFACES_DOESEXIST, TRUE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_ALL, FALSE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_ALL | DDENUMSURFACES_CANBECREATED, FALSE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_NOMATCH | DDENUMSURFACES_CANBECREATED, TRUE, DDERR_INVALIDPARAMS },
        { DDENUMSURFACES_ALL | DDENUMSURFACES_DOESEXIST | DDENUMSURFACES_CANBECREATED, FALSE, DDERR_INVALIDPARAMS },
    };
    IDirectDraw7 *ddraw = NULL;
    DDSURFACEDESC2 desc;
    ULONG count;
    HRESULT hr;
    HWND window;
    UINT i;

    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx: %#lx\n", hr);
    if (!ddraw)
        return;
    window = CreateWindowW(L"static", L"EnumSurfaces", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = tests[i].flags;
        desc.ddsCaps.dwCaps = tests[i].caps;
        desc.dwWidth = 8;
        desc.dwHeight = 8;
        count = 0;
        hr = IDirectDraw7_EnumSurfaces(ddraw, DDENUMSURFACES_MATCH | DDENUMSURFACES_CANBECREATED, &desc, &count,
                                       CountSurface);
        ok(hr == tests[i].expected, "%s: %#lx\n", tests[i].name, hr);
        if (FAILED(tests[i].expected))
            ok(count == 0, "%s: %lu surfaces\n", tests[i].name, count);
    }

    for (i = 0; i < ARRAYSIZE(flag_tests); i++)
    {
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_WIDTH;
        desc.dwWidth = 8;
        count = 0;
        hr = IDirectDraw7_EnumSurfaces(ddraw, flag_tests[i].flags, flag_tests[i].with_desc ? &desc : NULL, &count,
                                       CountSurface);
        ok(hr == flag_tests[i].expected, "flags %#lx: %#lx\n", flag_tests[i].flags, hr);
        if (FAILED(flag_tests[i].expected))
            ok(count == 0, "flags %#lx: %lu surfaces\n", flag_tests[i].flags, count);
    }

    TestDescriptions(ddraw);

    IDirectDraw7_Release(ddraw);
    DestroyWindow(window);
}
