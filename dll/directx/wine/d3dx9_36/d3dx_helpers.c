/*
 * Copyright 2025 Connor McAdams for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 *
 */

#include "wine/debug.h"
#include "d3dx_helpers.h"

#define COBJMACROS
#include "ole2.h"
#include "wincodec.h"

#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "bcdec.h"
#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include "stb_dxt.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3dx);

#define D3DERR_INVALIDCALL  0x8876086c
#define D3DXERR_INVALIDDATA 0x88760b59
#define D3D_OK              S_OK

#define D3DX_FILTER_NONE             0x00000001
#define D3DX_FILTER_POINT            0x00000002
#define D3DX_FILTER_LINEAR           0x00000003
#define D3DX_FILTER_TRIANGLE         0x00000004
#define D3DX_FILTER_BOX              0x00000005
#define D3DX_FILTER_MIRROR_U         0x00010000
#define D3DX_FILTER_MIRROR_V         0x00020000
#define D3DX_FILTER_MIRROR_W         0x00040000
#define D3DX_FILTER_MIRROR           0x00070000
#define D3DX_FILTER_DITHER           0x00080000
#define D3DX_FILTER_DITHER_DIFFUSION 0x00100000
#define D3DX_FILTER_SRGB_IN          0x00200000
#define D3DX_FILTER_SRGB_OUT         0x00400000
#define D3DX_FILTER_SRGB             0x00600000

/* These are custom Wine only filter flags. */
#define D3DX_FILTER_PMA_IN  0x00800000
#define D3DX_FILTER_PMA_OUT 0x01000000
#define D3DX_FILTER_PMA     0x01800000

#define D3DX_FILTER_INVALID_BITS     0xff80fff8
HRESULT d3dx_validate_filter(uint32_t filter)
{
    if ((filter & D3DX_FILTER_INVALID_BITS) || !(filter & 0x7) || ((filter & 0x7) > D3DX_FILTER_BOX))
        return D3DERR_INVALIDCALL;

    return D3D_OK;
}

static uint32_t d3dx_conv_flags_from_filter(uint32_t filter)
{
    uint32_t conv_flags = 0;

    if ((filter & D3DX_FILTER_PMA) && ((filter & D3DX_FILTER_PMA) != D3DX_FILTER_PMA))
        conv_flags |= (filter & D3DX_FILTER_PMA_IN) ? CONV_FLAG_PM_ALPHA_IN : CONV_FLAG_PM_ALPHA_OUT;
    if ((filter & D3DX_FILTER_SRGB) && ((filter & D3DX_FILTER_SRGB) != D3DX_FILTER_SRGB))
        conv_flags |= (filter & D3DX_FILTER_SRGB_IN) ? CONV_FLAG_SRGB_IN : CONV_FLAG_SRGB_OUT;

    return conv_flags;
}

HRESULT WINAPI WICCreateImagingFactory_Proxy(UINT, IWICImagingFactory**);

/************************************************************
 * pixel format table providing info about number of bytes per pixel,
 * number of bits per channel and format type.
 *
 * Call get_format_info to request information about a specific format.
 */
static const struct pixel_format_desc formats[] =
{
    /* format                                    bpc               shifts             bpp blocks   alpha type   rgb type     flags */
    {D3DX_PIXEL_FORMAT_B8G8R8_UNORM,             { 0,  8,  8,  8}, { 0, 16,  8,  0},  3, 1, 1,  3, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM,           { 8,  8,  8,  8}, {24, 16,  8,  0},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM,           { 0,  8,  8,  8}, { 0, 16,  8,  0},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM,           { 8,  8,  8,  8}, {24,  0,  8, 16},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM_SRGB,      { 8,  8,  8,  8}, {24,  0,  8, 16},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXGI|FMT_FLAG_SRGB},
    {D3DX_PIXEL_FORMAT_R8G8B8X8_UNORM,           { 0,  8,  8,  8}, { 0,  0,  8, 16},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B5G6R5_UNORM,             { 0,  5,  6,  5}, { 0, 11,  5,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM,           { 0,  5,  5,  5}, { 0, 10,  5,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B5G5R5A1_UNORM,           { 1,  5,  5,  5}, {15, 10,  5,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B2G3R3_UNORM,             { 0,  3,  3,  2}, { 0,  5,  2,  0},  1, 1, 1,  1, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B2G3R3A8_UNORM,           { 8,  3,  3,  2}, { 8,  5,  2,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B4G4R4A4_UNORM,           { 4,  4,  4,  4}, {12,  8,  4,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B4G4R4X4_UNORM,           { 0,  4,  4,  4}, { 0,  8,  4,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_B10G10R10A2_UNORM,        { 2, 10, 10, 10}, {30, 20, 10,  0},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_R10G10B10A2_UNORM,        { 2, 10, 10, 10}, {30,  0, 10, 20},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_R16G16B16_UNORM,          { 0, 16, 16, 16}, { 0,  0, 16, 32},  6, 1, 1,  6, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_INTERNAL},
    {D3DX_PIXEL_FORMAT_R16G16B16A16_UNORM,       {16, 16, 16, 16}, {48,  0, 16, 32},  8, 1, 1,  8, CTYPE_UNORM, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_R8_UNORM,                 { 0,  8,  0,  0}, { 0,  0,  0,  0},  1, 1, 1,  1, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R8_SNORM,                 { 0,  8,  0,  0}, { 0,  0,  0,  0},  1, 1, 1,  1, CTYPE_EMPTY, CTYPE_SNORM, FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R8G8_UNORM,               { 0,  8,  8,  0}, { 0,  0,  8,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R16_UNORM,                { 0, 16,  0,  0}, { 0,  0,  0,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R16G16_UNORM,             { 0, 16, 16,  0}, { 0,  0, 16,  0},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, 0           },
    {D3DX_PIXEL_FORMAT_A8_UNORM,                 { 8,  0,  0,  0}, { 0,  0,  0,  0},  1, 1, 1,  1, CTYPE_UNORM, CTYPE_EMPTY, 0           },
    {D3DX_PIXEL_FORMAT_L8A8_UNORM,               { 8,  8,  0,  0}, { 8,  0,  0,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_LUMA,  0           },
    {D3DX_PIXEL_FORMAT_L4A4_UNORM,               { 4,  4,  0,  0}, { 4,  0,  0,  0},  1, 1, 1,  1, CTYPE_UNORM, CTYPE_LUMA,  0           },
    {D3DX_PIXEL_FORMAT_L8_UNORM,                 { 0,  8,  0,  0}, { 0,  0,  0,  0},  1, 1, 1,  1, CTYPE_EMPTY, CTYPE_LUMA,  0           },
    {D3DX_PIXEL_FORMAT_L16_UNORM,                { 0, 16,  0,  0}, { 0,  0,  0,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_LUMA,  0           },
    {D3DX_PIXEL_FORMAT_DXT1_UNORM,               { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4,  8, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT},
    {D3DX_PIXEL_FORMAT_DXT2_UNORM,               { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT|FMT_FLAG_PM_ALPHA},
    {D3DX_PIXEL_FORMAT_DXT3_UNORM,               { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT},
    {D3DX_PIXEL_FORMAT_DXT4_UNORM,               { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT|FMT_FLAG_PM_ALPHA},
    {D3DX_PIXEL_FORMAT_DXT5_UNORM,               { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT},
    {D3DX_PIXEL_FORMAT_BC4_UNORM,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4,  8, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC4_SNORM,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4,  8, CTYPE_EMPTY, CTYPE_SNORM, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC5_UNORM,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC5_SNORM,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_EMPTY, CTYPE_SNORM, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC6H_UF16,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_EMPTY, CTYPE_FLOAT, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC6H_SF16,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_EMPTY, CTYPE_FLOAT, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_BC7_UNORM,                { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 4, 4, 16, CTYPE_UNORM, CTYPE_UNORM, FMT_FLAG_DXT|FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R16_FLOAT,                { 0, 16,  0,  0}, { 0,  0,  0,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_R16G16_FLOAT,             { 0, 16, 16,  0}, { 0,  0, 16,  0},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_R16G16B16A16_FLOAT,       {16, 16, 16, 16}, {48,  0, 16, 32},  8, 1, 1,  8, CTYPE_FLOAT, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_R32_FLOAT,                { 0, 32,  0,  0}, { 0,  0,  0,  0},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_R32G32_FLOAT,             { 0, 32, 32,  0}, { 0,  0, 32,  0},  8, 1, 1,  8, CTYPE_EMPTY, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_R32G32B32_FLOAT,          { 0, 32, 32, 32}, { 0,  0, 32, 64}, 12, 1, 1, 12, CTYPE_EMPTY, CTYPE_FLOAT, FMT_FLAG_DXGI},
    {D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT,       {32, 32, 32, 32}, {96,  0, 32, 64}, 16, 1, 1, 16, CTYPE_FLOAT, CTYPE_FLOAT, 0           },
    {D3DX_PIXEL_FORMAT_P1_UINT,                  { 8,  8,  8,  8}, { 0,  0,  0,  0},  1, 8, 1,  1, CTYPE_INDEX, CTYPE_INDEX, FMT_FLAG_INTERNAL},
    {D3DX_PIXEL_FORMAT_P2_UINT,                  { 8,  8,  8,  8}, { 0,  0,  0,  0},  1, 4, 1,  1, CTYPE_INDEX, CTYPE_INDEX, FMT_FLAG_INTERNAL},
    {D3DX_PIXEL_FORMAT_P4_UINT,                  { 8,  8,  8,  8}, { 0,  0,  0,  0},  1, 2, 1,  1, CTYPE_INDEX, CTYPE_INDEX, FMT_FLAG_INTERNAL},
    {D3DX_PIXEL_FORMAT_P8_UINT,                  { 8,  8,  8,  8}, { 0,  0,  0,  0},  1, 1, 1,  1, CTYPE_INDEX, CTYPE_INDEX, 0           },
    {D3DX_PIXEL_FORMAT_P8_UINT_A8_UNORM,         { 8,  8,  8,  8}, { 8,  0,  0,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_INDEX, 0           },
    {D3DX_PIXEL_FORMAT_U8V8W8Q8_SNORM,           { 8,  8,  8,  8}, {24,  0,  8, 16},  4, 1, 1,  4, CTYPE_SNORM, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U16V16W16Q16_SNORM,       {16, 16, 16, 16}, {48,  0, 16, 32},  8, 1, 1,  8, CTYPE_SNORM, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U8V8_SNORM,               { 0,  8,  8,  0}, { 0,  0,  8,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U8V8_SNORM_Cx,            { 0,  8,  8,  0}, { 0,  0,  8,  0},  2, 1, 1,  2, CTYPE_EMPTY, CTYPE_SHILO, 0           },
    {D3DX_PIXEL_FORMAT_U16V16_SNORM,             { 0, 16, 16,  0}, { 0,  0, 16,  0},  4, 1, 1,  4, CTYPE_EMPTY, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U8V8_SNORM_L8X8_UNORM,    { 8,  8,  8,  0}, {16,  0,  8,  0},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U5V5_SNORM_L6_UNORM,      { 6,  5,  5,  0}, {10,  0,  5,  0},  2, 1, 1,  2, CTYPE_UNORM, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_U10V10W10_SNORM_A2_UNORM, { 2, 10, 10, 10}, {30,  0, 10, 20},  4, 1, 1,  4, CTYPE_UNORM, CTYPE_SNORM, 0           },
    {D3DX_PIXEL_FORMAT_R8G8_B8G8_UNORM,          { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 2, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_PACKED},
    {D3DX_PIXEL_FORMAT_G8R8_G8B8_UNORM,          { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 2, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_PACKED},
    {D3DX_PIXEL_FORMAT_UYVY,                     { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 2, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_PACKED},
    {D3DX_PIXEL_FORMAT_YUY2,                     { 0,  0,  0,  0}, { 0,  0,  0,  0},  1, 2, 1,  4, CTYPE_EMPTY, CTYPE_UNORM, FMT_FLAG_PACKED},
    /* marks last element */
    {D3DX_PIXEL_FORMAT_COUNT,                    { 0,  0,  0,  0}, { 0,  0,  0,  0},  0, 1, 1,  0, CTYPE_EMPTY, CTYPE_EMPTY, 0           },
};

const struct pixel_format_desc *get_d3dx_pixel_format_info(enum d3dx_pixel_format_id format)
{
    return &formats[min(format, D3DX_PIXEL_FORMAT_COUNT)];
}

static const struct
{
    const GUID *wic_guid;
    enum d3dx_pixel_format_id d3dx_pixel_format;
} wic_pixel_formats[] =
{
    { &GUID_WICPixelFormat8bppIndexed, D3DX_PIXEL_FORMAT_P8_UINT },
    { &GUID_WICPixelFormat1bppIndexed, D3DX_PIXEL_FORMAT_P1_UINT },
    { &GUID_WICPixelFormat2bppIndexed, D3DX_PIXEL_FORMAT_P2_UINT },
    { &GUID_WICPixelFormat4bppIndexed, D3DX_PIXEL_FORMAT_P4_UINT },
    { &GUID_WICPixelFormat8bppGray,    D3DX_PIXEL_FORMAT_L8_UNORM },
    { &GUID_WICPixelFormat16bppBGR555, D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM },
    { &GUID_WICPixelFormat16bppBGR565, D3DX_PIXEL_FORMAT_B5G6R5_UNORM },
    { &GUID_WICPixelFormat24bppBGR,    D3DX_PIXEL_FORMAT_B8G8R8_UNORM },
    { &GUID_WICPixelFormat32bppBGR,    D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM },
    { &GUID_WICPixelFormat32bppBGRA,   D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM },
    { &GUID_WICPixelFormat48bppRGB,    D3DX_PIXEL_FORMAT_R16G16B16_UNORM },
    { &GUID_WICPixelFormat64bppRGBA,   D3DX_PIXEL_FORMAT_R16G16B16A16_UNORM },
};

static enum d3dx_pixel_format_id d3dx_pixel_format_id_from_wic_pixel_format(const GUID *guid)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(wic_pixel_formats); i++)
    {
        if (IsEqualGUID(wic_pixel_formats[i].wic_guid, guid))
            return wic_pixel_formats[i].d3dx_pixel_format;
    }

    return D3DX_PIXEL_FORMAT_COUNT;

}

static const GUID *wic_guid_from_d3dx_pixel_format_id(enum d3dx_pixel_format_id d3dx_pixel_format)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(wic_pixel_formats); i++)
    {
        if (wic_pixel_formats[i].d3dx_pixel_format == d3dx_pixel_format)
            return wic_pixel_formats[i].wic_guid;
    }

    return NULL;
}

#define TGA_IMAGETYPE_COLORMAPPED 1
#define TGA_IMAGETYPE_TRUECOLOR 2
#define TGA_IMAGETYPE_GRAYSCALE 3
#define TGA_IMAGETYPE_MASK 0x07
#define TGA_IMAGETYPE_RLE 8

#define TGA_IMAGE_RIGHTTOLEFT 0x10
#define TGA_IMAGE_TOPTOBOTTOM 0x20

#pragma pack(push,1)
struct tga_header
{
    uint8_t  id_length;
    uint8_t  color_map_type;
    uint8_t  image_type;
    uint16_t color_map_firstentry;
    uint16_t color_map_length;
    uint8_t  color_map_entrysize;
    uint16_t xorigin;
    uint16_t yorigin;
    uint16_t width;
    uint16_t height;
    uint8_t  depth;
    uint8_t  image_descriptor;
};
#pragma pack(pop)

#ifndef MAKEFOURCC
#define MAKEFOURCC(ch0, ch1, ch2, ch3)  \
    ((DWORD)(BYTE)(ch0) | ((DWORD)(BYTE)(ch1) << 8) |  \
    ((DWORD)(BYTE)(ch2) << 16) | ((DWORD)(BYTE)(ch3) << 24 ))
#endif

static const struct
{
    struct dds_pixel_format dds_pixel_format;
    enum d3dx_pixel_format_id d3dx_pixel_format;
} dds_pixel_formats[] =
{
    /* DDS_PF_FOURCC. */
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('U','Y','V','Y') }, D3DX_PIXEL_FORMAT_UYVY },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('Y','U','Y','2') }, D3DX_PIXEL_FORMAT_YUY2 },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('R','G','B','G') }, D3DX_PIXEL_FORMAT_R8G8_B8G8_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('G','R','G','B') }, D3DX_PIXEL_FORMAT_G8R8_G8B8_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('D','X','T','1') }, D3DX_PIXEL_FORMAT_DXT1_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('D','X','T','2') }, D3DX_PIXEL_FORMAT_DXT2_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('D','X','T','3') }, D3DX_PIXEL_FORMAT_DXT3_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('D','X','T','4') }, D3DX_PIXEL_FORMAT_DXT4_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('D','X','T','5') }, D3DX_PIXEL_FORMAT_DXT5_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('B','C','4','U') }, D3DX_PIXEL_FORMAT_BC4_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('B','C','4','S') }, D3DX_PIXEL_FORMAT_BC4_SNORM },
    /* ATI2 is treated identically to BC5U in d3dx10+. */
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('A','T','I','2') }, D3DX_PIXEL_FORMAT_BC5_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('B','C','5','U') }, D3DX_PIXEL_FORMAT_BC5_UNORM },
    { { 32, DDS_PF_FOURCC, MAKEFOURCC('B','C','5','S') }, D3DX_PIXEL_FORMAT_BC5_SNORM },
    /* These aren't actually fourcc values, they're just D3DFMT values. */
    { { 32, DDS_PF_FOURCC, 0x24 }, D3DX_PIXEL_FORMAT_R16G16B16A16_UNORM },
    { { 32, DDS_PF_FOURCC, 0x6e }, D3DX_PIXEL_FORMAT_U16V16W16Q16_SNORM },
    { { 32, DDS_PF_FOURCC, 0x6f }, D3DX_PIXEL_FORMAT_R16_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x70 }, D3DX_PIXEL_FORMAT_R16G16_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x71 }, D3DX_PIXEL_FORMAT_R16G16B16A16_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x72 }, D3DX_PIXEL_FORMAT_R32_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x73 }, D3DX_PIXEL_FORMAT_R32G32_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x74 }, D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT },
    { { 32, DDS_PF_FOURCC, 0x75 }, D3DX_PIXEL_FORMAT_U8V8_SNORM_Cx },
    /* DDS_PF_RGB. */
    { { 32, DDS_PF_RGB,  0, 8,  0xe0,       0x1c,       0x03,       0x00       }, D3DX_PIXEL_FORMAT_B2G3R3_UNORM },
    { { 32, DDS_PF_RGB,  0, 16, 0xf800,     0x07e0,     0x001f,     0x0000     }, D3DX_PIXEL_FORMAT_B5G6R5_UNORM },
    { { 32, DDS_PF_RGB,  0, 16, 0x7c00,     0x03e0,     0x001f,     0x0000     }, D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM },
    { { 32, DDS_PF_RGB,  0, 16, 0x0f00,     0x00f0,     0x000f,     0x0000     }, D3DX_PIXEL_FORMAT_B4G4R4X4_UNORM },
    { { 32, DDS_PF_RGB,  0, 24, 0xff0000,   0x00ff00,   0x0000ff,   0x000000   }, D3DX_PIXEL_FORMAT_B8G8R8_UNORM },
    { { 32, DDS_PF_RGB,  0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0x00000000 }, D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM },
    { { 32, DDS_PF_RGB,  0, 32, 0x0000ffff, 0xffff0000, 0x00000000, 0x00000000 }, D3DX_PIXEL_FORMAT_R16G16_UNORM },
    { { 32, DDS_PF_RGB,  0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0x00000000 }, D3DX_PIXEL_FORMAT_R8G8B8X8_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 16, 0x00e0,     0x001c,     0x0003,     0xff00     }, D3DX_PIXEL_FORMAT_B2G3R3A8_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 16, 0x7c00,     0x03e0,     0x001f,     0x8000     }, D3DX_PIXEL_FORMAT_B5G5R5A1_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 16, 0x0f00,     0x00f0,     0x000f,     0xf000     }, D3DX_PIXEL_FORMAT_B4G4R4A4_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000 }, D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 }, D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 32, 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000 }, D3DX_PIXEL_FORMAT_R10G10B10A2_UNORM },
    { { 32, DDS_PF_RGB | DDS_PF_ALPHA, 0, 32, 0x000003ff, 0x000ffc00, 0x3ff00000, 0xc0000000 }, D3DX_PIXEL_FORMAT_B10G10R10A2_UNORM },
    /* DDS_PF_INDEXED. */
    { { 32, DDS_PF_INDEXED, 0, 8 },                                   D3DX_PIXEL_FORMAT_P8_UINT },
    { { 32, DDS_PF_INDEXED | DDS_PF_ALPHA, 0, 16, 0, 0, 0, 0xff00, }, D3DX_PIXEL_FORMAT_P8_UINT_A8_UNORM },
    /* DDS_PF_LUMINANCE. */
    { { 32, DDS_PF_LUMINANCE, 0,  8, 0x00ff },                              D3DX_PIXEL_FORMAT_L8_UNORM },
    { { 32, DDS_PF_LUMINANCE, 0, 16, 0xffff },                              D3DX_PIXEL_FORMAT_L16_UNORM },
    { { 32, DDS_PF_LUMINANCE | DDS_PF_ALPHA, 0,  8, 0x000f, 0, 0, 0x00f0 }, D3DX_PIXEL_FORMAT_L4A4_UNORM },
    { { 32, DDS_PF_LUMINANCE | DDS_PF_ALPHA, 0, 16, 0x00ff, 0, 0, 0xff00 }, D3DX_PIXEL_FORMAT_L8A8_UNORM },
    /* Exceptional case, A8L8 can also have 8bpp. */
    { { 32, DDS_PF_LUMINANCE | DDS_PF_ALPHA, 0, 8,  0x00ff, 0, 0, 0xff00 }, D3DX_PIXEL_FORMAT_L8A8_UNORM },
    /* DDS_PF_ALPHA_ONLY. */
    { { 32, DDS_PF_ALPHA_ONLY, 0, 8, 0, 0, 0, 0xff }, D3DX_PIXEL_FORMAT_A8_UNORM },
    /* DDS_PF_BUMPDUDV. */
    { { 32, DDS_PF_BUMPDUDV, 0, 16, 0x000000ff, 0x0000ff00, 0x00000000, 0x00000000 }, D3DX_PIXEL_FORMAT_U8V8_SNORM },
    { { 32, DDS_PF_BUMPDUDV, 0, 32, 0x0000ffff, 0xffff0000, 0x00000000, 0x00000000 }, D3DX_PIXEL_FORMAT_U16V16_SNORM },
    { { 32, DDS_PF_BUMPDUDV, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 }, D3DX_PIXEL_FORMAT_U8V8W8Q8_SNORM },
    { { 32, DDS_PF_BUMPDUDV | DDS_PF_ALPHA, 0, 32, 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000 }, D3DX_PIXEL_FORMAT_U10V10W10_SNORM_A2_UNORM },
    /* DDS_PF_BUMPLUMINANCE. */
    { { 32, DDS_PF_BUMPLUMINANCE, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0x00000000 }, D3DX_PIXEL_FORMAT_U8V8_SNORM_L8X8_UNORM },
    { { 32, DDS_PF_BUMPLUMINANCE, 0, 16, 0x0000001f, 0x000003e0, 0x0000fc00, 0x00000000 }, D3DX_PIXEL_FORMAT_U5V5_SNORM_L6_UNORM },
};

static BOOL dds_pixel_format_compare(const struct dds_pixel_format *pf_a, const struct dds_pixel_format *pf_b,
        BOOL check_rmask, BOOL check_gmask, BOOL check_bmask, BOOL check_amask)
{
    return pf_a->bpp == pf_b->bpp && !((check_rmask && pf_a->rmask != pf_b->rmask)
            || (check_gmask && pf_a->gmask != pf_b->gmask) || (check_bmask && pf_a->bmask != pf_b->bmask)
            || (check_amask && pf_a->amask != pf_b->amask));
}

static enum d3dx_pixel_format_id d3dx_pixel_format_id_from_dds_pixel_format(const struct dds_pixel_format *pixel_format)
{
    DWORD flags = pixel_format->flags;
    uint32_t i;

    TRACE("pixel_format: size %lu, flags %#lx, fourcc %#lx, bpp %lu.\n", pixel_format->size,
            pixel_format->flags, pixel_format->fourcc, pixel_format->bpp);
    TRACE("rmask %#lx, gmask %#lx, bmask %#lx, amask %#lx.\n", pixel_format->rmask, pixel_format->gmask,
            pixel_format->bmask, pixel_format->amask);

    /* DDS_PF_FOURCC overrides all other flags. */
    if (flags & DDS_PF_FOURCC)
        flags = DDS_PF_FOURCC;
    for (i = 0; i < ARRAY_SIZE(dds_pixel_formats); ++i)
    {
        const struct dds_pixel_format *dds_pf = &dds_pixel_formats[i].dds_pixel_format;

        if (flags != dds_pf->flags)
            continue;

        switch (flags & ~DDS_PF_ALPHA)
        {
            case DDS_PF_ALPHA_ONLY:
                if (dds_pixel_format_compare(pixel_format, dds_pf, FALSE, FALSE, FALSE, TRUE))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_FOURCC:
                if (pixel_format->fourcc == dds_pf->fourcc)
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_INDEXED:
                if (dds_pixel_format_compare(pixel_format, dds_pf, FALSE, FALSE, FALSE, pixel_format->flags & DDS_PF_ALPHA))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_RGB:
                if (dds_pixel_format_compare(pixel_format, dds_pf, TRUE, TRUE, TRUE, pixel_format->flags & DDS_PF_ALPHA))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_LUMINANCE:
                if (dds_pixel_format_compare(pixel_format, dds_pf, TRUE, FALSE, FALSE, pixel_format->flags & DDS_PF_ALPHA))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_BUMPLUMINANCE:
                if (dds_pixel_format_compare(pixel_format, dds_pf, TRUE, TRUE, TRUE, FALSE))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            case DDS_PF_BUMPDUDV:
                if (dds_pixel_format_compare(pixel_format, dds_pf, TRUE, TRUE, TRUE, TRUE))
                    return dds_pixel_formats[i].d3dx_pixel_format;
                break;

            default:
                assert(0); /* Should not happen. */
                break;
        }
    }

    WARN("Unknown pixel format (flags %#lx, fourcc %#lx, bpp %lu, r %#lx, g %#lx, b %#lx, a %#lx).\n",
        pixel_format->flags, pixel_format->fourcc, pixel_format->bpp,
        pixel_format->rmask, pixel_format->gmask, pixel_format->bmask, pixel_format->amask);
    return D3DX_PIXEL_FORMAT_COUNT;
}

static HRESULT dds_pixel_format_from_d3dx_pixel_format_id(struct dds_pixel_format *pixel_format,
        enum d3dx_pixel_format_id d3dx_pixel_format)
{
    const struct dds_pixel_format *pf = NULL;
    uint32_t i;

    for (i = 0; i < ARRAY_SIZE(dds_pixel_formats); ++i)
    {
        if (dds_pixel_formats[i].d3dx_pixel_format == d3dx_pixel_format)
        {
            pf = &dds_pixel_formats[i].dds_pixel_format;
            break;
        }
    }

    if (!pf)
    {
        WARN("Unhandled format %#x.\n", d3dx_pixel_format);
        return E_NOTIMPL;
    }

    if (pixel_format)
        *pixel_format = *pf;

