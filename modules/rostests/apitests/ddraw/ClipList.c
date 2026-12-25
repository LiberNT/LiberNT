/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IDirectDrawClipper keeps a clip list as the application gave it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

#define SURFACE_SIZE 64
#define HEADER_SIZE  FIELD_OFFSET(RGNDATA, Buffer)

typedef struct
{
    RGNDATAHEADER header;
    RECT rects[4];
} CLIP_LIST;

static void MakeList(CLIP_LIST *list, const RECT *bound, const RECT *rects, DWORD count)
{
    memset(list, 0, sizeof(*list));
    list->header.dwSize = sizeof(list->header);
    list->header.iType = RDH_RECTANGLES;
    list->header.nCount = count;
    list->header.nRgnSize = count * sizeof(RECT);
    list->header.rcBound = *bound;
    memcpy(list->rects, rects, count * sizeof(RECT));
}

static void CheckList(const char *name, IDirectDrawClipper *clipper, RECT *clip, const CLIP_LIST *expected,
                      DWORD needed)
{
    CLIP_LIST list, untouched;
    DWORD size;
    HRESULT hr;

    size = 0xaaaa;
    hr = IDirectDrawClipper_GetClipList(clipper, clip, NULL, &size);
    ok(hr == DD_OK, "%s: size query %#lx\n", name, hr);
    ok(size == needed, "%s: needs %lu bytes, expected %lu\n", name, size, needed);

    memset(&untouched, 0xcc, sizeof(untouched));
    memset(&list, 0xcc, sizeof(list));
    size = needed - 1;
    hr = IDirectDrawClipper_GetClipList(clipper, clip, (RGNDATA *)&list, &size);
    ok(hr == DDERR_REGIONTOOSMALL, "%s: small buffer %#lx\n", name, hr);
    ok(size == needed, "%s: small buffer needs %lu bytes, expected %lu\n", name, size, needed);
    ok(list.header.nCount == 0, "%s: small buffer has %lu rectangles\n", name, list.header.nCount);
    list.header.nCount = untouched.header.nCount;
    ok(!memcmp(&list, &untouched, sizeof(list)), "%s: more than the count was written to the small buffer\n", name);

    size = needed;
    hr = IDirectDrawClipper_GetClipList(clipper, clip, (RGNDATA *)&list, &size);
    ok(hr == DD_OK, "%s: exact buffer %#lx\n", name, hr);
    ok(size == needed, "%s: exact buffer size became %lu, expected %lu\n", name, size, needed);
    ok(!memcmp(&list.header, &expected->header, sizeof(list.header)), "%s: wrong header in the exact buffer\n", name);
    ok(!memcmp(list.rects, expected->rects, expected->header.nCount * sizeof(RECT)),
       "%s: wrong rectangles in the exact buffer\n", name);
    ok(!memcmp((BYTE *)&list + needed, (BYTE *)&untouched + needed, sizeof(list) - needed),
       "%s: written behind the exact buffer\n", name);

    memset(&list, 0xcc, sizeof(list));
    size = sizeof(list);
    hr = IDirectDrawClipper_GetClipList(clipper, clip, (RGNDATA *)&list, &size);
    ok(hr == DD_OK, "%s: %#lx\n", name, hr);
    ok(size == sizeof(list), "%s: size became %lu\n", name, size);
    ok(!memcmp(&list.header, &expected->header, sizeof(list.header)),
       "%s: header size %lu type %lu count %lu bytes %lu bound %s\n", name, list.header.dwSize, list.header.iType,
       list.header.nCount, list.header.nRgnSize, wine_dbgstr_rect(&list.header.rcBound));
    ok(!memcmp(list.rects, expected->rects, expected->header.nCount * sizeof(RECT)), "%s: first rectangles %s %s\n",
       name, wine_dbgstr_rect(&list.rects[0]), wine_dbgstr_rect(&list.rects[1]));
}

