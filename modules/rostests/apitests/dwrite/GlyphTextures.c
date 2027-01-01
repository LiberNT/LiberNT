/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the alpha textures of TrueType outlines that are thinner than a pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_2.h>

#define UNITS_PER_EM 1024
#define GLYPH_COUNT 4

typedef struct _FONT_BUFFER
{
    BYTE Data[2048];
    UINT32 Size;
} FONT_BUFFER;

typedef struct _POINT_LIST
{
    UINT16 Count;
    INT16 Points[8][2];
} POINT_LIST;

static const POINT_LIST Outlines[GLYPH_COUNT] =
{
    { 0 },
    { 8, { { 20, 640 }, { 20, 716 }, { 520, 716 }, { 520, 640 }, { 312, 640 }, { 312, 0 }, { 228, 0 }, { 228, 640 } } },
    { 4, { { 72, 228 }, { 72, 292 }, { 345, 292 }, { 345, 228 } } },
    { 4, { { 90, 10 }, { 90, 50 }, { 130, 50 }, { 130, 10 } } },
};

/* The control value program of each font: it selects the dropout mode. */
static const struct
{
    const char *Name;
    BYTE Program[20];
    UINT16 Size;
} Fonts[] =
{
    { "no program", { 0 }, 0 },
    { "simple", { 0xb8, 0x01, 0xff, 0x85, 0xb0, 0x00, 0x8d }, 7 },
    { "smart", { 0xb8, 0x01, 0xff, 0x85, 0xb0, 0x04, 0x8d }, 7 },
    /* Smart without stubs when symmetric smoothing is reported, simple otherwise. */
    { "by smoothing", { 0xb8, 0x01, 0xff, 0x85, 0xb8, 0x08, 0x00, 0x88, 0x58, 0xb0, 0x05, 0x8d, 0x1b, 0xb0, 0x00, 0x8d, 0x59 }, 17 },
};

static const struct
{
    DWRITE_RENDERING_MODE Mode;
    DWRITE_MEASURING_MODE Measuring;
    DWRITE_TEXT_ANTIALIAS_MODE Antialias;
} Modes[] =
{
    { DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE },
    { DWRITE_RENDERING_MODE_GDI_CLASSIC, DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE },
    { DWRITE_RENDERING_MODE_GDI_CLASSIC, DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE },
    { DWRITE_RENDERING_MODE_GDI_NATURAL, DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE },
    { DWRITE_RENDERING_MODE_GDI_NATURAL, DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE },
    { DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE },
    { DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE },
    { DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE },
    { DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE },
};

static const FLOAT Sizes[] = { 8.0f, 9.0f, 11.0f, 12.0f, 13.0f, 40.0f / 3.0f, 44.0f / 3.0f, 16.0f, 20.0f, 27.0f };