    return D3D_OK;
}

enum d3dx_pixel_format_id d3dx_pixel_format_id_from_dxgi_format(uint32_t format)
{
    switch (format)
    {
        case DXGI_FORMAT_R8G8B8A8_UNORM:           return D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:      return D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8A8_UNORM:           return D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_B8G8R8X8_UNORM:           return D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM;
        case DXGI_FORMAT_B5G6R5_UNORM:             return D3DX_PIXEL_FORMAT_B5G6R5_UNORM;
        case DXGI_FORMAT_B5G5R5A1_UNORM:           return D3DX_PIXEL_FORMAT_B5G5R5A1_UNORM;
        case DXGI_FORMAT_B4G4R4A4_UNORM:           return D3DX_PIXEL_FORMAT_B4G4R4A4_UNORM;
        case DXGI_FORMAT_R10G10B10A2_UNORM:        return D3DX_PIXEL_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_UNORM:       return D3DX_PIXEL_FORMAT_R16G16B16A16_UNORM;
        case DXGI_FORMAT_R8_UNORM:                 return D3DX_PIXEL_FORMAT_R8_UNORM;
        case DXGI_FORMAT_R8_SNORM:                 return D3DX_PIXEL_FORMAT_R8_SNORM;
        case DXGI_FORMAT_R8G8_UNORM:               return D3DX_PIXEL_FORMAT_R8G8_UNORM;
        case DXGI_FORMAT_R16_UNORM:                return D3DX_PIXEL_FORMAT_R16_UNORM;
        case DXGI_FORMAT_R16G16_UNORM:             return D3DX_PIXEL_FORMAT_R16G16_UNORM;
        case DXGI_FORMAT_A8_UNORM:                 return D3DX_PIXEL_FORMAT_A8_UNORM;
        case DXGI_FORMAT_R16_FLOAT:                return D3DX_PIXEL_FORMAT_R16_FLOAT;
        case DXGI_FORMAT_R16G16_FLOAT:             return D3DX_PIXEL_FORMAT_R16G16_FLOAT;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:       return D3DX_PIXEL_FORMAT_R16G16B16A16_FLOAT;
        case DXGI_FORMAT_R32_FLOAT:                return D3DX_PIXEL_FORMAT_R32_FLOAT;
        case DXGI_FORMAT_R32G32_FLOAT:             return D3DX_PIXEL_FORMAT_R32G32_FLOAT;
        case DXGI_FORMAT_R32G32B32_FLOAT:          return D3DX_PIXEL_FORMAT_R32G32B32_FLOAT;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:       return D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT;
        case DXGI_FORMAT_G8R8_G8B8_UNORM:          return D3DX_PIXEL_FORMAT_G8R8_G8B8_UNORM;
        case DXGI_FORMAT_R8G8_B8G8_UNORM:          return D3DX_PIXEL_FORMAT_R8G8_B8G8_UNORM;
        case DXGI_FORMAT_BC1_UNORM:                return D3DX_PIXEL_FORMAT_BC1_UNORM;
        case DXGI_FORMAT_BC2_UNORM:                return D3DX_PIXEL_FORMAT_BC2_UNORM;
        case DXGI_FORMAT_BC3_UNORM:                return D3DX_PIXEL_FORMAT_BC3_UNORM;
        case DXGI_FORMAT_BC4_UNORM:                return D3DX_PIXEL_FORMAT_BC4_UNORM;
        case DXGI_FORMAT_BC4_SNORM:                return D3DX_PIXEL_FORMAT_BC4_SNORM;
        case DXGI_FORMAT_BC5_UNORM:                return D3DX_PIXEL_FORMAT_BC5_UNORM;
        case DXGI_FORMAT_BC5_SNORM:                return D3DX_PIXEL_FORMAT_BC5_SNORM;
        case DXGI_FORMAT_BC6H_UF16:                return D3DX_PIXEL_FORMAT_BC6H_UF16;
        case DXGI_FORMAT_BC6H_SF16:                return D3DX_PIXEL_FORMAT_BC6H_SF16;
        case DXGI_FORMAT_BC7_UNORM:                return D3DX_PIXEL_FORMAT_BC7_UNORM;
        case DXGI_FORMAT_R8G8B8A8_SNORM:           return D3DX_PIXEL_FORMAT_R8G8B8A8_SNORM;
        case DXGI_FORMAT_R8G8_SNORM:               return D3DX_PIXEL_FORMAT_R8G8_SNORM;
        case DXGI_FORMAT_R16G16_SNORM:             return D3DX_PIXEL_FORMAT_R16G16_SNORM;
        case DXGI_FORMAT_R16G16B16A16_SNORM:       return D3DX_PIXEL_FORMAT_R16G16B16A16_SNORM;

        default:
            FIXME("Unhandled DXGI format %#x.\n", format);
            return D3DX_PIXEL_FORMAT_COUNT;
    }
}

void d3dx_get_next_mip_level_size(struct volume *size)
{
    size->width  = max(size->width  / 2, 1);
    size->height = max(size->height / 2, 1);
    size->depth  = max(size->depth  / 2, 1);
}

void d3dx_get_mip_level_size(struct volume *size, uint32_t level)
{
    uint32_t i;

    for (i = 0; i < level; ++i)
        d3dx_get_next_mip_level_size(size);
}

uint32_t d3dx_get_max_mip_levels_for_size(uint32_t width, uint32_t height, uint32_t depth)
{
    struct volume tmp = { width, height, depth };
    uint32_t mip_levels = 1;

    while (!(tmp.width == 1 && tmp.height == 1 && tmp.depth == 1))
    {
        d3dx_get_next_mip_level_size(&tmp);
        mip_levels++;
    }

    return mip_levels;
}

static BOOL d3dx_size_is_half(struct volume *src, struct volume *dst)
{
    return (max(src->width / 2, 1) == dst->width) && (max(src->height / 2, 1) == dst->height)
        && (max(src->depth / 2, 1) == dst->depth);
}

static BOOL d3dx_size_is_pow2(struct volume *size)
{
    return is_pow2(size->width) && is_pow2(size->height) && is_pow2(size->depth);
}

static const char *debug_volume(const struct volume *volume)
{
    if (!volume)
        return "(null)";
    return wine_dbg_sprintf("(%ux%ux%u)", volume->width, volume->height, volume->depth);
}

HRESULT d3dx_calculate_pixels_size(enum d3dx_pixel_format_id format, uint32_t width, uint32_t height,
    uint32_t *pitch, uint32_t *size)
{
    const struct pixel_format_desc *format_desc = get_d3dx_pixel_format_info(format);

    if (is_unknown_format(format_desc))
        return E_NOTIMPL;

    if (format_desc->block_width != 1 || format_desc->block_height != 1)
    {
        *pitch = format_desc->block_byte_count
            * max(1, (width + format_desc->block_width - 1) / format_desc->block_width);
        *size = *pitch
            * max(1, (height + format_desc->block_height - 1) / format_desc->block_height);
    }
    else
    {
        *pitch = width * format_desc->bytes_per_pixel;
        *size = *pitch * height;
    }

    return D3D_OK;
}

uint32_t d3dx_calculate_layer_pixels_size(enum d3dx_pixel_format_id format, uint32_t width, uint32_t height, uint32_t depth,
        uint32_t mip_levels)
{
    uint32_t layer_size, row_pitch, slice_pitch, i;
    struct volume dims = { width, height, depth };

    layer_size = 0;
    for (i = 0; i < mip_levels; ++i)
    {
        if (FAILED(d3dx_calculate_pixels_size(format, dims.width, dims.height, &row_pitch, &slice_pitch)))
            return 0;
        layer_size += slice_pitch * dims.depth;
        d3dx_get_next_mip_level_size(&dims);
    }

    return layer_size;
}

HRESULT d3dx_init_dds_header(struct dds_header *header, enum d3dx_resource_type resource_type,
        enum d3dx_pixel_format_id format, const struct volume *size, uint32_t mip_levels)
{
    HRESULT hr;

    memset(header, 0, sizeof(*header));
    header->signature = MAKEFOURCC('D','D','S',' ');
    /* The signature is not really part of the DDS header. */
    header->size = sizeof(*header) - FIELD_OFFSET(struct dds_header, size);
    hr = dds_pixel_format_from_d3dx_pixel_format_id(&header->pixel_format, format);
    if (FAILED(hr))
        return hr;

    header->flags = DDS_CAPS | DDS_HEIGHT | DDS_WIDTH | DDS_PIXELFORMAT;
    header->height = size->height;
    header->width = size->width;
    header->caps = DDS_CAPS_TEXTURE;
    if (size->depth > 1)
    {
        header->flags |= DDS_DEPTH;
        header->depth = size->depth;
        header->caps2 |= DDS_CAPS2_VOLUME;
    }

    if (mip_levels > 1)
    {
        header->flags |= DDS_MIPMAPCOUNT;
        header->caps |= (DDS_CAPS_MIPMAP | DDS_CAPS_COMPLEX);
        header->miplevels = mip_levels;
    }

    if (resource_type == D3DX_RESOURCE_TYPE_CUBE_TEXTURE)
    {
        header->caps |= DDS_CAPS_COMPLEX;
        header->caps2 |= (DDS_CAPS2_CUBEMAP | DDS_CAPS2_CUBEMAP_ALL_FACES);
    }

    if (header->pixel_format.flags & DDS_PF_ALPHA || header->pixel_format.flags & DDS_PF_ALPHA_ONLY)
        header->caps |= DDSCAPS_ALPHA;
    if (header->pixel_format.flags & DDS_PF_INDEXED)
        header->caps |= DDSCAPS_PALETTE;

    return D3D_OK;
}

static const GUID *wic_container_guid_from_d3dx_file_format(enum d3dx_image_file_format iff)
{
    switch (iff)
    {
        case D3DX_IMAGE_FILE_FORMAT_DIB:
        case D3DX_IMAGE_FILE_FORMAT_BMP: return &GUID_ContainerFormatBmp;
        case D3DX_IMAGE_FILE_FORMAT_JPG: return &GUID_ContainerFormatJpeg;
        case D3DX_IMAGE_FILE_FORMAT_PNG: return &GUID_ContainerFormatPng;
        case D3DX_IMAGE_FILE_FORMAT_TIFF: return &GUID_ContainerFormatTiff;
        case D3DX_IMAGE_FILE_FORMAT_GIF:  return &GUID_ContainerFormatGif;
        case D3DX_IMAGE_FILE_FORMAT_WMP:  return &GUID_ContainerFormatWmp;
        default:
            assert(0 && "Unexpected file format.");
            return NULL;
    }
}

static HRESULT d3dx_wic_set_jpeg_quality(IPropertyBag2 *encoder_options)
{
    PROPBAG2 quality_option = { 0 };
    VARIANT quality;

    quality_option.pstrName = (LPOLESTR)L"ImageQuality";
    V_VT(&quality) = VT_R4;
    V_R4(&quality) = 0.95f;
    return IPropertyBag2_Write(encoder_options, 1, &quality_option, &quality);
}

static HRESULT d3dx_pixels_save_wic(struct d3dx_pixels *pixels, const struct pixel_format_desc *fmt_desc,
        enum d3dx_image_file_format image_file_format, IStream **wic_file, uint32_t *wic_file_size)
{
    const GUID *container_format = wic_container_guid_from_d3dx_file_format(image_file_format);
    const GUID *pixel_format_guid = wic_guid_from_d3dx_pixel_format_id(fmt_desc->format);
    IWICBitmapFrameEncode *wic_frame = NULL;
    IPropertyBag2 *encoder_options = NULL;
    IWICBitmapEncoder *wic_encoder = NULL;
    WICPixelFormatGUID wic_pixel_format;
    const LARGE_INTEGER seek = { 0 };
    IWICImagingFactory *wic_factory;
    IWICPalette *wic_palette = NULL;
    IStream *stream = NULL;
    STATSTG stream_stats;
    HRESULT hr;

    assert(container_format && pixel_format_guid);
    hr = WICCreateImagingFactory_Proxy(WINCODEC_SDK_VERSION, &wic_factory);
    if (FAILED(hr))
        return D3DERR_INVALIDCALL;

    hr = IWICImagingFactory_CreateEncoder(wic_factory, container_format, NULL, &wic_encoder);
    if (FAILED(hr))
    {
        hr = D3DERR_INVALIDCALL;
        goto exit;
    }

    hr = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapEncoder_Initialize(wic_encoder, stream, WICBitmapEncoderNoCache);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapEncoder_CreateNewFrame(wic_encoder, &wic_frame, &encoder_options);
    if (FAILED(hr))
        goto exit;

    if (image_file_format == D3DX_IMAGE_FILE_FORMAT_JPG)
        hr = d3dx_wic_set_jpeg_quality(encoder_options);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Initialize(wic_frame, encoder_options);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapFrameEncode_SetSize(wic_frame, pixels->size.width, pixels->size.height);
    if (FAILED(hr))
        goto exit;

    if (pixels->palette)
    {
        WICColor tmp_palette[256];
        unsigned int i;

        hr = IWICImagingFactory_CreatePalette(wic_factory, &wic_palette);
        if (FAILED(hr))
            goto exit;

        for (i = 0; i < ARRAY_SIZE(tmp_palette); ++i)
        {
            const PALETTEENTRY *pe = &pixels->palette[i];

            tmp_palette[i] = (pe->peFlags << 24) | (pe->peRed << 16) | (pe->peGreen << 8) | (pe->peBlue);
        }

        hr = IWICPalette_InitializeCustom(wic_palette, tmp_palette, ARRAY_SIZE(tmp_palette));
        if (FAILED(hr))
            goto exit;

        hr = IWICBitmapFrameEncode_SetPalette(wic_frame, wic_palette);
        if (FAILED(hr))
            goto exit;
    }

    /*
     * Encode 32bpp BGRA format surfaces as 32bpp BGRX for BMP.
     * This matches the behavior of native.
     */
    if (IsEqualGUID(&GUID_ContainerFormatBmp, container_format) && (fmt_desc->format == D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM))
        pixel_format_guid = wic_guid_from_d3dx_pixel_format_id(D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM);

    wic_pixel_format = *pixel_format_guid;
    hr = IWICBitmapFrameEncode_SetPixelFormat(wic_frame, &wic_pixel_format);
    if (FAILED(hr))
        goto exit;

    if (!IsEqualGUID(pixel_format_guid, &wic_pixel_format))
    {
        ERR("SetPixelFormat returned a different pixel format.\n");
        hr = E_FAIL;
        goto exit;
    }

    hr = IWICBitmapFrameEncode_WritePixels(wic_frame, pixels->size.height, pixels->row_pitch, pixels->slice_pitch,
            (BYTE *)pixels->data);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapFrameEncode_Commit(wic_frame);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapEncoder_Commit(wic_encoder);
    if (FAILED(hr))
        goto exit;

    hr = IStream_Seek(stream, seek, STREAM_SEEK_SET, NULL);
    if (FAILED(hr))
        goto exit;

    hr = IStream_Stat(stream, &stream_stats, STATFLAG_NONAME);
    if (FAILED(hr))
        goto exit;

    if (!stream_stats.cbSize.u.HighPart && !!stream_stats.cbSize.u.LowPart)
    {
        *wic_file = stream;
        *wic_file_size = stream_stats.cbSize.u.LowPart;
    }
    else
    {
        hr = D3DXERR_INVALIDDATA;
    }

exit:
    if (wic_factory)
        IWICImagingFactory_Release(wic_factory);
    if (stream && (*wic_file != stream))
        IStream_Release(stream);
    if (wic_frame)
        IWICBitmapFrameEncode_Release(wic_frame);
    if (wic_palette)
        IWICPalette_Release(wic_palette);
    if (encoder_options)
        IPropertyBag2_Release(encoder_options);
    if (wic_encoder)
        IWICBitmapEncoder_Release(wic_encoder);

    return hr;
}

static const enum d3dx_pixel_format_id tga_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_B8G8R8_UNORM,
    D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM
};

static const enum d3dx_pixel_format_id png_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_B8G8R8_UNORM,
    D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM,
    D3DX_PIXEL_FORMAT_R16G16B16A16_UNORM
};

static const enum d3dx_pixel_format_id jpg_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_B8G8R8_UNORM,
};

static const enum d3dx_pixel_format_id bmp_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM,
    D3DX_PIXEL_FORMAT_B5G6R5_UNORM,
    D3DX_PIXEL_FORMAT_B8G8R8_UNORM,
    D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM,
    D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM,
    D3DX_PIXEL_FORMAT_P8_UINT,
};

struct d3dx_bmp_layout
{
    enum d3dx_pixel_format_id format;
    uint32_t header_size;
    uint16_t bit_count;
    uint32_t compression;
    uint32_t masks[4];
};

/* Masks are red, green, blue, alpha. */
static const struct d3dx_bmp_layout d3dx_bmp_layouts[] =
{
    { D3DX_PIXEL_FORMAT_B8G8R8_UNORM,       40, 24, BI_RGB },
    { D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM,     40, 32, BI_RGB },
    { D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM,     40, 32, BI_RGB },
    { D3DX_PIXEL_FORMAT_B5G6R5_UNORM,       52, 16, BI_BITFIELDS, { 0xf800, 0x07e0, 0x001f, 0 } },
    { D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM,     40, 16, BI_RGB },
    { D3DX_PIXEL_FORMAT_B5G5R5A1_UNORM,     56, 16, BI_BITFIELDS, { 0x7c00, 0x03e0, 0x001f, 0x8000 } },
    { D3DX_PIXEL_FORMAT_B4G4R4A4_UNORM,     56, 16, BI_BITFIELDS, { 0x0f00, 0x00f0, 0x000f, 0xf000 } },
    { D3DX_PIXEL_FORMAT_B2G3R3_UNORM,       40,  8, BI_RGB },
    { D3DX_PIXEL_FORMAT_B2G3R3A8_UNORM,     56, 16, BI_BITFIELDS, { 0x00e0, 0x001c, 0x0003, 0xff00 } },
    { D3DX_PIXEL_FORMAT_B4G4R4X4_UNORM,     52, 16, BI_BITFIELDS, { 0x0f00, 0x00f0, 0x000f, 0 } },
    { D3DX_PIXEL_FORMAT_R10G10B10A2_UNORM,  56, 32, BI_BITFIELDS, { 0x000003ff, 0x000ffc00, 0x3ff00000, 0xc0000000 } },
    { D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM,     56, 32, BI_BITFIELDS, { 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 } },
    { D3DX_PIXEL_FORMAT_R8G8B8X8_UNORM,     52, 32, BI_BITFIELDS, { 0x000000ff, 0x0000ff00, 0x00ff0000, 0 } },
    { D3DX_PIXEL_FORMAT_R16G16_UNORM,       52, 32, BI_BITFIELDS, { 0x0000ffff, 0xffff0000, 0, 0 } },
    { D3DX_PIXEL_FORMAT_B10G10R10A2_UNORM,  56, 32, BI_BITFIELDS, { 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000 } },
    { D3DX_PIXEL_FORMAT_P8_UINT,            40,  8, BI_RGB },
    { D3DX_PIXEL_FORMAT_P8_UINT_A8_UNORM,   40,  8, BI_RGB },
    { D3DX_PIXEL_FORMAT_L8_UNORM,           40,  8, BI_RGB },
    { D3DX_PIXEL_FORMAT_L8A8_UNORM,         56, 16, BI_BITFIELDS, { 0x00ff, 0x00ff, 0x00ff, 0xff00 } },
    { D3DX_PIXEL_FORMAT_L16_UNORM,          52, 16, BI_BITFIELDS, { 0xffff, 0xffff, 0xffff, 0 } },
};

static const struct d3dx_bmp_layout *d3dx_bmp_layout_from_format(enum d3dx_pixel_format_id format)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(d3dx_bmp_layouts); ++i)
    {
        if (d3dx_bmp_layouts[i].format == format)
            return &d3dx_bmp_layouts[i];
    }
    return NULL;
}

static enum d3dx_pixel_format_id d3dx_get_closest_d3dx_pixel_format_id(const enum d3dx_pixel_format_id *format_ids,
        uint32_t format_ids_size, enum d3dx_pixel_format_id format_id)
{
    const struct pixel_format_desc *fmt, *curfmt, *bestfmt = NULL;
    int bestscore = INT_MIN, rgb_channels, a_channel, i, j;
    BOOL alpha_only, rgb_only;

    for (i = 0; i < format_ids_size; ++i)
    {
        if (format_ids[i] == format_id)
            return format_id;
    }

    TRACE("Requested format is not directly supported, looking for the best alternative.\n");
    switch (format_id)
    {
        case D3DX_PIXEL_FORMAT_P8_UINT:
        case D3DX_PIXEL_FORMAT_P8_UINT_A8_UNORM:
        case D3DX_PIXEL_FORMAT_DXT1_UNORM:
        case D3DX_PIXEL_FORMAT_DXT2_UNORM:
        case D3DX_PIXEL_FORMAT_DXT3_UNORM:
        case D3DX_PIXEL_FORMAT_DXT4_UNORM:
        case D3DX_PIXEL_FORMAT_DXT5_UNORM:
            fmt = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM);
            break;

        default:
            fmt = get_d3dx_pixel_format_info(format_id);
            break;
    }

    alpha_only = rgb_only = FALSE;
    if (fmt->a_type != CTYPE_EMPTY && fmt->rgb_type == CTYPE_EMPTY)
        alpha_only = TRUE;
    else if (fmt->a_type == CTYPE_EMPTY && fmt->rgb_type != CTYPE_EMPTY)
        rgb_only = TRUE;

    if (fmt->rgb_type == CTYPE_LUMA)
        rgb_channels = 3;
    else
        rgb_channels = !!fmt->bits[1] + !!fmt->bits[2] + !!fmt->bits[3];
    a_channel = !!fmt->bits[0];
    for (i = 0; i < format_ids_size; ++i)
    {
        int cur_rgb_channels, cur_a_channel, score;

        curfmt = get_d3dx_pixel_format_info(format_ids[i]);
        if (!is_conversion_to_supported(curfmt))
            continue;
        if (alpha_only && curfmt->a_type == CTYPE_EMPTY)
            continue;
        if (rgb_only && curfmt->rgb_type == CTYPE_EMPTY)
            continue;
        if ((fmt->rgb_type == CTYPE_SNORM && curfmt->rgb_type != CTYPE_SNORM)
                || (fmt->rgb_type == CTYPE_SHILO && curfmt->rgb_type != CTYPE_SHILO))
            continue;

        cur_rgb_channels = !!curfmt->bits[1] + !!curfmt->bits[2] + !!curfmt->bits[3];
        cur_a_channel = !!curfmt->bits[0];
        /* Calculate a score for this format. */
        score = 512 * (format_types_match(curfmt, fmt));
        score -= 32 * abs(cur_a_channel - a_channel);
        score -= 32 * abs(cur_rgb_channels - rgb_channels);
        for (j = 0; j < 4; ++j)
        {
            int diff = curfmt->bits[j] - fmt->bits[j];

            score -= (diff < 0 ? -diff * 8 : diff) * (j == 0 ? 1 : 2);
        }

        if (score > bestscore)
        {
            bestscore = score;
            bestfmt = curfmt;
        }
    }

    return (bestfmt) ? bestfmt->format : D3DX_PIXEL_FORMAT_COUNT;
}

static float d3dx_clamp_unorm(float value)
{
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

/* Each 32-bit block holds two pixels as two 16-bit words; luma or green is at
 * luma_shift in each word and the shared chroma or red and blue at chroma_shift. */
static HRESULT d3dx_pixels_unpack_packed(const struct d3dx_pixels *pixels, const struct pixel_format_desc *desc,
        void **out_memory, uint32_t *out_row_pitch, uint32_t *out_slice_pitch, const struct pixel_format_desc **out_desc)
{
    const struct volume *size = &pixels->size;
    uint32_t x, y, z, row_pitch, slice_pitch;
    unsigned int luma_shift, chroma_shift;
    float *unpacked;
    BOOL yuv;

    switch (desc->format)
    {
        case D3DX_PIXEL_FORMAT_YUY2:
        case D3DX_PIXEL_FORMAT_R8G8_B8G8_UNORM:
            luma_shift = 0;
            chroma_shift = 8;
            break;

        case D3DX_PIXEL_FORMAT_UYVY:
        case D3DX_PIXEL_FORMAT_G8R8_G8B8_UNORM:
            luma_shift = 8;
            chroma_shift = 0;
            break;

        default:
            FIXME("Unexpected format %u.\n", desc->format);
            return E_NOTIMPL;
    }
    yuv = desc->format == D3DX_PIXEL_FORMAT_YUY2 || desc->format == D3DX_PIXEL_FORMAT_UYVY;

    *out_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT);
    if ((uint64_t)size->width * (*out_desc)->bytes_per_pixel * size->height * size->depth > UINT_MAX)
        return E_OUTOFMEMORY;
    row_pitch = size->width * (*out_desc)->bytes_per_pixel;
    slice_pitch = row_pitch * size->height;
    if (!(unpacked = malloc((size_t)slice_pitch * size->depth)))
        return E_OUTOFMEMORY;

    for (z = 0; z < size->depth; ++z)
    {
        for (y = 0; y < size->height; ++y)
        {
            const uint8_t *row = (const uint8_t *)pixels->data + (size_t)z * pixels->slice_pitch
                    + (size_t)y * pixels->row_pitch;
            float *dst = (float *)((uint8_t *)unpacked + (size_t)z * slice_pitch + (size_t)y * row_pitch);

            for (x = 0; x < size->width; ++x, dst += 4)
            {
                const uint8_t *block = row + (x / 2) * desc->block_byte_count;
                const uint16_t word0 = block[0] | (block[1] << 8), word1 = block[2] | (block[3] << 8);
                const unsigned int luma = (((x & 1) ? word1 : word0) >> luma_shift) & 0xff;
                const unsigned int chroma0 = (word0 >> chroma_shift) & 0xff;
                const unsigned int chroma1 = (word1 >> chroma_shift) & 0xff;

                if (yuv)
                {
                    const float l = ((float)luma - 16.0f) * 0.00456621f;
                    const float u = (float)chroma0 - 128.0f, v = (float)chroma1 - 128.0f;

                    dst[0] = d3dx_clamp_unorm(l + v * 0.00625893f);
                    dst[1] = d3dx_clamp_unorm(l - u * 0.00153632f - v * 0.00318811f);
                    dst[2] = d3dx_clamp_unorm(l + u * 0.00791071f);
                }
                else
                {
                    dst[0] = chroma0 / 255.0f;
                    dst[1] = luma / 255.0f;
                    dst[2] = chroma1 / 255.0f;
                }
                dst[3] = 1.0f;
            }
        }
    }

    *out_memory = unpacked;
    *out_row_pitch = row_pitch;
    *out_slice_pitch = slice_pitch;
    return S_OK;
}

static enum d3dx_pixel_format_id d3dx_get_bmp_save_format(enum d3dx_pixel_format_id format)
{
    if (d3dx_bmp_layout_from_format(format))
        return format;

