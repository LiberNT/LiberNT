/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the COLR paint tree IDWritePaintReader reports and the system emoji fallback
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <math.h>
#include <initguid.h>
#include <d2d1.h>
#include <dwrite_3.h>

struct expected_glyph
{
    HRESULT Hr;
    const char *Dump;
};

struct expected_noto
{
    UINT16 Glyph;
    UINT32 Length;
    UINT32 Hash;
};

static const unsigned char ColrTestFont[] =
{
    0x00, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x80, 0x00, 0x03, 0x00, 0x40, 0x43, 0x4f, 0x4c, 0x52,
    0xfe, 0x09, 0x50, 0x75, 0x00, 0x00, 0x06, 0xa8, 0x00, 0x00, 0x02, 0x7b, 0x43, 0x50, 0x41, 0x4c,
    0x99, 0xa8, 0x76, 0xda, 0x00, 0x00, 0x09, 0x24, 0x00, 0x00, 0x00, 0x30, 0x4f, 0x53, 0x2f, 0x32,
    0x45, 0x20, 0x45, 0x18, 0x00, 0x00, 0x01, 0x48, 0x00, 0x00, 0x00, 0x60, 0x63, 0x6d, 0x61, 0x70,
    0x00, 0x0c, 0x00, 0xaf, 0x00, 0x00, 0x01, 0xe4, 0x00, 0x00, 0x00, 0x34, 0x67, 0x6c, 0x79, 0x66,
    0xa2, 0x0d, 0x92, 0xd3, 0x00, 0x00, 0x02, 0x54, 0x00, 0x00, 0x02, 0xa2, 0x68, 0x65, 0x61, 0x64,
    0x2f, 0x80, 0xda, 0xec, 0x00, 0x00, 0x00, 0xcc, 0x00, 0x00, 0x00, 0x36, 0x68, 0x68, 0x65, 0x61,
    0x05, 0x16, 0x01, 0xf6, 0x00, 0x00, 0x01, 0x04, 0x00, 0x00, 0x00, 0x24, 0x68, 0x6d, 0x74, 0x78,
    0x02, 0x58, 0x00, 0x00, 0x00, 0x00, 0x01, 0xa8, 0x00, 0x00, 0x00, 0x3c, 0x6c, 0x6f, 0x63, 0x61,
    0x09, 0x3d, 0x09, 0xe6, 0x00, 0x00, 0x02, 0x18, 0x00, 0x00, 0x00, 0x3c, 0x6d, 0x61, 0x78, 0x70,
    0x00, 0x1f, 0x00, 0x06, 0x00, 0x00, 0x01, 0x28, 0x00, 0x00, 0x00, 0x20, 0x6e, 0x61, 0x6d, 0x65,
    0xae, 0xd3, 0x6b, 0xe5, 0x00, 0x00, 0x04, 0xf8, 0x00, 0x00, 0x00, 0x63, 0x70, 0x6f, 0x73, 0x74,
    0xa8, 0x5d, 0xce, 0xc2, 0x00, 0x00, 0x05, 0x5c, 0x00, 0x00, 0x01, 0x4a, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x00, 0xf2, 0x27, 0x6d, 0xd9, 0x5f, 0x0f, 0x3c, 0xf5, 0x00, 0x01, 0x03, 0xe8,
    0x00, 0x00, 0x00, 0x00, 0xe7, 0x3c, 0x4c, 0x0c, 0x00, 0x00, 0x00, 0x00, 0xe7, 0x3c, 0x4c, 0x0c,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x00, 0x00, 0x03, 0x00, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x03, 0x20, 0xff, 0x38, 0x00, 0x00, 0x02, 0x58,
    0x00, 0x00, 0x00, 0x64, 0x01, 0xf4, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x04,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x02, 0x58, 0x01, 0x90, 0x00, 0x05,
    0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x3f, 0x3f, 0x3f, 0x3f, 0x00, 0x00, 0x00, 0x41, 0x00, 0x5c, 0x03, 0x20, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x20, 0x00, 0xc8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x02, 0x58, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x14,
    0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x14, 0x00, 0x04, 0x00, 0x20, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5c, 0xff, 0xff, 0x00, 0x00, 0x00, 0x41, 0xff, 0xff,
    0xff, 0xc0, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x19,
    0x00, 0x25, 0x00, 0x31, 0x00, 0x3d, 0x00, 0x49, 0x00, 0x55, 0x00, 0x61, 0x00, 0x6d, 0x00, 0x79,
    0x00, 0x85, 0x00, 0x91, 0x00, 0x9d, 0x00, 0xa9, 0x00, 0xb5, 0x00, 0xc1, 0x00, 0xcd, 0x00, 0xd9,
    0x00, 0xe5, 0x00, 0xf1, 0x00, 0xfd, 0x01, 0x09, 0x01, 0x15, 0x01, 0x21, 0x01, 0x2d, 0x01, 0x39,
    0x01, 0x45, 0x01, 0x51, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03,
    0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x64,
    0x00, 0x64, 0x01, 0x90, 0x01, 0xc2, 0x00, 0x03, 0x00, 0x00, 0x37, 0x11, 0x21, 0x11, 0x64, 0x01,
    0x2c, 0x64, 0x01, 0x5e, 0xfe, 0xa2, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4,
    0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11, 0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x01, 0xf4, 0x00, 0x03, 0x00, 0x00, 0x31, 0x11, 0x21, 0x11,
    0x01, 0xf4, 0x01, 0xf4, 0xfe, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x36, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x07, 0x00, 0x08, 0x00, 0x03, 0x00, 0x01, 0x04, 0x09, 0x00, 0x01, 0x00, 0x10,
    0x00, 0x0f, 0x00, 0x03, 0x00, 0x01, 0x04, 0x09, 0x00, 0x02, 0x00, 0x0e, 0x00, 0x1f, 0x43, 0x6f,
    0x6c, 0x72, 0x54, 0x65, 0x73, 0x74, 0x52, 0x65, 0x67, 0x75, 0x6c, 0x61, 0x72, 0x00, 0x43, 0x00,
    0x6f, 0x00, 0x6c, 0x00, 0x72, 0x00, 0x54, 0x00, 0x65, 0x00, 0x73, 0x00, 0x74, 0x00, 0x52, 0x00,
    0x65, 0x00, 0x67, 0x00, 0x75, 0x00, 0x6c, 0x00, 0x61, 0x00, 0x72, 0x00, 0x00, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00,
    0x01, 0x02, 0x01, 0x03, 0x01, 0x04, 0x01, 0x05, 0x01, 0x06, 0x01, 0x07, 0x01, 0x08, 0x01, 0x09,
    0x01, 0x0a, 0x01, 0x0b, 0x01, 0x0c, 0x01, 0x0d, 0x01, 0x0e, 0x01, 0x0f, 0x01, 0x10, 0x01, 0x11,
    0x01, 0x12, 0x01, 0x13, 0x01, 0x14, 0x01, 0x15, 0x01, 0x16, 0x01, 0x17, 0x01, 0x18, 0x01, 0x19,
    0x01, 0x1a, 0x01, 0x1b, 0x01, 0x1c, 0x01, 0x1d, 0x03, 0x62, 0x6f, 0x78, 0x03, 0x74, 0x72, 0x69,
    0x05, 0x70, 0x6c, 0x61, 0x69, 0x6e, 0x07, 0x63, 0x5f, 0x73, 0x6f, 0x6c, 0x69, 0x64, 0x06, 0x63,
    0x5f, 0x74, 0x65, 0x78, 0x74, 0x08, 0x63, 0x5f, 0x6c, 0x69, 0x6e, 0x65, 0x61, 0x72, 0x08, 0x63,
    0x5f, 0x72, 0x61, 0x64, 0x69, 0x61, 0x6c, 0x07, 0x63, 0x5f, 0x73, 0x77, 0x65, 0x65, 0x70, 0x0b,
    0x63, 0x5f, 0x74, 0x72, 0x61, 0x6e, 0x73, 0x66, 0x6f, 0x72, 0x6d, 0x0b, 0x63, 0x5f, 0x74, 0x72,
    0x61, 0x6e, 0x73, 0x6c, 0x61, 0x74, 0x65, 0x07, 0x63, 0x5f, 0x73, 0x63, 0x61, 0x6c, 0x65, 0x08,
    0x63, 0x5f, 0x73, 0x63, 0x61, 0x6c, 0x65, 0x63, 0x08, 0x63, 0x5f, 0x73, 0x63, 0x61, 0x6c, 0x65,
    0x75, 0x09, 0x63, 0x5f, 0x73, 0x63, 0x61, 0x6c, 0x65, 0x75, 0x63, 0x08, 0x63, 0x5f, 0x72, 0x6f,
    0x74, 0x61, 0x74, 0x65, 0x09, 0x63, 0x5f, 0x72, 0x6f, 0x74, 0x61, 0x74, 0x65, 0x63, 0x06, 0x63,
    0x5f, 0x73, 0x6b, 0x65, 0x77, 0x07, 0x63, 0x5f, 0x73, 0x6b, 0x65, 0x77, 0x63, 0x0b, 0x63, 0x5f,
    0x63, 0x6f, 0x6d, 0x70, 0x6f, 0x73, 0x69, 0x74, 0x65, 0x0b, 0x63, 0x5f, 0x63, 0x6f, 0x6c, 0x72,
    0x67, 0x6c, 0x79, 0x70, 0x68, 0x08, 0x63, 0x5f, 0x6c, 0x61, 0x79, 0x65, 0x72, 0x73, 0x05, 0x63,
    0x5f, 0x76, 0x61, 0x72, 0x07, 0x63, 0x5f, 0x63, 0x79, 0x63, 0x6c, 0x65, 0x08, 0x63, 0x5f, 0x63,
    0x79, 0x63, 0x6c, 0x65, 0x32, 0x08, 0x63, 0x5f, 0x63, 0x79, 0x63, 0x6c, 0x65, 0x33, 0x06, 0x63,
    0x5f, 0x6e, 0x65, 0x73, 0x74, 0x04, 0x63, 0x5f, 0x76, 0x30, 0x0b, 0x63, 0x5f, 0x63, 0x67, 0x6d,
    0x69, 0x73, 0x73, 0x69, 0x6e, 0x67, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x22,
    0x00, 0x00, 0x00, 0x28, 0x00, 0x02, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x02, 0x22, 0x00, 0x00,
    0x02, 0x56, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0xff, 0xff, 0x00, 0x00, 0x00, 0x18, 0x00, 0x04, 0x00, 0x00,
    0x00, 0x94, 0x00, 0x05, 0x00, 0x00, 0x00, 0x9f, 0x00, 0x06, 0x00, 0x00, 0x00, 0xaa, 0x00, 0x07,
    0x00, 0x00, 0x00, 0xd5, 0x00, 0x08, 0x00, 0x00, 0x00, 0xfa, 0x00, 0x09, 0x00, 0x00, 0x01, 0x1b,
    0x00, 0x0a, 0x00, 0x00, 0x01, 0x3a, 0x00, 0x0b, 0x00, 0x00, 0x01, 0x42, 0x00, 0x0c, 0x00, 0x00,
    0x01, 0x4a, 0x00, 0x0d, 0x00, 0x00, 0x01, 0x56, 0x00, 0x0e, 0x00, 0x00, 0x01, 0x5c, 0x00, 0x0f,
    0x00, 0x00, 0x01, 0x66, 0x00, 0x10, 0x00, 0x00, 0x01, 0x6c, 0x00, 0x11, 0x00, 0x00, 0x01, 0x76,
    0x00, 0x12, 0x00, 0x00, 0x01, 0x7e, 0x00, 0x13, 0x00, 0x00, 0x01, 0x95, 0x00, 0x14, 0x00, 0x00,
    0x01, 0xb3, 0x00, 0x15, 0x00, 0x00, 0x01, 0xb6, 0x00, 0x16, 0x00, 0x00, 0x01, 0xbc, 0x00, 0x17,
    0x00, 0x00, 0x01, 0xd7, 0x00, 0x18, 0x00, 0x00, 0x01, 0xda, 0x00, 0x19, 0x00, 0x00, 0x01, 0xe3,
    0x00, 0x1a, 0x00, 0x00, 0x01, 0xe6, 0x00, 0x1c, 0x00, 0x00, 0x01, 0xec, 0x0a, 0x00, 0x00, 0x06,
    0x00, 0x01, 0x02, 0x00, 0x01, 0x20, 0x00, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x02, 0xff, 0xff,
    0x30, 0x00, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x04, 0x00, 0x00, 0x10, 0x00, 0x64, 0x00, 0xc8,
    0x01, 0x2c, 0x01, 0x90, 0x00, 0x64, 0x02, 0x58, 0x01, 0x00, 0x03, 0x40, 0x00, 0x00, 0x02, 0x40,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x40, 0x00, 0x20, 0x00, 0x00, 0x03, 0x10, 0x00, 0x0a, 0x00, 0x00,
    0x06, 0x00, 0x01, 0x06, 0x00, 0x00, 0x10, 0x00, 0xfa, 0x01, 0x04, 0x00, 0x0a, 0x01, 0x2c, 0x01,
    0x36, 0x00, 0xc8, 0x02, 0x00, 0x02, 0xe0, 0x00, 0xff, 0xff, 0x40, 0x00, 0x50, 0x00, 0x00, 0x02,
    0x20, 0x00, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x08, 0x00, 0x00, 0x0c, 0x00, 0xfa, 0x00, 0xf0,
    0xd0, 0x00, 0x20, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x40, 0x00, 0x40, 0x00, 0x00,
    0x02, 0x40, 0x00, 0x0c, 0x00, 0x00, 0x6f, 0x00, 0x00, 0x07, 0x00, 0x01, 0x80, 0x00, 0x00, 0x00,
    0x40, 0x00, 0xff, 0xff, 0x80, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x14,
    0x00, 0x00, 0x0e, 0x00, 0x00, 0x50, 0x00, 0x1e, 0xff, 0xd8, 0x10, 0x00, 0x00, 0x48, 0x70, 0x00,
    0x20, 0x00, 0x12, 0x00, 0x00, 0x40, 0x60, 0x00, 0x20, 0x00, 0x00, 0x64, 0x00, 0x32, 0x14, 0x00,
    0x00, 0x34, 0x50, 0x00, 0x16, 0x00, 0x00, 0x2e, 0x30, 0x00, 0x00, 0xc8, 0x01, 0x2c, 0x18, 0x00,
    0x00, 0x24, 0x0a, 0xab, 0x1a, 0x00, 0x00, 0x1e, 0xf0, 0x00, 0x00, 0x64, 0x00, 0x64, 0x1c, 0x00,
    0x00, 0x14, 0x03, 0x8e, 0x07, 0x1c, 0x1e, 0x00, 0x00, 0x0c, 0x05, 0x55, 0xf7, 0x1c, 0x00, 0x32,
    0x00, 0x3c, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x02, 0x00, 0x00, 0x40, 0x00, 0x20, 0x00, 0x00,
    0x08, 0x0b, 0x00, 0x00, 0x13, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x02, 0x02, 0x00, 0x02, 0x40, 0x00,
    0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x02, 0x00, 0x03, 0x40, 0x00, 0x0b, 0x00, 0x04, 0x01, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x0c, 0x00, 0x05, 0x00, 0x06, 0xff, 0xff, 0xff, 0xff,
    0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x03, 0x00, 0x03, 0x20, 0x00, 0xff, 0xff, 0xff, 0xff, 0x0b,
    0x00, 0x17, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x0b, 0x00, 0x19, 0x0b, 0x00, 0x18, 0x0a, 0x00,
    0x00, 0x32, 0x00, 0x02, 0x01, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00,
    0x00, 0x26, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00, 0x26, 0x00, 0x00,
    0x00, 0x31, 0x0b, 0x00, 0x06, 0x0a, 0x00, 0x00, 0x06, 0x00, 0x02, 0x02, 0x00, 0x02, 0x00, 0x00,
    0x0a, 0x00, 0x00, 0x06, 0x00, 0x01, 0x02, 0x00, 0x01, 0x40, 0x00, 0x0b, 0x00, 0x03, 0x01, 0x00,
    0x00, 0x00, 0x02, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x13, 0x00, 0x06, 0x00, 0x06, 0x00, 0x00,
    0x1c, 0x01, 0x00, 0x0a, 0xff, 0xec, 0x01, 0xea, 0x01, 0xfe, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01,
    0xf4, 0x01, 0xf4, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x02, 0x00, 0x08, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xff, 0xff, 0xff, 0x80, 0x00, 0xff, 0x00, 0xbf, 0x40, 0x80,
    0x99, 0x66, 0x33, 0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0xff,
    0xff, 0x00, 0xff, 0x40,
};