static void TestKeptLists(IDirectDraw7 *ddraw)
{
    static const struct
    {
        const char *name;
        RECT bound;
        RECT rects[3];
        DWORD count;
    }
    tests[] =
    {
        { "one", { 0, 0, 10, 10 }, { { 0, 0, 10, 10 } }, 1 },
        { "bound smaller than the rectangle", { 0, 0, 10, 10 }, { { 1, 2, 30, 40 } }, 1 },
        { "bound larger than the rectangle", { 0, 0, 50, 50 }, { { 1, 2, 30, 40 } }, 1 },
        { "out of order", { 0, 0, 50, 50 }, { { 30, 30, 50, 50 }, { 0, 0, 10, 10 } }, 2 },
        { "overlapping", { 0, 0, 16, 16 }, { { 0, 0, 12, 12 }, { 4, 4, 16, 16 } }, 2 },
        { "touching", { 0, 0, 20, 10 }, { { 0, 0, 10, 10 }, { 10, 0, 20, 10 } }, 2 },
        { "with an empty one", { 0, 0, 20, 10 }, { { 5, 5, 5, 5 }, { 0, 0, 10, 10 }, { 10, 0, 20, 10 } }, 3 },
    };
    IDirectDrawClipper *clipper;
    CLIP_LIST list;
    HRESULT hr;
    UINT i;

    hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        MakeList(&list, &tests[i].bound, tests[i].rects, tests[i].count);
        hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
        ok(hr == DD_OK, "%s: SetClipList %#lx\n", tests[i].name, hr);
        CheckList(tests[i].name, clipper, NULL, &list, HEADER_SIZE + tests[i].count * sizeof(RECT));
    }

    MakeList(&list, &tests[0].bound, tests[0].rects, tests[0].count);
    list.header.nRgnSize = 777;
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DD_OK, "wrong byte count: SetClipList %#lx\n", hr);
    CheckList("wrong byte count", clipper, NULL, &list, HEADER_SIZE + sizeof(RECT));

    IDirectDrawClipper_Release(clipper);
}

static void TestRefusedLists(IDirectDraw7 *ddraw)
{
    static const RECT bound = { 0, 0, 40, 40 }, rects[] = { { 0, 0, 10, 10 }, { 30, 30, 40, 40 } };
    IDirectDrawClipper *clipper;
    CLIP_LIST kept, list;
    DWORD size;
    HRESULT hr;

    hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
    if (FAILED(hr))
        return;

    size = 0xaaaa;
    hr = IDirectDrawClipper_GetClipList(clipper, NULL, NULL, &size);
    ok(hr == DDERR_NOCLIPLIST, "no list: %#lx\n", hr);
    ok(size == 0xaaaa, "no list: size became %lu\n", size);

    MakeList(&kept, &bound, rects, 2);
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&kept, 0);
    ok(hr == DD_OK, "SetClipList: %#lx\n", hr);
    hr = IDirectDrawClipper_GetClipList(clipper, NULL, (RGNDATA *)&list, NULL);
    ok(hr == DDERR_INVALIDPARAMS, "no size: %#lx\n", hr);

    MakeList(&list, &rects[0], rects, 1);
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 1);
    ok(hr == DDERR_INVALIDPARAMS, "flags: %#lx\n", hr);
    CheckList("after flags", clipper, NULL, &kept, HEADER_SIZE + 2 * sizeof(RECT));
    hr = IDirectDrawClipper_SetClipList(clipper, NULL, 1);
    ok(hr == DDERR_INVALIDPARAMS, "flags without a list: %#lx\n", hr);
    CheckList("after flags without a list", clipper, NULL, &kept, HEADER_SIZE + 2 * sizeof(RECT));

    list.header.dwSize = sizeof(list.header) - 1;
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DDERR_INVALIDCLIPLIST, "header size: %#lx\n", hr);
    CheckList("after a wrong header size", clipper, NULL, &kept, HEADER_SIZE + 2 * sizeof(RECT));

    MakeList(&list, &rects[0], rects, 1);
    list.header.iType = 2;
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DDERR_INVALIDCLIPLIST, "type: %#lx\n", hr);
    CheckList("after a wrong type", clipper, NULL, &kept, HEADER_SIZE + 2 * sizeof(RECT));

    MakeList(&list, &rects[0], rects, 0);
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DDERR_INVALIDCLIPLIST, "no rectangles: %#lx\n", hr);
    CheckList("after no rectangles", clipper, NULL, &kept, HEADER_SIZE + 2 * sizeof(RECT));

    hr = IDirectDrawClipper_SetClipList(clipper, NULL, 0);
    ok(hr == DD_OK, "delete: %#lx\n", hr);
    hr = IDirectDrawClipper_GetClipList(clipper, NULL, NULL, &size);
    ok(hr == DDERR_NOCLIPLIST, "deleted list: %#lx\n", hr);

    IDirectDrawClipper_Release(clipper);
}