    switch (format)
    {
        case D3DX_PIXEL_FORMAT_A8_UNORM:
            return D3DX_PIXEL_FORMAT_B2G3R3A8_UNORM;

        case D3DX_PIXEL_FORMAT_L4A4_UNORM:
            return D3DX_PIXEL_FORMAT_B4G4R4A4_UNORM;

        case D3DX_PIXEL_FORMAT_R16_FLOAT:
        case D3DX_PIXEL_FORMAT_R16G16_FLOAT:
        case D3DX_PIXEL_FORMAT_R32_FLOAT:
        case D3DX_PIXEL_FORMAT_R32G32_FLOAT:
            return D3DX_PIXEL_FORMAT_R16G16_UNORM;

        case D3DX_PIXEL_FORMAT_R8G8_B8G8_UNORM:
        case D3DX_PIXEL_FORMAT_G8R8_G8B8_UNORM:
        case D3DX_PIXEL_FORMAT_UYVY:
        case D3DX_PIXEL_FORMAT_YUY2:
            return D3DX_PIXEL_FORMAT_B8G8R8_UNORM;

        default:
            return d3dx_get_closest_d3dx_pixel_format_id(bmp_save_pixel_formats, ARRAY_SIZE(bmp_save_pixel_formats),
                    format);
    }
}

static void d3dx_bmp_palette(const struct d3dx_bmp_layout *layout, const PALETTEENTRY *palette, RGBQUAD *dst)
{
    static const BYTE levels3[8] = { 0x00, 0x24, 0x49, 0x6d, 0x92, 0xb6, 0xdb, 0xff };
    static const BYTE levels2[4] = { 0x00, 0x55, 0xaa, 0xff };
    unsigned int i;

    for (i = 0; i < 256; ++i)
    {
        switch (layout->format)
        {
            case D3DX_PIXEL_FORMAT_B2G3R3_UNORM:
                dst[i].rgbRed = levels3[(i >> 5) & 0x7];
                dst[i].rgbGreen = levels3[(i >> 2) & 0x7];
                dst[i].rgbBlue = levels2[i & 0x3];
                break;

            case D3DX_PIXEL_FORMAT_L8_UNORM:
                dst[i].rgbRed = dst[i].rgbGreen = dst[i].rgbBlue = i;
                break;

            default:
                assert(palette);
                dst[i].rgbRed = palette[i].peRed;
                dst[i].rgbGreen = palette[i].peGreen;
                dst[i].rgbBlue = palette[i].peBlue;
                break;
        }
        dst[i].rgbReserved = 0;
    }
}

static HRESULT d3dx_save_bmp(const struct d3dx_pixels *pixels, const struct pixel_format_desc *fmt_desc,
        const struct d3dx_buffer_wrapper *wrapper, struct d3dx_buffer *dst_buffer)
{
    const struct d3dx_bmp_layout *layout = d3dx_bmp_layout_from_format(fmt_desc->format);
    const uint32_t width = pixels->size.width, height = pixels->size.height;
    uint32_t row_size, padded_row_size, palette_size, data_offset, file_size;
    uint64_t total_size;
    BITMAPFILEHEADER file_header;
    BITMAPINFOHEADER info;
    uint8_t *buffer;
    uint32_t x, y;
    HRESULT hr;

    if (!layout)
        return E_FAIL;
    assert(layout->header_size == sizeof(info) || layout->header_size == sizeof(info) + 3 * sizeof(DWORD)
            || layout->header_size == sizeof(info) + 4 * sizeof(DWORD));

    row_size = width * (layout->bit_count / 8);
    padded_row_size = (row_size + 3) & ~3u;
    palette_size = layout->bit_count == 8 ? 256 * sizeof(RGBQUAD) : 0;
    data_offset = sizeof(file_header) + layout->header_size + palette_size;
    total_size = (((uint64_t)data_offset + (uint64_t)padded_row_size * height) + 3) & ~(uint64_t)3;
    if (total_size > UINT_MAX)
        return D3DERR_INVALIDCALL;
    file_size = total_size;

    hr = wrapper->d3dx_buffer_create(file_size, dst_buffer);
    if (FAILED(hr))
        return hr;
    buffer = dst_buffer->buffer_data;
    memset(buffer, 0, file_size);

    memset(&file_header, 0, sizeof(file_header));
    file_header.bfType = 0x4d42;
    file_header.bfSize = file_size;
    file_header.bfOffBits = data_offset;
    memcpy(buffer, &file_header, sizeof(file_header));

    memset(&info, 0, sizeof(info));
    info.biSize = layout->header_size;
    info.biWidth = width;
    info.biHeight = height;
    info.biPlanes = 1;
    info.biBitCount = layout->bit_count;
    info.biCompression = layout->compression;
    info.biXPelsPerMeter = 0xb12;
    info.biYPelsPerMeter = 0xb12;
    memcpy(buffer + sizeof(file_header), &info, sizeof(info));
    memcpy(buffer + sizeof(file_header) + sizeof(info), layout->masks, layout->header_size - sizeof(info));

    if (palette_size)
        d3dx_bmp_palette(layout, pixels->palette, (RGBQUAD *)(buffer + data_offset - palette_size));

    for (y = 0; y < height; ++y)
    {
        const uint8_t *src_row = (const uint8_t *)pixels->data + (size_t)y * pixels->row_pitch;
        uint8_t *dst_row = buffer + data_offset + (size_t)(height - 1 - y) * padded_row_size;

        if (layout->format == D3DX_PIXEL_FORMAT_P8_UINT_A8_UNORM)
        {
            for (x = 0; x < width; ++x)
                dst_row[x] = src_row[x * fmt_desc->bytes_per_pixel];
        }
        else
        {
            assert(fmt_desc->bytes_per_pixel * 8 == layout->bit_count);
            memcpy(dst_row, src_row, row_size);
        }
    }

    return D3D_OK;
}

/* An uncompressed bitmap must hold every row of its pixel data. */
static BOOL d3dx_bmp_pixel_data_truncated(const void *src_data, uint32_t src_data_size)
{
    BITMAPFILEHEADER file_header;
    BITMAPINFOHEADER info;
    uint64_t row_size, height;

    if (src_data_size < sizeof(file_header) + sizeof(info))
        return FALSE;
    memcpy(&file_header, src_data, sizeof(file_header));
    memcpy(&info, (const uint8_t *)src_data + sizeof(file_header), sizeof(info));
    if (info.biSize < sizeof(info) || (info.biCompression != BI_RGB && info.biCompression != BI_BITFIELDS)
            || info.biWidth <= 0 || !info.biBitCount)
        return FALSE;

    row_size = (((uint64_t)info.biWidth * info.biBitCount + 31) / 32) * 4;
    height = info.biHeight < 0 ? -(int64_t)info.biHeight : info.biHeight;
    return (uint64_t)src_data_size < file_header.bfOffBits + row_size * height;
}

static HRESULT d3dx_initialize_image_from_bmp_bitfields(const void *src_data, uint32_t src_data_size,
        struct d3dx_image *image, uint32_t flags)
{
    const struct d3dx_bmp_layout *layout = NULL;
    uint32_t masks[4] = { 0 }, height, row_size, padded_row_size, y;
    BITMAPFILEHEADER file_header;
    BITMAPINFOHEADER info;
    const uint8_t *src_pixels;
    unsigned int i;
    uint8_t *buffer;

    if (src_data_size < sizeof(file_header) + sizeof(info) + 3 * sizeof(DWORD))
        return S_FALSE;
    memcpy(&file_header, src_data, sizeof(file_header));
    memcpy(&info, (const uint8_t *)src_data + sizeof(file_header), sizeof(info));
    if (file_header.bfType != 0x4d42 || info.biCompression != BI_BITFIELDS || info.biPlanes != 1
            || (info.biBitCount != 16 && info.biBitCount != 32) || info.biWidth <= 0 || !info.biHeight
            || info.biHeight == INT_MIN)
        return S_FALSE;
    if (info.biSize != 52 && info.biSize != 56 && info.biSize != sizeof(BITMAPV4HEADER)
            && info.biSize != sizeof(BITMAPV5HEADER))
        return S_FALSE;
    if (src_data_size < sizeof(file_header) + info.biSize)
        return S_FALSE;
    memcpy(masks, (const uint8_t *)src_data + sizeof(file_header) + sizeof(info),
            (info.biSize >= 56 ? 4 : 3) * sizeof(DWORD));

    for (i = 0; i < ARRAY_SIZE(d3dx_bmp_layouts); ++i)
    {
        const struct d3dx_bmp_layout *cur = &d3dx_bmp_layouts[i];

        if (cur->compression == BI_BITFIELDS && cur->bit_count == info.biBitCount
                && !memcmp(cur->masks, masks, sizeof(masks)))
        {
            layout = cur;
            break;
        }
    }
    if (!layout)
        return S_FALSE;

    height = info.biHeight < 0 ? -info.biHeight : info.biHeight;
    if ((uint64_t)info.biWidth * (info.biBitCount / 8) > UINT_MAX - 3)
        return D3DXERR_INVALIDDATA;
    row_size = info.biWidth * (info.biBitCount / 8);
    padded_row_size = (row_size + 3) & ~3u;
    if (file_header.bfOffBits > src_data_size
            || (uint64_t)padded_row_size * (height - 1) + row_size > src_data_size - file_header.bfOffBits)
        return D3DXERR_INVALIDDATA;

    image->format = layout->format;
    image->size.width = info.biWidth;
    image->size.height = height;
    image->size.depth = 1;
    image->mip_levels = 1;
    image->layer_count = 1;
    image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;
    image->image_file_format = D3DX_IMAGE_FILE_FORMAT_BMP;
    if (flags & D3DX_IMAGE_INFO_ONLY)
        return S_OK;

    if ((uint64_t)row_size * height > UINT_MAX || !(buffer = malloc((size_t)row_size * height)))
        return E_OUTOFMEMORY;
    src_pixels = (const uint8_t *)src_data + file_header.bfOffBits;
    for (y = 0; y < height; ++y)
    {
        const uint32_t src_y = info.biHeight > 0 ? height - 1 - y : y;

        memcpy(buffer + (size_t)y * row_size, src_pixels + (size_t)src_y * padded_row_size, row_size);
    }
    image->image_buf = image->pixels = buffer;
    return S_OK;
}

static const enum d3dx_pixel_format_id ppm_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_B8G8R8_UNORM,
};

static const enum d3dx_pixel_format_id float_rgb_save_pixel_formats[] =
{
    D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT,
};

static HRESULT d3dx_save_ppm(const struct d3dx_pixels *pixels, const struct d3dx_buffer_wrapper *wrapper,
        struct d3dx_buffer *dst_buffer)
{
    const uint32_t width = pixels->size.width, height = pixels->size.height;
    const uint8_t *src;
    char header[64];
    uint64_t size;
    uint32_t x, y;
    uint8_t *dst;
    HRESULT hr;
    int len;

    len = sprintf(header, "P6\n%u %u\n255\n", width, height);
    size = (uint64_t)width * height * 3 + len;
    if (size > UINT_MAX)
        return D3DERR_INVALIDCALL;
    if (FAILED(hr = wrapper->d3dx_buffer_create(size, dst_buffer)))
        return hr;

    dst = dst_buffer->buffer_data;
    memcpy(dst, header, len);
    dst += len;
    for (y = 0; y < height; ++y)
    {
        src = (const uint8_t *)pixels->data + y * pixels->row_pitch;
        for (x = 0; x < width; ++x, src += 3)
        {
            *dst++ = src[2];
            *dst++ = src[1];
            *dst++ = src[0];
        }
    }
    return D3D_OK;
}

static HRESULT d3dx_save_pfm(const struct d3dx_pixels *pixels, const struct d3dx_buffer_wrapper *wrapper,
        struct d3dx_buffer *dst_buffer)
{
    const uint32_t width = pixels->size.width, height = pixels->size.height;
    const float *src;
    uint32_t x, y, c, bits;
    char header[64];
    uint64_t size;
    uint8_t *dst;
    HRESULT hr;
    int len;

    len = sprintf(header, "PF\n%u %u\n-1.000000\n", width, height);
    size = (uint64_t)width * height * 3 * sizeof(float) + len;
    if (size > UINT_MAX)
        return D3DERR_INVALIDCALL;
    if (FAILED(hr = wrapper->d3dx_buffer_create(size, dst_buffer)))
        return hr;

    dst = dst_buffer->buffer_data;
    memcpy(dst, header, len);
    dst += len;
    for (y = 0; y < height; ++y)
    {
        src = (const float *)((const uint8_t *)pixels->data + (height - y - 1) * pixels->row_pitch);
        for (x = 0; x < width; ++x, src += 4)
        {
            for (c = 0; c < 3; ++c)
            {
                memcpy(&bits, &src[c], sizeof(bits));
                *dst++ = bits;
                *dst++ = bits >> 8;
                *dst++ = bits >> 16;
                *dst++ = bits >> 24;
            }
        }
    }
    return D3D_OK;
}

static void rgbe_from_float_rgb(const float *rgb, uint8_t *rgbe)
{
    float v, channel[3];
    unsigned int c;
    int e;

    for (c = 0; c < 3; ++c)
        channel[c] = rgb[c] > 0.0f ? min(rgb[c], FLT_MAX) : 0.0f;
    v = max(max(channel[0], channel[1]), channel[2]);
    if (v < 1e-32f)
    {
        memset(rgbe, 0, 4);
        return;
    }

    v = frexpf(v, &e) * 256.0f / v;
    if (e > 127)
    {
        memset(rgbe, 0xff, 4);
        return;
    }
    for (c = 0; c < 3; ++c)
        rgbe[c] = min(channel[c] * v, 255.0f);
    rgbe[3] = e + 128;
}

static HRESULT d3dx_save_hdr(const struct d3dx_pixels *pixels, const struct d3dx_buffer_wrapper *wrapper,
        struct d3dx_buffer *dst_buffer)
{
    const uint32_t width = pixels->size.width, height = pixels->size.height;
    const BOOL rle = width >= 8 && width <= 0x7fff;
    uint32_t x, y, c, i, count, row_size;
    uint8_t *dst, *rgbe;
    const float *src;
    char header[96];
    uint64_t size;
    HRESULT hr;
    int len;

    len = sprintf(header, "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %u +X %u\n", height, width);
    row_size = rle ? 4 + 4 * (width + (width + 127) / 128) : width * 4;
    size = (uint64_t)row_size * height + len;
    if (size > UINT_MAX)
        return D3DERR_INVALIDCALL;
    if (!(rgbe = malloc(width * 4)))
        return E_OUTOFMEMORY;
    if (FAILED(hr = wrapper->d3dx_buffer_create(size, dst_buffer)))
    {
        free(rgbe);
        return hr;
    }

    dst = dst_buffer->buffer_data;
    memcpy(dst, header, len);
    dst += len;
    for (y = 0; y < height; ++y)
    {
        src = (const float *)((const uint8_t *)pixels->data + y * pixels->row_pitch);
        for (x = 0; x < width; ++x)
            rgbe_from_float_rgb(&src[x * 4], &rgbe[x * 4]);

        if (!rle)
        {
            memcpy(dst, rgbe, width * 4);
            dst += width * 4;
            continue;
        }

        *dst++ = 2;
        *dst++ = 2;
        *dst++ = width >> 8;
        *dst++ = width & 0xff;
        for (c = 0; c < 4; ++c)
        {
            for (x = 0; x < width; x += count)
            {
                count = min(width - x, 128);
                *dst++ = count;
                for (i = 0; i < count; ++i)
                    *dst++ = rgbe[(x + i) * 4 + c];
            }
        }
    }

    free(rgbe);
    return D3D_OK;
}

HRESULT d3dx_save_pixels_to_memory(struct d3dx_pixels *src_pixels, const struct pixel_format_desc *src_fmt_desc,
        enum d3dx_image_file_format file_format, const struct d3dx_buffer_wrapper *wrapper,
        struct d3dx_buffer *dst_buffer)
{
#define D3DX_WHITE4 { 0xff, 0xff, 0xff, 0xff }, { 0xff, 0xff, 0xff, 0xff }, { 0xff, 0xff, 0xff, 0xff }, \
        { 0xff, 0xff, 0xff, 0xff }
#define D3DX_WHITE16 D3DX_WHITE4, D3DX_WHITE4, D3DX_WHITE4, D3DX_WHITE4
#define D3DX_WHITE64 D3DX_WHITE16, D3DX_WHITE16, D3DX_WHITE16, D3DX_WHITE16
    static const PALETTEENTRY default_palette[256] = { D3DX_WHITE64, D3DX_WHITE64, D3DX_WHITE64, D3DX_WHITE64 };
#undef D3DX_WHITE64
#undef D3DX_WHITE16
#undef D3DX_WHITE4
    enum d3dx_pixel_format_id dst_format = src_fmt_desc->format;
    const struct pixel_format_desc *dst_fmt_desc;
    uint32_t dst_row_pitch, dst_slice_pitch;
    struct d3dx_pixels dst_pixels, unpacked_pixels;
    uint8_t *pixels, *tmp_buf;
    void *unpacked_mem = NULL;
    HRESULT hr;

    memset(dst_buffer, 0, sizeof(*dst_buffer));
    pixels = tmp_buf = NULL;
    if (is_index_format(src_fmt_desc) && !src_pixels->palette)
    {
        src_pixels->palette = default_palette;
        if (file_format == D3DX_IMAGE_FILE_FORMAT_DDS || file_format == D3DX_IMAGE_FILE_FORMAT_BMP
                || file_format == D3DX_IMAGE_FILE_FORMAT_DIB)
            dst_format = D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM;
    }

    switch (file_format)
    {
        case D3DX_IMAGE_FILE_FORMAT_DDS:
            hr = dds_pixel_format_from_d3dx_pixel_format_id(NULL, dst_format);
            if (FAILED(hr))
                return hr;
            break;

        case D3DX_IMAGE_FILE_FORMAT_TGA:
            dst_format = d3dx_get_closest_d3dx_pixel_format_id(tga_save_pixel_formats, ARRAY_SIZE(tga_save_pixel_formats),
                    dst_format);
            break;

        case D3DX_IMAGE_FILE_FORMAT_PNG:
            dst_format = d3dx_get_closest_d3dx_pixel_format_id(png_save_pixel_formats, ARRAY_SIZE(png_save_pixel_formats),
                    dst_format);
            break;

        case D3DX_IMAGE_FILE_FORMAT_JPG:
            dst_format = d3dx_get_closest_d3dx_pixel_format_id(jpg_save_pixel_formats, ARRAY_SIZE(jpg_save_pixel_formats),
                    dst_format);
            break;

        case D3DX_IMAGE_FILE_FORMAT_PPM:
            dst_format = d3dx_get_closest_d3dx_pixel_format_id(ppm_save_pixel_formats, ARRAY_SIZE(ppm_save_pixel_formats),
                    dst_format);
            break;

        case D3DX_IMAGE_FILE_FORMAT_HDR:
        case D3DX_IMAGE_FILE_FORMAT_PFM:
            dst_format = d3dx_get_closest_d3dx_pixel_format_id(float_rgb_save_pixel_formats,
                    ARRAY_SIZE(float_rgb_save_pixel_formats), dst_format);
            break;

        case D3DX_IMAGE_FILE_FORMAT_BMP:
        case D3DX_IMAGE_FILE_FORMAT_DIB:
            dst_format = d3dx_get_bmp_save_format(dst_format);
            break;

        default:
            assert(0 && "Unexpected file format.");
            return E_FAIL;
    }

    if (dst_format == D3DX_PIXEL_FORMAT_COUNT)
    {
        WARN("Failed to find adequate replacement format for saving.\n");
        return D3DERR_INVALIDCALL;
    }

    if (dst_format != src_fmt_desc->format && is_packed_format(src_fmt_desc))
    {
        uint32_t unpacked_row_pitch, unpacked_slice_pitch;
        const struct pixel_format_desc *unpacked_desc;
        const RECT unpacked_rect = { 0, 0, src_pixels->size.width, src_pixels->size.height };

        hr = d3dx_pixels_unpack_packed(src_pixels, src_fmt_desc, &unpacked_mem, &unpacked_row_pitch,
                &unpacked_slice_pitch, &unpacked_desc);
        if (FAILED(hr))
            return hr;
        set_d3dx_pixels(&unpacked_pixels, unpacked_mem, unpacked_row_pitch, unpacked_slice_pitch, NULL,
                src_pixels->size.width, src_pixels->size.height, src_pixels->size.depth, &unpacked_rect);
        src_pixels = &unpacked_pixels;
        src_fmt_desc = unpacked_desc;
    }

    if (dst_format != src_fmt_desc->format && !is_conversion_from_supported(src_fmt_desc))
    {
        FIXME("Cannot convert d3dx pixel format %d, can't save.\n", src_fmt_desc->format);
        hr = E_NOTIMPL;
        goto exit;
    }

    dst_fmt_desc = get_d3dx_pixel_format_info(dst_format);
    src_pixels->size.depth = (file_format == D3DX_IMAGE_FILE_FORMAT_DDS) ? src_pixels->size.depth : 1;
    hr = d3dx_calculate_pixels_size(dst_format, src_pixels->size.width, src_pixels->size.height, &dst_row_pitch,
            &dst_slice_pitch);
    if (FAILED(hr))
        goto exit;

    switch (file_format)
    {
        case D3DX_IMAGE_FILE_FORMAT_DDS:
        {
            struct dds_header *header;
            uint32_t header_size;

            header_size = is_index_format(dst_fmt_desc) ? sizeof(*header) + DDS_PALETTE_SIZE : sizeof(*header);
            hr = wrapper->d3dx_buffer_create((dst_slice_pitch * src_pixels->size.depth) + header_size, dst_buffer);
            if (FAILED(hr))
                goto exit;

            header = dst_buffer->buffer_data;
            pixels = (uint8_t *)dst_buffer->buffer_data + header_size;
            hr = d3dx_init_dds_header(header, D3DX_RESOURCE_TYPE_TEXTURE_2D, dst_format, &src_pixels->size, 1);
            if (FAILED(hr))
                goto exit;
            if (is_index_format(dst_fmt_desc))
                memcpy((uint8_t *)dst_buffer->buffer_data + sizeof(*header), src_pixels->palette, DDS_PALETTE_SIZE);
            break;
        }

        case D3DX_IMAGE_FILE_FORMAT_TGA:
        {
            struct tga_header *header;

            hr = wrapper->d3dx_buffer_create(dst_slice_pitch + sizeof(*header), dst_buffer);
            if (FAILED(hr))
                goto exit;

            header = dst_buffer->buffer_data;
            pixels = (uint8_t *)dst_buffer->buffer_data + sizeof(*header);

            memset(header, 0, sizeof(*header));
            header->image_type = TGA_IMAGETYPE_TRUECOLOR;
            header->width = src_pixels->size.width;
            header->height = src_pixels->size.height;
            header->image_descriptor = TGA_IMAGE_TOPTOBOTTOM;
            header->depth = dst_fmt_desc->bytes_per_pixel * 8;
            if (dst_fmt_desc->format == D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM)
                header->image_descriptor |= 0x08;
             break;
        }

        case D3DX_IMAGE_FILE_FORMAT_PNG:
        case D3DX_IMAGE_FILE_FORMAT_JPG:
        case D3DX_IMAGE_FILE_FORMAT_BMP:
        case D3DX_IMAGE_FILE_FORMAT_DIB:
        case D3DX_IMAGE_FILE_FORMAT_PPM:
        case D3DX_IMAGE_FILE_FORMAT_HDR:
        case D3DX_IMAGE_FILE_FORMAT_PFM:
            if (src_fmt_desc == dst_fmt_desc)
            {
                dst_pixels = *src_pixels;
            }
            else if (!(pixels = tmp_buf = malloc(dst_slice_pitch)))
            {
                hr = E_OUTOFMEMORY;
                goto exit;
            }
            break;

        default:
            break;
    }

    if (src_pixels->size.width != 0 && src_pixels->size.height != 0)
    {
        if (pixels)
        {
            const PALETTEENTRY *dst_palette = is_index_format(dst_fmt_desc) ? src_pixels->palette : NULL;
            const RECT dst_rect = { 0, 0, src_pixels->size.width, src_pixels->size.height };

            set_d3dx_pixels(&dst_pixels, pixels, dst_row_pitch, dst_slice_pitch, dst_palette,
                    src_pixels->size.width, src_pixels->size.height, src_pixels->size.depth, &dst_rect);

            hr = d3dx_load_pixels_from_pixels(&dst_pixels, dst_fmt_desc, src_pixels, src_fmt_desc, D3DX_FILTER_NONE, 0);
            if (FAILED(hr))
                goto exit;
        }

        if (!dst_buffer->buffer_data && file_format == D3DX_IMAGE_FILE_FORMAT_PPM)
        {
            hr = d3dx_save_ppm(&dst_pixels, wrapper, dst_buffer);
        }
        else if (!dst_buffer->buffer_data && file_format == D3DX_IMAGE_FILE_FORMAT_HDR)
        {
            hr = d3dx_save_hdr(&dst_pixels, wrapper, dst_buffer);
        }
        else if (!dst_buffer->buffer_data && file_format == D3DX_IMAGE_FILE_FORMAT_PFM)
        {
            hr = d3dx_save_pfm(&dst_pixels, wrapper, dst_buffer);
        }
        else if (!dst_buffer->buffer_data && (file_format == D3DX_IMAGE_FILE_FORMAT_BMP
                || file_format == D3DX_IMAGE_FILE_FORMAT_DIB))
        {
            hr = d3dx_save_bmp(&dst_pixels, dst_fmt_desc, wrapper, dst_buffer);
        }
        /* WIC path, encode the image. */
        else if (!dst_buffer->buffer_data)
        {
            IStream *wic_file = NULL;
            uint32_t buf_size = 0;

            hr = d3dx_pixels_save_wic(&dst_pixels, dst_fmt_desc, file_format, &wic_file, &buf_size);
            if (FAILED(hr))
                goto exit;
            hr = wrapper->d3dx_buffer_create(buf_size, dst_buffer);
            if (FAILED(hr))
            {
                IStream_Release(wic_file);
                goto exit;
            }

            hr = IStream_Read(wic_file, dst_buffer->buffer_data, buf_size, NULL);
            IStream_Release(wic_file);
            if (FAILED(hr))
                goto exit;
        }
    }
    /* Return an empty buffer for size 0 images via WIC. */
    else if (!dst_buffer->buffer_data)
    {
        FIXME("Returning empty buffer for size 0 image.\n");
        hr = wrapper->d3dx_buffer_create(64, dst_buffer);
        if (FAILED(hr))
            goto exit;
    }

exit:
    free(tmp_buf);
    free(unpacked_mem);
    if (FAILED(hr))
        wrapper->d3dx_buffer_destroy(dst_buffer);
    return hr;
}

