/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the gradients and combined geometries that Direct2D makes for a compositor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d2d1_1.h>
#include <math.h>
#include <stdlib.h>

static const GUID IID_PrivateFactory = { 0x6f72c0a2, 0x6db7, 0x46e9, { 0x9b, 0x62, 0xb5, 0x8a, 0x23, 0xf4, 0x92, 0x8b } };

typedef HRESULT (STDMETHODCALLTYPE *FN_GRADIENT)(void *, const D2D1_GRADIENT_STOP *, UINT32, UINT32, UINT32, UINT32, UINT32,
                                                 UINT32, UINT32, UINT32, void *, UINT32);
typedef HRESULT (STDMETHODCALLTYPE *FN_COMBINE)(void *, UINT32, ID2D1Geometry *, const D2D1_MATRIX_3X2_F *, ID2D1Geometry *,
                                                const D2D1_MATRIX_3X2_F *, float, ID2D1Geometry **);

#define FILLER 0xcd
#define MAX_SIZE 65536

static const D2D1_GRADIENT_STOP Stops[][3] =
{
    { { 0, { 1, 0, 0, 1 } }, { 1, { 0, 0, 1, 1 } } },
    { { 0.33f, { 1, 1, 1, 0.0941176489f } }, { 1, { 1, 1, 1, 0.0705882385f } } },
    { { 0.7f, { 1, 0, 0, 1 } }, { 0.5f, { 0, 1, 0, 1 } } },
    { { 0.25f, { 1, 0, 0, 0.5f } }, { 0.25f, { 0, 1, 0, 1 } }, { 0.75f, { 0, 0, 1, 0 } } },
    { { 0.5f, { 0.2f, 0.4f, 0.6f, 0.8f } } },
    { { -1, { 1, 0, 0, 1 } }, { 2, { 0, 0, 1, 1 } } },
    { { 0, { 2, -1, 0.5f, 1 } }, { 1, { 0.5f, 0.5f, 0.5f, 2 } } },
    { { 0, { 0.5f, 0.25f, 0.75f, 0.5f } }, { 1, { 0.5f, 0.25f, 0.75f, 0.5f } } },
};

typedef struct
{
    UCHAR Set, Count, Usage, Before, Between, After, Extend, Mode;
    DXGI_FORMAT Format;
    UINT Size;
    HRESULT Result;
    UINT Written;
    struct { USHORT Index; DWORD Pixel; } Pixels[8];
} GRADIENT;