static void TestClippedLists(IDirectDraw7 *ddraw)
{
    static const RECT bound = { 0, 0, 40, 40 }, rects[] = { { 30, 30, 40, 40 }, { 0, 0, 12, 12 }, { 4, 4, 16, 16 } };
    static const struct
    {
        const char *name;
        RECT clip;
        RECT rects[3];
        DWORD count;
    }
    tests[] =
    {
        { "around", { -5, -5, 50, 50 }, { { 30, 30, 40, 40 }, { 0, 0, 12, 12 }, { 4, 4, 16, 16 } }, 3 },
        { "same", { 0, 0, 40, 40 }, { { 30, 30, 40, 40 }, { 0, 0, 12, 12 }, { 4, 4, 16, 16 } }, 3 },
        { "part", { 2, 2, 20, 20 }, { { 2, 2, 12, 12 }, { 4, 4, 16, 16 } }, 2 },
        { "part of each", { 10, 10, 35, 35 }, { { 30, 30, 35, 35 }, { 10, 10, 12, 12 }, { 10, 10, 16, 16 } }, 3 },
        { "outside", { 60, 60, 70, 70 }, { { 0 } }, 0 },
        { "empty", { 5, 5, 5, 5 }, { { 0 } }, 0 },
    };
    IDirectDrawClipper *clipper;
    CLIP_LIST list, expected;
    HRESULT hr;
    UINT i;

    hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
    if (FAILED(hr))
        return;
    MakeList(&list, &bound, rects, 3);
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DD_OK, "SetClipList: %#lx\n", hr);

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        RECT clip = tests[i].clip;

        MakeList(&expected, &bound, tests[i].rects, tests[i].count);
        expected.header.nRgnSize = 3 * sizeof(RECT);
        CheckList(tests[i].name, clipper, &clip, &expected, HEADER_SIZE + 3 * sizeof(RECT));
    }
    CheckList("afterwards", clipper, NULL, &list, HEADER_SIZE + 3 * sizeof(RECT));

    IDirectDrawClipper_Release(clipper);
}