static const uint8_t bmp_file_signature[] =       { 'B', 'M' };
static const uint8_t jpg_file_signature[] =       { 0xff, 0xd8 };
static const uint8_t png_file_signature[] =       { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
static const uint8_t dds_file_signature[] =       { 'D', 'D', 'S', ' ' };
static const uint8_t ppm_plain_file_signature[] = { 'P', '3' };
static const uint8_t ppm_raw_file_signature[] =   { 'P', '6' };
static const uint8_t hdr_file_signature[] =       { '#', '?', 'R', 'A', 'D', 'I', 'A', 'N', 'C', 'E', '\n' };
static const uint8_t pfm_color_file_signature[] = { 'P', 'F' };
static const uint8_t pfm_gray_file_signature[] =  { 'P', 'f' };
static const uint8_t tiff_le_file_signature[] =  { 'I', 'I', 0x2a, 0x00 };
static const uint8_t tiff_be_file_signature[] =  { 'M', 'M', 0x00, 0x2a };
static const uint8_t gif_87a_file_signature[] =  { 'G', 'I', 'F', '8', '7', 'a' };
static const uint8_t gif_89a_file_signature[] =  { 'G', 'I', 'F', '8', '9', 'a' };
static const uint8_t wmp_v0_file_signature[] =   { 'I', 'I', 0xbc, 0x00 };
static const uint8_t wmp_v1_file_signature[] =   { 'I', 'I', 0xbc, 0x01 };

/*
 * If none of these match, the file is either DIB, TGA, or something we don't
 * support.
 */
struct d3dx_file_format_signature
{
    const uint8_t *file_signature;
    uint32_t file_signature_len;
    enum d3dx_image_file_format image_file_format;
};

static const struct d3dx_file_format_signature file_format_signatures[] =
{
    { bmp_file_signature,       sizeof(bmp_file_signature),       D3DX_IMAGE_FILE_FORMAT_BMP },
    { jpg_file_signature,       sizeof(jpg_file_signature),       D3DX_IMAGE_FILE_FORMAT_JPG },
    { png_file_signature,       sizeof(png_file_signature),       D3DX_IMAGE_FILE_FORMAT_PNG },
    { dds_file_signature,       sizeof(dds_file_signature),       D3DX_IMAGE_FILE_FORMAT_DDS },
    { ppm_plain_file_signature, sizeof(ppm_plain_file_signature), D3DX_IMAGE_FILE_FORMAT_PPM },
    { ppm_raw_file_signature,   sizeof(ppm_raw_file_signature),   D3DX_IMAGE_FILE_FORMAT_PPM },
    { hdr_file_signature,       sizeof(hdr_file_signature),       D3DX_IMAGE_FILE_FORMAT_HDR },
    { pfm_color_file_signature, sizeof(pfm_color_file_signature), D3DX_IMAGE_FILE_FORMAT_PFM },
    { pfm_gray_file_signature,  sizeof(pfm_gray_file_signature),  D3DX_IMAGE_FILE_FORMAT_PFM },
    { tiff_le_file_signature,   sizeof(tiff_le_file_signature),   D3DX_IMAGE_FILE_FORMAT_TIFF },
    { tiff_be_file_signature,   sizeof(tiff_be_file_signature),   D3DX_IMAGE_FILE_FORMAT_TIFF },
    { gif_87a_file_signature,   sizeof(gif_87a_file_signature),   D3DX_IMAGE_FILE_FORMAT_GIF },
    { gif_89a_file_signature,   sizeof(gif_89a_file_signature),   D3DX_IMAGE_FILE_FORMAT_GIF },
    { wmp_v0_file_signature,    sizeof(wmp_v0_file_signature),    D3DX_IMAGE_FILE_FORMAT_WMP },
    { wmp_v1_file_signature,    sizeof(wmp_v1_file_signature),    D3DX_IMAGE_FILE_FORMAT_WMP },
};

static BOOL d3dx_get_image_file_format_from_file_signature(const void *src_data, uint32_t src_data_size,
        enum d3dx_image_file_format *out_iff)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(file_format_signatures); ++i)
    {
        const struct d3dx_file_format_signature *signature = &file_format_signatures[i];

        if ((src_data_size >= signature->file_signature_len)
                && !memcmp(src_data, signature->file_signature, signature->file_signature_len))
        {
            *out_iff = signature->image_file_format;
            return TRUE;
        }
    }

    return FALSE;
}

/* These defines match D3D10/D3D11 values. */
#define DDS_RESOURCE_MISC_TEXTURECUBE 0x04
#define DDS_RESOURCE_DIMENSION_TEXTURE1D 2
#define DDS_RESOURCE_DIMENSION_TEXTURE2D 3
#define DDS_RESOURCE_DIMENSION_TEXTURE3D 4
struct dds_header_dxt10
{
    uint32_t dxgi_format;
    uint32_t resource_dimension;
    uint32_t misc_flags;
    uint32_t array_size;
    uint32_t misc_flags2;
};

static enum d3dx_resource_type dxt10_resource_dimension_to_d3dx_resource_type(uint32_t resource_dimension)
{
    switch (resource_dimension)
    {
        case DDS_RESOURCE_DIMENSION_TEXTURE1D: return D3DX_RESOURCE_TYPE_TEXTURE_1D;
        case DDS_RESOURCE_DIMENSION_TEXTURE2D: return D3DX_RESOURCE_TYPE_TEXTURE_2D;
        case DDS_RESOURCE_DIMENSION_TEXTURE3D: return D3DX_RESOURCE_TYPE_TEXTURE_3D;

        default:
            break;
    }

    FIXME("Unhandled DXT10 resource dimension value %u.\n", resource_dimension);
    return D3DX_RESOURCE_TYPE_UNKNOWN;
}

static BOOL has_extended_header(const struct dds_header *header)
{
    return (header->pixel_format.flags & DDS_PF_FOURCC) &&
           (header->pixel_format.fourcc == MAKEFOURCC('D', 'X', '1', '0'));
}

static HRESULT d3dx_initialize_image_from_dds(const void *src_data, uint32_t src_data_size,
        struct d3dx_image *image, uint32_t starting_mip_level, uint32_t flags)
{
    uint32_t expected_src_data_size, header_size;
    const struct dds_header *header = src_data;
    BOOL is_indexed_fmt;
    HRESULT hr;

    if (src_data_size < sizeof(*header) || header->pixel_format.size != sizeof(header->pixel_format))
        return D3DXERR_INVALIDDATA;

    is_indexed_fmt = !!(header->pixel_format.flags & DDS_PF_INDEXED);
    header_size = is_indexed_fmt ? sizeof(*header) + DDS_PALETTE_SIZE : sizeof(*header);

    set_volume_struct(&image->size, header->width, header->height, 1);
    image->mip_levels = header->miplevels ? header->miplevels : 1;
    if (has_extended_header(header) && (flags & D3DX_IMAGE_SUPPORT_DXT10))
    {
        const struct dds_header_dxt10 *dxt10 = (const struct dds_header_dxt10 *)((uint8_t *)src_data + header_size);

        header_size += sizeof(*dxt10);
        if (src_data_size < header_size)
            return D3DXERR_INVALIDDATA;

        TRACE("File type is DXT10 DDS.\n");
        if ((image->format = d3dx_pixel_format_id_from_dxgi_format(dxt10->dxgi_format)) == D3DX_PIXEL_FORMAT_COUNT)
            return D3DXERR_INVALIDDATA;

        if (dxt10->misc_flags2)
        {
            ERR("Invalid misc_flags2 field %#x.\n", dxt10->misc_flags2);
            return D3DXERR_INVALIDDATA;
        }

        image->image_file_format = D3DX_IMAGE_FILE_FORMAT_DDS_DXT10;
        image->dxt10_resource_dimension = dxt10->resource_dimension;
        image->size.depth = (header->flags & DDS_DEPTH) ? max(header->depth, 1) : 1;
        image->layer_count = max(1, dxt10->array_size);
        image->resource_type = dxt10_resource_dimension_to_d3dx_resource_type(dxt10->resource_dimension);
        if (dxt10->misc_flags & DDS_RESOURCE_MISC_TEXTURECUBE)
        {
            if (image->resource_type != D3DX_RESOURCE_TYPE_TEXTURE_2D)
                return D3DXERR_INVALIDDATA;
            image->resource_type = D3DX_RESOURCE_TYPE_CUBE_TEXTURE;
            image->layer_count *= 6;
        }
    }
    else
    {
        TRACE("File type is DDS.\n");

        if ((image->format = d3dx_pixel_format_id_from_dds_pixel_format(&header->pixel_format)) == D3DX_PIXEL_FORMAT_COUNT)
            return D3DXERR_INVALIDDATA;
        if (flags & D3DX_IMAGE_SUPPORT_DXT10 && (image->format == D3DX_PIXEL_FORMAT_DXT2_UNORM
                    || image->format == D3DX_PIXEL_FORMAT_DXT4_UNORM))
        {
            TRACE("Loading a DXT%d texture on d3dx10+, ignoring premultiplied alpha.\n",
                    image->format == D3DX_PIXEL_FORMAT_DXT2_UNORM ? 2 : 4);
            if (image->format == D3DX_PIXEL_FORMAT_DXT2_UNORM)
                image->format = D3DX_PIXEL_FORMAT_DXT3_UNORM;
            else
                image->format = D3DX_PIXEL_FORMAT_DXT5_UNORM;
        }

        image->image_file_format = D3DX_IMAGE_FILE_FORMAT_DDS;
        image->layer_count = 1;
        if (header->flags & DDS_DEPTH)
        {
            image->size.depth = max(header->depth, 1);
            image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_3D;
        }
        else if (header->caps2 & DDS_CAPS2_CUBEMAP)
        {
            if ((header->caps2 & DDS_CAPS2_CUBEMAP_ALL_FACES) != DDS_CAPS2_CUBEMAP_ALL_FACES)
            {
                WARN("Tried to load a partial cubemap DDS file.\n");
                return D3DXERR_INVALIDDATA;
            }

            image->layer_count = 6;
            image->resource_type = D3DX_RESOURCE_TYPE_CUBE_TEXTURE;
        }
        else
            image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;
    }

    TRACE("Pixel format is %#x.\n", image->format);
    if (is_unknown_format(get_d3dx_pixel_format_info(image->format)))
        return D3DXERR_INVALIDDATA;
    /* The size wraps in 32 bits, and a wrapped size is accepted. */
    image->layer_pitch = d3dx_calculate_layer_pixels_size(image->format, image->size.width, image->size.height,
            image->size.depth, image->mip_levels);
    expected_src_data_size = (image->layer_pitch * image->layer_count) + header_size;
    if (src_data_size < expected_src_data_size)
    {
        const uint32_t dxt10_info_only_flags = D3DX_IMAGE_INFO_ONLY | D3DX_IMAGE_SUPPORT_DXT10;

        WARN("File is too short %u, expected at least %u bytes.\n", src_data_size, expected_src_data_size);
        /*
         * D3DX10/D3DX11 do not validate the size of the pixels, only the header.
         * This is safe if we're only getting image info, but we should avoid
         * matching native behavior here when loading image data until we have
         * a reason to do otherwise.
         */
        if ((flags & dxt10_info_only_flags) != dxt10_info_only_flags)
            return D3DXERR_INVALIDDATA;
    }

    image->palette = (is_indexed_fmt) ? (PALETTEENTRY *)(((uint8_t *)src_data) + sizeof(*header)) : NULL;
    image->pixels = ((BYTE *)src_data) + header_size;
    if (starting_mip_level && (image->mip_levels > 1))
    {
        uint32_t i, row_pitch, slice_pitch, initial_mip_levels;
        const struct volume initial_size = image->size;

        initial_mip_levels = image->mip_levels;
        for (i = 0; i < starting_mip_level; i++)
        {
            hr = d3dx_calculate_pixels_size(image->format, image->size.width, image->size.height, &row_pitch, &slice_pitch);
            if (FAILED(hr))
                return hr;

            image->pixels += slice_pitch * image->size.depth;
            d3dx_get_next_mip_level_size(&image->size);
            if (--image->mip_levels == 1)
                break;
        }

        TRACE("Requested starting mip level %u, actual starting mip level is %u (of %u total in image).\n",
                starting_mip_level, (initial_mip_levels - image->mip_levels), initial_mip_levels);
        TRACE("Original dimensions %s, new dimensions %s.\n", debug_volume(&initial_size), debug_volume(&image->size));
    }

    return D3D_OK;
}

static BOOL convert_dib_to_bmp(const void **data, unsigned int *size)
{
    ULONG header_size;
    ULONG count = 0;
    ULONG offset;
    BITMAPFILEHEADER *header;
    BYTE *new_data;
    UINT new_size;

    if ((*size < 4) || (*size < (header_size = *(ULONG*)*data)))
        return FALSE;

    if ((header_size == sizeof(BITMAPINFOHEADER)) ||
        (header_size == sizeof(BITMAPV4HEADER)) ||
        (header_size == sizeof(BITMAPV5HEADER)) ||
        (header_size == 64 /* sizeof(BITMAPCOREHEADER2) */))
    {
        /* All structures begin with the same memory layout as BITMAPINFOHEADER */
        BITMAPINFOHEADER *info_header = (BITMAPINFOHEADER*)*data;
        count = info_header->biClrUsed;

        if (!count && info_header->biBitCount <= 8)
            count = 1 << info_header->biBitCount;

        offset = sizeof(BITMAPFILEHEADER) + header_size + sizeof(RGBQUAD) * count;

        /* For BITMAPINFOHEADER with BI_BITFIELDS compression, there are 3 additional color masks after header */
        if ((info_header->biSize == sizeof(BITMAPINFOHEADER)) && (info_header->biCompression == BI_BITFIELDS))
            offset += 3 * sizeof(DWORD);
    }
    else if (header_size == sizeof(BITMAPCOREHEADER))
    {
        BITMAPCOREHEADER *core_header = (BITMAPCOREHEADER*)*data;

        if (core_header->bcBitCount <= 8)
            count = 1 << core_header->bcBitCount;

        offset = sizeof(BITMAPFILEHEADER) + header_size + sizeof(RGBTRIPLE) * count;
    }
    else
    {
        return FALSE;
    }

    TRACE("Converting DIB file to BMP\n");

#ifdef __REACTOS__
    if (*size > UINT_MAX - sizeof(BITMAPFILEHEADER))
        return FALSE;
#endif
    new_size = *size + sizeof(BITMAPFILEHEADER);
    new_data = malloc(new_size);
    if (!new_data)
        return FALSE;
    CopyMemory(new_data + sizeof(BITMAPFILEHEADER), *data, *size);

    /* Add BMP header */
    header = (BITMAPFILEHEADER*)new_data;
    header->bfType = 0x4d42; /* BM */
    header->bfSize = new_size;
    header->bfReserved1 = 0;
    header->bfReserved2 = 0;
    header->bfOffBits = offset;

    /* Update input data */
    *data = new_data;
    *size = new_size;

    return TRUE;
}

/* windowscodecs always returns xRGB, but we should return ARGB if and only if
 * at least one pixel has a non-zero alpha component. */
static BOOL image_is_argb(IWICBitmapFrameDecode *frame, struct d3dx_image *image)
{
    unsigned int size, i;
    BYTE *buffer;
    HRESULT hr;

    if (image->format != D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM || image->image_file_format != D3DX_IMAGE_FILE_FORMAT_BMP)
        return FALSE;

    size = image->size.width * image->size.height * 4;
    if (!(buffer = malloc(size)))
        return FALSE;

    if (FAILED(hr = IWICBitmapFrameDecode_CopyPixels(frame, NULL, image->size.width * 4, size, buffer)))
    {
        ERR("Failed to copy pixels, hr %#lx.\n", hr);
        free(buffer);
        return FALSE;
    }

    for (i = 0; i < image->size.width * image->size.height; ++i)
    {
        if (buffer[i * 4 + 3])
        {
            free(buffer);
            return TRUE;
        }
    }

    free(buffer);
    return FALSE;
}

const char *debug_d3dx_image_file_format(enum d3dx_image_file_format format)
{
    switch (format)
    {
#define FMT_TO_STR(format) case format: return #format
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_BMP);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_JPG);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_TGA);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_PNG);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_DDS);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_PPM);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_DIB);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_HDR);
        FMT_TO_STR(D3DX_IMAGE_FILE_FORMAT_PFM);
#undef FMT_TO_STR
        default:
            return "unrecognized";
    }
}

static HRESULT d3dx_image_wic_frame_decode(struct d3dx_image *image,
        IWICImagingFactory *wic_factory, IWICBitmapFrameDecode *bitmap_frame)
{
    const struct pixel_format_desc *fmt_desc;
    uint32_t row_pitch, slice_pitch;
    IWICPalette *wic_palette = NULL;
    PALETTEENTRY *palette = NULL;
    WICColor *colors = NULL;
    BYTE *buffer = NULL;
    HRESULT hr;

    fmt_desc = get_d3dx_pixel_format_info(image->format);
    hr = d3dx_calculate_pixels_size(image->format, image->size.width, image->size.height, &row_pitch, &slice_pitch);
    if (FAILED(hr))
        return hr;

    /* Allocate a buffer for our image. */
    if (!(buffer = malloc(slice_pitch)))
        return E_OUTOFMEMORY;

    hr = IWICBitmapFrameDecode_CopyPixels(bitmap_frame, NULL, row_pitch, slice_pitch, buffer);
    if (FAILED(hr))
    {
        free(buffer);
        return hr;
    }

    if (is_index_format(fmt_desc))
    {
        uint32_t nb_colors, i;

        hr = IWICImagingFactory_CreatePalette(wic_factory, &wic_palette);
        if (FAILED(hr))
            goto exit;

        hr = IWICBitmapFrameDecode_CopyPalette(bitmap_frame, wic_palette);
        if (FAILED(hr))
            goto exit;

        hr = IWICPalette_GetColorCount(wic_palette, &nb_colors);
        if (FAILED(hr))
            goto exit;

        colors = malloc(nb_colors * sizeof(colors[0]));
        palette = malloc(256 * sizeof(palette[0]));
        if (!colors || !palette)
        {
            hr = E_OUTOFMEMORY;
            goto exit;
        }

        hr = IWICPalette_GetColors(wic_palette, nb_colors, colors, &nb_colors);
        if (FAILED(hr))
            goto exit;

        /* Convert colors from WICColor (ARGB) to PALETTEENTRY (ABGR) */
        for (i = 0; i < nb_colors; i++)
        {
            palette[i].peRed   = (colors[i] >> 16) & 0xff;
            palette[i].peGreen = (colors[i] >> 8) & 0xff;
            palette[i].peBlue  = colors[i] & 0xff;
            palette[i].peFlags = (colors[i] >> 24) & 0xff; /* peFlags is the alpha component in DX8 and higher */
        }
        if (nb_colors < 256)
            memset(&palette[nb_colors], 0xff, sizeof(*palette) * (256 - nb_colors));
    }

    image->image_buf = image->pixels = buffer;
    image->image_palette = image->palette = palette;

exit:
    free(colors);
    if (image->image_buf != buffer)
        free(buffer);
    if (image->image_palette != palette)
        free(palette);
    if (wic_palette)
        IWICPalette_Release(wic_palette);

    return hr;
}

static HRESULT d3dx_initialize_image_from_wic(const void *src_data, uint32_t src_data_size,
        struct d3dx_image *image, enum d3dx_image_file_format d3dx_file_format, uint32_t flags)
{
    const GUID *container_format_guid = wic_container_guid_from_d3dx_file_format(d3dx_file_format);
    IWICBitmapFrameDecode *bitmap_frame = NULL;
    IWICBitmapDecoder *bitmap_decoder = NULL;
    IWICImagingFactory *wic_factory;
    WICPixelFormatGUID pixel_format;
    IWICStream *wic_stream = NULL;
    uint32_t frame_count = 0;
    HRESULT hr;

    hr = WICCreateImagingFactory_Proxy(WINCODEC_SDK_VERSION, &wic_factory);
    if (FAILED(hr))
        return hr;

    hr = IWICImagingFactory_CreateDecoder(wic_factory, container_format_guid, NULL, &bitmap_decoder);
    if (FAILED(hr))
        goto exit;

    hr = IWICImagingFactory_CreateStream(wic_factory, &wic_stream);
    if (FAILED(hr))
        goto exit;

    hr = IWICStream_InitializeFromMemory(wic_stream, (BYTE *)src_data, src_data_size);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapDecoder_Initialize(bitmap_decoder, (IStream *)wic_stream, 0);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapDecoder_GetFrameCount(bitmap_decoder, &frame_count);
    if (FAILED(hr) || (SUCCEEDED(hr) && !frame_count))
    {
        hr = D3DXERR_INVALIDDATA;
        goto exit;
    }

    image->image_file_format = d3dx_file_format;
    hr = IWICBitmapDecoder_GetFrame(bitmap_decoder, 0, &bitmap_frame);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapFrameDecode_GetSize(bitmap_frame, &image->size.width, &image->size.height);
    if (FAILED(hr))
        goto exit;

    hr = IWICBitmapFrameDecode_GetPixelFormat(bitmap_frame, &pixel_format);
    if (FAILED(hr))
        goto exit;

    image->format = d3dx_pixel_format_id_from_wic_pixel_format(&pixel_format);
    switch (image->format)
    {
        case D3DX_PIXEL_FORMAT_P2_UINT:
            if (image->image_file_format != D3DX_IMAGE_FILE_FORMAT_BMP)
                break;
            /* Fall through. */

        case D3DX_PIXEL_FORMAT_COUNT:
            WARN("Unsupported pixel format %s.\n", debugstr_guid(&pixel_format));
            hr = D3DXERR_INVALIDDATA;
            goto exit;

        default:
            break;
    }

    /* D3DX10/D3DX11 ignore alpha channels in X8 bitmaps. */
    if (!(flags & D3DX_IMAGE_SUPPORT_DXT10) && image_is_argb(bitmap_frame, image))
        image->format = D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM;

    if (!(flags & D3DX_IMAGE_INFO_ONLY))
    {
        hr = d3dx_image_wic_frame_decode(image, wic_factory, bitmap_frame);
        if (FAILED(hr))
            goto exit;
    }

    image->size.depth = 1;
    image->mip_levels = 1;
    image->layer_count = 1;
    image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;

exit:
    if (bitmap_frame)
        IWICBitmapFrameDecode_Release(bitmap_frame);
    if (bitmap_decoder)
        IWICBitmapDecoder_Release(bitmap_decoder);
    if (wic_stream)
        IWICStream_Release(wic_stream);
    IWICImagingFactory_Release(wic_factory);

    return hr;
}

static enum d3dx_pixel_format_id d3dx_get_tga_format_for_bpp(uint8_t bpp)
{
    switch (bpp)
    {
        case 15: return D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM;
        case 16: return D3DX_PIXEL_FORMAT_B5G5R5A1_UNORM;
        case 24: return D3DX_PIXEL_FORMAT_B8G8R8_UNORM;
        case 32: return D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM;
        default:
            WARN("Unhandled bpp %u for targa.\n", bpp);
            return D3DX_PIXEL_FORMAT_COUNT;
    }
}

static HRESULT d3dx_image_tga_rle_decode_row(const uint8_t **src, uint32_t src_bytes_left, uint32_t row_width,
        uint32_t bytes_per_pixel, uint8_t *dst_row)
{
    const uint8_t *src_ptr = *src;
    uint32_t pixel_count = 0;

    while (src_bytes_left && pixel_count != row_width)
    {
        uint32_t rle_count = (src_ptr[0] & 0x7f) + 1;
        uint32_t rle_packet_size = 1;

        rle_packet_size += (src_ptr[0] & 0x80) ? bytes_per_pixel : (bytes_per_pixel * rle_count);
        if ((rle_packet_size > src_bytes_left) || (pixel_count + rle_count) > row_width)
            return D3DXERR_INVALIDDATA;

        if (src_ptr[0] & 0x80)
        {
            uint32_t i;

            for (i = 0; i < rle_count; ++i)
                memcpy(&dst_row[(pixel_count + i) * bytes_per_pixel], src_ptr + 1, bytes_per_pixel);
        }
        else
        {
            memcpy(&dst_row[pixel_count * bytes_per_pixel], src_ptr + 1, rle_packet_size - 1);
        }

        src_ptr += rle_packet_size;
        src_bytes_left -= rle_packet_size;
        pixel_count += rle_count;
    }
    if (pixel_count != row_width)
        return D3DXERR_INVALIDDATA;

    *src = src_ptr;
    return D3D_OK;
}

struct d3dx_color_key;
static void convert_argb_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch, const struct volume *src_size,
        const struct pixel_format_desc *src_format, BYTE *dst, UINT dst_row_pitch, UINT dst_slice_pitch,
        const struct volume *dst_size, const struct pixel_format_desc *dst_format, const struct d3dx_color_key *color_key,
        const PALETTEENTRY *palette, uint32_t conv_flags);

static HRESULT d3dx_image_tga_decode(const void *src_data, uint32_t src_data_size, uint32_t src_header_size,
        struct d3dx_image *image)
{
    const struct pixel_format_desc *fmt_desc = get_d3dx_pixel_format_info(image->format);
    const struct tga_header *header = (const struct tga_header *)src_data;
    const BOOL right_to_left = !!(header->image_descriptor & TGA_IMAGE_RIGHTTOLEFT);
    const BOOL bottom_to_top = !(header->image_descriptor & TGA_IMAGE_TOPTOBOTTOM);
    const BOOL is_rle = !!(header->image_type & TGA_IMAGETYPE_RLE);
    uint8_t *img_buf = NULL, *src_row = NULL;
    uint32_t row_pitch, slice_pitch, i;
    PALETTEENTRY *palette = NULL;
    const uint8_t *src_pos;
    HRESULT hr;

    hr = d3dx_calculate_pixels_size(image->format, image->size.width, image->size.height, &row_pitch, &slice_pitch);
    if (FAILED(hr))
        return hr;

    /* File is too small. */
    if (!is_rle && (src_header_size + slice_pitch) > src_data_size)
        return D3DXERR_INVALIDDATA;

    if (image->format == D3DX_PIXEL_FORMAT_P8_UINT)
    {
        const uint8_t *src_palette = ((const uint8_t *)src_data) + sizeof(*header) + header->id_length;
        const struct volume image_map_size = { header->color_map_length, 1, 1 };
        uint32_t src_row_pitch, src_slice_pitch, dst_row_pitch, dst_slice_pitch;
        const struct pixel_format_desc *src_desc, *dst_desc;

        if (!(palette = malloc(sizeof(*palette) * 256)))
            return E_OUTOFMEMORY;

        /*
         * Convert from a TGA colormap to PALETTEENTRY. TGA is BGRA,
         * PALETTEENTRY is RGBA.
         */
        src_desc = get_d3dx_pixel_format_info(d3dx_get_tga_format_for_bpp(header->color_map_entrysize));
        hr = d3dx_calculate_pixels_size(src_desc->format, header->color_map_length, 1, &src_row_pitch, &src_slice_pitch);
        if (FAILED(hr))
            goto exit;

        dst_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM);
        d3dx_calculate_pixels_size(dst_desc->format, 256, 1, &dst_row_pitch, &dst_slice_pitch);
        convert_argb_pixels(src_palette, src_row_pitch, src_slice_pitch, &image_map_size, src_desc, (BYTE *)palette,
                dst_row_pitch, dst_slice_pitch, &image_map_size, dst_desc, NULL, NULL, 0);

        /* Initialize unused palette entries to 0xff. */
        if (header->color_map_length < 256)
            memset(&palette[header->color_map_length], 0xff, sizeof(*palette) * (256 - header->color_map_length));
    }

    if (!is_rle && !bottom_to_top && !right_to_left)
    {
        image->pixels = (uint8_t *)src_data + src_header_size;
        image->image_palette = image->palette = palette;
        return D3D_OK;
    }

    if (!(img_buf = malloc(slice_pitch)))
    {
        hr = E_OUTOFMEMORY;
        goto exit;
    }

    /* Allocate an extra row to use as a temporary buffer. */
    if (is_rle)
    {
        if (!(src_row = malloc(row_pitch)))
        {
            hr = E_OUTOFMEMORY;
            goto exit;
        }
    }

    src_pos = (const uint8_t *)src_data + src_header_size;
    for (i = 0; i < image->size.height; ++i)
    {
        const uint32_t dst_row_idx = bottom_to_top ? (image->size.height - i - 1) : i;
        uint8_t *dst_row = img_buf + (dst_row_idx * row_pitch);

        if (is_rle)
        {
            hr = d3dx_image_tga_rle_decode_row(&src_pos, src_data_size - (src_pos - (const uint8_t *)src_data),
                    image->size.width, fmt_desc->bytes_per_pixel, src_row);
            if (FAILED(hr))
                goto exit;
        }
        else
        {
            src_row = (uint8_t *)src_pos;
            src_pos += row_pitch;
        }

        if (right_to_left)
        {
            const uint8_t *src_pixel = &src_row[((image->size.width - 1)) * fmt_desc->bytes_per_pixel];
            uint8_t *dst_pixel = dst_row;
            uint32_t j;

            for (j = 0; j < image->size.width; ++j)
            {
                memcpy(dst_pixel, src_pixel, fmt_desc->bytes_per_pixel);
                src_pixel -= fmt_desc->bytes_per_pixel;
                dst_pixel += fmt_desc->bytes_per_pixel;
            }
        }
        else
        {
            memcpy(dst_row, src_row, row_pitch);
        }
    }

    image->image_buf = image->pixels = img_buf;
    image->image_palette = image->palette = palette;