/* Seen on Windows 11 */
static const GRADIENT Gradients[] =
{
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0x18181818 }, { 2, 0x18181818 }, { 256, 0x18181818 }, { 675, 0x18181818 },
        { 677, 0x18181818 }, { 1024, 0x16161616 }, { 1536, 0x14141414 }, { 2047, 0x12121212 } } },
    { 2, 2, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xff00ff00 }, { 2, 0xff00ff00 }, { 256, 0xff00ff00 }, { 675, 0xff00ff00 },
        { 677, 0xff00ff00 }, { 1024, 0xff00ff00 }, { 1536, 0xffff0000 }, { 2047, 0xffff0000 } } },
    { 3, 3, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0x80800000 }, { 2, 0x80800000 }, { 256, 0x80800000 }, { 675, 0xd600b422 },
        { 677, 0xd600b322 }, { 1024, 0x7f004040 }, { 1536, 0x00000000 }, { 2047, 0x00000000 } } },
    { 4, 1, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xcc29527a }, { 2, 0xcc29527a }, { 256, 0xcc29527a }, { 675, 0xcc29527a },
        { 677, 0xcc29527a }, { 1024, 0xcc29527a }, { 1536, 0xcc29527a }, { 2047, 0xcc29527a } } },
    { 5, 2, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffaa0055 }, { 2, 0xffaa0055 }, { 256, 0xff9f0060 }, { 675, 0xff8e0071 },
        { 677, 0xff8e0071 }, { 1024, 0xff7f0080 }, { 1536, 0xff6a0095 }, { 2047, 0xff5500aa } } },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0080 }, { 2, 0xffff0080 }, { 256, 0xffef1080 }, { 675, 0xffd52a80 },
        { 677, 0xffd52a80 }, { 1024, 0xffbf4080 }, { 1536, 0xff9f6080 }, { 2047, 0xff808080 } } },
    { 0, 0, 0, 1, 1, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 1, 2, 0, 1, 1, 1, 1, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0x18181818 }, { 2, 0x18181818 }, { 256, 0x18181818 }, { 675, 0x18181818 },
        { 677, 0x18181818 }, { 1024, 0x16161616 }, { 1536, 0x14141414 }, { 2047, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 1, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 2, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0x18181818 }, { 2, 0x18181818 }, { 256, 0x18181818 }, { 675, 0x18181818 },
        { 677, 0x18181818 }, { 1024, 0x16161616 }, { 1536, 0x14141414 }, { 2047, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 2, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 3, 3, 0, 1, 1, 1, 0, 1, 0x57, 8192, S_OK, 8192,
      { { 0, 0x80800000 }, { 2, 0x80800000 }, { 256, 0x80800000 }, { 675, 0xd600d600 },
        { 677, 0xd600d600 }, { 1024, 0x7f007f00 }, { 1536, 0x00000000 }, { 2047, 0x00000000 } } },
    { 4, 1, 0, 1, 1, 1, 0, 1, 0x57, 8192, S_OK, 8192,
      { { 0, 0xcc29527a }, { 2, 0xcc29527a }, { 256, 0xcc29527a }, { 675, 0xcc29527a },
        { 677, 0xcc29527a }, { 1024, 0xcc29527a }, { 1536, 0xcc29527a }, { 2047, 0xcc29527a } } },
    { 3, 3, 0, 1, 1, 1, 0, 2, 0x57, 8192, E_INVALIDARG, 0 },
    { 4, 1, 0, 1, 1, 1, 0, 2, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 0, E_INVALIDARG, 0 },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 0, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 3, E_INVALIDARG, 0 },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 3, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xff800080 } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x15151515 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 8, S_OK, 8,
      { { 0, 0xffff0000 }, { 1, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 8, S_OK, 8,
      { { 0, 0x18181818 }, { 1, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 16, S_OK, 16,
      { { 0, 0xffff0000 }, { 1, 0xffbf0040 }, { 2, 0xff4000bf }, { 3, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 16, S_OK, 16,
      { { 0, 0x18181818 }, { 1, 0x18181818 }, { 2, 0x14141414 }, { 3, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 64, S_OK, 64,
      { { 0, 0xffff0000 }, { 1, 0xfff60009 }, { 2, 0xffe4001b }, { 3, 0xffd1002e } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 64, S_OK, 64,
      { { 0, 0x18181818 }, { 1, 0x18181818 }, { 2, 0x18181818 }, { 3, 0x18181818 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 1024, S_OK, 1024,
      { { 0, 0xffff0000 }, { 1, 0xfffe0001 }, { 2, 0xfffd0002 }, { 3, 0xfffc0003 },
        { 255, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 1024, S_OK, 1024,
      { { 0, 0x18181818 }, { 1, 0x18181818 }, { 2, 0x18181818 }, { 3, 0x18181818 },
        { 255, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 4096, S_OK, 4096,
      { { 0, 0xffff0000 }, { 1, 0xffff0000 }, { 3, 0xfffe0001 }, { 256, 0xffbf0040 },
        { 511, 0xff80007f }, { 675, 0xff5700a8 }, { 677, 0xff5600a9 }, { 1023, 0xff0000ff } } },
    { 1, 2, 0, 1, 1, 1, 0, 0, 0x57, 4096, S_OK, 4096,
      { { 0, 0x18181818 }, { 1, 0x18181818 }, { 3, 0x18181818 }, { 256, 0x18181818 },
        { 511, 0x16161616 }, { 675, 0x15151515 }, { 677, 0x15151515 }, { 1023, 0x12121212 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 16384, S_OK, 16384,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffef0010 }, { 675, 0xffd5002a },
        { 677, 0xffd5002a }, { 1024, 0xffbf0040 }, { 1536, 0xff9f0060 }, { 2047, 0xff80007f } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 65536, S_OK, 65536,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xfffb0004 }, { 675, 0xfff5000a },
        { 677, 0xfff4000b }, { 1024, 0xffef0010 }, { 1536, 0xffe70018 }, { 2047, 0xffdf0020 } } },
    { 0, 2, 1, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 0, 2, 2, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 0, 2, 3, 1, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 0, 2, 4, 1, 1, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 0, 0, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 0, 1, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 0, 2, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 0, 3, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 0, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 2, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0002 }, { 256, 0xfff00063 }, { 675, 0xffd6009b },
        { 677, 0xffd6009c }, { 1024, 0xffbb00bc }, { 1536, 0xff8900e1 }, { 2047, 0xff0000ff } } },
    { 0, 2, 0, 1, 3, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 2, 0, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 2, 1, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffdf0020 }, { 675, 0xffab0054 },
        { 677, 0xffab0054 }, { 1024, 0xff7f0080 }, { 1536, 0xff4000bf }, { 2047, 0xff0000ff } } },
    { 0, 2, 0, 2, 2, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0002 }, { 256, 0xfff00063 }, { 675, 0xffd6009b },
        { 677, 0xffd6009c }, { 1024, 0xffbb00bc }, { 1536, 0xff8900e1 }, { 2047, 0xff0000ff } } },
    { 0, 2, 0, 2, 3, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 3, 0, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 3, 1, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 3, 2, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 3, 3, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 0, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 2, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0000 }, { 256, 0xffbc0004 }, { 675, 0xff680017 },
        { 677, 0xff670017 }, { 1024, 0xff370037 }, { 1536, 0xff0d0085 }, { 2047, 0xff0000ff } } },
    { 0, 2, 0, 1, 1, 3, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 3, 3, 0, 1, 0, 1, 0, 1, 0x57, 8192, E_INVALIDARG, 0 },
    { 3, 3, 0, 1, 2, 1, 0, 1, 0x57, 8192, S_OK, 8192,
      { { 0, 0x80800000 }, { 2, 0x80800000 }, { 256, 0x80800000 }, { 675, 0xd600d600 },
        { 677, 0xd600d600 }, { 1024, 0x7f007f00 }, { 1536, 0x00000000 }, { 2047, 0x00000000 } } },
    { 3, 3, 0, 1, 3, 1, 0, 1, 0x57, 8192, E_INVALIDARG, 0 },
    { 3, 3, 0, 1, 0, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 3, 3, 0, 1, 2, 1, 0, 0, 0x57, 8192, S_OK, 8192,
      { { 0, 0x80800000 }, { 2, 0x80800000 }, { 256, 0x80800000 }, { 675, 0xd600c65d },
        { 677, 0xd600c65e }, { 1024, 0x7f005d5e }, { 1536, 0x00000000 }, { 2047, 0x00000000 } } },
    { 3, 3, 0, 1, 3, 1, 0, 0, 0x57, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x1c, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x5b, 8192, S_OK, 8192,
      { { 0, 0xffff0000 }, { 2, 0xffff0002 }, { 256, 0xfff00063 }, { 675, 0xffd6009b },
        { 677, 0xffd6009c }, { 1024, 0xffbb00bc }, { 1536, 0xff8900e1 }, { 2047, 0xff0000ff } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x58, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x2, 8192, S_OK, 8192 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0xa, 8192, S_OK, 8192 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0xb, 8192, S_OK, 8192 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x18, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x41, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x3d, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x31, 8192, E_INVALIDARG, 0 },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x0, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x1c, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x5b, 8192, S_OK, 8192,
      { { 0, 0xffff00bc }, { 2, 0xffff01bc }, { 256, 0xfff847bc }, { 675, 0xffec71bc },
        { 677, 0xffeb71bc }, { 1024, 0xffe189bc }, { 1536, 0xffcfa5bc }, { 2047, 0xffbcbcbc } } },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x58, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x2, 8192, S_OK, 8192 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0xa, 8192, S_OK, 8192 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0xb, 8192, S_OK, 8192 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x18, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x41, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x3d, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x31, 8192, E_INVALIDARG, 0 },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x0, 8192, E_INVALIDARG, 0 },
    { 3, 3, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x40200020 } } },
    { 2, 2, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xff808000 } } },
    { 4, 1, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xcc29527a } } },
    { 3, 3, 0, 1, 1, 1, 0, 1, 0x57, 4, S_OK, 4,
      { { 0, 0x40400000 } } },
    { 3, 3, 0, 1, 2, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x402f002f } } },
    { 6, 2, 0, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xffbf4080 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 7, S_OK, 4,
      { { 0, 0xff800080 } } },
    { 0, 2, 0, 1, 1, 1, 0, 0, 0x57, 9, S_OK, 8,
      { { 0, 0xffff0000 }, { 1, 0xff0000ff } } },
    { 0, 2, 0, 1, 1, 1, 3, 0, 0x57, 8, E_INVALIDARG, 0 },
    { 3, 3, 1, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x00000000 } } },
    { 1, 2, 1, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x12121212 } } },
    { 2, 2, 1, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xffff0000 } } },
    { 4, 1, 1, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xcc29527a } } },
    { 3, 3, 1, 1, 1, 1, 0, 1, 0x57, 4, S_OK, 4,
      { { 0, 0x00000000 } } },
    { 3, 3, 1, 1, 2, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0x00000000 } } },
    { 6, 2, 1, 1, 1, 1, 0, 0, 0x57, 4, S_OK, 4,
      { { 0, 0xff808080 } } },
    { 0, 2, 1, 1, 1, 1, 0, 0, 0x57, 7, S_OK, 4,
      { { 0, 0xff0000ff } } },
    { 0, 2, 1, 1, 1, 1, 0, 0, 0x57, 9, S_OK, 8,
      { { 0, 0xff800080 }, { 1, 0xff0000ff } } },
    { 0, 2, 1, 1, 1, 1, 3, 0, 0x57, 8, E_INVALIDARG, 0 },
    { 7, 2, 0, 1, 1, 1, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 1, 1, 2, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 1, 1, 1, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x808963a5 }, { 1, 0x808963a5 }, { 2, 0x808963a5 }, { 3, 0x808963a5 } } },
    { 7, 2, 0, 1, 1, 2, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x805c2c8c }, { 1, 0x805c2c8c }, { 2, 0x805c2c8c }, { 3, 0x805c2c8c } } },
    { 7, 2, 0, 1, 2, 1, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 1, 2, 2, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 1, 2, 1, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x808963a5 }, { 1, 0x808963a5 }, { 2, 0x808963a5 }, { 3, 0x808963a5 } } },
    { 7, 2, 0, 1, 2, 2, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x805c2c8c }, { 1, 0x805c2c8c }, { 2, 0x805c2c8c }, { 3, 0x805c2c8c } } },
    { 7, 2, 0, 2, 1, 1, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 2, 1, 2, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 2, 1, 1, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x805c2c8c }, { 1, 0x805c2c8c }, { 2, 0x805c2c8c }, { 3, 0x805c2c8c } } },
    { 7, 2, 0, 2, 1, 2, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x80250760 }, { 1, 0x80250760 }, { 2, 0x80250760 }, { 3, 0x80250760 } } },
    { 7, 2, 0, 2, 2, 1, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 2, 2, 2, 0, 0, 0x2, 32, S_OK, 32 },
    { 7, 2, 0, 2, 2, 1, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x80a38eb1 }, { 1, 0x80a38eb1 }, { 2, 0x80a38eb1 }, { 3, 0x80a38eb1 } } },
    { 7, 2, 0, 2, 2, 2, 0, 0, 0x5b, 32, S_OK, 32,
      { { 0, 0x808963a5 }, { 1, 0x808963a5 }, { 2, 0x808963a5 }, { 3, 0x808963a5 } } },
};