/* Hash of the bounds and pixels of the three glyphs, without and with a scale of 1.25. */
static const UINT32 Expected[ARRAYSIZE(Fonts)][ARRAYSIZE(Modes)][ARRAYSIZE(Sizes)][2] =
{
    {
        {
            { 0xfbf4814b, 0x9f6840a7 }, { 0xb8f695e9, 0x8ea73416 }, { 0x8ea73416, 0xcf66c910 }, { 0x4bf1ad82, 0x81b32691 }, { 0xe2d9a4d0, 0x02ad2614 },
            { 0xe2d9a4d0, 0x41e3166c }, { 0x81b32691, 0x52e72e50 }, { 0x02ad2614, 0x750f53b4 }, { 0x750f53b4, 0x2594b4a4 }, { 0x61f31b9f, 0x3bef17dd },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xc9bb2d2f }, { 0xdf86d45b, 0x679a4e16 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0x43967713 },
            { 0xfb7ed7f4, 0x9d03e41c }, { 0x5fbcecf7, 0x4d13b07a }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x9300cc6f },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa607906b }, { 0xa161b88b, 0xe7891c3d }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x71c147f1 },
            { 0x6cb15352, 0xd5a5f0d0 }, { 0x27070c5b, 0x1d0b979d }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x029f9ad9 },
        },
        {
            { 0x88720c6f, 0x63628240 }, { 0x4cb0d4d5, 0x2d05573b }, { 0x1bc1836f, 0xb255d829 }, { 0xa44ab012, 0x015b795e }, { 0x7149ee43, 0x842e3f02 },
            { 0xfda76960, 0x4fa8dc34 }, { 0x2de5940e, 0xba4c0b4e }, { 0xb9e39323, 0xcaee94c4 }, { 0xcaee94c4, 0x28cef82d }, { 0xc9fc29f0, 0xb2e52702 },
        },
        {
            { 0xc0c2679c, 0x5ac31fac }, { 0xd0102926, 0x11353d21 }, { 0x1dbc2c07, 0xacb80041 }, { 0xb9f98203, 0x3b13d551 }, { 0x57b91499, 0x63e03ff9 },
            { 0x78233bf9, 0x37a4d12f }, { 0x07cc7a96, 0x0e425954 }, { 0xe03ff335, 0xdf53f1db }, { 0xdf53f1db, 0x6561e929 }, { 0xf0fe5460, 0x08492e80 },
        },
    },
    {
        {
            { 0xfbf4814b, 0x9f6840a7 }, { 0xb8f695e9, 0x8ea73416 }, { 0x8ea73416, 0xcf66c910 }, { 0x4bf1ad82, 0x81b32691 }, { 0xe2d9a4d0, 0x02ad2614 },
            { 0xe2d9a4d0, 0x41e3166c }, { 0x81b32691, 0x52e72e50 }, { 0x02ad2614, 0x750f53b4 }, { 0x750f53b4, 0x2594b4a4 }, { 0x61f31b9f, 0x3bef17dd },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xc9bb2d2f }, { 0xdf86d45b, 0x679a4e16 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0x43967713 },
            { 0xfb7ed7f4, 0x9d03e41c }, { 0x5fbcecf7, 0x4d13b07a }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x9300cc6f },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa607906b }, { 0xa161b88b, 0xe7891c3d }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x71c147f1 },
            { 0x6cb15352, 0xd5a5f0d0 }, { 0x27070c5b, 0x1d0b979d }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x029f9ad9 },
        },
        {
            { 0x88720c6f, 0x63628240 }, { 0x4cb0d4d5, 0x2d05573b }, { 0x1bc1836f, 0xb255d829 }, { 0xa44ab012, 0x015b795e }, { 0x7149ee43, 0x842e3f02 },
            { 0xfda76960, 0x4fa8dc34 }, { 0x2de5940e, 0xba4c0b4e }, { 0xb9e39323, 0xcaee94c4 }, { 0xcaee94c4, 0x28cef82d }, { 0xc9fc29f0, 0xb2e52702 },
        },
        {
            { 0xc0c2679c, 0x5ac31fac }, { 0xd0102926, 0x11353d21 }, { 0x1dbc2c07, 0xacb80041 }, { 0xb9f98203, 0x3b13d551 }, { 0x57b91499, 0x63e03ff9 },
            { 0x78233bf9, 0x37a4d12f }, { 0x07cc7a96, 0x0e425954 }, { 0xe03ff335, 0xdf53f1db }, { 0xdf53f1db, 0x6561e929 }, { 0xf0fe5460, 0x08492e80 },
        },
    },
    {
        {
            { 0xc90afc4d, 0x9f6840a7 }, { 0xb8f695e9, 0x8ea73416 }, { 0x8ea73416, 0xcf66c910 }, { 0x4bf1ad82, 0x81b32691 }, { 0xe2d9a4d0, 0x02ad2614 },
            { 0xe2d9a4d0, 0x41e3166c }, { 0x81b32691, 0x52e72e50 }, { 0x02ad2614, 0x750f53b4 }, { 0x750f53b4, 0x2594b4a4 }, { 0x61f31b9f, 0x3bef17dd },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xc9bb2d2f }, { 0xdf86d45b, 0x679a4e16 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0x43967713 },
            { 0xfb7ed7f4, 0x9d03e41c }, { 0x5fbcecf7, 0x4d13b07a }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x9300cc6f },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa607906b }, { 0xa161b88b, 0xe7891c3d }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x71c147f1 },
            { 0x6cb15352, 0xd5a5f0d0 }, { 0x27070c5b, 0x1d0b979d }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x029f9ad9 },
        },
        {
            { 0x88720c6f, 0x63628240 }, { 0x4cb0d4d5, 0x2d05573b }, { 0x1bc1836f, 0xb255d829 }, { 0xa44ab012, 0x015b795e }, { 0x7149ee43, 0x842e3f02 },
            { 0xfda76960, 0x4fa8dc34 }, { 0x2de5940e, 0xba4c0b4e }, { 0xb9e39323, 0xcaee94c4 }, { 0xcaee94c4, 0x28cef82d }, { 0xc9fc29f0, 0xb2e52702 },
        },
        {
            { 0xc0c2679c, 0x5ac31fac }, { 0xd0102926, 0x11353d21 }, { 0x1dbc2c07, 0xacb80041 }, { 0xb9f98203, 0x3b13d551 }, { 0x57b91499, 0x63e03ff9 },
            { 0x78233bf9, 0x37a4d12f }, { 0x07cc7a96, 0x0e425954 }, { 0xe03ff335, 0xdf53f1db }, { 0xdf53f1db, 0x6561e929 }, { 0xf0fe5460, 0x08492e80 },
        },
    },
    {
        {
            { 0xfbf4814b, 0x9f6840a7 }, { 0xb8f695e9, 0x8ea73416 }, { 0x8ea73416, 0xcf66c910 }, { 0x4bf1ad82, 0x81b32691 }, { 0xe2d9a4d0, 0x02ad2614 },
            { 0xe2d9a4d0, 0x41e3166c }, { 0x81b32691, 0x52e72e50 }, { 0x02ad2614, 0x750f53b4 }, { 0x750f53b4, 0x2594b4a4 }, { 0x61f31b9f, 0x3bef17dd },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xdf86d45b }, { 0xdf86d45b, 0x768e08a5 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0xa289b754 },
            { 0xe4f93e68, 0x2d7dcfaa }, { 0x4ef4d931, 0xf3f944e2 }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x2d33f32d },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa161b88b }, { 0xa161b88b, 0xb497b272 }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x1b58e998 },
            { 0xe92529fb, 0x22e1012a }, { 0x61a276d1, 0xf78c9c9c }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x1f619239 },
        },
        {
            { 0xb1c1837f, 0xdcbf1b1b }, { 0xc1ad068a, 0xc9bb2d2f }, { 0xdf86d45b, 0x679a4e16 }, { 0x9961d7b9, 0x4ef4d931 }, { 0xe4f93e68, 0x43967713 },
            { 0xfb7ed7f4, 0x9d03e41c }, { 0x5fbcecf7, 0x4d13b07a }, { 0xa289b754, 0xdd05681f }, { 0xdd05681f, 0xecd4e010 }, { 0xf2639fc5, 0x9300cc6f },
        },
        {
            { 0x084e60f8, 0x34d83469 }, { 0xe3112c9d, 0xa607906b }, { 0xa161b88b, 0xe7891c3d }, { 0xb7c067e1, 0x61a276d1 }, { 0xe92529fb, 0x71c147f1 },
            { 0x6cb15352, 0xd5a5f0d0 }, { 0x27070c5b, 0x1d0b979d }, { 0x1b58e998, 0x7e3d0241 }, { 0x7e3d0241, 0xea613afc }, { 0x9590b1dd, 0x029f9ad9 },
        },
        {
            { 0x88720c6f, 0x63628240 }, { 0x4cb0d4d5, 0x2d05573b }, { 0x1bc1836f, 0xb255d829 }, { 0xa44ab012, 0x015b795e }, { 0x7149ee43, 0x842e3f02 },
            { 0xfda76960, 0x4fa8dc34 }, { 0x2de5940e, 0xba4c0b4e }, { 0xb9e39323, 0xcaee94c4 }, { 0xcaee94c4, 0x28cef82d }, { 0xc9fc29f0, 0xb2e52702 },
        },
        {
            { 0xc0c2679c, 0x5ac31fac }, { 0xd0102926, 0x11353d21 }, { 0x1dbc2c07, 0xacb80041 }, { 0xb9f98203, 0x3b13d551 }, { 0x57b91499, 0x63e03ff9 },
            { 0x78233bf9, 0x37a4d12f }, { 0x07cc7a96, 0x0e425954 }, { 0xe03ff335, 0xdf53f1db }, { 0xdf53f1db, 0x6561e929 }, { 0xf0fe5460, 0x08492e80 },
        },
    },
};