exit:
    if (is_rle)
        free(src_row);
    if (img_buf && (image->image_buf != img_buf))
        free(img_buf);
    if (palette && (image->image_palette != palette))
        free(palette);

    return hr;
}

static HRESULT d3dx_initialize_image_from_tga(const void *src_data, uint32_t src_data_size, struct d3dx_image *image,
        uint32_t flags)
{
    const struct tga_header *header = (const struct tga_header *)src_data;
    uint32_t expected_header_size = sizeof(*header);

    if (src_data_size < sizeof(*header))
        return D3DXERR_INVALIDDATA;

    expected_header_size += header->id_length;
    expected_header_size += header->color_map_length * ((header->color_map_entrysize + 7) / CHAR_BIT);
    if (src_data_size < expected_header_size)
        return D3DXERR_INVALIDDATA;

    if (header->color_map_type && ((header->color_map_type > 1) || (!header->color_map_length)
                || (d3dx_get_tga_format_for_bpp(header->color_map_entrysize) == D3DX_PIXEL_FORMAT_COUNT)))
        return D3DXERR_INVALIDDATA;

    switch (header->image_type & TGA_IMAGETYPE_MASK)
    {
        case TGA_IMAGETYPE_COLORMAPPED:
            if (header->depth != 8 || !header->color_map_type)
                return D3DXERR_INVALIDDATA;
            image->format = D3DX_PIXEL_FORMAT_P8_UINT;
            break;

        case TGA_IMAGETYPE_TRUECOLOR:
            if ((image->format = d3dx_get_tga_format_for_bpp(header->depth)) == D3DX_PIXEL_FORMAT_COUNT)
                return D3DXERR_INVALIDDATA;
            break;

        case TGA_IMAGETYPE_GRAYSCALE:
            if (header->depth != 8)
                return D3DXERR_INVALIDDATA;
            image->format = D3DX_PIXEL_FORMAT_L8_UNORM;
            break;

        default:
            return D3DXERR_INVALIDDATA;
    }

    set_volume_struct(&image->size, header->width, header->height, 1);
    image->mip_levels = 1;
    image->layer_count = 1;
    image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;
    image->image_file_format = D3DX_IMAGE_FILE_FORMAT_TGA;

    if (!(flags & D3DX_IMAGE_INFO_ONLY))
        return d3dx_image_tga_decode(src_data, src_data_size, expected_header_size, image);

    return D3D_OK;
}

static BOOL header_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static const char *header_skip_space(const char *pos, const char *end, BOOL comments)
{
    while (pos < end)
    {
        if (comments && *pos == '#')
        {
            while (pos < end && *pos != '\n' && *pos != '\r')
                ++pos;
        }
        else if (header_is_space(*pos))
        {
            ++pos;
        }
        else
        {
            break;
        }
    }
    return pos;
}

static BOOL header_read_uint(const char **pos, const char *end, BOOL comments, uint32_t *value)
{
    const char *p = header_skip_space(*pos, end, comments);
    uint64_t v = 0;

    if (p == end || *p < '0' || *p > '9')
        return FALSE;
    while (p < end && *p >= '0' && *p <= '9')
    {
        v = v * 10 + (*p - '0');
        if (v > UINT_MAX)
            return FALSE;
        ++p;
    }
    *value = v;
    *pos = p;
    return TRUE;
}

static BOOL header_read_float(const char **pos, const char *end, float *value)
{
    const char *p = header_skip_space(*pos, end, FALSE);
    char buffer[64], *buffer_end;
    unsigned int len = 0;

    while (p + len < end && !header_is_space(p[len]) && len < ARRAY_SIZE(buffer) - 1)
    {
        buffer[len] = p[len];
        ++len;
    }
    if (!len)
        return FALSE;
    buffer[len] = 0;
    *value = strtod(buffer, &buffer_end);
    if (buffer_end != buffer + len)
        return FALSE;
    *pos = p + len;
    return TRUE;
}

static void d3dx_image_init_2d(struct d3dx_image *image, enum d3dx_pixel_format_id format, uint32_t width,
        uint32_t height, enum d3dx_image_file_format file_format)
{
    image->format = format;
    set_volume_struct(&image->size, width, height, 1);
    image->mip_levels = 1;
    image->layer_count = 1;
    image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;
    image->image_file_format = file_format;
}

static HRESULT d3dx_initialize_image_from_ppm(const void *src_data, uint32_t src_data_size, struct d3dx_image *image,
        uint32_t flags)
{
    const char *start = src_data, *end = start + src_data_size, *pos = start + 2;
    uint32_t width, height, max_value, sample, row_pitch, slice_pitch, x, y, c;
    const BOOL plain = start[1] == '3';
    const uint8_t *src;
    uint8_t *img_buf, *dst;
    HRESULT hr;

    if (!header_read_uint(&pos, end, TRUE, &width) || !header_read_uint(&pos, end, TRUE, &height)
            || !header_read_uint(&pos, end, TRUE, &max_value))
        return D3DXERR_INVALIDDATA;
    if (!width || !height || !max_value || max_value > 0xffff || width > UINT_MAX / 4 / height)
        return D3DXERR_INVALIDDATA;
    if (pos == end || !header_is_space(*pos))
        return D3DXERR_INVALIDDATA;
    ++pos;

    d3dx_image_init_2d(image, D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM, width, height, D3DX_IMAGE_FILE_FORMAT_PPM);
    if (flags & D3DX_IMAGE_INFO_ONLY)
        return D3D_OK;

    if (!plain && (uint64_t)width * height * 3 * (max_value > 0xff ? 2 : 1) > (uint64_t)(end - pos))
        return D3DXERR_INVALIDDATA;
    if (FAILED(hr = d3dx_calculate_pixels_size(image->format, width, height, &row_pitch, &slice_pitch)))
        return hr;
    if (!(img_buf = malloc(slice_pitch)))
        return E_OUTOFMEMORY;

    src = (const uint8_t *)pos;
    for (y = 0; y < height; ++y)
    {
        dst = img_buf + y * row_pitch;
        for (x = 0; x < width; ++x, dst += 4)
        {
            for (c = 0; c < 3; ++c)
            {
                if (plain)
                {
                    if (!header_read_uint(&pos, end, FALSE, &sample))
                    {
                        free(img_buf);
                        return D3DXERR_INVALIDDATA;
                    }
                }
                else if (max_value > 0xff)
                {
                    sample = (src[0] << 8) | src[1];
                    src += 2;
                }
                else
                {
                    sample = *src++;
                }

                if (sample > max_value)
                {
                    free(img_buf);
                    return D3DXERR_INVALIDDATA;
                }
                dst[2 - c] = (sample * 255 + max_value / 2) / max_value;
            }
            dst[3] = 0xff;
        }
    }

    image->image_buf = image->pixels = img_buf;
    return D3D_OK;
}

static HRESULT d3dx_initialize_image_from_pfm(const void *src_data, uint32_t src_data_size, struct d3dx_image *image,
        uint32_t flags)
{
    const char *start = src_data, *end = start + src_data_size, *pos = start + 2;
    const unsigned int channels = start[1] == 'F' ? 3 : 1;
    uint32_t width, height, row_pitch, slice_pitch, x, y, c, bits;
    const uint8_t *src_row, *src;
    float scale, *dst;
    uint8_t *img_buf;
    HRESULT hr;

    if (!header_read_uint(&pos, end, FALSE, &width) || !header_read_uint(&pos, end, FALSE, &height)
            || !header_read_float(&pos, end, &scale))
        return D3DXERR_INVALIDDATA;
    if (!width || !height || width > UINT_MAX / 16 / height || !(scale < 0.0f || scale > 0.0f))
        return D3DXERR_INVALIDDATA;
    if (pos == end || !header_is_space(*pos))
        return D3DXERR_INVALIDDATA;
    ++pos;

    d3dx_image_init_2d(image, D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT, width, height, D3DX_IMAGE_FILE_FORMAT_PFM);
    if (flags & D3DX_IMAGE_INFO_ONLY)
        return D3D_OK;

    if ((uint64_t)width * height * channels * sizeof(float) > (uint64_t)(end - pos))
        return D3DXERR_INVALIDDATA;
    if (FAILED(hr = d3dx_calculate_pixels_size(image->format, width, height, &row_pitch, &slice_pitch)))
        return hr;
    if (!(img_buf = malloc(slice_pitch)))
        return E_OUTOFMEMORY;

    for (y = 0; y < height; ++y)
    {
        src_row = (const uint8_t *)pos + (size_t)(height - y - 1) * width * channels * sizeof(float);
        dst = (float *)(img_buf + y * row_pitch);
        for (x = 0; x < width; ++x, dst += 4)
        {
            for (c = 0; c < 3; ++c)
            {
                src = src_row + (x * channels + (channels == 3 ? c : 0)) * sizeof(float);
                if (scale < 0.0f)
                    bits = src[0] | (src[1] << 8) | (src[2] << 16) | ((uint32_t)src[3] << 24);
                else
                    bits = ((uint32_t)src[0] << 24) | (src[1] << 16) | (src[2] << 8) | src[3];
                memcpy(&dst[c], &bits, sizeof(bits));
            }
            dst[3] = 1.0f;
        }
    }

    image->image_buf = image->pixels = img_buf;
    return D3D_OK;
}

static HRESULT d3dx_hdr_read_scanline(const uint8_t **pos, const uint8_t *end, uint32_t width, uint8_t *rgbe)
{
    const uint8_t *p = *pos;
    uint32_t x, c, count, shift;
    uint8_t value;

    if (width >= 8 && width <= 0x7fff && end - p >= 4 && p[0] == 2 && p[1] == 2 && !(p[2] & 0x80))
    {
        if (((p[2] << 8) | p[3]) != width)
            return D3DXERR_INVALIDDATA;
        p += 4;
        for (c = 0; c < 4; ++c)
        {
            x = 0;
            while (x < width)
            {
                if (p == end)
                    return D3DXERR_INVALIDDATA;
                count = *p++;
                if (count > 128)
                {
                    count -= 128;
                    if (count > width - x || p == end)
                        return D3DXERR_INVALIDDATA;
                    value = *p++;
                    while (count--)
                        rgbe[(x++) * 4 + c] = value;
                }
                else
                {
                    if (!count || count > width - x || count > end - p)
                        return D3DXERR_INVALIDDATA;
                    while (count--)
                        rgbe[(x++) * 4 + c] = *p++;
                }
            }
        }
    }
    else
    {
        x = shift = 0;
        while (x < width)
        {
            if (end - p < 4)
                return D3DXERR_INVALIDDATA;
            if (p[0] == 1 && p[1] == 1 && p[2] == 1)
            {
                if (!x || shift > 24)
                    return D3DXERR_INVALIDDATA;
                count = (uint32_t)p[3] << shift;
                if (count > width - x)
                    return D3DXERR_INVALIDDATA;
                for (; count; --count, ++x)
                    memcpy(&rgbe[x * 4], &rgbe[(x - 1) * 4], 4);
                shift += 8;
            }
            else
            {
                memcpy(&rgbe[(x++) * 4], p, 4);
                shift = 0;
            }
            p += 4;
        }
    }

    *pos = p;
    return D3D_OK;
}

static HRESULT d3dx_initialize_image_from_hdr(const void *src_data, uint32_t src_data_size, struct d3dx_image *image,
        uint32_t flags)
{
    static const char format_key[] = "FORMAT=";
    static const char rgbe_format[] = "32-bit_rle_rgbe";
    const char *start = src_data, *end = start + src_data_size, *pos, *line_end;
    uint32_t width, height, row_pitch, slice_pitch, x, y, c;
    uint8_t *img_buf = NULL, *rgbe = NULL;
    const uint8_t *src;
    BOOL bottom_up;
    HRESULT hr;
    float *dst;

    pos = start + sizeof(hdr_file_signature);
    for (;;)
    {
        if (!(line_end = memchr(pos, '\n', end - pos)))
            return D3DXERR_INVALIDDATA;
        if (line_end == pos)
            break;
        if ((size_t)(line_end - pos) >= strlen(format_key) && !memcmp(pos, format_key, strlen(format_key)))
        {
            const char *value = pos + strlen(format_key);

            if ((size_t)(line_end - value) != strlen(rgbe_format) || memcmp(value, rgbe_format, strlen(rgbe_format)))
            {
                FIXME("Unsupported Radiance format %s.\n", debugstr_an(value, line_end - value));
                return E_NOTIMPL;
            }
        }
        pos = line_end + 1;
    }
    pos = header_skip_space(pos, end, FALSE);
    if (end - pos < 2 || (pos[0] != '-' && pos[0] != '+') || pos[1] != 'Y')
    {
        FIXME("Unsupported Radiance image orientation.\n");
        return E_NOTIMPL;
    }
    bottom_up = pos[0] == '+';
    pos += 2;
    if (!header_read_uint(&pos, end, FALSE, &height))
        return D3DXERR_INVALIDDATA;
    pos = header_skip_space(pos, end, FALSE);
    if (end - pos < 2 || pos[0] != '+' || pos[1] != 'X')
    {
        FIXME("Unsupported Radiance image orientation.\n");
        return E_NOTIMPL;
    }
    pos += 2;
    if (!header_read_uint(&pos, end, FALSE, &width))
        return D3DXERR_INVALIDDATA;
    if (!width || !height || width > UINT_MAX / 16 / height)
        return D3DXERR_INVALIDDATA;
    if (pos == end || *pos != '\n')
        return D3DXERR_INVALIDDATA;
    ++pos;

    d3dx_image_init_2d(image, D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT, width, height, D3DX_IMAGE_FILE_FORMAT_HDR);
    if (flags & D3DX_IMAGE_INFO_ONLY)
        return D3D_OK;

    if (FAILED(hr = d3dx_calculate_pixels_size(image->format, width, height, &row_pitch, &slice_pitch)))
        return hr;
    if (!(img_buf = malloc(slice_pitch)) || !(rgbe = malloc(width * 4)))
    {
        free(img_buf);
        return E_OUTOFMEMORY;
    }

    src = (const uint8_t *)pos;
    for (y = 0; y < height; ++y)
    {
        if (FAILED(hr = d3dx_hdr_read_scanline(&src, (const uint8_t *)end, width, rgbe)))
        {
            free(rgbe);
            free(img_buf);
            return hr;
        }

        dst = (float *)(img_buf + (bottom_up ? height - y - 1 : y) * row_pitch);
        for (x = 0; x < width; ++x, dst += 4)
        {
            const uint8_t *pixel = &rgbe[x * 4];
            const float f = pixel[3] ? ldexpf(1.0f, pixel[3] - (128 + 8)) : 0.0f;

            for (c = 0; c < 3; ++c)
                dst[c] = pixel[3] ? (pixel[c] + 0.5f) * f : 0.0f;
            dst[3] = 1.0f;
        }
    }

    free(rgbe);
    image->image_buf = image->pixels = img_buf;
    return D3D_OK;
}

HRESULT d3dx_image_init(const void *src_data, uint32_t src_data_size, struct d3dx_image *image,
        uint32_t starting_mip_level, uint32_t flags)
{
    enum d3dx_image_file_format iff = D3DX_IMAGE_FILE_FORMAT_FORCE_DWORD;
    HRESULT hr;

    if (!src_data || !src_data_size || !image)
        return D3DERR_INVALIDCALL;

    memset(image, 0, sizeof(*image));
    if (!d3dx_get_image_file_format_from_file_signature(src_data, src_data_size, &iff))
    {
        uint32_t src_image_size = src_data_size;
        const void *src_image = src_data;

        if (convert_dib_to_bmp(&src_image, &src_image_size))
        {
            hr = d3dx_image_init(src_image, src_image_size, image, starting_mip_level, flags);
            free((void *)src_image);
            if (SUCCEEDED(hr))
                image->image_file_format = D3DX_IMAGE_FILE_FORMAT_DIB;
            return hr;
        }

        /* Last resort, try TGA. */
        return d3dx_initialize_image_from_tga(src_data, src_data_size, image, flags);
    }

    switch (iff)
    {
        case D3DX_IMAGE_FILE_FORMAT_BMP:
            if (d3dx_bmp_pixel_data_truncated(src_data, src_data_size))
            {
                WARN("Bitmap pixel data is truncated.\n");
                hr = D3DXERR_INVALIDDATA;
                break;
            }
            hr = d3dx_initialize_image_from_bmp_bitfields(src_data, src_data_size, image, flags);
            if (hr != S_FALSE)
                break;
            /* Fall through. */
        case D3DX_IMAGE_FILE_FORMAT_JPG:
        case D3DX_IMAGE_FILE_FORMAT_PNG:
        case D3DX_IMAGE_FILE_FORMAT_TIFF:
        case D3DX_IMAGE_FILE_FORMAT_GIF:
        case D3DX_IMAGE_FILE_FORMAT_WMP:
            hr = d3dx_initialize_image_from_wic(src_data, src_data_size, image, iff, flags);
            break;

        case D3DX_IMAGE_FILE_FORMAT_DDS:
            hr = d3dx_initialize_image_from_dds(src_data, src_data_size, image, starting_mip_level, flags);
            break;

        case D3DX_IMAGE_FILE_FORMAT_PPM:
        case D3DX_IMAGE_FILE_FORMAT_HDR:
        case D3DX_IMAGE_FILE_FORMAT_PFM:
            if (!(flags & D3DX_IMAGE_SUPPORT_PPM_HDR_PFM))
            {
                WARN("Unsupported file format %s.\n", debug_d3dx_image_file_format(iff));
                hr = E_NOTIMPL;
            }
            else if (iff == D3DX_IMAGE_FILE_FORMAT_PPM)
            {
                hr = d3dx_initialize_image_from_ppm(src_data, src_data_size, image, flags);
            }
            else if (iff == D3DX_IMAGE_FILE_FORMAT_HDR)
            {
                hr = d3dx_initialize_image_from_hdr(src_data, src_data_size, image, flags);
            }
            else
            {
                hr = d3dx_initialize_image_from_pfm(src_data, src_data_size, image, flags);
            }
            break;

        case D3DX_IMAGE_FILE_FORMAT_FORCE_DWORD:
            ERR("Unrecognized file format.\n");
            hr = D3DXERR_INVALIDDATA;
            break;

        default:
            assert(0);
            return E_FAIL;
    }

    return hr;
}

void d3dx_image_cleanup(struct d3dx_image *image)
{
    free(image->image_buf);
    free(image->image_palette);
}

HRESULT d3dx_image_get_pixels(struct d3dx_image *image, uint32_t layer, uint32_t mip_level,
        struct d3dx_pixels *pixels)
{
    struct volume mip_level_size = image->size;
    const BYTE *pixels_ptr = image->pixels;
    uint32_t row_pitch, slice_pitch, i;
    RECT unaligned_rect;
    HRESULT hr = S_OK;

    if (mip_level >= image->mip_levels)
    {
        ERR("Tried to retrieve mip level %u, but image only has %u mip levels.\n", mip_level, image->mip_levels);
        return E_FAIL;
    }

    if (layer >= image->layer_count)
    {
        ERR("Tried to retrieve layer %u, but image only has %u layers.\n", layer, image->layer_count);
        return E_FAIL;
    }

    slice_pitch = row_pitch = 0;
    for (i = 0; i < image->mip_levels; i++)
    {
        hr = d3dx_calculate_pixels_size(image->format, mip_level_size.width, mip_level_size.height, &row_pitch, &slice_pitch);
        if (FAILED(hr))
            return hr;

        if (i == mip_level)
            break;

        pixels_ptr += slice_pitch * mip_level_size.depth;
        d3dx_get_next_mip_level_size(&mip_level_size);
    }

    pixels_ptr += (layer * image->layer_pitch);
    SetRect(&unaligned_rect, 0, 0, mip_level_size.width, mip_level_size.height);
    set_d3dx_pixels(pixels, pixels_ptr, row_pitch, slice_pitch, image->palette, mip_level_size.width,
            mip_level_size.height, mip_level_size.depth, &unaligned_rect);

    return D3D_OK;
}

unsigned short float_32_to_16(const float in)
{
    int exp = 0, origexp;
    float tmp = fabsf(in);
    int sign = (copysignf(1, in) < 0);
    unsigned int mantissa;
    unsigned short ret;

    /* Deal with special numbers */
    if (isinf(in)) return (sign ? 0xffff : 0x7fff);
    if (isnan(in)) return (sign ? 0xffff : 0x7fff);
    if (in == 0.0f) return (sign ? 0x8000 : 0x0000);

    if (tmp < (float)(1u << 10))
    {
        do
        {
            tmp *= 2.0f;
            exp--;
        } while (tmp < (float)(1u << 10));
    }
    else if (tmp >= (float)(1u << 11))
    {
        do
        {
            tmp /= 2.0f;
            exp++;
        } while (tmp >= (float)(1u << 11));
    }

    exp += 10;  /* Normalize the mantissa */
    exp += 15;  /* Exponent is encoded with excess 15 */

    origexp = exp;

    mantissa = (unsigned int) tmp;
    if ((tmp - mantissa == 0.5f && mantissa % 2 == 1) || /* round half to even */
        (tmp - mantissa > 0.5f))
    {
        mantissa++; /* round to nearest, away from zero */
    }
    if (mantissa == 2048)
    {
        mantissa = 1024;
        exp++;
    }

    if (exp > 31)
    {
        /* too big */
        ret = 0x7fff; /* INF */
    }
    else if (exp <= 0)
    {
        unsigned int rounding = 0;

        /* Denormalized half float */

        /* return 0x0000 (=0.0) for numbers too small to represent in half floats */
        if (exp < -11)
            return (sign ? 0x8000 : 0x0000);

        exp = origexp;

        /* the 13 extra bits from single precision are used for rounding */
        mantissa = (unsigned int)(tmp * (1u << 13));
        mantissa >>= 1 - exp; /* denormalize */

        mantissa -= ~(mantissa >> 13) & 1; /* round half to even */
        /* remove 13 least significant bits to get half float precision */
        mantissa >>= 12;
        rounding = mantissa & 1;
        mantissa >>= 1;

        ret = mantissa + rounding;
    }
    else
    {
        ret = (exp << 10) | (mantissa & 0x3ff);
    }

    ret |= ((sign ? 1 : 0) << 15); /* Add the sign */
    return ret;
}

/* Native d3dx9's D3DXFloat16to32Array lacks support for NaN and Inf. Specifically, e = 16 is treated as a
 * regular number - e.g., 0x7fff is converted to 131008.0 and 0xffff to -131008.0. */
float float_16_to_32(const unsigned short in)
{
    const unsigned short s = (in & 0x8000);
    const unsigned short e = (in & 0x7C00) >> 10;
    const unsigned short m = in & 0x3FF;
    const float sgn = (s ? -1.0f : 1.0f);

    if (e == 0)
    {
        if (m == 0) return sgn * 0.0f; /* +0.0 or -0.0 */
        else return sgn * powf(2, -14.0f) * (m / 1024.0f);
    }
    else
    {
        return sgn * powf(2, e - 15.0f) * (1.0f + (m / 1024.0f));
    }
}

struct argb_conversion_info
{
    const struct pixel_format_desc *srcformat;
    const struct pixel_format_desc *destformat;
    DWORD srcshift[4], destshift[4];
    DWORD srcmask[4], destmask[4];
    BOOL process_channel[4];
    DWORD channelmask;
};

static void init_argb_conversion_info(const struct pixel_format_desc *srcformat, const struct pixel_format_desc *destformat, struct argb_conversion_info *info)
{
    UINT i;
    ZeroMemory(info->process_channel, 4 * sizeof(BOOL));
    info->channelmask = 0;

    info->srcformat  =  srcformat;
    info->destformat = destformat;

    for(i = 0;i < 4;i++) {
        /* srcshift is used to extract the _relevant_ components */
        info->srcshift[i]  =  srcformat->shift[i] + max( srcformat->bits[i] - destformat->bits[i], 0);

        /* destshift is used to move the components to the correct position */
        info->destshift[i] = destformat->shift[i] + max(destformat->bits[i] -  srcformat->bits[i], 0);

        info->srcmask[i]  = ((1 <<  srcformat->bits[i]) - 1) <<  srcformat->shift[i];
        info->destmask[i] = ((1 << destformat->bits[i]) - 1) << destformat->shift[i];

        /* channelmask specifies bits which aren't used in the source format but in the destination one */
        if(destformat->bits[i]) {
            if(srcformat->bits[i]) info->process_channel[i] = TRUE;
            else info->channelmask |= info->destmask[i];
        }
    }
}

/************************************************************
 * get_relevant_argb_components
 *
 * Extracts the relevant components from the source color and
 * drops the less significant bits if they aren't used by the destination format.
 */
static void get_relevant_argb_components(const struct argb_conversion_info *info, const BYTE *col, DWORD *out)
{
    unsigned int i, j;
    unsigned int component, mask;

    for (i = 0; i < 4; ++i)
    {
        if (!info->process_channel[i])
            continue;

        component = 0;
        mask = info->srcmask[i];
        for (j = 0; j < 4 && mask; ++j)
        {
            if (info->srcshift[i] < j * 8)
                component |= (col[j] & mask) << (j * 8 - info->srcshift[i]);
            else
                component |= (col[j] & mask) >> (info->srcshift[i] - j * 8);
            mask >>= 8;
        }
        out[i] = component;
    }
}

static float d3dx_clamp(float value, float min_value, float max_value)
{
    if (isnan(value))
        return max_value;
    return value < min_value ? min_value : value > max_value ? max_value : value;
}

/************************************************************
 * make_argb_color
 *
 * Recombines the output of get_relevant_argb_components and converts
 * it to the destination format.
 */
static DWORD make_argb_color(const struct argb_conversion_info *info, const DWORD *in)
{
    UINT i;
    DWORD val = 0;

    for(i = 0;i < 4;i++) {
        if(info->process_channel[i]) {
            /* necessary to make sure that e.g. an X4R4G4B4 white maps to an R8G8B8 white instead of 0xf0f0f0 */
            signed int shift;
            for(shift = info->destshift[i]; shift > info->destformat->shift[i]; shift -= info->srcformat->bits[i]) val |= in[i] << shift;
            val |= (in[i] >> (info->destformat->shift[i] - shift)) << info->destformat->shift[i];
        }
    }
    val |= info->channelmask;   /* new channels are set to their maximal value */
    return val;
}