static BOOL SamePixel(DWORD Pixel, DWORD Expected)
{
    UINT i;

    for (i = 0; i < 32; i += 8)
    {
        if (abs((int)((Pixel >> i) & 0xff) - (int)((Expected >> i) & 0xff)) > 1)
            return FALSE;
    }
    return TRUE;
}

static void Test_Gradients(void *Factory, FN_GRADIENT Generate)
{
    BYTE *Buffer = malloc(MAX_SIZE);
    UINT i, j, Written;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Gradients); i++)
    {
        const GRADIENT *Test = &Gradients[i];

        memset(Buffer, FILLER, MAX_SIZE);
        hr = Generate(Factory, Stops[Test->Set], Test->Count, Test->Usage, Test->Before, Test->Between, Test->After, Test->Extend,
                      Test->Mode, Test->Format, Buffer, Test->Size);
        ok(hr == Test->Result, "case %u: got 0x%08lx\n", i, hr);
        for (Written = MAX_SIZE; Written && Buffer[Written - 1] == FILLER; Written--)
            ;
        ok(Written == Test->Written, "case %u: wrote %u bytes\n", i, Written);
        for (j = 0; j < ARRAYSIZE(Test->Pixels) && Test->Pixels[j].Pixel; j++)
        {
            DWORD Pixel = ((DWORD *)Buffer)[Test->Pixels[j].Index];

            ok(SamePixel(Pixel, Test->Pixels[j].Pixel), "case %u, pixel %u: got %08lx, not %08lx\n", i, Test->Pixels[j].Index,
               Pixel, Test->Pixels[j].Pixel);
        }
    }
    free(Buffer);
}