static void TestWindowLists(IDirectDraw7 *ddraw)
{
    static const RECT bound = { 100, 100, 300, 250 }, listed = { 0, 0, 10, 10 };
    RECT part = { 160, 130, 400, 400 }, part_result = { 160, 130, 300, 250 }, outside = { 600, 600, 700, 700 };
    IDirectDrawClipper *clipper;
    CLIP_LIST list, expected;
    HWND window, hidden;
    HRESULT hr;

    hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
    if (FAILED(hr))
        return;
    window = CreateWindowExW(WS_EX_TOPMOST, L"static", L"", WS_POPUP | WS_VISIBLE, 100, 100, 200, 150, NULL, NULL,
                             NULL, NULL);
    hidden = CreateWindowExW(0, L"static", L"", WS_POPUP, 100, 100, 200, 150, NULL, NULL, NULL, NULL);
    ok(window && hidden, "no window\n");

    MakeList(&list, &listed, &listed, 1);
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DD_OK, "SetClipList: %#lx\n", hr);
    hr = IDirectDrawClipper_SetHWnd(clipper, 0, (HWND)(ULONG_PTR)0x1234);
    ok(hr == DDERR_INVALIDPARAMS, "invalid window: %#lx\n", hr);
    CheckList("after an invalid window", clipper, NULL, &list, HEADER_SIZE + sizeof(RECT));
    hr = IDirectDrawClipper_SetHWnd(clipper, 0, window);
    ok(hr == DD_OK, "SetHWnd: %#lx\n", hr);

    MakeList(&expected, &bound, &bound, 1);
    CheckList("window", clipper, NULL, &expected, HEADER_SIZE + sizeof(RECT));
    MakeList(&expected, &bound, &part_result, 1);
    CheckList("part of a window", clipper, &part, &expected, HEADER_SIZE + sizeof(RECT));
    MakeList(&expected, &bound, &bound, 0);
    expected.header.nRgnSize = sizeof(RECT);
    CheckList("outside a window", clipper, &outside, &expected, HEADER_SIZE + sizeof(RECT));

    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DDERR_CLIPPERISUSINGHWND, "list with a window: %#lx\n", hr);
    hr = IDirectDrawClipper_SetClipList(clipper, NULL, 0);
    ok(hr == DDERR_CLIPPERISUSINGHWND, "delete with a window: %#lx\n", hr);
    list.header.dwSize = 1;
    hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
    ok(hr == DDERR_INVALIDCLIPLIST, "wrong list with a window: %#lx\n", hr);

    hr = IDirectDrawClipper_SetHWnd(clipper, 0, hidden);
    ok(hr == DD_OK, "SetHWnd: %#lx\n", hr);
    memset(&expected, 0, sizeof(expected));
    expected.header.dwSize = sizeof(expected.header);
    expected.header.iType = RDH_RECTANGLES;
    CheckList("hidden window", clipper, NULL, &expected, HEADER_SIZE);

    hr = IDirectDrawClipper_SetHWnd(clipper, 0, NULL);
    ok(hr == DD_OK, "SetHWnd: %#lx\n", hr);
    MakeList(&list, &listed, &listed, 1);
    CheckList("after the window", clipper, NULL, &list, HEADER_SIZE + sizeof(RECT));

    IDirectDrawClipper_Release(clipper);
    DestroyWindow(hidden);
    DestroyWindow(window);
}

static BOOL IsClipped(const RECT *rects, DWORD count, LONG x, LONG y)
{
    POINT point = { x, y };
    DWORD i;

    for (i = 0; i < count; i++)
        if (PtInRect(&rects[i], point))
            return TRUE;
    return FALSE;
}

static ULONG CountWrongPixels(IDirectDrawSurface7 *surface, const RECT *rects, DWORD count, DWORD color)
{
    DDSURFACEDESC2 desc;
    ULONG wrong = 0;
    HRESULT hr;
    LONG x, y;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(surface, NULL, &desc, DDLOCK_READONLY | DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "Lock: %#lx\n", hr);
    if (FAILED(hr))
        return ~0u;
    for (y = 0; y < SURFACE_SIZE; y++)
        for (x = 0; x < SURFACE_SIZE; x++)
            wrong += (((const DWORD *)((const BYTE *)desc.lpSurface + y * desc.lPitch))[x] & 0xffffff)
                     != (IsClipped(rects, count, x, y) ? color : 0);
    IDirectDrawSurface7_Unlock(surface, NULL);
    return wrong;
}

static void Fill(IDirectDrawSurface7 *surface, DWORD color)
{
    DDBLTFX fx;
    HRESULT hr;

    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = color;
    hr = IDirectDrawSurface7_Blt(surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "fill: %#lx\n", hr);
}