static enum range get_range_for_component_type(enum component_type type)
{
    switch (type)
    {
        case CTYPE_SNORM:
        case CTYPE_SHILO:
            return RANGE_SNORM;

        case CTYPE_LUMA:
        case CTYPE_INDEX:
        case CTYPE_UNORM:
            return RANGE_UNORM;

        case CTYPE_EMPTY:
        case CTYPE_FLOAT:
            return RANGE_FULL;

        default:
            assert(0);
            return RANGE_FULL;
    }
}

/* It doesn't work for components bigger than 32 bits (or somewhat smaller but unaligned). */
void format_to_d3dx_color(const struct pixel_format_desc *format, const BYTE *src, const PALETTEENTRY *palette,
        struct d3dx_color *dst)
{
    DWORD mask, tmp;
    unsigned int c;

    dst->rgb_range = get_range_for_component_type(format->rgb_type);
    dst->a_range = get_range_for_component_type(format->a_type);
    for (c = 0; c < 4; ++c)
    {
        const enum component_type dst_ctype = !c ? format->a_type : format->rgb_type;
        static const unsigned int component_offsets[4] = {3, 0, 1, 2};
        float *dst_component = &dst->value.x + component_offsets[c];

        if (format->bits[c])
        {
            mask = ~0u >> (32 - format->bits[c]);

            memcpy(&tmp, src + format->shift[c] / 8,
                    min(sizeof(DWORD), (format->shift[c] % 8 + format->bits[c] + 7) / 8));
            tmp = (tmp >> (format->shift[c] % 8)) & mask;

            switch (dst_ctype)
            {
            case CTYPE_FLOAT:
                if (format->bits[c] == 16)
                    *dst_component = float_16_to_32(tmp);
                else
                    *dst_component = *(float *)&tmp;
                break;

            case CTYPE_INDEX:
                *dst_component = (&palette[tmp].peRed)[component_offsets[c]] / 255.0f;
                break;

            case CTYPE_LUMA:
            case CTYPE_UNORM:
                *dst_component = tmp * (1.0f / mask);
                break;

            case CTYPE_SHILO:
            case CTYPE_SNORM:
            {
                const uint32_t sign_bit = (1u << (format->bits[c] - 1));
                uint32_t tmp_extended = (tmp & sign_bit) ? (tmp | ~(sign_bit - 1)) : tmp;

                /*
                 * In order to clamp to an even range, we need to ignore
                 * the maximum negative value.
                 */
                if (tmp == sign_bit)
                    tmp_extended |= 1;

                *dst_component = (float)(((int32_t)tmp_extended)) / (sign_bit - 1);
                break;
            }

            default:
                break;
            }
        }
        else if (dst_ctype == CTYPE_LUMA)
        {
            assert(format->bits[1]);
            *dst_component = dst->value.x;
        }
        else if (dst_ctype == CTYPE_SHILO)
        {
            float cx_val;

            assert(format->bits[1] && format->bits[2] && c == 3);
            cx_val = 1.0f - dst->value.x * dst->value.x - dst->value.y * dst->value.y;
            if (cx_val <= 0.0f || cx_val > 1.0f)
                *dst_component = 0.0f;
            else
                *dst_component = sqrtf(cx_val);
        }
        else
        {
            *dst_component = 1.0f;
        }
    }
}

/* It doesn't work for components bigger than 32 bits. */
static uint32_t d3dx_round_unorm(float value, BOOL round_even, float bias)
{
    uint32_t v = value;
    const float frac = value - v;

    assert(value >= 0.0f);
    assert(bias >= 0.0f && bias < 1.0f);
    if (!round_even)
        return value + bias;
    if (frac > 0.5f || (frac == 0.5f && (v & 1)))
        ++v;
    return v;
}

static void format_from_d3dx_color_rounded(const struct pixel_format_desc *format, const struct d3dx_color *src,
        BYTE *dst, BOOL round_even, float bias)
{
    DWORD v = 0, mask32;
    unsigned int c, i;

    memset(dst, 0, format->bytes_per_pixel);

    for (c = 0; c < 4; ++c)
    {
        const enum component_type dst_ctype = !c ? format->a_type : format->rgb_type;
        static const unsigned int component_offsets[4] = {3, 0, 1, 2};
        const float src_component = *(&src->value.x + component_offsets[c]);
        const enum range src_range = !c ? src->a_range : src->rgb_range;

        if (!format->bits[c])
            continue;

        mask32 = ~0u >> (32 - format->bits[c]);

        switch (dst_ctype)
        {
        case CTYPE_FLOAT:
            if (format->bits[c] == 16)
                v = float_32_to_16(src_component);
            else
                v = *(DWORD *)&src_component;
            break;

        case CTYPE_LUMA:
        {
            float r = src->value.x, g = src->value.y, b = src->value.z, val;

            /* Full range channels are clamped before they are weighted. */
            if (src_range == RANGE_FULL)
            {
                r = d3dx_clamp(r, 0.0f, 1.0f);
                g = d3dx_clamp(g, 0.0f, 1.0f);
                b = d3dx_clamp(b, 0.0f, 1.0f);
            }
            val = r * 0.2125f + g * 0.7154f + b * 0.0721f;

            if (src_range == RANGE_SNORM)
                val = (val + 1.0f) / 2.0f;

            v = d3dx_clamp(val, 0.0f, 1.0f) * ((1u << format->bits[c]) - 1) + 0.5f;
            break;
        }

        case CTYPE_UNORM:
        {
            float val = src_component;

            if (src_range == RANGE_SNORM)
                val = (val + 1.0f) / 2.0f;

            v = d3dx_round_unorm(d3dx_clamp(val, 0.0f, 1.0f) * ((1u << format->bits[c]) - 1), round_even, bias);
            break;
        }

        case CTYPE_SNORM:
        {
            const uint32_t max_value = (1u << (format->bits[c] - 1)) - 1;
            float val = src_component;

            if (src_range == RANGE_UNORM)
                val = (val * 2.0f) - 1.0f;

            v = d3dx_clamp(val, -1.0f, 1.0f) * max_value + 0.5f;
            break;
        }

        /* We shouldn't be trying to output to CTYPE_INDEX or CTYPE_SHILO. */
        case CTYPE_INDEX:
        case CTYPE_SHILO:
            assert(0);
            break;

        default:
            v = 0;
            break;
        }

        for (i = format->shift[c] / 8 * 8; i < format->shift[c] + format->bits[c]; i += 8)
        {
            BYTE mask, byte;

            if (format->shift[c] > i)
            {
                mask = mask32 << (format->shift[c] - i);
                byte = (v << (format->shift[c] - i)) & mask;
            }
            else
            {
                mask = mask32 >> (i - format->shift[c]);
                byte = (v >> (i - format->shift[c])) & mask;
            }
            dst[i / 8] |= byte;
        }
    }
}

void format_from_d3dx_color(const struct pixel_format_desc *format, const struct d3dx_color *src, BYTE *dst)
{
    format_from_d3dx_color_rounded(format, src, dst, FALSE, 0.5f);
}

struct d3dx_color_key
{
    uint8_t color_key_min[4];
    uint8_t color_key_max[4];
};

static const char *debug_d3dx_color_key(const struct d3dx_color_key *color_key)
{
    if (!color_key)
        return "(null)";
    return wine_dbg_sprintf("(0x%02x->0x%02x)-(0x%02x->0x%02x)-(0x%02x->0x%02x)-(0x%02x->0x%02x)",
            color_key->color_key_min[0], color_key->color_key_max[0],
            color_key->color_key_min[1], color_key->color_key_max[1],
            color_key->color_key_min[2], color_key->color_key_max[2],
            color_key->color_key_min[3], color_key->color_key_max[3]);
}

static void d3dx_init_color_key(const struct pixel_format_desc *src_fmt, uint32_t color_key,
        struct d3dx_color_key *color_key_out)
{
    /* DXT color endpoints are R5G6B5. */
    static const uint8_t dxt_channel_bits[4] = { 8, 5, 6, 5 };
    const BOOL is_dxt = is_compressed_format(src_fmt) && !(src_fmt->flags & FMT_FLAG_DXGI);
    unsigned int i;

    for (i = 0; i < 4; ++i)
    {
        const enum component_type src_ctype = !i ? src_fmt->a_type : src_fmt->rgb_type;
        const uint8_t channel_bits = is_dxt ? dxt_channel_bits[i]
                : (src_ctype == CTYPE_LUMA) ? src_fmt->bits[1] : src_fmt->bits[i];
        const uint8_t ck_channel = (color_key >> (24 - (i * 8))) & 0xff;
        float slop, channel_conv, unique_values;

        if (!channel_bits)
        {
            color_key_out->color_key_min[i] = 0x00;
            color_key_out->color_key_max[i] = 0xff;
            continue;
        }

        /*
         * If the source format channel can represent all unique channel
         * values in the color key, no extra processing is necessary.
         */
        if (src_ctype == CTYPE_FLOAT || (src_ctype == CTYPE_SNORM && channel_bits > 8)
                || (src_ctype != CTYPE_SNORM && channel_bits >= 8))
        {
            color_key_out->color_key_min[i] = color_key_out->color_key_max[i] = ck_channel;
            continue;
        }

        channel_conv = ck_channel / 255.0f;
        if (src_ctype == CTYPE_SNORM)
        {
            const uint32_t max_value = (1u << (channel_bits - 1)) - 1;

            unique_values = (1u << channel_bits) - 2;
            channel_conv = (channel_conv * 2.0f) - 1.0f;
            channel_conv = rintf(channel_conv * max_value) / max_value;
            channel_conv = (channel_conv + 1.0f) / 2.0f;
        }
        else
        {
            unique_values = (1u << channel_bits) - 1;
            channel_conv = rintf(channel_conv * unique_values) / unique_values;
        }

        channel_conv = channel_conv * 255.0f;
        slop = (255.0f - unique_values) / unique_values / 2.0f;
        color_key_out->color_key_min[i] = rintf(d3dx_clamp(channel_conv - slop, 0.0f, 255.0f));
        color_key_out->color_key_max[i] = rintf(d3dx_clamp(channel_conv + slop, 0.0f, 255.0f));
    }
}

/************************************************************
 * copy_pixels
 *
 * Copies the source buffer to the destination buffer.
 * Works for any pixel format.
 * The source and the destination must be block-aligned.
 */
static void copy_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch,
        BYTE *dst, UINT dst_row_pitch, UINT dst_slice_pitch, const struct volume *size,
        const struct pixel_format_desc *format)
{
    UINT row, slice;
    BYTE *dst_addr;
    const BYTE *src_addr;
    UINT row_block_count = (size->width + format->block_width - 1) / format->block_width;
    UINT row_count = (size->height + format->block_height - 1) / format->block_height;

    for (slice = 0; slice < size->depth; slice++)
    {
        src_addr = src + slice * src_slice_pitch;
        dst_addr = dst + slice * dst_slice_pitch;

        for (row = 0; row < row_count; row++)
        {
            memcpy(dst_addr, src_addr, row_block_count * format->block_byte_count);
            src_addr += src_row_pitch;
            dst_addr += dst_row_pitch;
        }
    }
}

static void premultiplied_alpha_from_straight_alpha(struct vec4 *vec)
{
    vec->x *= vec->w;
    vec->y *= vec->w;
    vec->z *= vec->w;
}

static void straight_alpha_from_premultiplied_alpha(struct vec4 *vec)
{
    vec->x = (vec->w == 0.0f) ? 0.0f : vec->x / vec->w;
    vec->y = (vec->w == 0.0f) ? 0.0f : vec->y / vec->w;
    vec->z = (vec->w == 0.0f) ? 0.0f : vec->z / vec->w;
}

/*
 * All versions of d3dx (9-11) treat sRGB as "simplified sRGB." Rather
 * than using the sRGB transfer function defined in IEC 61966-2-1:1999, they
 * use a plain gamma 2.2 transfer function which ignores the special handling
 * of the linear section near 0.
 *
 * Native d3dx interpolates linearly between the entries of two 256-entry
 * lookup tables, an encode table indexed by sqrtf(x) * 254 directly followed
 * by a decode table indexed by x * x * 254, without clamping the index. The
 * last entry of each table is 1.0. D3DX10/D3DX11 round the index to the
 * nearest entry and extrapolate from it.
 */
static float d3dx_srgb_table_entry(unsigned int i)
{
    float x = (float)(i % 256) / 254.0f;
    float x2 = x * x;

    if (i % 256 == 255)
        return 1.0f;
    if (i < 256)
        return (float)pow(x2, 1.0f / 2.2f);
    return (float)pow(sqrtf(x), 2.2f);
}

static float d3dx_srgb_lookup(unsigned int base, float index, float value, float gamma)
{
    unsigned int i;
    float entry, t;

    if (isnan(index))
        return index;
    i = index < 512.0f ? (unsigned int)index : 512;
    t = index - (float)i;
#if defined(D3DX10_SDK_VERSION) || defined(D3DX11_SDK_VERSION)
    /* FIXME: native also has a truncating table path; which conversions take it is not established. */
    if (t > 0.5f || (t == 0.5f && (i & 1)))
    {
        ++i;
        t -= 1.0f;
    }
#endif
    if (base + i >= 511)
    {
        /* FIXME: native reads past the end of its tables here; the gamma curve is used instead. */
        return powf(value, gamma);
    }
    entry = d3dx_srgb_table_entry(base + i);
    return entry + t * (d3dx_srgb_table_entry(base + i + 1) - entry);
}

static float d3dx_srgb_encode(float value)
{
    return d3dx_srgb_lookup(0, sqrtf(value) * 254.0f, value, 1.0f / 2.2f);
}

static float d3dx_srgb_decode(float value)
{
    return d3dx_srgb_lookup(256, value * value * 254.0f, value, 2.2f);
}

static void srgb_from_linear_rgb(struct vec4 *vec)
{
    vec->x = d3dx_srgb_encode(vec->x);
    vec->y = d3dx_srgb_encode(vec->y);
    vec->z = d3dx_srgb_encode(vec->z);
}

static void linear_rgb_from_srgb(struct vec4 *vec)
{
    vec->x = d3dx_srgb_decode(vec->x);
    vec->y = d3dx_srgb_decode(vec->y);
    vec->z = d3dx_srgb_decode(vec->z);
}

static void check_color_key(struct d3dx_color *color, const struct d3dx_color_key *color_key,
        const struct pixel_format_desc *ck_format)
{
    struct d3dx_color tmp;
    DWORD ck_pixel = 0;
    unsigned int i;

    tmp = *color;
    format_from_d3dx_color(ck_format, &tmp, (BYTE *)&ck_pixel);
    for (i = 0; i < 4; ++i)
    {
        const uint8_t ck_channel = (ck_pixel >> (24 - (i * 8))) & 0xff;

        if ((ck_channel < color_key->color_key_min[i]) || (ck_channel > color_key->color_key_max[i]))
            break;
    }

    if (i == 4)
        tmp.value.x = tmp.value.y = tmp.value.z = tmp.value.w = 0.0f;

    *color = tmp;
}

static void linear_color_from_format(const struct pixel_format_desc *format, const uint8_t *src,
        const PALETTEENTRY *palette, const struct d3dx_color_key *color_key, uint32_t conv_flags, struct d3dx_color *dst)
{
    const struct pixel_format_desc *ck_format = color_key ? get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM) : NULL;

    format_to_d3dx_color(format, src, palette, dst);
    if (conv_flags & CONV_FLAG_PM_ALPHA_IN)
        straight_alpha_from_premultiplied_alpha(&dst->value);
    if (conv_flags & CONV_FLAG_SRGB_IN)
        linear_rgb_from_srgb(&dst->value);
    if (color_key)
        check_color_key(dst, color_key, ck_format);
}

/* Ordered dithering offsets the rounding of each destination pixel. */
static float d3dx_dither_bias(unsigned int x, unsigned int y, unsigned int z)
{
    /* FIXME: fitted on cells with an even x only; the offsets of the other cells are not pinned. */
    return ((x + y + z) & 1) ? 0.25f : 0.75f;
}

static void format_from_linear_color(const struct pixel_format_desc *format, const struct d3dx_color *src,
        uint32_t conv_flags, float bias, uint8_t *dst)
{
    struct d3dx_color color = *src;

    if (conv_flags & CONV_FLAG_SRGB_OUT)
        srgb_from_linear_rgb(&color.value);
    if (conv_flags & CONV_FLAG_PM_ALPHA_OUT)
        premultiplied_alpha_from_straight_alpha(&color.value);
    format_from_d3dx_color_rounded(format, &color, dst,
            (conv_flags & (CONV_FLAG_ROUND_EVEN | CONV_FLAG_DITHER)) == CONV_FLAG_ROUND_EVEN, bias);
}

/* Dropping low bits truncates, so narrowing a channel goes through the rounding conversion.
 * Signed channels always do, because the most negative value is clamped. */
static BOOL d3dx_conversion_needs_rounding(const struct pixel_format_desc *src_fmt, const struct pixel_format_desc *dst_fmt)
{
    unsigned int i;

    if (src_fmt->rgb_type == CTYPE_SNORM || src_fmt->a_type == CTYPE_SNORM)
        return TRUE;
    for (i = 0; i < 4; ++i)
    {
        if (dst_fmt->bits[i] && src_fmt->bits[i] > dst_fmt->bits[i])
            return TRUE;
    }
    return FALSE;
}

static void convert_argb_pixel(const uint8_t *src_ptr, const struct pixel_format_desc *src_fmt,
        uint8_t *dst_ptr, const struct pixel_format_desc *dst_fmt, const PALETTEENTRY *palette,
        struct argb_conversion_info *conv_info, const struct d3dx_color_key *color_key,
        const struct pixel_format_desc *ck_format, struct argb_conversion_info *ck_conv_info, uint32_t conv_flags)
{
    unsigned int i;

    if (format_types_match(src_fmt, dst_fmt) && src_fmt->bytes_per_pixel <= 4 && dst_fmt->bytes_per_pixel <= 4
            && !conv_flags && !d3dx_conversion_needs_rounding(src_fmt, dst_fmt))
    {
        DWORD channels[4];
        DWORD val;

        get_relevant_argb_components(conv_info, src_ptr, channels);
        val = make_argb_color(conv_info, channels);

        if (color_key)
        {
            DWORD ck_pixel;

            get_relevant_argb_components(ck_conv_info, src_ptr, channels);
            ck_pixel = make_argb_color(ck_conv_info, channels);
            for (i = 0; i < 4; ++i)
            {
                const uint8_t ck_channel = (ck_pixel >> (24 - (i * 8))) & 0xff;

                if ((ck_channel < color_key->color_key_min[i]) || (ck_channel > color_key->color_key_max[i]))
                    break;
            }
            if (i == 4)
                val = 0;
        }
        memcpy(dst_ptr, &val, dst_fmt->bytes_per_pixel);
    }
    else
    {
        struct d3dx_color color;

        linear_color_from_format(src_fmt, src_ptr, palette, color_key, conv_flags, &color);
        format_from_linear_color(dst_fmt, &color, conv_flags, 0.5f, dst_ptr);
    }
}

/************************************************************
 * convert_argb_pixels
 *
 * Copies the source buffer to the destination buffer, performing
 * any necessary format conversion and color keying.
 * Pixels outsize the source rect are blacked out.
 */
static void convert_argb_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch, const struct volume *src_size,
        const struct pixel_format_desc *src_format, BYTE *dst, UINT dst_row_pitch, UINT dst_slice_pitch,
        const struct volume *dst_size, const struct pixel_format_desc *dst_format, const struct d3dx_color_key *color_key,
        const PALETTEENTRY *palette, uint32_t conv_flags)
{
    /* Color keys are always represented in D3DFMT_A8R8G8B8 format. */
    const struct pixel_format_desc *ck_format = color_key ? get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM) : NULL;
    struct argb_conversion_info conv_info, ck_conv_info;
    UINT min_width, min_height, min_depth;
    UINT x, y, z;

    TRACE("src %p, src_row_pitch %u, src_slice_pitch %u, src_size %p, src_format %p, dst %p, "
            "dst_row_pitch %u, dst_slice_pitch %u, dst_size %p, dst_format %p, color_key %s, palette %p.\n",
            src, src_row_pitch, src_slice_pitch, src_size, src_format, dst, dst_row_pitch, dst_slice_pitch, dst_size,
            dst_format, debug_d3dx_color_key(color_key), palette);

    init_argb_conversion_info(src_format, dst_format, &conv_info);

    min_width = min(src_size->width, dst_size->width);
    min_height = min(src_size->height, dst_size->height);
    min_depth = min(src_size->depth, dst_size->depth);

    if (color_key)
        init_argb_conversion_info(src_format, ck_format, &ck_conv_info);

    for (z = 0; z < min_depth; z++) {
        const BYTE *src_slice_ptr = src + z * src_slice_pitch;
        BYTE *dst_slice_ptr = dst + z * dst_slice_pitch;

        for (y = 0; y < min_height; y++) {
            const BYTE *src_ptr = src_slice_ptr + y * src_row_pitch;
            BYTE *dst_ptr = dst_slice_ptr + y * dst_row_pitch;

            for (x = 0; x < min_width; x++) {
                convert_argb_pixel(src_ptr, src_format, dst_ptr, dst_format, palette,
                        &conv_info, color_key, ck_format, &ck_conv_info, conv_flags);

                src_ptr += src_format->bytes_per_pixel;
                dst_ptr += dst_format->bytes_per_pixel;
            }

            if (src_size->width < dst_size->width) /* black out remaining pixels */
                memset(dst_ptr, 0, dst_format->bytes_per_pixel * (dst_size->width - src_size->width));
        }

        if (src_size->height < dst_size->height) /* black out remaining pixels */
            memset(dst + src_size->height * dst_row_pitch, 0, dst_row_pitch * (dst_size->height - src_size->height));
    }
    if (src_size->depth < dst_size->depth) /* black out remaining pixels */
        memset(dst + src_size->depth * dst_slice_pitch, 0, dst_slice_pitch * (dst_size->depth - src_size->depth));
}

/************************************************************
 * point_filter_argb_pixels
 *
 * Copies the source buffer to the destination buffer, performing
 * any necessary format conversion, color keying and stretching
 * using a point filter.
 */
/* The source position advances by a 16.16 fixed-point step truncated from src / dst. */
static uint32_t d3dx_point_filter_index(uint32_t dst_index, uint32_t src, uint32_t dst)
{
    const uint64_t step = ((uint64_t)src << 16) / dst;
    const uint64_t index = (dst_index * step) >> 16;

    assert(index < src);
    return index;
}

static void point_filter_argb_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch,
        const struct volume *src_size, const struct pixel_format_desc *src_format, BYTE *dst, UINT dst_row_pitch,
        UINT dst_slice_pitch, const struct volume *dst_size, const struct pixel_format_desc *dst_format,
        const struct d3dx_color_key *color_key, const PALETTEENTRY *palette, uint32_t conv_flags)
{
    /* Color keys are always represented in D3DFMT_A8R8G8B8 format. */
    const struct pixel_format_desc *ck_format = color_key ? get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM) : NULL;
    struct argb_conversion_info conv_info, ck_conv_info;
    UINT x, y, z;

    TRACE("src %p, src_row_pitch %u, src_slice_pitch %u, src_size %p, src_format %p, dst %p, "
            "dst_row_pitch %u, dst_slice_pitch %u, dst_size %p, dst_format %p, color_key %s, palette %p.\n",
            src, src_row_pitch, src_slice_pitch, src_size, src_format, dst, dst_row_pitch, dst_slice_pitch, dst_size,
            dst_format, debug_d3dx_color_key(color_key), palette);

    init_argb_conversion_info(src_format, dst_format, &conv_info);

    if (color_key)
        init_argb_conversion_info(src_format, ck_format, &ck_conv_info);

    for (z = 0; z < dst_size->depth; z++)
    {
        BYTE *dst_slice_ptr = dst + z * dst_slice_pitch;
        const BYTE *src_slice_ptr = src + src_slice_pitch * d3dx_point_filter_index(z, src_size->depth, dst_size->depth);

        for (y = 0; y < dst_size->height; y++)
        {
            BYTE *dst_ptr = dst_slice_ptr + y * dst_row_pitch;
            const BYTE *src_row_ptr = src_slice_ptr + src_row_pitch * d3dx_point_filter_index(y, src_size->height, dst_size->height);

            for (x = 0; x < dst_size->width; x++)
            {
                const BYTE *src_ptr = src_row_ptr + d3dx_point_filter_index(x, src_size->width, dst_size->width)
                        * src_format->bytes_per_pixel;

                convert_argb_pixel(src_ptr, src_format, dst_ptr, dst_format, palette,
                        &conv_info, color_key, ck_format, &ck_conv_info, conv_flags);
                dst_ptr += dst_format->bytes_per_pixel;
            }
        }
    }
}

static inline void vec4_add(struct vec4 *out, const struct vec4 *in)
{
    out->x += in->x;
    out->y += in->y;
    out->z += in->z;
    out->w += in->w;
}

static inline void vec4_scale(struct vec4 *out, const float scale)
{
    out->x *= scale;
    out->y *= scale;
    out->z *= scale;
    out->w *= scale;
}

static void box_filter_argb_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch,
        const struct volume *src_size, const struct pixel_format_desc *src_format, BYTE *dst, UINT dst_row_pitch,
        UINT dst_slice_pitch, const struct volume *dst_size, const struct pixel_format_desc *dst_format,
        const struct d3dx_color_key *color_key, const PALETTEENTRY *palette, uint32_t conv_flags)
{
    /* Color keys are always represented in D3DFMT_A8R8G8B8 format. */
    const struct pixel_format_desc *ck_format = color_key ? get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM) : NULL;
    struct argb_conversion_info conv_info, ck_conv_info;
    struct d3dx_color color, tmp;
    unsigned int i;
    UINT x, y, z;

    TRACE("src %p, src_row_pitch %u, src_slice_pitch %u, src_size %p, src_format %p, dst %p, "
            "dst_row_pitch %u, dst_slice_pitch %u, dst_size %p, dst_format %p, color_key %s, palette %p.\n",
            src, src_row_pitch, src_slice_pitch, src_size, src_format, dst, dst_row_pitch, dst_slice_pitch, dst_size,
            dst_format, debug_d3dx_color_key(color_key), palette);

    init_argb_conversion_info(src_format, dst_format, &conv_info);

    if (color_key)
        init_argb_conversion_info(src_format, ck_format, &ck_conv_info);

    color.rgb_range = get_range_for_component_type(src_format->rgb_type);
    color.a_range = get_range_for_component_type(src_format->a_type);
    for (z = 0; z < src_size->depth; z += 2)
    {
        BYTE *dst_slice_ptr = dst + (z >> 1) * dst_slice_pitch;
        const BYTE *src_slice_ptr = src + src_slice_pitch * z;

        for (y = 0; y < src_size->height; y += 2)
        {
            const BYTE *src_row_ptr = src_slice_ptr + src_row_pitch * y;
            BYTE *dst_ptr = dst_slice_ptr + (y >> 1) * dst_row_pitch;

            for (x = 0; x < src_size->width; x += 2)
            {
                const BYTE *src_ptr = src_row_ptr + x * src_format->bytes_per_pixel;

                memset(&color.value, 0, sizeof(color.value));
                for (i = 0; i < (src_size->depth > 1 ? 2 : 1); ++i)
                {
                    const BYTE *ptr = src_ptr + i * src_slice_pitch;

                    linear_color_from_format(src_format, ptr, palette, color_key, conv_flags, &tmp);
                    vec4_add(&color.value, &tmp.value);

                    linear_color_from_format(src_format, ptr + src_format->bytes_per_pixel, palette,
                            color_key, conv_flags, &tmp);
                    vec4_add(&color.value, &tmp.value);

                    ptr += src_row_pitch;
                    linear_color_from_format(src_format, ptr, palette, color_key, conv_flags, &tmp);
                    vec4_add(&color.value, &tmp.value);

                    linear_color_from_format(src_format, ptr + src_format->bytes_per_pixel, palette,
                            color_key, conv_flags, &tmp);
                    vec4_add(&color.value, &tmp.value);
                }

                vec4_scale(&color.value, src_size->depth > 1 ? 0.125f : 0.25f);
                format_from_linear_color(dst_format, &color, conv_flags, 0.5f, dst_ptr);
                dst_ptr += dst_format->bytes_per_pixel;
            }
        }
    }
}