/* Where the pixels take their color from, for each size */
static void Test_Positions(void *Factory, FN_GRADIENT Generate)
{
    float Pixels[256][4], Expected;
    UINT Usage, Width, i;
    HRESULT hr;

    for (Usage = 0; Usage < 4; Usage++)
    {
        for (Width = 1; Width <= ARRAYSIZE(Pixels); Width++)
        {
            BOOL Power = !(Width & (Width - 1));

            hr = Generate(Factory, Stops[0], 2, Usage, 1, 1, 1, 0, 0, DXGI_FORMAT_R32G32B32A32_FLOAT, Pixels, Width * sizeof(Pixels[0]));
            ok(hr == (Power ? S_OK : E_INVALIDARG), "usage %u, width %u: got 0x%08lx\n", Usage, Width, hr);
            for (i = 0; Power && i < Width; i++)
            {
                if (Usage)
                    Expected = Width == 1 ? 1 : min((i + 0.5f) / (Width - 1), 1);
                else
                    Expected = Width == 1 ? 0.5f : i == 0 ? 0 : i == Width - 1 ? 1 : (i - 0.5f) / (Width - 2);
                ok(fabsf(Pixels[i][2] - Expected) < 1e-4f && fabsf(Pixels[i][0] - (1 - Expected)) < 1e-4f,
                   "usage %u, width %u, pixel %u: got %f %f, not %f\n", Usage, Width, i, Pixels[i][0], Pixels[i][2], Expected);
            }
        }
    }
}