static void TestDrawing(IDirectDraw7 *ddraw)
{
    static const struct
    {
        const char *name;
        RECT bound;
        RECT rects[2];
        DWORD count;
        RECT drawn[2];
        DWORD drawn_count;
    }
    tests[] =
    {
        { "part", { 0, 0, 64, 64 }, { { 2, 2, 40, 40 } }, 1, { { 2, 2, 20, 20 } }, 1 },
        { "overlapping", { 0, 0, 64, 64 }, { { 0, 0, 12, 12 }, { 4, 4, 16, 16 } }, 2,
          { { 0, 0, 12, 12 }, { 4, 4, 16, 16 } }, 2 },
        { "bound smaller than the rectangle", { 0, 0, 10, 10 }, { { 2, 2, 40, 40 } }, 1, { { 2, 2, 40, 40 } }, 1 },
        { "with an empty one", { 0, 0, 10, 10 }, { { 7, 7, 7, 7 }, { 2, 2, 10, 10 } }, 2, { { 2, 2, 10, 10 } }, 1 },
        { "nothing", { 0, 0, 64, 64 }, { { 40, 40, 50, 50 } }, 1, { { 0 } }, 0 },
    };
    RECT target = { 0, 0, 20, 20 };
    IDirectDrawSurface7 *surface = NULL, *source = NULL;
    IDirectDrawClipper *clipper = NULL;
    DDSURFACEDESC2 desc;
    CLIP_LIST list;
    ULONG wrong;
    DDBLTFX fx;
    HRESULT hr;
    UINT i;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    desc.dwWidth = desc.dwHeight = SURFACE_SIZE;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
    desc.ddpfPixelFormat.dwRGBBitCount = 32;
    desc.ddpfPixelFormat.dwRBitMask = 0xff0000;
    desc.ddpfPixelFormat.dwGBitMask = 0xff00;
    desc.ddpfPixelFormat.dwBBitMask = 0xff;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &surface, NULL);
    ok(hr == DD_OK, "CreateSurface: %#lx\n", hr);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &source, NULL);
    ok(hr == DD_OK, "CreateSurface: %#lx\n", hr);
    hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
    if (!surface || !source || !clipper)
        goto cleanup;
    Fill(source, 0xff00);
    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = 0xff;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        MakeList(&list, &tests[i].bound, tests[i].rects, tests[i].count);
        hr = IDirectDrawClipper_SetClipList(clipper, (RGNDATA *)&list, 0);
        ok(hr == DD_OK, "%s: SetClipList %#lx\n", tests[i].name, hr);

        Fill(surface, 0);
        IDirectDrawSurface7_SetClipper(surface, clipper);
        hr = IDirectDrawSurface7_Blt(surface, &target, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
        ok(hr == DD_OK, "%s: fill %#lx\n", tests[i].name, hr);
        wrong = CountWrongPixels(surface, tests[i].drawn, tests[i].drawn_count, 0xff);
        ok(!wrong, "%s: %lu wrong pixels after a fill\n", tests[i].name, wrong);

        hr = IDirectDrawSurface7_Blt(surface, &target, source, &target, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "%s: copy %#lx\n", tests[i].name, hr);
        wrong = CountWrongPixels(surface, tests[i].drawn, tests[i].drawn_count, 0xff00);
        ok(!wrong, "%s: %lu wrong pixels after a copy\n", tests[i].name, wrong);
        IDirectDrawSurface7_SetClipper(surface, NULL);
    }

cleanup:
    if (clipper)
        IDirectDrawClipper_Release(clipper);
    if (source)
        IDirectDrawSurface7_Release(source);
    if (surface)
        IDirectDrawSurface7_Release(surface);
}

START_TEST(ClipList)
{
    IDirectDraw7 *ddraw = NULL;
    HRESULT hr;

    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx: %#lx\n", hr);
    if (!ddraw)
        return;
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, NULL, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);

    TestKeptLists(ddraw);
    TestRefusedLists(ddraw);
    TestClippedLists(ddraw);
    TestWindowLists(ddraw);
    TestDrawing(ddraw);

    IDirectDraw7_Release(ddraw);
}