struct d3dx_filter_tap
{
    uint32_t index;
    double weight;
};

struct d3dx_filter_axis
{
    struct d3dx_filter_tap *taps;
    uint32_t taps_per_dst;
    uint32_t *tap_count;
};

static void d3dx_filter_axis_cleanup(struct d3dx_filter_axis *axis)
{
    free(axis->taps);
    free(axis->tap_count);
    axis->taps = NULL;
    axis->tap_count = NULL;
}

static uint32_t d3dx_filter_address(int64_t index, uint32_t size, BOOL mirror)
{
    int64_t n = size;

    if (mirror)
    {
        index %= 2 * n;
        if (index < 0)
            index += 2 * n;
        return index < n ? index : 2 * n - 1 - index;
    }
    index %= n;
    return index < 0 ? index + n : index;
}

/* Keeps the taps of each destination pixel sorted by source index. */
static void d3dx_filter_axis_add(struct d3dx_filter_axis *axis, uint32_t dst, uint32_t index, double weight)
{
    struct d3dx_filter_tap *taps = &axis->taps[(size_t)dst * axis->taps_per_dst];
    uint32_t i, count = axis->tap_count[dst];

    if (weight <= 0.0)
        return;
    for (i = 0; i < count && taps[i].index < index; ++i)
        ;
    if (i < count && taps[i].index == index)
    {
        taps[i].weight += weight;
        return;
    }
    assert(count < axis->taps_per_dst);
    memmove(&taps[i + 1], &taps[i], (count - i) * sizeof(*taps));
    taps[i].index = index;
    taps[i].weight = weight;
    axis->tap_count[dst] = count + 1;
}

/* Triangle: every source pixel is a tent one source pixel wide on each side of
 * its center. Each half of the tent is integrated over the destination pixels
 * it covers in single precision with the midpoint rule, and the pieces landing
 * on one destination pixel are summed; sums up to 1e-5 are dropped. Off-edge
 * pieces wrap; mirroring clamps them and holds the outer halves at 1. */
static void d3dx_filter_axis_init_triangle(struct d3dx_filter_axis *axis, uint32_t src, uint32_t dst, BOOL mirror)
{
    const float scale = (float)dst / (float)src, half_scale_inv = 0.5f / scale;
    uint32_t u, h, index, last = 0;
    float start, end, a, b, w, p, weight;
    int64_t k;

    for (u = 0; u < src; ++u)
    {
        weight = 0.0f;
        for (h = 0; h < 2; ++h)
        {
            p = (float)h + (float)u - 0.5f;
            start = p * scale;
            end = start + scale;
            if (mirror)
            {
                start = max(start, 0.0f);
                end = min(end, (float)dst);
            }
            for (k = (int64_t)floorf(start); (float)k < end; ++k)
            {
                assert(k >= -(int64_t)dst && k < 2 * (int64_t)dst);
                index = k < 0 ? k + dst : (k >= dst ? k - dst : k);
                if (index != last)
                {
                    /* FIXME: a wrapped piece on a destination pixel this source pixel already reached is merged. */
                    if (weight > 1e-5f)
                        d3dx_filter_axis_add(axis, last, u, weight);
                    weight = 0.0f;
                    last = index;
                }
                a = max((float)k, start);
                b = min((float)k + 1.0f, end);
                if (mirror && p < 0.0f)
                    w = 1.0f;
                else if (mirror && p + 1.0f >= (float)src)
                    w = 0.0f;
                else
                    w = (b + a) * half_scale_inv - p;
                if (h)
                    w = 1.0f - w;
                weight += (b - a) * w;
            }
        }
        if (weight > 1e-5f)
            d3dx_filter_axis_add(axis, last, u, weight);
    }
}

/* Linear: two taps around (dst + 0.5) * src / dst - 0.5. An axis that keeps
 * its size passes each pixel through. */
static HRESULT d3dx_filter_axis_init(struct d3dx_filter_axis *axis, uint32_t src, uint32_t dst,
        uint32_t filter, BOOL mirror)
{
    const double scale = (double)dst / src;
    uint32_t k;

    assert(src && dst);
    if (src == dst)
        axis->taps_per_dst = 1;
    else
        axis->taps_per_dst = filter == D3DX_FILTER_LINEAR ? 2 : (uint32_t)(1.0 / scale) + 5;
    axis->taps = malloc((size_t)dst * axis->taps_per_dst * sizeof(*axis->taps));
    axis->tap_count = calloc(dst, sizeof(*axis->tap_count));
    if (!axis->taps || !axis->tap_count)
    {
        d3dx_filter_axis_cleanup(axis);
        return E_OUTOFMEMORY;
    }

    for (k = 0; k < dst; ++k)
    {
        if (src == dst)
        {
            d3dx_filter_axis_add(axis, k, k, 1.0);
        }
        else if (filter == D3DX_FILTER_LINEAR)
        {
            const double u = (k + 0.5) / scale - 0.5;
            const double i = floor(u);

            d3dx_filter_axis_add(axis, k, d3dx_filter_address((int64_t)i, src, mirror), 1.0 - (u - i));
            d3dx_filter_axis_add(axis, k, d3dx_filter_address((int64_t)i + 1, src, mirror), u - i);
        }
    }
    if (src != dst && filter != D3DX_FILTER_LINEAR)
        d3dx_filter_axis_init_triangle(axis, src, dst, mirror);
    for (k = 0; k < dst; ++k)
        assert(axis->tap_count[k]);
    return S_OK;
}

struct d3dx_filter_row
{
    int64_t key;
    uint32_t stamp;
    struct vec4 *values;
};

/* Linear filters each source row horizontally into a cached row, then weights
 * the cached rows by row and by slice. Triangle sums every source pixel once,
 * weighted by the product of its three tap weights, in source order; the rows
 * cache the converted source pixels. Both accumulate in single precision. */
struct d3dx_resampler
{
    uint32_t filter;
    struct d3dx_filter_axis axes[3];
    struct d3dx_filter_row *rows;
    uint32_t row_count;
    uint32_t row_width;
    struct vec4 *accum;
    struct vec4 *slice_accum;
};

static void d3dx_resampler_cleanup(struct d3dx_resampler *r)
{
    uint32_t i;

    if (r->rows)
    {
        for (i = 0; i < r->row_count; ++i)
            free(r->rows[i].values);
    }
    free(r->rows);
    free(r->accum);
    free(r->slice_accum);
    for (i = 0; i < ARRAY_SIZE(r->axes); ++i)
        d3dx_filter_axis_cleanup(&r->axes[i]);
}

static HRESULT d3dx_resampler_init(struct d3dx_resampler *r, const struct volume *src_size,
        const struct volume *dst_size, uint32_t filter_flags)
{
    uint32_t i;
    HRESULT hr;

    memset(r, 0, sizeof(*r));
    r->filter = filter_flags & 0xf;
    assert(r->filter == D3DX_FILTER_LINEAR || r->filter == D3DX_FILTER_TRIANGLE);
    if (FAILED(hr = d3dx_filter_axis_init(&r->axes[0], src_size->width, dst_size->width, r->filter,
            !!(filter_flags & D3DX_FILTER_MIRROR_U))))
        return hr;
    if (FAILED(hr = d3dx_filter_axis_init(&r->axes[1], src_size->height, dst_size->height, r->filter,
            !!(filter_flags & D3DX_FILTER_MIRROR_V))))
        return hr;
    if (FAILED(hr = d3dx_filter_axis_init(&r->axes[2], src_size->depth, dst_size->depth, r->filter,
            !!(filter_flags & D3DX_FILTER_MIRROR_W))))
        return hr;

    r->row_count = r->axes[1].taps_per_dst * r->axes[2].taps_per_dst;
    r->row_width = r->filter == D3DX_FILTER_LINEAR ? dst_size->width : src_size->width;
    if (!(r->rows = calloc(r->row_count, sizeof(*r->rows))))
        return E_OUTOFMEMORY;
    if (!(r->accum = malloc(dst_size->width * sizeof(*r->accum))))
        return E_OUTOFMEMORY;
    if (!(r->slice_accum = malloc(dst_size->width * sizeof(*r->slice_accum))))
        return E_OUTOFMEMORY;
    for (i = 0; i < r->row_count; ++i)
    {
        r->rows[i].key = -1;
        if (!(r->rows[i].values = malloc(r->row_width * sizeof(*r->rows[i].values))))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

static void d3dx_vec4_add_scaled(struct vec4 *dst, float weight, const struct vec4 *src)
{
    dst->x += weight * src->x;
    dst->y += weight * src->y;
    dst->z += weight * src->z;
    dst->w += weight * src->w;
}

/* Returns the cached row of source row src_y of slice src_z, filling a slot no
 * tap of the current destination row uses when it is not cached. */
static const struct vec4 *d3dx_resampler_row(struct d3dx_resampler *r, uint32_t src_z, uint32_t src_y,
        const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch, const struct volume *src_size,
        const struct pixel_format_desc *src_format, const struct d3dx_color_key *color_key,
        const PALETTEENTRY *palette, uint32_t conv_flags, uint32_t stamp)
{
    const int64_t key = (int64_t)src_z * src_size->height + src_y;
    const BYTE *src_row = src + src_z * src_slice_pitch + src_y * src_row_pitch;
    struct d3dx_filter_row *row = NULL;
    struct d3dx_color color;
    uint32_t i, x;

    for (i = 0; i < r->row_count && !row; ++i)
    {
        if (r->rows[i].key == key)
            row = &r->rows[i];
    }
    if (row)
    {
        row->stamp = stamp;
        return row->values;
    }

    for (i = 0; i < r->row_count && !row; ++i)
    {
        if (r->rows[i].stamp != stamp)
            row = &r->rows[i];
    }
    assert(row);
    row->key = key;
    row->stamp = stamp;

    color.rgb_range = get_range_for_component_type(src_format->rgb_type);
    color.a_range = get_range_for_component_type(src_format->a_type);
    if (r->filter != D3DX_FILTER_LINEAR)
    {
        assert(r->row_width == src_size->width);
        for (x = 0; x < src_size->width; ++x)
        {
            linear_color_from_format(src_format, src_row + x * src_format->bytes_per_pixel,
                    palette, color_key, conv_flags, &color);
            row->values[x] = color.value;
        }
        return row->values;
    }

    for (x = 0; x < r->row_width; ++x)
    {
        const struct d3dx_filter_tap *taps = &r->axes[0].taps[(size_t)x * r->axes[0].taps_per_dst];
        struct vec4 *v = &row->values[x];

        memset(v, 0, sizeof(*v));
        for (i = 0; i < r->axes[0].tap_count[x]; ++i)
        {
            assert(taps[i].index < src_size->width);
            linear_color_from_format(src_format, src_row + taps[i].index * src_format->bytes_per_pixel,
                    palette, color_key, conv_flags, &color);
            d3dx_vec4_add_scaled(v, taps[i].weight, &color.value);
        }
    }
    return row->values;
}

static void d3dx_resampler_run(struct d3dx_resampler *r, const BYTE *src, UINT src_row_pitch,
        UINT src_slice_pitch, const struct volume *src_size, const struct pixel_format_desc *src_format, BYTE *dst,
        UINT dst_row_pitch, UINT dst_slice_pitch, const struct volume *dst_size,
        const struct pixel_format_desc *dst_format, const struct d3dx_color_key *color_key,
        const PALETTEENTRY *palette, uint32_t conv_flags)
{
    uint32_t stamp = 0, x, y, z, i, j, k;
    struct d3dx_color color;

    color.rgb_range = get_range_for_component_type(src_format->rgb_type);
    color.a_range = get_range_for_component_type(src_format->a_type);
    for (z = 0; z < dst_size->depth; ++z)
    {
        for (y = 0; y < dst_size->height; ++y)
        {
            BYTE *dst_ptr = dst + z * dst_slice_pitch + y * dst_row_pitch;

            ++stamp;
            memset(r->accum, 0, dst_size->width * sizeof(*r->accum));
            for (i = 0; i < r->axes[2].tap_count[z]; ++i)
            {
                const struct d3dx_filter_tap *tap_z = &r->axes[2].taps[(size_t)z * r->axes[2].taps_per_dst + i];

                assert(tap_z->index < src_size->depth);
                memset(r->slice_accum, 0, dst_size->width * sizeof(*r->slice_accum));
                for (j = 0; j < r->axes[1].tap_count[y]; ++j)
                {
                    const struct d3dx_filter_tap *tap_y = &r->axes[1].taps[(size_t)y * r->axes[1].taps_per_dst + j];
                    const struct vec4 *row;

                    assert(tap_y->index < src_size->height);
                    row = d3dx_resampler_row(r, tap_z->index, tap_y->index, src, src_row_pitch, src_slice_pitch,
                            src_size, src_format, color_key, palette, conv_flags, stamp);
                    if (r->filter == D3DX_FILTER_LINEAR)
                    {
                        for (x = 0; x < dst_size->width; ++x)
                            d3dx_vec4_add_scaled(&r->slice_accum[x], tap_y->weight, &row[x]);
                        continue;
                    }
                    for (x = 0; x < dst_size->width; ++x)
                    {
                        const struct d3dx_filter_tap *taps = &r->axes[0].taps[(size_t)x * r->axes[0].taps_per_dst];
                        const float weight_zy = (float)tap_z->weight * (float)tap_y->weight;

                        for (k = 0; k < r->axes[0].tap_count[x]; ++k)
                        {
                            assert(taps[k].index < src_size->width);
                            d3dx_vec4_add_scaled(&r->accum[x], weight_zy * (float)taps[k].weight,
                                    &row[taps[k].index]);
                        }
                    }
                }
                if (r->filter == D3DX_FILTER_LINEAR)
                {
                    for (x = 0; x < dst_size->width; ++x)
                        d3dx_vec4_add_scaled(&r->accum[x], tap_z->weight, &r->slice_accum[x]);
                }
            }
            for (x = 0; x < dst_size->width; ++x)
            {
                color.value = r->accum[x];
                format_from_linear_color(dst_format, &color, conv_flags,
                        (conv_flags & CONV_FLAG_DITHER) ? d3dx_dither_bias(x, y, z) : 0.5f, dst_ptr);
                dst_ptr += dst_format->bytes_per_pixel;
            }
        }
    }
}

static HRESULT resample_argb_pixels(const BYTE *src, UINT src_row_pitch, UINT src_slice_pitch,
        const struct volume *src_size, const struct pixel_format_desc *src_format, BYTE *dst, UINT dst_row_pitch,
        UINT dst_slice_pitch, const struct volume *dst_size, const struct pixel_format_desc *dst_format,
        const struct d3dx_color_key *color_key, const PALETTEENTRY *palette, uint32_t conv_flags, uint32_t filter_flags)
{
    struct d3dx_resampler resampler;
    HRESULT hr;

#if defined(D3DX10_SDK_VERSION) || defined(D3DX11_SDK_VERSION)
    conv_flags |= CONV_FLAG_ROUND_EVEN;
#endif
    /* TODO: dither the other filters. */
    if (filter_flags & D3DX_FILTER_DITHER)
        conv_flags |= CONV_FLAG_DITHER;
    if (SUCCEEDED(hr = d3dx_resampler_init(&resampler, src_size, dst_size, filter_flags)))
        d3dx_resampler_run(&resampler, src, src_row_pitch, src_slice_pitch, src_size, src_format, dst,
                dst_row_pitch, dst_slice_pitch, dst_size, dst_format, color_key, palette, conv_flags);
    d3dx_resampler_cleanup(&resampler);
    return hr;
}

/* Source DXT blocks are decoded to float: endpoints are not rounded to 8 bits first. */
static void d3dx_decode_dxt_color_block(const uint8_t *block, BOOL four_colors, uint8_t *dst, int row_pitch)
{
    struct vec4 colors[4];
    uint32_t indices;
    uint16_t c[2];
    unsigned int i, x, y;

    memcpy(c, block, sizeof(c));
    memcpy(&indices, block + 4, sizeof(indices));
    for (i = 0; i < 2; ++i)
    {
        colors[i].x = ((c[i] >> 11) & 0x1f) / 31.0f;
        colors[i].y = ((c[i] >> 5) & 0x3f) / 63.0f;
        colors[i].z = (c[i] & 0x1f) / 31.0f;
        colors[i].w = 1.0f;
    }
    if (four_colors || c[0] > c[1])
    {
        colors[2].x = (2.0f * colors[0].x + colors[1].x) / 3.0f;
        colors[2].y = (2.0f * colors[0].y + colors[1].y) / 3.0f;
        colors[2].z = (2.0f * colors[0].z + colors[1].z) / 3.0f;
        colors[2].w = 1.0f;
        colors[3].x = (colors[0].x + 2.0f * colors[1].x) / 3.0f;
        colors[3].y = (colors[0].y + 2.0f * colors[1].y) / 3.0f;
        colors[3].z = (colors[0].z + 2.0f * colors[1].z) / 3.0f;
        colors[3].w = 1.0f;
    }
    else
    {
        colors[2].x = (colors[0].x + colors[1].x) / 2.0f;
        colors[2].y = (colors[0].y + colors[1].y) / 2.0f;
        colors[2].z = (colors[0].z + colors[1].z) / 2.0f;
        colors[2].w = 1.0f;
        memset(&colors[3], 0, sizeof(colors[3]));
    }

    for (y = 0; y < 4; ++y)
    {
        for (x = 0; x < 4; ++x)
        {
            memcpy(dst + y * row_pitch + x * sizeof(struct vec4), &colors[indices & 0x3], sizeof(struct vec4));
            indices >>= 2;
        }
    }
}

static void d3dx_decode_dxt_explicit_alpha_block(const uint8_t *block, uint8_t *dst, int row_pitch)
{
    unsigned int x, y;
    uint64_t alpha;
    float value;

    memcpy(&alpha, block, sizeof(alpha));
    for (y = 0; y < 4; ++y)
    {
        for (x = 0; x < 4; ++x)
        {
            value = (alpha & 0xf) / 15.0f;
            memcpy(dst + y * row_pitch + x * sizeof(struct vec4) + offsetof(struct vec4, w), &value, sizeof(value));
            alpha >>= 4;
        }
    }
}

static void d3dx_decode_dxt_interpolated_alpha_block(const uint8_t *block, uint8_t *dst, int row_pitch)
{
    uint64_t indices = 0;
    float alpha[8], value;
    unsigned int i, x, y;

    alpha[0] = block[0];
    alpha[1] = block[1];
    if (block[0] > block[1])
    {
        for (i = 1; i < 7; ++i)
            alpha[i + 1] = ((7 - i) * alpha[0] + i * alpha[1]) / 7.0f;
    }
    else
    {
        for (i = 1; i < 5; ++i)
            alpha[i + 1] = ((5 - i) * alpha[0] + i * alpha[1]) / 5.0f;
        alpha[6] = 0.0f;
        alpha[7] = 255.0f;
    }
    memcpy(&indices, block + 2, 6);

    for (y = 0; y < 4; ++y)
    {
        for (x = 0; x < 4; ++x)
        {
            value = alpha[indices & 0x7] / 255.0f;
            memcpy(dst + y * row_pitch + x * sizeof(struct vec4) + offsetof(struct vec4, w), &value, sizeof(value));
            indices >>= 3;
        }
    }
}

static void d3dx_decode_dxt1_block(const void *src, void *dst, int row_pitch)
{
    d3dx_decode_dxt_color_block(src, FALSE, dst, row_pitch);
}

static void d3dx_decode_dxt3_block(const void *src, void *dst, int row_pitch)
{
    d3dx_decode_dxt_color_block((const uint8_t *)src + 8, TRUE, dst, row_pitch);
    d3dx_decode_dxt_explicit_alpha_block(src, dst, row_pitch);
}

static void d3dx_decode_dxt5_block(const void *src, void *dst, int row_pitch)
{
    d3dx_decode_dxt_color_block((const uint8_t *)src + 8, TRUE, dst, row_pitch);
    d3dx_decode_dxt_interpolated_alpha_block(src, dst, row_pitch);
}

static HRESULT d3dx_pixels_decompress(struct d3dx_pixels *pixels, const struct pixel_format_desc *desc,
        BOOL is_dst, void **out_memory, uint32_t *out_row_pitch, uint32_t *out_slice_pitch,
        const struct pixel_format_desc **out_desc)
{
    uint32_t uncompressed_slice_pitch, uncompressed_row_pitch, block_buf_row_pitch, block_width_mask, block_height_mask;
    void (*decompress_bcn_block)(const void *src, void *dst, int dst_row_pitch);
    const struct pixel_format_desc *uncompressed_desc = NULL;
    const struct volume *size = &pixels->size;
    struct vec4 block_storage[16];
    uint8_t *block_buf = (uint8_t *)block_storage;
    BYTE *uncompressed_mem;
    unsigned int x, y, z;
    RECT aligned_rect;

    /* Destination blocks are recompressed from 8-bit pixels. */
    switch (desc->format)
    {
        case D3DX_PIXEL_FORMAT_DXT1_UNORM:
            uncompressed_desc = get_d3dx_pixel_format_info(is_dst ? D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM
                    : D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT);
            decompress_bcn_block = is_dst ? bcdec_bc1 : d3dx_decode_dxt1_block;
            break;

        case D3DX_PIXEL_FORMAT_DXT2_UNORM:
        case D3DX_PIXEL_FORMAT_DXT3_UNORM:
            uncompressed_desc = get_d3dx_pixel_format_info(is_dst ? D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM
                    : D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT);
            decompress_bcn_block = is_dst ? bcdec_bc2 : d3dx_decode_dxt3_block;
            break;

        case D3DX_PIXEL_FORMAT_DXT4_UNORM:
        case D3DX_PIXEL_FORMAT_DXT5_UNORM:
            uncompressed_desc = get_d3dx_pixel_format_info(is_dst ? D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM
                    : D3DX_PIXEL_FORMAT_R32G32B32A32_FLOAT);
            decompress_bcn_block = is_dst ? bcdec_bc3 : d3dx_decode_dxt5_block;
            break;

        case D3DX_PIXEL_FORMAT_BC4_UNORM:
        case D3DX_PIXEL_FORMAT_BC4_SNORM:
            if (desc->rgb_type == CTYPE_UNORM)
                uncompressed_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R8_UNORM);
            else
                uncompressed_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R8_SNORM);
            decompress_bcn_block = bcdec_bc4;
            break;

        case D3DX_PIXEL_FORMAT_BC5_UNORM:
        case D3DX_PIXEL_FORMAT_BC5_SNORM:
            if (desc->rgb_type == CTYPE_UNORM)
                uncompressed_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R8G8_UNORM);
            else
                uncompressed_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_R8G8_SNORM);
            decompress_bcn_block = bcdec_bc5;
            break;

        /* TODO: decompress BC6H and BC7 blocks. */


        default:
            FIXME("Unexpected compressed texture format %u.\n", desc->format);
            return E_NOTIMPL;
    }

    block_width_mask = desc->block_width - 1;
    block_height_mask = desc->block_height - 1;
    block_buf_row_pitch = desc->block_width * uncompressed_desc->bytes_per_pixel;
    uncompressed_row_pitch = size->width * uncompressed_desc->bytes_per_pixel;
    uncompressed_slice_pitch = uncompressed_row_pitch * size->height;
    if (!(uncompressed_mem = malloc(size->depth * uncompressed_slice_pitch)))
        return E_OUTOFMEMORY;

    /*
     * For compressed destination pixels, width/height will represent
     * the entire set of compressed blocks our destination rectangle touches.
     * If we're only updating a sub-area of any blocks, we need to decompress
     * the pixels outside of the sub-area.
     */
    if (is_dst)
    {
        SetRect(&aligned_rect, 0, 0, size->width, size->height);

        /*
         * If our destination covers the entire set of blocks, no
         * decompression needs to be done, just return the allocated memory.
         */
        if (EqualRect(&aligned_rect, &pixels->unaligned_rect))
            goto exit;
    }
    /*
     * For compressed source pixels, width/height will represent the size of
     * the unaligned rectangle. I.e, if we have an 8x8 source with an
     * unaligned rect of (2,2)-(6,6) our width/height will be 4.
     */
    else
    {
        SetRect(&aligned_rect, 0, 0, (pixels->unaligned_rect.right + block_width_mask) & ~block_width_mask,
                (pixels->unaligned_rect.bottom + block_height_mask) & ~block_height_mask);
    }

    TRACE("Decompressing pixels.\n");
    for (z = 0; z < size->depth; ++z)
    {
        const uint8_t *src_slice = &((const uint8_t *)pixels->data)[z * pixels->slice_pitch];
        uint8_t *dst_slice = &uncompressed_mem[z * uncompressed_slice_pitch];

        for (y = 0; y < aligned_rect.bottom; y += desc->block_height)
        {
            const uint8_t *src_ptr = &src_slice[(y / desc->block_height) * pixels->row_pitch];

            for (x = 0; x < aligned_rect.right; x += desc->block_width)
            {
                struct volume dst_block_size;
                RECT src_rect, dst_rect;
                uint8_t *dst_ptr;

                SetRect(&src_rect, x, y, x + desc->block_width, y + desc->block_height);
                IntersectRect(&src_rect, &src_rect, &pixels->unaligned_rect);
                dst_rect = src_rect;
                OffsetRect(&dst_rect, -pixels->unaligned_rect.left, -pixels->unaligned_rect.top);

                set_volume_struct(&dst_block_size, dst_rect.right - dst_rect.left, dst_rect.bottom - dst_rect.top, 1);
                dst_ptr = &dst_slice[(dst_rect.top * uncompressed_row_pitch)];
                dst_ptr += dst_rect.left * uncompressed_desc->bytes_per_pixel;

                if (dst_block_size.width != desc->block_width || dst_block_size.height != desc->block_height)
                {
                    if (!is_dst)
                    {
                        unsigned int block_buf_offset;

                        decompress_bcn_block(src_ptr, block_buf, block_buf_row_pitch);
                        block_buf_offset = (src_rect.top - y) * block_buf_row_pitch;
                        block_buf_offset += uncompressed_desc->bytes_per_pixel * (src_rect.left - x);
                        copy_pixels(&block_buf[block_buf_offset], block_buf_row_pitch, 0, dst_ptr,
                                uncompressed_row_pitch, 0, &dst_block_size, uncompressed_desc);
                    }
                    /*
                     * If this is the destination, we can just copy the whole
                     * block. It will be partially overwritten later.
                     */
                    else
                    {
                        dst_ptr = &dst_slice[y * uncompressed_row_pitch + x * uncompressed_desc->bytes_per_pixel];
                        decompress_bcn_block(src_ptr, dst_ptr, uncompressed_row_pitch);
                    }

                }
                /* Full block copy. */
                else if (!is_dst)
                {
                    decompress_bcn_block(src_ptr, dst_ptr, uncompressed_row_pitch);
                }
                src_ptr += desc->block_byte_count;
            }
        }
    }