static const struct expected_glyph ExpectedDefault[] =
{
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(100,-5100,4900,200) a1 SG1{0,5020,10000,5000 p1 am5000 a1}" },
    { 0x00000000L, "clip(0,0,0,0) a2 SG1{0,0,0,0 p65535 am7500 a2}" },
    { 0x00000000L, "clip(0,-5000,5000,0) a1 G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:0,5020,10000,10000 5000:2000,4000,6000,2500 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2000,4000,6000,2500 p3 am2500 a1}{2510,7490,0,5020 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a3 G1[RG e2 n2 (2500,-2600,100)(3000,-3100,2000)<-5000:0,0,0,0 12500:2510,7490,0,2510|{0,0,0,0 p65535 am10000 a2}{2510,7490,0,2510 p2 am5000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 G1[SW e0 n2 (2500,-2400) 450000 2700000<0:0,5020,10000,10000 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2510,7490,0,5020 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,-2500,5000,7500,100,-200)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,300,400)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(17500,0,0,5000,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,0,0,5000,-500,-250)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(12500,0,0,12500,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7500,0,0,7500,500,-750)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(8660,-5001,5001,8660,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7071,7071,-7071,7071,-414,-1000)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,-3639,1763,10000,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,4664,2679,10000,161,-233)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 C11[SG2{2510,7490,0,5020 p2 am10000 a1},SG1{2000,4000,6000,10000 p3 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 CG4 (100,-5100,4900,200)[SG1{0,5020,10000,5000 p1 am5000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 L3[SG1{0,5020,10000,10000 p1 am10000 a1},CG6 (0,-5000,5000,0)[G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:0,5020,10000,10000 5000:2000,4000,6000,2500 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2000,4000,6000,2500 p3 am2500 a1}{2510,7490,0,5020 p2 am10000 a1}>]],SG2{2510,7490,0,0 p2 am0 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,50,-60)[SG1{2000,4000,6000,5000 p3 am5000 a1}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x00000000L, "clip(0,0,0,0) a1 G2[SG1{0,5020,10000,10000 p1 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a3 L2[SG1{0,5020,10000,10000 p1 am10000 a1},SG2{0,0,0,0 p65535 am10000 a2}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
};

static const struct expected_glyph ExpectedText[] =
{
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(100,-5100,4900,200) a1 SG1{0,5020,10000,5000 p1 am5000 a1}" },
    { 0x00000000L, "clip(0,0,0,0) a2 SG1{2500,5000,7500,7500 p65535 am7500 a2}" },
    { 0x00000000L, "clip(0,-5000,5000,0) a1 G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:0,5020,10000,10000 5000:2000,4000,6000,2500 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2000,4000,6000,2500 p3 am2500 a1}{2510,7490,0,5020 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a3 G1[RG e2 n2 (2500,-2600,100)(3000,-3100,2000)<-5000:2500,5000,7500,10000 12500:2510,7490,0,2510|{2500,5000,7500,10000 p65535 am10000 a2}{2510,7490,0,2510 p2 am5000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 G1[SW e0 n2 (2500,-2400) 450000 2700000<0:0,5020,10000,10000 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2510,7490,0,5020 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,-2500,5000,7500,100,-200)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,300,400)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(17500,0,0,5000,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,0,0,5000,-500,-250)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(12500,0,0,12500,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7500,0,0,7500,500,-750)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(8660,-5001,5001,8660,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7071,7071,-7071,7071,-414,-1000)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,-3639,1763,10000,0,0)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,4664,2679,10000,161,-233)[SG1{10000,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 C11[SG2{2510,7490,0,5020 p2 am10000 a1},SG1{2000,4000,6000,10000 p3 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 CG4 (100,-5100,4900,200)[SG1{0,5020,10000,5000 p1 am5000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 L3[SG1{0,5020,10000,10000 p1 am10000 a1},CG6 (0,-5000,5000,0)[G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:0,5020,10000,10000 5000:2000,4000,6000,2500 10000:2510,7490,0,5020|{0,5020,10000,10000 p1 am10000 a1}{2000,4000,6000,2500 p3 am2500 a1}{2510,7490,0,5020 p2 am10000 a1}>]],SG2{2510,7490,0,0 p2 am0 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,50,-60)[SG1{2000,4000,6000,5000 p3 am5000 a1}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x00000000L, "clip(0,0,0,0) a1 G2[SG1{0,5020,10000,10000 p1 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a3 L2[SG1{0,5020,10000,10000 p1 am10000 a1},SG2{2500,5000,7500,10000 p65535 am10000 a2}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
};

static const struct expected_glyph ExpectedPalette1[] =
{
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(100,-5100,4900,200) a1 SG1{10000,10000,0,5000 p1 am5000 a1}" },
    { 0x00000000L, "clip(0,0,0,0) a2 SG1{2500,5000,7500,7500 p65535 am7500 a2}" },
    { 0x00000000L, "clip(0,-5000,5000,0) a1 G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:10000,10000,0,10000 5000:10000,0,10000,627 10000:0,10000,10000,10000|{10000,10000,0,10000 p1 am10000 a1}{10000,0,10000,627 p3 am2500 a1}{0,10000,10000,10000 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a3 G1[RG e2 n2 (2500,-2600,100)(3000,-3100,2000)<-5000:2500,5000,7500,10000 12500:0,10000,10000,5000|{2500,5000,7500,10000 p65535 am10000 a2}{0,10000,10000,5000 p2 am5000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 G1[SW e0 n2 (2500,-2400) 450000 2700000<0:10000,10000,0,10000 10000:0,10000,10000,10000|{10000,10000,0,10000 p1 am10000 a1}{0,10000,10000,10000 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,-2500,5000,7500,100,-200)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,300,400)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(17500,0,0,5000,0,0)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,0,0,5000,-500,-250)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(12500,0,0,12500,0,0)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7500,0,0,7500,500,-750)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(8660,-5001,5001,8660,0,0)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7071,7071,-7071,7071,-414,-1000)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,-3639,1763,10000,0,0)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,4664,2679,10000,161,-233)[SG1{0,0,0,10000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 C11[SG2{0,10000,10000,10000 p2 am10000 a1},SG1{10000,0,10000,2510 p3 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 CG4 (100,-5100,4900,200)[SG1{10000,10000,0,5000 p1 am5000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 L3[SG1{10000,10000,0,10000 p1 am10000 a1},CG6 (0,-5000,5000,0)[G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:10000,10000,0,10000 5000:10000,0,10000,627 10000:0,10000,10000,10000|{10000,10000,0,10000 p1 am10000 a1}{10000,0,10000,627 p3 am2500 a1}{0,10000,10000,10000 p2 am10000 a1}>]],SG2{0,10000,10000,0 p2 am0 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,50,-60)[SG1{10000,0,10000,1255 p3 am5000 a1}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x00000000L, "clip(0,0,0,0) a1 G2[SG1{10000,10000,0,10000 p1 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a3 L2[SG1{10000,10000,0,10000 p1 am10000 a1},SG2{2500,5000,7500,10000 p65535 am10000 a2}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
};

static const struct expected_glyph ExpectedCustom[] =
{
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(100,-5100,4900,200) a1 SG1{5000,6000,7000,4000 p1 am5000 a1}" },
    { 0x00000000L, "clip(0,0,0,0) a2 SG1{2500,5000,7500,7500 p65535 am7500 a2}" },
    { 0x00000000L, "clip(0,-5000,5000,0) a1 G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:5000,6000,7000,8000 5000:0,0,10000,1250 10000:9000,10000,0,10000|{5000,6000,7000,8000 p1 am10000 a1}{0,0,10000,1250 p3 am2500 a1}{9000,10000,0,10000 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a3 G1[RG e2 n2 (2500,-2600,100)(3000,-3100,2000)<-5000:2500,5000,7500,10000 12500:9000,10000,0,5000|{2500,5000,7500,10000 p65535 am10000 a2}{9000,10000,0,5000 p2 am5000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 G1[SW e0 n2 (2500,-2400) 450000 2700000<0:5000,6000,7000,8000 10000:9000,10000,0,10000|{5000,6000,7000,8000 p1 am10000 a1}{9000,10000,0,10000 p2 am10000 a1}>]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,-2500,5000,7500,100,-200)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,300,400)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(17500,0,0,5000,0,0)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(15000,0,0,5000,-500,-250)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(12500,0,0,12500,0,0)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7500,0,0,7500,500,-750)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(8660,-5001,5001,8660,0,0)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(7071,7071,-7071,7071,-414,-1000)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,-3639,1763,10000,0,0)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,4664,2679,10000,161,-233)[SG1{1000,2000,3000,4000 p0 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 C11[SG2{9000,10000,0,10000 p2 am10000 a1},SG1{0,0,10000,5000 p3 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 CG4 (100,-5100,4900,200)[SG1{5000,6000,7000,4000 p1 am5000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 L3[SG1{5000,6000,7000,8000 p1 am10000 a1},CG6 (0,-5000,5000,0)[G1[LG e1 n3 (1000,-2000)(3000,-4000)(1000,-6000)<0:5000,6000,7000,8000 5000:0,0,10000,1250 10000:9000,10000,0,10000|{5000,6000,7000,8000 p1 am10000 a1}{0,0,10000,1250 p3 am2500 a1}{9000,10000,0,10000 p2 am10000 a1}>]],SG2{9000,10000,0,0 p2 am0 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a1 T(10000,0,0,10000,50,-60)[SG1{0,0,10000,2500 p3 am5000 a1}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
    { 0x00000000L, "clip(0,0,0,0) a1 G2[SG1{5000,6000,7000,8000 p1 am10000 a1}]" },
    { 0x00000000L, "clip(0,0,0,0) a3 L2[SG1{5000,6000,7000,8000 p1 am10000 a1},SG2{2500,5000,7500,10000 p65535 am10000 a2}]" },
    { 0x88985000L, "clip(-2147483648,-2147483648,-2147483648,-2147483648) acc ?3435973836" },
};

static const struct expected_glyph ExpectedV0[] =
{
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
    { 0x00000000L, "clip(0,0,0,0) a3 L2[SG1{0,5020,10000,10000 p1 am10000 a1},SG2{0,0,0,0 p65535 am10000 a2}]" },
    { 0x00000000L, "clip(0,0,0,0) a0 N" },
};

static const struct expected_noto ExpectedNoto[] =
{
    { 13, 209, 0x0195aed5 },
    { 122, 126, 0x52c281f5 },
    { 107, 502, 0x8d5aeeb9 },
    { 461, 443, 0xd373af58 },
    { 3576, 370, 0x52836a30 },
    { 160, 1074, 0x685dbb65 },
    { 263, 394, 0xa5b85ddd },
    { 620, 301, 0xd5b08e99 },
    { 229, 2088, 0x57e6237e },
    { 1875, 860, 0x7ccde301 },
    { 3740, 292, 0xfb1c0fb6 },
};

static char DumpBuffer[0x10000];
static size_t DumpLength;

static void Out(const char *Format, ...)
{
    va_list Args;
    int Written;

    va_start(Args, Format);
    Written = _vsnprintf(DumpBuffer + DumpLength, sizeof(DumpBuffer) - DumpLength - 1, Format, Args);
    va_end(Args);
    if (Written > 0)
        DumpLength += Written;
}

static long R(float Value)
{
    double Scaled = (double)(Value * 10000.0f);

    if (Scaled != Scaled || Scaled <= -2147483648.0)
        return -2147483647L - 1;
    if (Scaled >= 2147483647.0)
        return 2147483647L;
    return Scaled < 0 ? -(long)floor(-Scaled + 0.5) : (long)floor(Scaled + 0.5);
}

static void OutColor(const DWRITE_PAINT_COLOR *Color)
{
    Out("{%ld,%ld,%ld,%ld p%u am%ld a%u}", R(Color->value.r), R(Color->value.g), R(Color->value.b),
        R(Color->value.a), Color->paletteEntryIndex, R(Color->alphaMultiplier), Color->colorAttributes);
}

static void OutStops(IDWritePaintReader *Reader, UINT32 Count)
{
    D2D1_GRADIENT_STOP Stops[64];
    DWRITE_PAINT_COLOR Colors[64];
    HRESULT hr;
    UINT32 i;

    if (Count > ARRAYSIZE(Stops))
    {
        Out("<stops %u>", Count);
        return;
    }
    hr = IDWritePaintReader_GetGradientStops(Reader, 0, Count, Stops);
    Out("<");
    if (FAILED(hr))
        Out("hr%08lx", hr);
    else
        for (i = 0; i < Count; i++)
            Out("%s%ld:%ld,%ld,%ld,%ld", i ? " " : "", R(Stops[i].position), R(Stops[i].color.r),
                R(Stops[i].color.g), R(Stops[i].color.b), R(Stops[i].color.a));
    hr = IDWritePaintReader_GetGradientStopColors(Reader, 0, Count, Colors);
    Out("|");
    if (FAILED(hr))
        Out("hr%08lx", hr);
    else
        for (i = 0; i < Count; i++)
            OutColor(&Colors[i]);
    Out(">");
}

static void OutElement(IDWritePaintReader *Reader, const DWRITE_PAINT_ELEMENT *Element);

static void OutChildren(IDWritePaintReader *Reader, UINT32 Count)
{
    DWRITE_PAINT_ELEMENT Child;
    HRESULT hr;
    UINT32 i;

    Out("[");
    for (i = 0; i < Count; i++)
    {
        memset(&Child, 0xcc, sizeof(Child));
        hr = i ? IDWritePaintReader_MoveToNextSibling(Reader, &Child, sizeof(Child))
               : IDWritePaintReader_MoveToFirstChild(Reader, &Child, sizeof(Child));
        if (FAILED(hr))
        {
            Out("hr%08lx", hr);
            break;
        }
        if (i)
            Out(",");
        OutElement(Reader, &Child);
    }
    if (Count)
    {
        hr = IDWritePaintReader_MoveToParent(Reader);
        if (FAILED(hr))
            Out("up%08lx", hr);
    }
    Out("]");
}

static void OutElement(IDWritePaintReader *Reader, const DWRITE_PAINT_ELEMENT *Element)
{
    const DWRITE_MATRIX *Matrix = &Element->paint.transform;

    switch (Element->paintType)
    {
    case DWRITE_PAINT_TYPE_NONE:
        Out("N");
        break;
    case DWRITE_PAINT_TYPE_LAYERS:
        Out("L%u", Element->paint.layers.childCount);
        OutChildren(Reader, Element->paint.layers.childCount);
        break;
    case DWRITE_PAINT_TYPE_SOLID_GLYPH:
        Out("SG%u", Element->paint.solidGlyph.glyphIndex);
        OutColor(&Element->paint.solidGlyph.color);
        break;
    case DWRITE_PAINT_TYPE_SOLID:
        Out("S");
        OutColor(&Element->paint.solid);
        break;
    case DWRITE_PAINT_TYPE_LINEAR_GRADIENT:
        Out("LG e%u n%u (%ld,%ld)(%ld,%ld)(%ld,%ld)", Element->paint.linearGradient.extendMode,
            Element->paint.linearGradient.gradientStopCount, R(Element->paint.linearGradient.x0),
            R(Element->paint.linearGradient.y0), R(Element->paint.linearGradient.x1),
            R(Element->paint.linearGradient.y1), R(Element->paint.linearGradient.x2),
            R(Element->paint.linearGradient.y2));
        OutStops(Reader, Element->paint.linearGradient.gradientStopCount);
        break;
    case DWRITE_PAINT_TYPE_RADIAL_GRADIENT:
        Out("RG e%u n%u (%ld,%ld,%ld)(%ld,%ld,%ld)", Element->paint.radialGradient.extendMode,
            Element->paint.radialGradient.gradientStopCount, R(Element->paint.radialGradient.x0),
            R(Element->paint.radialGradient.y0), R(Element->paint.radialGradient.radius0),
            R(Element->paint.radialGradient.x1), R(Element->paint.radialGradient.y1),
            R(Element->paint.radialGradient.radius1));
        OutStops(Reader, Element->paint.radialGradient.gradientStopCount);
        break;
    case DWRITE_PAINT_TYPE_SWEEP_GRADIENT:
        Out("SW e%u n%u (%ld,%ld) %ld %ld", Element->paint.sweepGradient.extendMode,
            Element->paint.sweepGradient.gradientStopCount, R(Element->paint.sweepGradient.centerX),
            R(Element->paint.sweepGradient.centerY), R(Element->paint.sweepGradient.startAngle),
            R(Element->paint.sweepGradient.endAngle));
        OutStops(Reader, Element->paint.sweepGradient.gradientStopCount);
        break;
    case DWRITE_PAINT_TYPE_GLYPH:
        Out("G%u", Element->paint.glyph.glyphIndex);
        OutChildren(Reader, 1);
        break;
    case DWRITE_PAINT_TYPE_COLOR_GLYPH:
        Out("CG%u (%ld,%ld,%ld,%ld)", Element->paint.colorGlyph.glyphIndex,
            R(Element->paint.colorGlyph.clipBox.left), R(Element->paint.colorGlyph.clipBox.top),
            R(Element->paint.colorGlyph.clipBox.right), R(Element->paint.colorGlyph.clipBox.bottom));
        OutChildren(Reader, 1);
        break;
    case DWRITE_PAINT_TYPE_TRANSFORM:
        Out("T(%ld,%ld,%ld,%ld,%ld,%ld)", R(Matrix->m11), R(Matrix->m12), R(Matrix->m21), R(Matrix->m22),
            R(Matrix->dx), R(Matrix->dy));
        OutChildren(Reader, 1);
        break;
    case DWRITE_PAINT_TYPE_COMPOSITE:
        Out("C%u", Element->paint.composite.mode);
        OutChildren(Reader, 2);
        break;
    default:
        Out("?%u", (UINT32)Element->paintType);
        break;
    }
}

static HRESULT DumpGlyph(IDWritePaintReader *Reader, UINT32 Glyph)
{
    DWRITE_PAINT_ELEMENT Element;
    DWRITE_PAINT_ATTRIBUTES Attributes;
    D2D_RECT_F Clip;
    HRESULT hr;

    memset(&Element, 0xcc, sizeof(Element));
    memset(&Clip, 0xcc, sizeof(Clip));
    Attributes = 0xcc;
    hr = IDWritePaintReader_SetCurrentGlyph(Reader, Glyph, &Element, sizeof(Element), &Clip, &Attributes);
    DumpLength = 0;
    DumpBuffer[0] = 0;
    Out("clip(%ld,%ld,%ld,%ld) a%x ", R(Clip.left), R(Clip.top), R(Clip.right), R(Clip.bottom), Attributes);
    OutElement(Reader, &Element);
    return hr;
}

static UINT32 Fnv(const char *String)
{
    UINT32 Hash = 2166136261u;

    while (*String)
        Hash = (Hash ^ (unsigned char)*String++) * 16777619u;
    return Hash;
}

static void CheckGlyphs(IDWritePaintReader *Reader, const char *Step, const struct expected_glyph *Expected,
                        UINT32 Count)
{
    HRESULT hr;
    UINT32 i;

    for (i = 0; i < Count; i++)
    {
        hr = DumpGlyph(Reader, i);
        ok(hr == Expected[i].Hr, "%s glyph %u: hr %08lx, expected %08lx\n", Step, i, hr, Expected[i].Hr);
        ok(!strcmp(DumpBuffer, Expected[i].Dump), "%s glyph %u: got %s\n", Step, i, DumpBuffer);
        if (strcmp(DumpBuffer, Expected[i].Dump))
            trace("%s glyph %u: expected %s\n", Step, i, Expected[i].Dump);
    }
}

static IDWriteFontFace7 *CreateFace(IDWriteFactory2 *Factory, const WCHAR *Path)
{
    IDWriteFontFile *File;
    IDWriteFontFace *Face;
    IDWriteFontFace7 *Face7 = NULL;
    HRESULT hr;

    hr = IDWriteFactory2_CreateFontFileReference(Factory, Path, NULL, &File);
    ok(hr == S_OK, "CreateFontFileReference returned %08lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFactory2_CreateFontFace(Factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &File, 0,
                                        DWRITE_FONT_SIMULATIONS_NONE, &Face);
    IDWriteFontFile_Release(File);
    ok(hr == S_OK, "CreateFontFace returned %08lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFontFace_QueryInterface(Face, &IID_IDWriteFontFace7, (void **)&Face7);
    ok(hr == S_OK, "QueryInterface(IDWriteFontFace7) returned %08lx\n", hr);
    IDWriteFontFace_Release(Face);
    return SUCCEEDED(hr) ? Face7 : NULL;
}

static void TestReaderErrors(IDWriteFontFace7 *Face)
{
    DWRITE_COLOR_F Pair[2] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 } };
    DWRITE_PAINT_ELEMENT Element;
    DWRITE_PAINT_ATTRIBUTES Attributes;
    IDWritePaintReader *Reader;
    D2D1_GRADIENT_STOP Stop;
    D2D_RECT_F Clip;
    HRESULT hr;

    Reader = (void *)0xdeadbeef;
    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR, DWRITE_PAINT_FEATURE_LEVEL_COLR_V1,
                                            &Reader);
    ok(hr == DWRITE_E_NOCOLOR, "CreatePaintReader(COLR) returned %08lx\n", hr);
    ok(Reader == NULL, "reader %p\n", Reader);
    Reader = (void *)0xdeadbeef;
    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE,
                                            DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, &Reader);
    ok(hr == DWRITE_E_NOCOLOR, "CreatePaintReader(TRUETYPE) returned %08lx\n", hr);
    ok(Reader == NULL, "reader %p\n", Reader);

    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE,
                                            DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, &Reader);
    ok(hr == S_OK, "CreatePaintReader returned %08lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWritePaintReader_MoveToFirstChild(Reader, &Element, sizeof(Element));
    ok(hr == E_INVALIDARG, "MoveToFirstChild before a glyph returned %08lx\n", hr);
    hr = IDWritePaintReader_MoveToParent(Reader);
    ok(hr == E_INVALIDARG, "MoveToParent before a glyph returned %08lx\n", hr);
    hr = IDWritePaintReader_GetGradientStops(Reader, 0, 1, &Stop);
    ok(hr == E_INVALIDARG, "GetGradientStops before a glyph returned %08lx\n", hr);

    memset(&Element, 0xcc, sizeof(Element));
    memset(&Clip, 0xcc, sizeof(Clip));
    Attributes = 0xcc;
    hr = IDWritePaintReader_SetCurrentGlyph(Reader, 60000, &Element, sizeof(Element), &Clip, &Attributes);
    ok(hr == S_OK, "SetCurrentGlyph(60000) returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_NONE, "paint type %d\n", Element.paintType);
    ok(Clip.left == 0 && Clip.top == 0 && Clip.right == 0 && Clip.bottom == 0, "clip not zero\n");
    ok(Attributes == DWRITE_PAINT_ATTRIBUTES_NONE, "attributes %x\n", Attributes);

    memset(&Element, 0xcc, sizeof(Element));
    hr = IDWritePaintReader_SetCurrentGlyph(Reader, 13, &Element, sizeof(Element) - 4, &Clip, &Attributes);
    ok(hr == S_OK, "SetCurrentGlyph with a short struct returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_TRANSFORM, "paint type %d\n", Element.paintType);
    memset(&Element, 0xcc, sizeof(Element));
    hr = IDWritePaintReader_SetCurrentGlyph(Reader, 13, &Element, sizeof(Element), &Clip, NULL);
    ok(hr == S_OK, "SetCurrentGlyph without attributes returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_TRANSFORM, "paint type %d\n", Element.paintType);

    memset(&Element, 0xcc, sizeof(Element));
    hr = IDWritePaintReader_MoveToFirstChild(Reader, &Element, sizeof(Element));
    ok(hr == S_OK, "MoveToFirstChild returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_SOLID_GLYPH, "paint type %d\n", Element.paintType);
    memset(&Element, 0xcc, sizeof(Element));
    hr = IDWritePaintReader_MoveToFirstChild(Reader, &Element, sizeof(Element));
    ok(hr == E_INVALIDARG, "MoveToFirstChild on a leaf returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_NONE, "paint type %d\n", Element.paintType);
    memset(&Element, 0xcc, sizeof(Element));
    hr = IDWritePaintReader_MoveToNextSibling(Reader, &Element, sizeof(Element));
    ok(hr == E_INVALIDARG, "MoveToNextSibling past the last child returned %08lx\n", hr);
    ok(Element.paintType == DWRITE_PAINT_TYPE_NONE, "paint type %d\n", Element.paintType);
    hr = IDWritePaintReader_GetGradientStops(Reader, 0, 3, &Stop);
    ok(hr == E_INVALIDARG, "GetGradientStops on a solid returned %08lx\n", hr);
    hr = IDWritePaintReader_MoveToParent(Reader);
    ok(hr == S_OK, "MoveToParent returned %08lx\n", hr);
    hr = IDWritePaintReader_MoveToParent(Reader);
    ok(hr == E_INVALIDARG, "MoveToParent at the root returned %08lx\n", hr);

    hr = IDWritePaintReader_SetColorPaletteIndex(Reader, 5);
    ok(hr == DWRITE_E_NOCOLOR, "SetColorPaletteIndex(5) returned %08lx\n", hr);
    hr = IDWritePaintReader_SetCustomColorPalette(Reader, Pair, 2);
    ok(hr == E_INVALIDARG, "SetCustomColorPalette with 2 entries returned %08lx\n", hr);
    hr = IDWritePaintReader_SetCustomColorPalette(Reader, NULL, 0);
    ok(hr == E_INVALIDARG, "SetCustomColorPalette(NULL) returned %08lx\n", hr);
    hr = IDWritePaintReader_SetColorPaletteIndex(Reader, 1);
    ok(hr == S_OK, "SetColorPaletteIndex(1) returned %08lx\n", hr);

    IDWritePaintReader_Release(Reader);
}

static void TestColrTestFont(IDWriteFactory2 *Factory)
{
    DWRITE_COLOR_F TextColor = { 0.25f, 0.5f, 0.75f, 1.0f };
    DWRITE_COLOR_F Custom[4] = { { 0.1f, 0.2f, 0.3f, 0.4f }, { 0.5f, 0.6f, 0.7f, 0.8f },
                                 { 0.9f, 1.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f, 0.5f } };
    WCHAR Path[MAX_PATH], Dir[MAX_PATH];
    IDWritePaintReader *Reader;
    IDWriteFontFace7 *Face;
    HANDLE File;
    DWORD Written;
    HRESULT hr;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    GetTempFileNameW(Dir, L"clr", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, ColrTestFont, sizeof(ColrTestFont), &Written, NULL) && Written == sizeof(ColrTestFont),
       "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);

    Face = CreateFace(Factory, Path);
    if (!Face)
        goto done;

    ok(IDWriteFontFace7_IsColorFont(Face), "not a color font\n");
    ok(IDWriteFontFace7_GetColorPaletteCount(Face) == 2, "palettes %u\n", IDWriteFontFace7_GetColorPaletteCount(Face));
    ok(IDWriteFontFace7_GetPaletteEntryCount(Face) == 4, "entries %u\n", IDWriteFontFace7_GetPaletteEntryCount(Face));
    ok(IDWriteFontFace7_GetGlyphImageFormats(Face) ==
           (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR |
            DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE),
       "formats %x\n", IDWriteFontFace7_GetGlyphImageFormats(Face));
    ok(IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE) ==
           DWRITE_PAINT_FEATURE_LEVEL_COLR_V1,
       "paint tree level %d\n", IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE));
    ok(IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR) == DWRITE_PAINT_FEATURE_LEVEL_NONE,
       "COLR level %d\n", IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR));
    ok(IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) ==
           DWRITE_PAINT_FEATURE_LEVEL_NONE,
       "TRUETYPE level %d\n", IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE));

    TestReaderErrors(Face);

    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE,
                                            DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, &Reader);
    ok(hr == S_OK, "CreatePaintReader returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckGlyphs(Reader, "default", ExpectedDefault, ARRAYSIZE(ExpectedDefault));
        ok(IDWritePaintReader_SetTextColor(Reader, &TextColor) == S_OK, "SetTextColor failed\n");
        CheckGlyphs(Reader, "text", ExpectedText, ARRAYSIZE(ExpectedText));
        ok(IDWritePaintReader_SetColorPaletteIndex(Reader, 1) == S_OK, "SetColorPaletteIndex failed\n");
        CheckGlyphs(Reader, "palette1", ExpectedPalette1, ARRAYSIZE(ExpectedPalette1));
        ok(IDWritePaintReader_SetCustomColorPalette(Reader, Custom, 4) == S_OK, "SetCustomColorPalette failed\n");
        CheckGlyphs(Reader, "custom", ExpectedCustom, ARRAYSIZE(ExpectedCustom));
        IDWritePaintReader_Release(Reader);
    }

    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE,
                                            DWRITE_PAINT_FEATURE_LEVEL_COLR_V0, &Reader);
    ok(hr == S_OK, "CreatePaintReader(COLR_V0) returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckGlyphs(Reader, "v0", ExpectedV0, ARRAYSIZE(ExpectedV0));
        IDWritePaintReader_Release(Reader);
    }

    IDWriteFontFace7_Release(Face);
done:
    DeleteFileW(Path);
}

static void TestNotoColorEmoji(IDWriteFactory2 *Factory)
{
    IDWritePaintReader *Reader;
    IDWriteFontFace7 *Face;
    WCHAR Path[MAX_PATH], *Slash;
    HRESULT hr;
    UINT32 i;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    wcscat(Path, L"\\Fonts\\Noto-COLRv1.ttf");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path) - 16);
        Slash = wcsrchr(Path, L'\\');
        wcscpy(Slash ? Slash + 1 : Path, L"Noto-COLRv1.ttf");
    }
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("Noto-COLRv1.ttf is not installed\n");
        return;
    }
    Face = CreateFace(Factory, Path);
    if (!Face)
        return;
    ok(IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE) ==
           DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, "paint tree level %d\n",
       IDWriteFontFace7_GetPaintFeatureLevel(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE));
    hr = IDWriteFontFace7_CreatePaintReader(Face, DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE,
                                            DWRITE_PAINT_FEATURE_LEVEL_COLR_V1, &Reader);
    ok(hr == S_OK, "CreatePaintReader returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        DWRITE_COLOR_F TextColor = { 0.25f, 0.5f, 0.75f, 1.0f };

        IDWritePaintReader_SetTextColor(Reader, &TextColor);
        for (i = 0; i < ARRAYSIZE(ExpectedNoto); i++)
        {
            hr = DumpGlyph(Reader, ExpectedNoto[i].Glyph);
            ok(hr == S_OK, "glyph %u: hr %08lx\n", ExpectedNoto[i].Glyph, hr);
            ok(DumpLength == ExpectedNoto[i].Length && Fnv(DumpBuffer) == ExpectedNoto[i].Hash,
               "glyph %u: length %u hash %08x, expected %u %08x\n", ExpectedNoto[i].Glyph, (UINT32)DumpLength,
               Fnv(DumpBuffer), ExpectedNoto[i].Length, ExpectedNoto[i].Hash);
        }
        IDWritePaintReader_Release(Reader);
    }
    IDWriteFontFace7_Release(Face);
}

struct text_source
{
    IDWriteTextAnalysisSource IDWriteTextAnalysisSource_iface;
    const WCHAR *Text;
    UINT32 Length;
};

static struct text_source *impl_from_source(IDWriteTextAnalysisSource *iface)
{
    return CONTAINING_RECORD(iface, struct text_source, IDWriteTextAnalysisSource_iface);
}

static HRESULT WINAPI Source_QueryInterface(IDWriteTextAnalysisSource *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IDWriteTextAnalysisSource) || IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        return S_OK;
    }
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Source_AddRef(IDWriteTextAnalysisSource *iface)
{
    return 2;
}

static ULONG WINAPI Source_Release(IDWriteTextAnalysisSource *iface)
{
    return 1;
}

static HRESULT WINAPI Source_GetTextAtPosition(IDWriteTextAnalysisSource *iface, UINT32 Position,
                                               const WCHAR **Text, UINT32 *Length)
{
    struct text_source *Source = impl_from_source(iface);

    *Text = Position < Source->Length ? Source->Text + Position : NULL;
    *Length = Position < Source->Length ? Source->Length - Position : 0;
    return S_OK;
}

static HRESULT WINAPI Source_GetTextBeforePosition(IDWriteTextAnalysisSource *iface, UINT32 Position,
                                                   const WCHAR **Text, UINT32 *Length)
{
    struct text_source *Source = impl_from_source(iface);

    *Text = Position && Position <= Source->Length ? Source->Text : NULL;
    *Length = Position && Position <= Source->Length ? Position : 0;
    return S_OK;
}

static DWRITE_READING_DIRECTION WINAPI Source_GetParagraphReadingDirection(IDWriteTextAnalysisSource *iface)
{
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
}

static HRESULT WINAPI Source_GetLocaleName(IDWriteTextAnalysisSource *iface, UINT32 Position, UINT32 *Length,
                                           const WCHAR **Locale)
{
    struct text_source *Source = impl_from_source(iface);

    *Locale = L"en-us";
    *Length = Source->Length - Position;
    return S_OK;
}

static HRESULT WINAPI Source_GetNumberSubstitution(IDWriteTextAnalysisSource *iface, UINT32 Position,
                                                   UINT32 *Length, IDWriteNumberSubstitution **Substitution)
{
    *Substitution = NULL;
    *Length = 0;
    return S_OK;
}

static IDWriteTextAnalysisSourceVtbl SourceVtbl =
{
    Source_QueryInterface,
    Source_AddRef,
    Source_Release,
    Source_GetTextAtPosition,
    Source_GetTextBeforePosition,
    Source_GetParagraphReadingDirection,
    Source_GetLocaleName,
    Source_GetNumberSubstitution,
};

static void TestEmojiFallback(IDWriteFactory2 *Factory, const WCHAR *Text, UINT32 Length, UINT32 Character,
                              BOOL Color)
{
    struct text_source Source = { { &SourceVtbl }, Text, Length };
    IDWriteFontFallback *Fallback;
    IDWriteFont2 *Font2;
    IDWriteFont *Font = NULL;
    UINT32 Mapped = 0;
    BOOL Exists = FALSE;
    FLOAT Scale = 0;
    HRESULT hr;

    hr = IDWriteFactory2_GetSystemFontFallback(Factory, &Fallback);
    ok(hr == S_OK, "GetSystemFontFallback returned %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFallback_MapCharacters(Fallback, &Source.IDWriteTextAnalysisSource_iface, 0, Length, NULL,
                                           L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, &Mapped, &Font, &Scale);
    ok(hr == S_OK, "U+%04X: MapCharacters returned %08lx\n", Character, hr);
    ok(Mapped == Length, "U+%04X: mapped %u\n", Character, Mapped);
    ok(Font != NULL, "U+%04X: no font\n", Character);
    if (Font)
    {
        ok(Scale == 1.0f, "U+%04X: scale %f\n", Character, Scale);
        IDWriteFont_HasCharacter(Font, Character, &Exists);
        ok(Exists, "U+%04X: the mapped font lacks the character\n", Character);
        hr = IDWriteFont_QueryInterface(Font, &IID_IDWriteFont2, (void **)&Font2);
        ok(hr == S_OK, "QueryInterface(IDWriteFont2) returned %08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(!Color || IDWriteFont2_IsColorFont(Font2), "U+%04X: the mapped font is not a color font\n", Character);
            IDWriteFont2_Release(Font2);
        }
        IDWriteFont_Release(Font);
    }
    IDWriteFontFallback_Release(Fallback);
}

START_TEST(ColrPaintTree)
{
    IDWriteFactory2 *Factory;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory returned %08lx\n", hr);
    if (FAILED(hr))
        return;

    TestColrTestFont(Factory);
    TestNotoColorEmoji(Factory);
    TestEmojiFallback(Factory, L"\xd83c\xdf84", 2, 0x1F384, TRUE);
    TestEmojiFallback(Factory, L"\x2764", 1, 0x2764, TRUE);
    TestEmojiFallback(Factory, L"\x2764\xfe0f", 2, 0x2764, TRUE);
    TestEmojiFallback(Factory, L"\x2b50", 1, 0x2B50, TRUE);
    TestEmojiFallback(Factory, L"\x23f8", 1, 0x23F8, TRUE);
    TestEmojiFallback(Factory, L"\xd83c\xdffb", 2, 0x1F3FB, TRUE);
    TestEmojiFallback(Factory, L"\x2b05", 1, 0x2B05, FALSE);

    IDWriteFactory2_Release(Factory);
}