static const struct
{
    UINT Mode;
    UINT First, FirstMatrix, Second, SecondMatrix;
    D2D1_RECT_F Bounds;
    float Area, Length;
    BOOL IsPath;
} Combinations[] =
{
    { 1, 0, 0, 1, 1, { 0, 1, 220, 2 }, 220, 442, FALSE },
    { 0, 2, 0, 3, 1, { 10, 10, 90, 60 }, 2800, 260, TRUE },
    { 1, 2, 0, 3, 1, { 30, 20, 50, 40 }, 400, 80, FALSE },
    { 2, 2, 0, 3, 1, { 10, 10, 90, 60 }, 2400, 340, TRUE },
    { 3, 2, 0, 3, 1, { 10, 10, 50, 60 }, 1600, 220, TRUE },
    { 0, 2, 0, 4, 1, { 10, 10, 210, 210 }, 2100, 220, TRUE },
    { 1, 2, 0, 2, 1, { 10, 10, 50, 60 }, 2000, 180, FALSE },
    { 1, 2, 0, 3, 0, { 30, 20, 50, 40 }, 400, 80, FALSE },
    { 1, 2, 2, 3, 0, { 30, 20, 60, 40 }, 600, 100, FALSE },
    { 1, 2, 1, 3, 2, { 40, 25, 50, 45 }, 200, 60, FALSE },
    { 1, 2, 2, 3, 2, { 40, 25, 60, 45 }, 400, 80, FALSE },
    { 1, 2, 3, 3, 1, { 30, 20, 90, 30 }, 600, 140, TRUE },
    { 1, 5, 0, 6, 1, { 15.548f, 30, 84.452f, 40 }, 491.15f, 142.09f, TRUE },
    { 0, 5, 0, 6, 1, { 0, 0, 100, 70 }, 5966.39f, 317.942f, TRUE },
    { 3, 5, 0, 6, 1, { 0, 0, 100, 40 }, 3453.83f, 270.546f, TRUE },
    { 1, 5, 0, 2, 1, { 10, 10, 50, 40 }, 1200, 140, TRUE },
    { 1, 6, 0, 6, 2, { 20, 35, 90, 70 }, 1950.69f, 171.337f, TRUE },
};