exit:
    *out_memory = uncompressed_mem;
    *out_row_pitch = uncompressed_row_pitch;
    *out_slice_pitch = uncompressed_slice_pitch;
    *out_desc = uncompressed_desc;

    return S_OK;
}

static HRESULT d3dx_pixels_unpack_index(struct d3dx_pixels *pixels, const struct pixel_format_desc *desc,
        void **out_memory, uint32_t *out_row_pitch, uint32_t *out_slice_pitch, const struct pixel_format_desc **out_desc)
{
    uint32_t x, y, z, unpacked_slice_pitch, unpacked_row_pitch;
    const struct pixel_format_desc *unpacked_desc = NULL;
    const struct volume *size = &pixels->size;
    uint8_t *unpacked_mem;
    uint8_t mask, shift;

    switch (desc->format)
    {
        case D3DX_PIXEL_FORMAT_P1_UINT:
        case D3DX_PIXEL_FORMAT_P2_UINT:
        case D3DX_PIXEL_FORMAT_P4_UINT:
            unpacked_desc = get_d3dx_pixel_format_info(D3DX_PIXEL_FORMAT_P8_UINT);
            break;

        default:
            FIXME("Unexpected format %u.\n", desc->format);
            return E_NOTIMPL;
    }

    unpacked_row_pitch = size->width * unpacked_desc->bytes_per_pixel;
    unpacked_slice_pitch = unpacked_row_pitch * size->height;
    if (!(unpacked_mem = malloc(size->depth * unpacked_slice_pitch)))
        return E_OUTOFMEMORY;

    shift = 8 / desc->block_width;
    mask = (1u << shift) - 1;

    TRACE("Unpacking pixels.\n");
    for (z = 0; z < size->depth; ++z)
    {
        const uint8_t *slice_data = (const uint8_t *)pixels->data + (pixels->slice_pitch * z);

        for (y = 0; y < size->height; ++y)
        {
            uint8_t *ptr = &unpacked_mem[(z * unpacked_slice_pitch) + (y * unpacked_row_pitch)];
            const uint8_t *row_data = slice_data + (pixels->row_pitch * y);

            for (x = 0; x < size->width; x += desc->block_width)
            {
                const uint8_t packed_data = *row_data;
                unsigned int i;

                for (i = 0; i < desc->block_width; ++i)
                {
                    const uint8_t cur_shift = ((desc->block_width - 1) - i) * shift;

                    if (x + i >= size->width)
                        break;
                    ptr[i] = (packed_data >> cur_shift) & mask;
                }
                ptr += unpacked_desc->bytes_per_pixel * desc->block_width;
                row_data++;
            }
        }
    }

    *out_memory = unpacked_mem;
    *out_row_pitch = unpacked_row_pitch;
    *out_slice_pitch = unpacked_slice_pitch;
    *out_desc = unpacked_desc;

    return S_OK;
}

static void d3dx_compress_block(enum d3dx_pixel_format_id fmt, uint8_t *block_buf, void *dst_buf)
{
    switch (fmt)
    {
        case D3DX_PIXEL_FORMAT_DXT1_UNORM:
            stb_compress_dxt_block(dst_buf, block_buf, FALSE, 0);
            break;

        case D3DX_PIXEL_FORMAT_DXT2_UNORM:
        case D3DX_PIXEL_FORMAT_DXT3_UNORM:
        {
            uint8_t *dst_data_offset = dst_buf;
            unsigned int y;

            /* STB doesn't do DXT2/DXT3, we'll do the alpha part ourselves. */
            for (y = 0; y < 4; ++y)
            {
                uint8_t *tmp_row = &block_buf[y * 4 * 4];

                dst_data_offset[0]  = (tmp_row[7] & 0xf0);
                dst_data_offset[0] |= (tmp_row[3] >> 4);
                dst_data_offset[1]  = (tmp_row[15] & 0xf0);
                dst_data_offset[1] |= (tmp_row[11] >> 4);

                /*
                 * Set all alpha values to 0xff so they aren't considered during
                 * compression. This modifies the source data being passed in.
                 */
                tmp_row[3] = tmp_row[7] = tmp_row[11] = tmp_row[15] = 0xff;
                dst_data_offset += 2;
            }
            stb_compress_dxt_block(dst_data_offset, block_buf, FALSE, 0);
            break;
        }

        case D3DX_PIXEL_FORMAT_DXT4_UNORM:
        case D3DX_PIXEL_FORMAT_DXT5_UNORM:
            stb_compress_dxt_block(dst_buf, block_buf, TRUE, 0);
            break;

        case D3DX_PIXEL_FORMAT_BC4_UNORM:
        case D3DX_PIXEL_FORMAT_BC4_SNORM:
            stb_compress_bc4_block(dst_buf, block_buf);
            break;

        case D3DX_PIXEL_FORMAT_BC5_UNORM:
        case D3DX_PIXEL_FORMAT_BC5_SNORM:
            stb_compress_bc5_block(dst_buf, block_buf);
            break;

        default:
            assert(0);
            break;
    }
}

/*
 * Source data passed into this function is potentially modified (currently
 * only in the case of DXT2/DXT3). As of now we only pass temporary buffers
 * into this function, but this should be taken to account if used elsewhere
 * outside of d3dx_load_pixels_from_pixels() in the future.
 */
static HRESULT d3dx_pixels_compress(struct d3dx_pixels *src_pixels,
        const struct pixel_format_desc *src_desc, struct d3dx_pixels *dst_pixels,
        const struct pixel_format_desc *dst_desc)
{
    unsigned int x, y, z, block_buf_row_pitch;
    uint8_t block_buf[64];

    switch (dst_desc->format)
    {
        case D3DX_PIXEL_FORMAT_DXT1_UNORM:
        case D3DX_PIXEL_FORMAT_DXT2_UNORM:
        case D3DX_PIXEL_FORMAT_DXT3_UNORM:
        case D3DX_PIXEL_FORMAT_DXT4_UNORM:
        case D3DX_PIXEL_FORMAT_DXT5_UNORM:
            assert(src_desc->format == D3DX_PIXEL_FORMAT_R8G8B8A8_UNORM);
            break;

        case D3DX_PIXEL_FORMAT_BC4_UNORM:
            assert(src_desc->format == D3DX_PIXEL_FORMAT_R8_UNORM);
            break;

        case D3DX_PIXEL_FORMAT_BC4_SNORM:
            assert(src_desc->format == D3DX_PIXEL_FORMAT_R8_SNORM);
            break;

        case D3DX_PIXEL_FORMAT_BC5_UNORM:
            assert(src_desc->format == D3DX_PIXEL_FORMAT_R8G8_UNORM);
            break;

        case D3DX_PIXEL_FORMAT_BC5_SNORM:
            assert(src_desc->format == D3DX_PIXEL_FORMAT_R8G8_SNORM);
            break;

        default:
            FIXME("Unexpected compressed texture format %u.\n", dst_desc->format);
            return E_NOTIMPL;
    }

    TRACE("Compressing pixels.\n");
    block_buf_row_pitch = src_desc->bytes_per_pixel * dst_desc->block_width;
    for (z = 0; z < src_pixels->size.depth; ++z)
    {
        const uint8_t *src_slice = &((const uint8_t *)src_pixels->data)[z * src_pixels->slice_pitch];
        uint8_t *dst_slice = &((uint8_t *)dst_pixels->data)[z * dst_pixels->slice_pitch];

        for (y = 0; y < src_pixels->size.height; y += dst_desc->block_height)
        {
            const unsigned int tmp_src_height = min(dst_desc->block_height, src_pixels->size.height - y);
            uint8_t *dst_ptr = &dst_slice[(y / dst_desc->block_height) * dst_pixels->row_pitch];
            const uint8_t *src_ptr = &src_slice[y * src_pixels->row_pitch];

            for (x = 0; x < src_pixels->size.width; x += dst_desc->block_width)
            {
                const unsigned int tmp_src_width = min(dst_desc->block_width, src_pixels->size.width - x);
                struct volume block_buf_size = { tmp_src_width, tmp_src_height, 1 };

                if (tmp_src_width != dst_desc->block_width || tmp_src_height != dst_desc->block_height)
                    memset(block_buf, 0, sizeof(block_buf));
                copy_pixels(src_ptr, src_pixels->row_pitch, src_pixels->slice_pitch, block_buf, block_buf_row_pitch, 0,
                        &block_buf_size, src_desc);
                d3dx_compress_block(dst_desc->format, block_buf, dst_ptr);
                src_ptr += (src_desc->bytes_per_pixel * dst_desc->block_width);
                dst_ptr += dst_desc->block_byte_count;
            }
        }
    }

    return S_OK;
}

HRESULT d3dx_pixels_init(const void *data, uint32_t row_pitch, uint32_t slice_pitch,
        const PALETTEENTRY *palette, enum d3dx_pixel_format_id format, uint32_t left, uint32_t top, uint32_t right,
        uint32_t bottom, uint32_t front, uint32_t back, struct d3dx_pixels *pixels)
{
    const struct pixel_format_desc *fmt_desc = get_d3dx_pixel_format_info(format);
    const BYTE *ptr = data;
    RECT unaligned_rect;

    memset(pixels, 0, sizeof(*pixels));
    if (is_unknown_format(fmt_desc))
    {
        FIXME("Unsupported format %#x.\n", format);
        return E_NOTIMPL;
    }

    ptr += front * slice_pitch;
    ptr += (top / fmt_desc->block_height) * row_pitch;
    ptr += (left / fmt_desc->block_width) * fmt_desc->block_byte_count;

    if (is_compressed_format(fmt_desc))
    {
        uint32_t left_aligned, top_aligned;

        top_aligned = top & ~(fmt_desc->block_height - 1);
        left_aligned = left & ~(fmt_desc->block_width - 1);
        SetRect(&unaligned_rect, left, top, right, bottom);
        OffsetRect(&unaligned_rect, -left_aligned, -top_aligned);
    }
    else
    {
        SetRect(&unaligned_rect, 0, 0, (right - left), (bottom - top));
    }

    if (!slice_pitch)
        slice_pitch = row_pitch * (bottom - top);
    set_d3dx_pixels(pixels, ptr, row_pitch, slice_pitch, palette, (right - left), (bottom - top), (back - front),
            &unaligned_rect);

    return S_OK;
}

static const char *debug_d3dx_pixels(struct d3dx_pixels *pixels)
{
    if (!pixels)
        return "(null)";
    return wine_dbg_sprintf("(data %p, row_pitch %d, slice_pitch %d, palette %p, width %d, height %d, depth %d, "
            "unaligned_rect %s)", pixels->data, pixels->row_pitch, pixels->slice_pitch, pixels->palette,
            pixels->size.width, pixels->size.height, pixels->size.depth, wine_dbgstr_rect(&pixels->unaligned_rect));
}

/* ck_desc is the format whose precision the color key is matched with. */
static HRESULT d3dx_load_pixels(struct d3dx_pixels *dst_pixels, const struct pixel_format_desc *dst_desc,
        struct d3dx_pixels *src_pixels, const struct pixel_format_desc *src_desc, uint32_t filter_flags,
        uint32_t color_key, const struct pixel_format_desc *ck_desc)
{
    struct volume src_size, dst_size, dst_size_aligned;
    const struct d3dx_color_key *d3dx_ck = NULL;
    struct d3dx_color_key d3dx_color_key;
    uint32_t conv_flags;
    HRESULT hr = S_OK;

    TRACE("dst_pixels %s, dst_desc %p, src_pixels %s, src_desc %p, filter_flags %#x, color_key %#x.\n",
            debug_d3dx_pixels(dst_pixels), dst_desc, debug_d3dx_pixels(src_pixels), src_desc,
            filter_flags, color_key);

    if (src_desc->flags & FMT_FLAG_PM_ALPHA)
        filter_flags |= D3DX_FILTER_PMA_IN;

    if (dst_desc->flags & FMT_FLAG_PM_ALPHA)
        filter_flags |= D3DX_FILTER_PMA_OUT;

    if (src_desc->flags & FMT_FLAG_SRGB)
        filter_flags |= D3DX_FILTER_SRGB_IN;

    if (dst_desc->flags & FMT_FLAG_SRGB)
        filter_flags |= D3DX_FILTER_SRGB_OUT;

    conv_flags = d3dx_conv_flags_from_filter(filter_flags);
    if (is_compressed_format(src_desc))
        set_volume_struct(&src_size, (src_pixels->unaligned_rect.right - src_pixels->unaligned_rect.left),
                (src_pixels->unaligned_rect.bottom - src_pixels->unaligned_rect.top), src_pixels->size.depth);
    else
        src_size = src_pixels->size;

    dst_size_aligned = dst_pixels->size;
    if (is_compressed_format(dst_desc))
        set_volume_struct(&dst_size, (dst_pixels->unaligned_rect.right - dst_pixels->unaligned_rect.left),
                (dst_pixels->unaligned_rect.bottom - dst_pixels->unaligned_rect.top), dst_pixels->size.depth);
    else
        dst_size = dst_size_aligned;

    /* Everything matches, simply copy the pixels. */
    if (src_desc->format == dst_desc->format
            && (dst_size.width == src_size.width && !(dst_size.width % dst_desc->block_width))
            && (dst_size.height == src_size.height && !(dst_size.height % dst_desc->block_height))
            && (dst_size.depth == src_size.depth)
            && color_key == 0
            && !conv_flags
            && !(src_pixels->unaligned_rect.left & (src_desc->block_width - 1))
            && !(src_pixels->unaligned_rect.top & (src_desc->block_height - 1))
            && !(dst_pixels->unaligned_rect.left & (dst_desc->block_width - 1))
            && !(dst_pixels->unaligned_rect.top & (dst_desc->block_height - 1)))
    {
        TRACE("Simple copy.\n");
        copy_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, (void *)dst_pixels->data,
                dst_pixels->row_pitch, dst_pixels->slice_pitch, &src_size, src_desc);
        return S_OK;
    }

    /* Stretching or format conversion. */
    if (!is_conversion_from_supported(src_desc)
            || !is_conversion_to_supported(dst_desc))
    {
        FIXME("Unsupported format conversion %#x -> %#x.\n", src_desc->format, dst_desc->format);
        return E_NOTIMPL;
    }

    /*
     * Check to see if we potentially need to change to linear or triangle
     * filtering.
     */
    if ((filter_flags & 0xf) == D3DX_FILTER_BOX)
    {
        if (d3dx_size_is_half(&src_size, &dst_size))
            filter_flags = !d3dx_size_is_pow2(&src_size) ? ((filter_flags & ~0xf) | D3DX_FILTER_LINEAR) : filter_flags;
        else
            filter_flags = (filter_flags & ~0xf) | D3DX_FILTER_TRIANGLE;
    }

    if (is_index_format(src_desc) && (src_desc->block_width > 1))
    {
        uint32_t unpacked_row_pitch, unpacked_slice_pitch;
        const struct pixel_format_desc *unpacked_desc;
        void *unpacked_mem = NULL;

        hr = d3dx_pixels_unpack_index(src_pixels, src_desc, &unpacked_mem, &unpacked_row_pitch,
                &unpacked_slice_pitch, &unpacked_desc);
        if (SUCCEEDED(hr))
        {
            struct d3dx_pixels unpacked_pixels;

            d3dx_pixels_init(unpacked_mem, unpacked_row_pitch, unpacked_slice_pitch, src_pixels->palette,
                    unpacked_desc->format, 0, 0, src_pixels->size.width, src_pixels->size.height,
                    0, src_pixels->size.depth, &unpacked_pixels);

            hr = d3dx_load_pixels(dst_pixels, dst_desc, &unpacked_pixels, unpacked_desc,
                    filter_flags, color_key, unpacked_desc);
        }
        free(unpacked_mem);
        goto exit;
    }

    /*
     * If the source is a compressed image, we need to decompress it first
     * before doing any modifications.
     */
    if (is_compressed_format(src_desc))
    {
        uint32_t uncompressed_row_pitch, uncompressed_slice_pitch;
        const struct pixel_format_desc *uncompressed_desc;
        void *uncompressed_mem = NULL;

        hr = d3dx_pixels_decompress(src_pixels, src_desc, FALSE, &uncompressed_mem, &uncompressed_row_pitch,
                &uncompressed_slice_pitch, &uncompressed_desc);
        if (SUCCEEDED(hr))
        {
            struct d3dx_pixels uncompressed_pixels;

            d3dx_pixels_init(uncompressed_mem, uncompressed_row_pitch, uncompressed_slice_pitch, NULL,
                    uncompressed_desc->format, 0, 0, src_pixels->size.width, src_pixels->size.height,
                    0, src_pixels->size.depth, &uncompressed_pixels);

            if (sizeof(void *) == 4 && color_key)
            {
                TRACE("Clearing color key value on compressed source pixels.\n");
                color_key = 0;
            }
            hr = d3dx_load_pixels(dst_pixels, dst_desc, &uncompressed_pixels, uncompressed_desc,
                    filter_flags, color_key, src_desc);
        }
        free(uncompressed_mem);
        goto exit;
    }

    /* Same as the above, need to decompress the destination prior to modifying. */
    if (is_compressed_format(dst_desc))
    {
        uint32_t uncompressed_row_pitch, uncompressed_slice_pitch;
        const struct pixel_format_desc *uncompressed_desc;
        struct d3dx_pixels uncompressed_pixels;
        void *uncompressed_mem = NULL;

        hr = d3dx_pixels_decompress(dst_pixels, dst_desc, TRUE, &uncompressed_mem, &uncompressed_row_pitch,
                &uncompressed_slice_pitch, &uncompressed_desc);
        if (FAILED(hr))
            goto exit;

        d3dx_pixels_init(uncompressed_mem, uncompressed_row_pitch, uncompressed_slice_pitch, NULL,
                uncompressed_desc->format, dst_pixels->unaligned_rect.left, dst_pixels->unaligned_rect.top,
                dst_pixels->unaligned_rect.right, dst_pixels->unaligned_rect.bottom, 0, dst_pixels->size.depth,
                &uncompressed_pixels);

        hr = d3dx_load_pixels(&uncompressed_pixels, uncompressed_desc, src_pixels, src_desc, filter_flags,
                color_key, ck_desc);
        if (SUCCEEDED(hr))
        {
            d3dx_pixels_init(uncompressed_mem, uncompressed_row_pitch, uncompressed_slice_pitch, NULL,
                    uncompressed_desc->format, 0, 0, dst_size_aligned.width, dst_size_aligned.height, 0,
                    dst_pixels->size.depth, &uncompressed_pixels);

            hr = d3dx_pixels_compress(&uncompressed_pixels, uncompressed_desc, dst_pixels, dst_desc);
            if (FAILED(hr))
                WARN("Failed to compress pixels, hr %#lx.\n", hr);
        }
        free(uncompressed_mem);
        goto exit;
    }

    if (color_key)
    {
        d3dx_init_color_key(ck_desc, color_key, &d3dx_color_key);
        d3dx_ck = &d3dx_color_key;
    }

    if ((filter_flags & 0xf) == D3DX_FILTER_NONE)
    {
        convert_argb_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, &src_size, src_desc,
                (BYTE *)dst_pixels->data, dst_pixels->row_pitch, dst_pixels->slice_pitch, &dst_size, dst_desc,
                d3dx_ck, src_pixels->palette, conv_flags);
    }
    else if ((filter_flags & 0xf) == D3DX_FILTER_BOX)
    {
        box_filter_argb_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, &src_size,
                src_desc, (BYTE *)dst_pixels->data, dst_pixels->row_pitch, dst_pixels->slice_pitch, &dst_size,
                dst_desc, d3dx_ck, src_pixels->palette, conv_flags);
    }
    else if (((filter_flags & 0xf) == D3DX_FILTER_LINEAR || (filter_flags & 0xf) == D3DX_FILTER_TRIANGLE)
            && (src_size.width != dst_size.width || src_size.height != dst_size.height
            || src_size.depth != dst_size.depth))
    {
        /* FIXME: a few results exactly halfway between two values round the other way. */
        hr = resample_argb_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, &src_size,
                src_desc, (BYTE *)dst_pixels->data, dst_pixels->row_pitch, dst_pixels->slice_pitch, &dst_size,
                dst_desc, d3dx_ck, src_pixels->palette, conv_flags, filter_flags);
    }
    else if ((filter_flags & 0xf) != D3DX_FILTER_POINT)
    {
        convert_argb_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, &src_size, src_desc,
                (BYTE *)dst_pixels->data, dst_pixels->row_pitch, dst_pixels->slice_pitch, &dst_size, dst_desc,
                d3dx_ck, src_pixels->palette, conv_flags);
    }
    else
    {
        point_filter_argb_pixels(src_pixels->data, src_pixels->row_pitch, src_pixels->slice_pitch, &src_size,
                src_desc, (BYTE *)dst_pixels->data, dst_pixels->row_pitch, dst_pixels->slice_pitch, &dst_size,
                dst_desc, d3dx_ck, src_pixels->palette, conv_flags);
    }

exit:
    if (FAILED(hr))
        WARN("Failed to load pixels, hr %#lx.\n", hr);
    return hr;
}

HRESULT d3dx_load_pixels_from_pixels(struct d3dx_pixels *dst_pixels,
       const struct pixel_format_desc *dst_desc, struct d3dx_pixels *src_pixels,
       const struct pixel_format_desc *src_desc, uint32_t filter_flags, uint32_t color_key)
{
    return d3dx_load_pixels(dst_pixels, dst_desc, src_pixels, src_desc, filter_flags, color_key, src_desc);
}

void get_aligned_rect(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, uint32_t width, uint32_t height,
        const struct pixel_format_desc *fmt_desc, RECT *aligned_rect)
{
    SetRect(aligned_rect, left, top, right, bottom);
    if (aligned_rect->left & (fmt_desc->block_width - 1))
        aligned_rect->left = aligned_rect->left & ~(fmt_desc->block_width - 1);
    if (aligned_rect->top & (fmt_desc->block_height - 1))
        aligned_rect->top = aligned_rect->top & ~(fmt_desc->block_height - 1);
    if (aligned_rect->right & (fmt_desc->block_width - 1) && aligned_rect->right != width)
        aligned_rect->right = min((aligned_rect->right + fmt_desc->block_width - 1)
                & ~(fmt_desc->block_width - 1), width);
    if (aligned_rect->bottom & (fmt_desc->block_height - 1) && aligned_rect->bottom != height)
        aligned_rect->bottom = min((aligned_rect->bottom + fmt_desc->block_height - 1)
                & ~(fmt_desc->block_height - 1), height);
}

HRESULT d3dx_create_subresource_data_for_texture(uint32_t width, uint32_t height, uint32_t depth,
        uint32_t mip_levels, uint32_t layer_count, const struct pixel_format_desc *fmt_desc,
        struct d3dx_subresource_data **out_sub_rsrc_data)
{
    struct d3dx_subresource_data *sub_rsrcs = NULL;
    uint8_t *sub_rsrc_data = NULL, *pixels_ptr;
    uint32_t pixels_size, pixels_offset;
    unsigned int i, j;
    HRESULT hr = S_OK;

    *out_sub_rsrc_data = NULL;
    pixels_offset = sizeof(*sub_rsrcs) * mip_levels * layer_count;
    pixels_size = d3dx_calculate_layer_pixels_size(fmt_desc->format, width, height, depth, mip_levels) * layer_count;
    if (!(sub_rsrc_data = malloc(pixels_size + pixels_offset)))
        return E_OUTOFMEMORY;

    sub_rsrcs = (struct d3dx_subresource_data *)sub_rsrc_data;
    pixels_ptr = sub_rsrc_data + pixels_offset;
    for (i = 0; i < layer_count; ++i)
    {
        struct volume size = { width, height, depth };

        for (j = 0; j < mip_levels; ++j)
        {
            uint32_t row_pitch, slice_pitch;

            hr = d3dx_calculate_pixels_size(fmt_desc->format, size.width, size.height, &row_pitch, &slice_pitch);
            if (FAILED(hr))
                goto exit;

            sub_rsrcs[i * mip_levels + j].data = pixels_ptr;
            sub_rsrcs[i * mip_levels + j].row_pitch = row_pitch;
            sub_rsrcs[i * mip_levels + j].slice_pitch = slice_pitch;

            pixels_ptr += slice_pitch * size.depth;
            d3dx_get_next_mip_level_size(&size);
        }
    }

    *out_sub_rsrc_data = sub_rsrcs;
    sub_rsrc_data = NULL;

exit:
    free(sub_rsrc_data);
    return hr;
}

/*
 * File/resource loading helper functions.
 */
HRESULT d3dx_load_file(const WCHAR *path, void **data, uint32_t *size)
{
    DWORD read_len;
    HANDLE file;
    BOOL ret;

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return ERROR_FILE_NOT_FOUND;

    *size = GetFileSize(file, NULL);
    *data = malloc(*size);
    if (!*data)
    {
        CloseHandle(file);
        return E_OUTOFMEMORY;
    }

    ret = ReadFile(file, *data, *size, &read_len, NULL);
    CloseHandle(file);
    if (!ret || read_len != *size)
    {
        WARN("Failed to read file contents.\n");
        free(*data);
        return E_FAIL;
    }

    return S_OK;
}

HRESULT d3dx_load_resource_init_a(HMODULE module, const char *resource, HRSRC *rsrc)
{
    if (!(*rsrc = FindResourceA(module, resource, (const char *)RT_RCDATA)))
        *rsrc = FindResourceA(module, resource, (const char *)RT_BITMAP);
    if (!*rsrc)
    {
        WARN("Failed to find resource.\n");
        return D3DXERR_INVALIDDATA;
    }
    return S_OK;
}

HRESULT d3dx_load_resource_init_w(HMODULE module, const WCHAR *resource, HRSRC *rsrc)
{
    if (!(*rsrc = FindResourceW(module, resource, (const WCHAR *)RT_RCDATA)))
        *rsrc = FindResourceW(module, resource, (const WCHAR *)RT_BITMAP);
    if (!*rsrc)
    {
        WARN("Failed to find resource.\n");
        return D3DXERR_INVALIDDATA;
    }
    return S_OK;
}

HRESULT d3dx_load_resource(HMODULE module, HRSRC rsrc, void **data, uint32_t *size)
{
    HGLOBAL hglobal;

    if (!(*size = SizeofResource(module, rsrc)))
        return D3DXERR_INVALIDDATA;
    if (!(hglobal = LoadResource(module, rsrc)))
        return D3DXERR_INVALIDDATA;
    if (!(*data = LockResource(hglobal)))
        return D3DXERR_INVALIDDATA;
    return S_OK;
}

HRESULT d3dx_load_resource_a(HMODULE module, const char *resource, void **data, uint32_t *size)
{
    HRESULT hr;
    HRSRC rsrc;

    if (FAILED((hr = d3dx_load_resource_init_a(module, resource, &rsrc))))
        return hr;
    return d3dx_load_resource(module, rsrc, data, size);
}

HRESULT d3dx_load_resource_w(HMODULE module, const WCHAR *resource, void **data, uint32_t *size)
{
    HRESULT hr;
    HRSRC rsrc;

    if ((FAILED(hr = d3dx_load_resource_init_w(module, resource, &rsrc))))
        return hr;
    return d3dx_load_resource(module, rsrc, data, size);
}