static void
Put16(FONT_BUFFER *Buffer, UINT32 Value)
{
    Buffer->Data[Buffer->Size++] = (BYTE)(Value >> 8);
    Buffer->Data[Buffer->Size++] = (BYTE)Value;
}

static void
Put32(FONT_BUFFER *Buffer, UINT32 Value)
{
    Put16(Buffer, Value >> 16);
    Put16(Buffer, Value & 0xffff);
}

static void
PutWords(FONT_BUFFER *Buffer, const UINT16 *Values, UINT32 Count)
{
    while (Count--)
        Put16(Buffer, *Values++);
}

static void
BuildFont(FONT_BUFFER *Font, const BYTE *Program, UINT16 ProgramSize)
{
    static const char Tags[][5] = { "OS/2", "cmap", "gasp", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "name", "post", "prep" };
    static const UINT16 Os2[] = { 4, 500, 400, 5, 0, 300, 300, 0, 0, 300, 300, 0, 0, 50, 300, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                  0, 0, 0x4c4e, 0x5420, 0x40, 0x41, 0x44, 800, 0xff38, 0, 800, 200, 1, 0, 500, 700, 0, 0x20, 0 };
    static const UINT16 Cmap[] = { 0, 1, 3, 1, 0, 12, 4, 32, 0, 4, 4, 1, 0, 0x44, 0xffff, 0, 0x41, 0xffff, 0xffc0, 1, 0, 0 };
    static const UINT16 Gasp[] = { 1, 1, 0xffff, 0xf };
    static const UINT16 Head[] = { 1, 0, 1, 0, 0, 0, 0x5f0f, 0x3cf5, 1, UNITS_PER_EM, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 520, 716, 0, 6, 2, 0, 0 };
    static const UINT16 Hhea[] = { 1, 0, 800, 0xff38, 0, 600, 0, 0, 520, 1, 0, 0, 0, 0, 0, 0, 0, 1 };
    static const UINT16 Maxp[] = { 1, 0, GLYPH_COUNT, 8, 1, 0, 0, 2, 0, 0, 0, 0, 16, 16, 0, 0 };
    static const UINT16 Name[] = { 0, 4, 54, 3, 1, 0x409, 1, 8, 0, 3, 1, 0x409, 2, 8, 0, 3, 1, 0x409, 4, 8, 0, 3, 1, 0x409, 6, 8, 0,
                                   'T', 'h', 'i', 'n' };
    static const UINT16 Post[] = { 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    UINT16 Locations[GLYPH_COUNT + 1] = { 0 };
    UINT32 Table, TableCount = ProgramSize ? ARRAYSIZE(Tags) : ARRAYSIZE(Tags) - 1, Start, i, k;
    FONT_BUFFER Entry;

    ZeroMemory(Font, sizeof(*Font));
    Put32(Font, 0x10000);
    Put16(Font, TableCount);
    Put16(Font, 128);
    Put16(Font, 3);
    Put16(Font, TableCount * 16 - 128);
    Font->Size += TableCount * 16;
    for (Table = 0; Table < TableCount; ++Table)
    {
        Start = Font->Size;
        switch (Table)
        {
            case 0: PutWords(Font, Os2, ARRAYSIZE(Os2)); break;
            case 1: PutWords(Font, Cmap, ARRAYSIZE(Cmap)); break;
            case 2: PutWords(Font, Gasp, ARRAYSIZE(Gasp)); break;
            case 3:
                for (i = 0; i < GLYPH_COUNT; ++i)
                {
                    const POINT_LIST *List = &Outlines[i];
                    INT16 Box[4] = { 0x7fff, 0x7fff, -0x7fff, -0x7fff };

                    Locations[i] = (UINT16)((Font->Size - Start) / 2);
                    if (!List->Count)
                        continue;
                    for (k = 0; k < List->Count; ++k)
                    {
                        Box[0] = min(Box[0], List->Points[k][0]);
                        Box[1] = min(Box[1], List->Points[k][1]);
                        Box[2] = max(Box[2], List->Points[k][0]);
                        Box[3] = max(Box[3], List->Points[k][1]);
                    }
                    Put16(Font, 1);
                    for (k = 0; k < 4; ++k)
                        Put16(Font, (UINT16)Box[k]);
                    Put16(Font, List->Count - 1);
                    Put16(Font, 0);
                    for (k = 0; k < List->Count; ++k)
                        Font->Data[Font->Size++] = 1;
                    for (k = 0; k < List->Count; ++k)
                        Put16(Font, (UINT16)(List->Points[k][0] - (k ? List->Points[k - 1][0] : 0)));
                    for (k = 0; k < List->Count; ++k)
                        Put16(Font, (UINT16)(List->Points[k][1] - (k ? List->Points[k - 1][1] : 0)));
                }
                Locations[GLYPH_COUNT] = (UINT16)((Font->Size - Start) / 2);
                break;
            case 4: PutWords(Font, Head, ARRAYSIZE(Head)); break;
            case 5: PutWords(Font, Hhea, ARRAYSIZE(Hhea)); break;
            case 6:
                Put16(Font, 600);
                Put16(Font, 0);
                for (i = 1; i < GLYPH_COUNT; ++i)
                    Put16(Font, (UINT16)Outlines[i].Points[0][0]);
                break;
            case 7: PutWords(Font, Locations, ARRAYSIZE(Locations)); break;
            case 8: PutWords(Font, Maxp, ARRAYSIZE(Maxp)); break;
            case 9: PutWords(Font, Name, ARRAYSIZE(Name)); break;
            case 10: PutWords(Font, Post, ARRAYSIZE(Post)); break;
            default:
                CopyMemory(Font->Data + Font->Size, Program, ProgramSize);
                Font->Size += ProgramSize;
        }
        Entry.Size = 0;
        CopyMemory(Entry.Data, Tags[Table], 4);
        Entry.Size = 4;
        Put32(&Entry, 0);
        Put32(&Entry, Start);
        Put32(&Entry, Font->Size - Start);
        CopyMemory(Font->Data + 12 + Table * 16, Entry.Data, 16);
        Font->Size = (Font->Size + 3) & ~3;
    }
}

static IDWriteFontFace *
CreateFace(IDWriteFactory2 *Factory, const FONT_BUFFER *Font, WCHAR *Path)
{
    IDWriteFontFile *File = NULL;
    IDWriteFontFace *Face = NULL;
    WCHAR Folder[MAX_PATH];
    HANDLE Handle;
    DWORD Length, Written = 0;
    BOOL Success;
    HRESULT hr;

    Length = GetTempPathW(ARRAYSIZE(Folder), Folder);
    if (!Length || Length >= ARRAYSIZE(Folder))
    {
        ok(0, "GetTempPathW returned %lu\n", Length);
        return NULL;
    }
    if (!GetTempFileNameW(Folder, L"thn", 0, Path))
    {
        ok(0, "GetTempFileNameW failed with %lu\n", GetLastError());
        return NULL;
    }
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        goto Failed;
    Success = WriteFile(Handle, Font->Data, Font->Size, &Written, NULL);
    CloseHandle(Handle);
    ok(Success && Written == Font->Size, "WriteFile returned %d and wrote %lu of %u bytes\n", Success, Written, Font->Size);
    if (!Success || Written != Font->Size)
        goto Failed;
    hr = IDWriteFactory2_CreateFontFileReference(Factory, Path, NULL, &File);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Failed;
    hr = IDWriteFactory2_CreateFontFace(Factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &File, 0, DWRITE_FONT_SIMULATIONS_NONE, &Face);
    ok_hr(hr, S_OK);
    IDWriteFontFile_Release(File);
    if (SUCCEEDED(hr))
        return Face;

Failed:
    DeleteFileW(Path);
    return NULL;
}

static UINT32
Hash(UINT32 Value, const void *Data, UINT32 Size)
{
    const BYTE *Bytes = Data;

    while (Size--)
        Value = (Value ^ *Bytes++) * 16777619;
    return Value;
}

static UINT32
HashGlyphs(IDWriteFactory2 *Factory, IDWriteFontFace *Face, UINT32 Mode, FLOAT Size, FLOAT Scale)
{
    const DWRITE_TEXTURE_TYPE Texture = Modes[Mode].Mode == DWRITE_RENDERING_MODE_ALIASED ||
            Modes[Mode].Antialias == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE ? DWRITE_TEXTURE_ALIASED_1x1 : DWRITE_TEXTURE_CLEARTYPE_3x1;
    const DWRITE_MATRIX Transform = { Scale, 0.0f, 0.0f, Scale, 0.0f, 0.0f };
    static BYTE Pixels[64 * 64 * 3];
    UINT32 Value = 2166136261u, PixelSize;
    UINT16 Glyph;
    HRESULT hr;

    for (Glyph = 1; Glyph < GLYPH_COUNT; ++Glyph)
    {
        const FLOAT Advance = 0.0f;
        const DWRITE_GLYPH_RUN Run = { Face, Size, 1, &Glyph, &Advance };
        IDWriteGlyphRunAnalysis *Analysis = NULL;
        RECT Bounds = { 0 };

        hr = IDWriteFactory2_CreateGlyphRunAnalysis(Factory, &Run, Scale != 1.0f ? &Transform : NULL, Modes[Mode].Mode, Modes[Mode].Measuring,
                                                    DWRITE_GRID_FIT_MODE_DEFAULT, Modes[Mode].Antialias, 0.0f, 0.0f, &Analysis);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            continue;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(Analysis, Texture, &Bounds);
        ok_hr(hr, S_OK);
        ok(!IsRectEmpty(&Bounds), "mode %u, size %f, scale %f: glyph %u is empty\n", Mode, Size, Scale, Glyph);
        PixelSize = (Bounds.right - Bounds.left) * (Bounds.bottom - Bounds.top) * (Texture == DWRITE_TEXTURE_CLEARTYPE_3x1 ? 3 : 1);
        if (PixelSize && PixelSize <= sizeof(Pixels))
        {
            ZeroMemory(Pixels, sizeof(Pixels));
            hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(Analysis, Texture, &Bounds, Pixels, PixelSize);
            ok_hr(hr, S_OK);
            Value = Hash(Hash(Value, &Bounds, sizeof(Bounds)), Pixels, PixelSize);
        }
        IDWriteGlyphRunAnalysis_Release(Analysis);
    }
    return Value;
}

START_TEST(GlyphTextures)
{
    IDWriteFactory2 *Factory = NULL;
    IDWriteFontFace *Face;
    FONT_BUFFER Font;
    WCHAR Path[MAX_PATH];
    UINT32 i, Mode, Size, Scaled, Value;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAYSIZE(Fonts); ++i)
    {
        BuildFont(&Font, Fonts[i].Program, Fonts[i].Size);
        Face = CreateFace(Factory, &Font, Path);
        if (Face == NULL)
        {
            skip("No face for the font '%s'\n", Fonts[i].Name);
            continue;
        }
        for (Mode = 0; Mode < ARRAYSIZE(Modes); ++Mode)
        {
            for (Size = 0; Size < ARRAYSIZE(Sizes); ++Size)
            {
                for (Scaled = 0; Scaled < 2; ++Scaled)
                {
                    Value = HashGlyphs(Factory, Face, Mode, Sizes[Size], Scaled ? 1.25f : 1.0f);
                    ok(Value == Expected[i][Mode][Size][Scaled], "font '%s', mode %u, size %f, scaled %u: got 0x%08x, expected 0x%08x\n",
                       Fonts[i].Name, Mode, Sizes[Size], Scaled, Value, Expected[i][Mode][Size][Scaled]);
                }
            }
        }
        IDWriteFontFace_Release(Face);
        DeleteFileW(Path);
    }
    IDWriteFactory2_Release(Factory);
}