static void Test_Combinations(void *Private, FN_COMBINE Combine, ID2D1Factory *Factory)
{
    static const D2D1_RECT_F Rectangles[] =
    {
        { 0, 1, 220, 2 }, { 0, 0, 220, 3 }, { 10, 10, 50, 60 }, { 30, 20, 90, 40 }, { 200, 200, 210, 210 }
    };
    static const D2D1_MATRIX_3X2_F Matrices[] =
    {
        { { { 0 } } }, { { { 1, 0, 0, 1, 0, 0 } } }, { { { 1, 0, 0, 1, 10, 5 } } }, { { { 2, 0, 0, 0.5f, 0, 0 } } }
    };
    static const D2D1_ROUNDED_RECT Rounded = { { 0, 0, 100, 40 }, 8, 8 };
    static const D2D1_ELLIPSE Ellipse = { { 50, 50 }, 40, 20 };
    ID2D1Geometry *Geometries[7], *Result;
    float Area, Length;
    D2D1_RECT_F Bounds;
    IUnknown *Path;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Rectangles); i++)
        ID2D1Factory_CreateRectangleGeometry(Factory, &Rectangles[i], (ID2D1RectangleGeometry **)&Geometries[i]);
    ID2D1Factory_CreateRoundedRectangleGeometry(Factory, &Rounded, (ID2D1RoundedRectangleGeometry **)&Geometries[5]);
    ID2D1Factory_CreateEllipseGeometry(Factory, &Ellipse, (ID2D1EllipseGeometry **)&Geometries[6]);

    for (i = 0; i < ARRAYSIZE(Combinations); i++)
    {
        Result = NULL;
        hr = Combine(Private, Combinations[i].Mode, Geometries[Combinations[i].First],
                     Combinations[i].FirstMatrix ? &Matrices[Combinations[i].FirstMatrix] : NULL, Geometries[Combinations[i].Second],
                     Combinations[i].SecondMatrix ? &Matrices[Combinations[i].SecondMatrix] : NULL, 0.25f, &Result);
        ok(hr == S_OK && Result, "case %u: got 0x%08lx\n", i, hr);
        if (FAILED(hr) || !Result)
            continue;
        ID2D1Geometry_GetBounds(Result, NULL, &Bounds);
        ok(fabsf(Bounds.left - Combinations[i].Bounds.left) < 0.25f && fabsf(Bounds.top - Combinations[i].Bounds.top) < 0.25f &&
           fabsf(Bounds.right - Combinations[i].Bounds.right) < 0.25f && fabsf(Bounds.bottom - Combinations[i].Bounds.bottom) < 0.25f,
           "case %u: got %f,%f-%f,%f\n", i, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
        ID2D1Geometry_ComputeArea(Result, NULL, 0.01f, &Area);
        ok(fabsf(Area - Combinations[i].Area) <= Combinations[i].Area * 0.01f, "case %u: got the area %f\n", i, Area);
        ID2D1Geometry_ComputeLength(Result, NULL, 0.01f, &Length);
        ok(fabsf(Length - Combinations[i].Length) <= Combinations[i].Length * 0.005f, "case %u: got the length %f\n", i, Length);
        hr = ID2D1Geometry_QueryInterface(Result, &IID_ID2D1PathGeometry, (void **)&Path);
        ok(hr == (Combinations[i].IsPath ? S_OK : E_NOINTERFACE), "case %u: got 0x%08lx for a path\n", i, hr);
        if (SUCCEEDED(hr))
            IUnknown_Release(Path);
        ID2D1Geometry_Release(Result);
    }

    Result = NULL;
    hr = Combine(Private, D2D1_COMBINE_MODE_INTERSECT, Geometries[2], NULL, Geometries[4], NULL, 0.25f, &Result);
    ok(hr == S_OK && Result, "got 0x%08lx\n", hr);
    if (Result)
    {
        hr = ID2D1Geometry_ComputeArea(Result, NULL, 0.01f, &Area);
        ok(hr == S_OK && Area == 0, "got 0x%08lx, area %f without anything in common\n", hr, Area);
        ID2D1Geometry_GetBounds(Result, NULL, &Bounds);
        ok(Bounds.left > Bounds.right && Bounds.top > Bounds.bottom, "got %g,%g-%g,%g\n", Bounds.left, Bounds.top, Bounds.right,
           Bounds.bottom);
        ID2D1Geometry_Release(Result);
    }
    hr = Combine(Private, 4, Geometries[2], NULL, Geometries[3], NULL, 0.25f, &Result);
    ok(hr == E_INVALIDARG, "got 0x%08lx for a bad mode\n", hr);

    for (i = 0; i < ARRAYSIZE(Geometries); i++)
        ID2D1Geometry_Release(Geometries[i]);
}

START_TEST(PrivateFactory)
{
    ID2D1Factory *Factory;
    IUnknown *Private;
    HRESULT hr;

    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = ID2D1Factory_QueryInterface(Factory, &IID_PrivateFactory, (void **)&Private);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        void **Methods = *(void ***)Private;

        Test_Gradients(Private, (FN_GRADIENT)Methods[5]);
        Test_Positions(Private, (FN_GRADIENT)Methods[5]);
        Test_Combinations(Private, (FN_COMBINE)Methods[4], Factory);
        IUnknown_Release(Private);
    }
    ID2D1Factory_Release(Factory);
}
