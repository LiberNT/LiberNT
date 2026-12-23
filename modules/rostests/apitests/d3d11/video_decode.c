/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 11 video decoder profiles, creation and H.264 frame decoding
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11_4.h>
#include <dxva.h>
#include <wine/test.h>
#include "../include/h264_idr.h"

static const GUID H264Profile = { 0x1b81be68, 0xa0c7, 0x11d3, { 0xb9, 0x84, 0x00, 0xc0, 0x4f, 0x2e, 0x73, 0xc5 } };
static const GUID Vp9Profile0 = { 0x463707f8, 0xa1d0, 0x4585, { 0x87, 0x6d, 0x83, 0xaa, 0x6d, 0x60, 0xb8, 0x9e } };
static const GUID Av1Profile0 = { 0xb8be4ccb, 0xcf53, 0x46ba, { 0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a } };

/* One 128x128 VP9 profile 0 key frame: one tile, loop filter level 11, base_q_idx 145, compressed header of 27 bytes. */
static const BYTE Vp9KeyFrame[] =
{
    0x82, 0x49, 0x83, 0x42, 0x00, 0x07, 0xf0, 0x07, 0xf6, 0x16, 0x38, 0x24, 0x1c, 0x19, 0x22, 0x00,
    0x01, 0xb0, 0x7f, 0xd9, 0xdb, 0xb8, 0xbf, 0xc2, 0xf8, 0xa6, 0x1c, 0xec, 0xd8, 0x24, 0x7b, 0xff,
    0x9b, 0xfb, 0x7e, 0x55, 0xef, 0x39, 0x5c, 0x14, 0x0c, 0xfc, 0x80, 0x00, 0x00, 0x7f, 0x90, 0xdf,
    0x2c, 0xa6, 0x7b, 0xea, 0x87, 0xfb, 0xf7, 0xa4, 0x72, 0x0f, 0x73, 0x01, 0x4f, 0xf2, 0x27, 0x5f,
    0x85, 0x00, 0xbb, 0xc6, 0xe5, 0x3a, 0x12, 0xf7, 0x2f, 0xea, 0x9e, 0x3a, 0x63, 0x19, 0x56, 0x86,
    0xa8, 0x3f, 0xd9, 0x3a, 0xd2, 0x52, 0x59, 0x7e, 0xb3, 0x95, 0xf8, 0x63, 0x18, 0x91, 0x75, 0xc5,
    0xe6, 0x55, 0xf0, 0x03, 0xfb, 0x7e, 0xbf, 0xde, 0x7e, 0x82, 0x19, 0xe8, 0x1f, 0xd2, 0xf0, 0x0f,
    0x66, 0x1f, 0x52, 0x19, 0x8a, 0x35, 0x2c, 0x81, 0xfa, 0x93, 0xc8, 0xe3, 0xcc, 0xea, 0xd1, 0x1c,
    0xad, 0x31, 0x0f, 0xc6, 0x9c, 0x67, 0x8d, 0x7d, 0x69, 0x97, 0xe5, 0x1c, 0x44, 0xff, 0x07, 0xc0,
    0x74, 0xe3, 0x40, 0xba, 0xd8, 0x69, 0xb0, 0x36, 0xc9, 0x7e, 0xf2, 0xc2, 0x1f, 0xf8, 0x8d, 0x23,
    0xdb, 0x9f, 0x5c, 0x0a, 0x0b, 0x11, 0x2f, 0xf2, 0x0b, 0x53, 0x90, 0xde, 0x14, 0x9c, 0x13, 0x15,
    0x2d, 0x51, 0xcc, 0x97, 0x61, 0xaa, 0xed, 0x59, 0xfd, 0x22, 0x52, 0x46, 0x4e, 0xd6, 0x66, 0x16,
    0xac, 0xc3, 0xee, 0x3e, 0x54, 0x4e, 0x90, 0x07, 0xdd, 0x9c, 0x91, 0x93, 0x1e, 0xc6, 0x3f, 0xaa,
    0x45, 0x79, 0xb8, 0xb0, 0x4f, 0x88, 0xa1, 0x5b, 0x54, 0x34, 0xde, 0x13, 0xd5, 0x68, 0xad, 0xcb,
    0x43, 0xbf, 0xf4, 0x4e, 0x86, 0xca, 0x5c, 0x04, 0x7e, 0xc5, 0xf1, 0x42, 0x40, 0xa4, 0xfd, 0x1d,
    0x2a, 0x2f, 0x07, 0x01, 0xf6, 0x05, 0xfc, 0x31, 0x98, 0x40, 0xc6, 0xf2, 0x86, 0x79, 0xf1, 0x7c,
    0x5e, 0x57, 0xcc, 0x7e, 0xe6, 0x08, 0x98, 0x09, 0x82, 0x19, 0x00, 0x6a, 0xea, 0x27, 0xce, 0xf7,
    0x15, 0xb2, 0x4b, 0xfb, 0xf7, 0x5b, 0x42, 0xcd, 0x75, 0x64, 0x7a, 0x75, 0x46, 0x62, 0x43, 0xf2,
    0x86, 0x34, 0xb3, 0xe2, 0x41, 0xab, 0xf0, 0x28, 0xda, 0xd4, 0xbf, 0xd7, 0xae, 0x3d, 0x27, 0xd3,
    0xd1, 0x09, 0xd5, 0xf8, 0x1f, 0xda, 0xbd, 0xf4, 0x42, 0x27, 0x8a, 0x98, 0xee, 0x83, 0x1f, 0x0c,
    0x7a, 0xf1, 0x7e, 0x47, 0x9b, 0x3e, 0x7d, 0x69, 0x8c, 0xcb, 0x62, 0x93, 0x6a, 0x74, 0x8e, 0x87,
    0x79, 0xb1, 0x99, 0xce, 0xc0, 0x77, 0x5d, 0xdf, 0xf7, 0x3b, 0xd8, 0x54, 0x89, 0xf4, 0x03, 0x96,
    0x1d, 0xa1, 0xfb, 0xe1, 0x6e, 0x1a, 0xa4, 0x6a, 0x7f, 0xd5, 0xe6, 0x8f, 0x49, 0xc7, 0x5b, 0x11,
    0x0e, 0x33, 0x1a, 0x69, 0x14, 0xf2, 0x16, 0x47, 0x25, 0x3d, 0x6a, 0x55, 0x40, 0xb9, 0xa6, 0xd2,
    0x81, 0x75, 0x23, 0x6b, 0xd1, 0x46, 0x73, 0x31, 0x00, 0x9e, 0x94, 0xba, 0x83, 0xe7, 0x72, 0x6f,
    0xfb, 0x4c, 0x75, 0xae, 0xb2, 0xa0, 0xd7, 0x07, 0x71, 0x30, 0x72, 0x0d, 0x07, 0x34, 0xb8, 0x2f,
    0xc1, 0xb4, 0xa2, 0x55, 0x81, 0x57, 0xb3, 0x38, 0x8c, 0x2d, 0x72, 0xb9, 0x70, 0x21, 0x36, 0x8f,
    0x5e, 0xb8, 0x37, 0x8e, 0x7b, 0x9c, 0xce, 0xee, 0x33, 0x39, 0xfb, 0x5a, 0x63, 0x6b, 0x2b, 0xde,
    0xa6, 0xea, 0x15, 0x24, 0x9d, 0x05, 0x39, 0x51, 0xfb, 0x9b, 0x45, 0x60, 0x34, 0x0b, 0x6b, 0x3a,
    0x60, 0x82, 0x2b, 0x6f, 0xb3, 0x27, 0xed, 0xca, 0x2e, 0xad, 0x76, 0x73, 0x1c, 0xd4, 0x08, 0x3b,
    0x37, 0x91, 0xfe, 0x1c, 0xbd, 0x8a, 0x48, 0x70, 0x7d, 0x6c, 0x45, 0xe5, 0x19, 0x12, 0x8b, 0x12,
    0xf4, 0x5e, 0xd0, 0x2f, 0x34, 0xe5, 0x21, 0xc9, 0x67, 0x2a, 0x2f, 0x9e, 0xd8, 0x73, 0xa7, 0x5b,
    0x7d, 0x54, 0xf4, 0xeb, 0x7e, 0x18, 0xb7, 0xeb, 0xf8, 0x62, 0xe9, 0x73, 0x0f, 0x1c, 0xf6, 0xab,
    0xee, 0x18, 0x93, 0x2b, 0x72, 0x39, 0xdb, 0xe3, 0x3b, 0x72, 0x5c, 0xd0, 0x2a, 0xaa, 0x1d, 0xca,
    0xf9, 0x9f, 0x75, 0x31, 0xca, 0xbf, 0x6c, 0x55, 0x0a, 0xe1, 0x45, 0x34, 0xe6, 0xb0, 0x36, 0xd0,
    0x79, 0xc3, 0x40, 0x0a, 0x92, 0x53, 0xc9, 0xa8, 0xfc, 0xe8, 0x07, 0x53, 0x70, 0x38, 0x01, 0x03,
    0xa9, 0x3d, 0x88, 0x32, 0x9d, 0x05, 0xb8, 0xe6, 0x95, 0x64, 0xc6, 0x1b, 0x0a, 0x03, 0xa6, 0x2c,
    0xc3, 0x65, 0x21, 0x33, 0x56, 0x4e, 0xed, 0xf5, 0x42, 0x00, 0x1d, 0x61, 0xf6, 0x7a, 0x9b, 0x47,
    0x6b, 0xf1, 0xba, 0x6b, 0x66, 0x5b, 0x9c, 0x37, 0x45, 0xec, 0x78, 0x27, 0x7e, 0x02, 0x5d, 0xfa,
    0xe9, 0x5a, 0x93, 0x51, 0x17, 0x6f, 0xd2, 0x10, 0x3a, 0x94, 0x3f, 0xf8, 0x29, 0xa8, 0xbe, 0xed,
    0x5d, 0x50, 0xfa, 0xad, 0x46, 0x20, 0x8d, 0x61, 0x94, 0xa2, 0x59, 0xfa, 0x2f, 0xa5, 0xa5, 0x51,
    0xe3, 0xeb, 0xf8, 0x74, 0x33, 0x6b, 0xae, 0xd0, 0x78, 0x34, 0x4f, 0xbd, 0x0e, 0x96, 0x47, 0x8b,
    0xbb, 0x18, 0x52, 0x25, 0xb9, 0xed, 0x41, 0xf1, 0x79, 0x94, 0xee, 0xbc, 0x24, 0x8c, 0x70, 0x2a,
    0x36, 0x8b, 0x50, 0x1f, 0x8d, 0x76, 0x72, 0xcd, 0x7a, 0x4a, 0x58, 0x2c, 0x2f, 0x1c, 0x10, 0x09,
    0x6f, 0x13, 0x00, 0x9a, 0xd5, 0x3c, 0xc1, 0x59, 0x12, 0xd8, 0x8b, 0xf9, 0x8e, 0x9b, 0x2e, 0xae,
    0x23, 0xbc, 0x3c, 0x33, 0xcd, 0x6e, 0xb7, 0xf9, 0x49, 0xfe, 0x30, 0xfa, 0x07, 0x1b, 0xd5, 0x7f,
    0x7a, 0xfd, 0xd6, 0x23, 0x94, 0x5f, 0x87, 0xe2, 0x0b, 0xa3, 0xd5, 0x83, 0x56, 0x80, 0xfe, 0x34,
    0xe4, 0x03, 0x91, 0x35, 0x44, 0x4c, 0x16, 0x45, 0xf9, 0xaa, 0x29, 0x2d, 0xae, 0xc6, 0x60, 0x14,
    0xfb, 0x5b, 0xd9, 0x3d, 0x01, 0x7d, 0xe2, 0x5f, 0x8d, 0xa9, 0x85, 0xf2, 0x7d, 0x2e, 0x85, 0x7f,
    0x25, 0x8f, 0x66, 0xb4, 0xa1, 0xef, 0xbc, 0x77, 0xd2, 0xa1, 0xe5, 0x7b, 0xc1, 0x72, 0x2b, 0x41,
    0x39, 0x73, 0x66, 0x47, 0x3f, 0x0c, 0x66, 0xb3, 0x86, 0xcd, 0x7b, 0x43, 0x55, 0x2a, 0x3d, 0xb3,
    0x75, 0x1d, 0xd2, 0xf0, 0xd2, 0xe4, 0x63, 0x7f, 0x75, 0x8d, 0x01, 0x8b, 0x6a, 0x9e, 0x02, 0x1d,
    0x01, 0xa1, 0xfb, 0x8b, 0xbc, 0xee, 0xff, 0xd8, 0x3d, 0xe9, 0xe1, 0x7f, 0xad, 0x40, 0x9a, 0xc7,
    0x48, 0xf1, 0xb5, 0x5c, 0xdc, 0x5b, 0x58, 0xc8, 0xea, 0x7a, 0x29, 0xfe, 0x46, 0x8a, 0x38, 0x71,
    0x5c, 0x4b, 0xd1, 0x83, 0x71, 0xab, 0x04, 0xd7, 0xb7, 0x18, 0x98, 0xe7, 0x29, 0xbe, 0xe7, 0xc7,
    0xdb, 0xd2, 0xba, 0x01, 0xc5, 0xea, 0xc5, 0xd6, 0xad, 0xc5, 0x20, 0x13, 0xbf, 0x89, 0xf0, 0x0a,
    0xbb, 0x5b, 0x8b, 0xed, 0xb9, 0x5e, 0x43, 0xf1, 0xd7, 0x8a, 0xff, 0xce, 0xdc, 0x0b, 0xd6, 0xb8,
    0x5c, 0x44, 0x81, 0x48, 0xbd, 0xe8, 0xe3, 0x3f, 0x25, 0x11, 0x03, 0xe3, 0xe7, 0x88, 0x8c, 0x03,
    0xed, 0xfb, 0x13, 0x8d, 0xd4, 0x7b, 0xac, 0xc1, 0x51, 0x48, 0x20, 0x20, 0x1c, 0xd8, 0xfc, 0xee,
    0x07, 0xaf, 0x35, 0xf3, 0x00, 0xde, 0xac, 0x5e, 0xe4, 0x3d, 0x05, 0x8f, 0x0a, 0x1b, 0x31, 0x70,
    0x99, 0x55, 0xdd, 0xa1, 0x73, 0xf0, 0x20, 0xc8, 0xa1, 0xaa, 0x57, 0x97, 0xed, 0xc4, 0x24, 0x74,
    0x17, 0x4f, 0x0d, 0x76, 0x9c, 0xbc, 0xa4, 0xab, 0xfe, 0xef, 0xbc, 0xb2, 0x8e, 0x7e, 0xa9, 0x2b,
    0xb7, 0x48, 0x90, 0x6a, 0x4d, 0x27, 0x4e, 0x83, 0x84, 0x53, 0x99, 0x82, 0xc8, 0xc2, 0x65, 0x53,
    0xe0, 0x18, 0xe8, 0xc2, 0x47, 0x7a, 0x99, 0xd6, 0x13, 0x99, 0x25, 0xaf, 0x9e, 0x45, 0x72, 0x36,
    0xec, 0x18, 0x50, 0x5b, 0xbc, 0xe6, 0x45, 0xe9, 0xd8, 0x8c, 0x01, 0x3b, 0x27, 0xd1, 0xf3, 0x64,
    0x2d, 0x02, 0xbb, 0xc3, 0x82, 0x09, 0x4e, 0x0a, 0x7a, 0x3b, 0x5b, 0xe5, 0x96, 0x7b, 0xf3, 0x03,
    0x0a, 0xef, 0xc2, 0x09, 0x04, 0xd8, 0x12, 0x3c, 0x79, 0x83, 0xcd, 0x77, 0x3d, 0xed, 0x90, 0x81,
    0x42, 0xee, 0x33, 0x2d, 0xf9, 0x4d, 0x50, 0xd5, 0xe8, 0x6e, 0x47, 0xd4, 0x12, 0x4b, 0x0b, 0xa4,
    0xa8, 0xf3, 0x67, 0x77, 0x33, 0x66, 0x50, 0xf2, 0x7e, 0xbb, 0xe5, 0x0a, 0x16, 0x1b, 0x32, 0x11,
    0x61, 0x79, 0x53, 0x41, 0xdb, 0x6d, 0x95, 0x23, 0x57, 0x8b, 0x0d, 0xad, 0x62, 0x48, 0x63, 0x78,
    0xb9, 0x3f, 0x59, 0xc3, 0x49, 0xd2, 0xc1, 0x9f, 0xbd, 0x5e, 0x6d, 0x57, 0xad, 0xa2, 0x99, 0xf9,
    0xe1, 0x01, 0x77, 0x5c, 0x89, 0x9c, 0x39, 0xc2, 0x3f, 0xbc, 0x3c, 0x62, 0xc9, 0x59, 0xe9, 0xcf,
    0x41, 0x50, 0x64, 0x43, 0x06, 0x05, 0xd9, 0x14, 0xac, 0x46, 0x3e, 0xc6, 0xac, 0x27, 0x90, 0xc8,
    0x1b, 0xf6, 0x39, 0x7f, 0x01, 0x3c, 0x86, 0x29, 0x4f, 0x78, 0x6e, 0x94, 0x12, 0x63, 0xbf, 0x42,
    0xee, 0x28, 0x9d, 0x9f, 0x96, 0x21, 0x1b, 0x23, 0x53, 0xf8, 0x11, 0x7e, 0x31, 0x98, 0xd0, 0x9d,
    0x14, 0x41, 0x30, 0x35, 0x3a, 0x07, 0x14, 0x30, 0xbe, 0xfb, 0x53, 0x82, 0x5a, 0x11, 0x89, 0x1b,
    0x15, 0xa7, 0x1e, 0xf1, 0x5d, 0x0d, 0x8b, 0xa1, 0x2e, 0xa8, 0xe7, 0x68, 0x17, 0x4f, 0x77, 0xb1,
    0xe0, 0xd9, 0x59, 0x44, 0x62, 0x25, 0x9c, 0xff, 0xb1, 0x00, 0x03, 0xe3, 0x18, 0xc3, 0xe2, 0xb8,
    0xd1, 0x01, 0x05, 0xad, 0x64, 0x49, 0x31, 0x44, 0x61, 0xcd, 0xb0, 0xbc, 0x3d, 0xb4, 0xf8, 0xfd,
    0xe9, 0xbf, 0xc1, 0x36, 0xe5, 0x0f, 0xac, 0x44, 0x0e, 0xec, 0xdd, 0xf1, 0xbc, 0x0b, 0x15, 0x62,
    0x3b, 0x8b, 0xb4, 0x21, 0x76, 0x44, 0x35, 0xe0, 0x22, 0x1d, 0x35, 0x27, 0x39, 0x30, 0x07, 0x38,
    0x18, 0xdc, 0x80, 0x8f, 0x9a, 0x2d, 0x9f, 0x00, 0x02, 0x1f, 0x62, 0x2f, 0x52, 0x64, 0xcb, 0x19,
    0xa0, 0x33, 0xda, 0x9e, 0x50, 0x92, 0x71, 0x90, 0xf3, 0xc2, 0x9d, 0x36, 0xf3, 0x2e, 0x3e, 0x01,
    0x04, 0x24, 0x24, 0x74, 0xf2, 0x9b, 0x0c, 0xf1, 0xcc, 0x5f, 0x74, 0x1a, 0xdb, 0xbf, 0x3b, 0x91,
    0xe2, 0x90, 0xb9, 0x6a, 0x82, 0x29, 0xf5, 0x2a, 0x33, 0x90, 0x42, 0x3b, 0x00, 0xa6, 0xbf, 0xb8,
    0x86, 0xd9, 0x18, 0x4e, 0xdd, 0xbf, 0x06, 0x44, 0x5e, 0x26, 0x1e, 0x05, 0x6b, 0xdd, 0xec, 0xa8,
    0x4d, 0xa5, 0xb3, 0x51, 0xed, 0x67, 0x0f, 0x8a, 0x33, 0x7e, 0x93, 0x91, 0x31, 0xec, 0x08, 0xa7,
    0xd0, 0xb9, 0xc3, 0xbc, 0x56, 0x17, 0xa3, 0x8a, 0x72, 0x10, 0xc6, 0xf1, 0xc4, 0x27, 0x76, 0x34,
    0x73, 0x0f, 0x64, 0x82, 0x55, 0x12, 0x3f, 0x5c, 0xdc, 0x52, 0x17, 0x4c, 0x68, 0xa4, 0x47, 0xf2,
    0xda, 0xf4, 0x09, 0x5c, 0x10, 0xa3, 0xa7, 0x7c, 0xd6, 0xf5, 0xbc, 0x9d, 0x5b, 0xe0, 0x9b, 0xc0,
    0x14, 0x7c, 0x32, 0x7c, 0x0c, 0x90, 0xbf, 0x93, 0x79, 0xa0, 0x00
};

#define VP9_SIZE 128
#define VP9_UNCOMPRESSED_HEADER_SIZE 18
#define VP9_COMPRESSED_HEADER_SIZE 27
#define VP9_LUMA_CRC 0xfb366944
#define VP9_CHROMA_CRC 0x78372930

/* The tile data of one 128x128 AV1 main profile key frame: 64x64 superblocks, one tile, base_q_idx 200, CDEF,
 * loop restoration, film grain and quantizer matrices off. */
static const BYTE Av1KeyFrameTile[] =
{
    0xdd, 0x87, 0x1f, 0x50, 0x94, 0xf0, 0x33, 0x92, 0x07, 0x53, 0x41, 0x02, 0xb1, 0xd6, 0x42, 0x8e,
    0xb2, 0x47, 0x89, 0xd6, 0x13, 0xf2, 0xd0, 0xcc, 0xa1, 0xb6, 0x29, 0xa5, 0x74, 0x33, 0x2b, 0x24,
    0x79, 0x15, 0xa7, 0xd6, 0xdd, 0x1e, 0x07, 0xad, 0x58, 0xdf, 0x07, 0xab, 0x17, 0x9c, 0x24, 0x21,
    0x4f, 0xb1, 0x54, 0xfe, 0x01, 0xd9, 0xa5, 0x39, 0x82, 0xcb, 0x3f, 0x34, 0x36, 0x77, 0x85, 0x78,
    0x8c, 0xb7, 0x0f, 0x9c, 0xfb, 0x42, 0x20, 0x07, 0x07, 0xf2, 0x19, 0x7f, 0x79, 0xdc, 0x25, 0xe8,
    0xde, 0x32, 0x19, 0xc0, 0x4a, 0x28, 0x39, 0x7b, 0x85, 0x41, 0x62, 0x21, 0x61, 0xab, 0x0c, 0x4c,
    0xfc, 0xaa, 0x2a, 0x26, 0xe5, 0x1e, 0xff, 0x07, 0xb9, 0x86, 0xc4, 0xfd, 0x57, 0x9d, 0xde, 0xb4,
    0x61, 0xf1, 0x33, 0x58, 0xc0, 0x2a, 0x89, 0x8c, 0x6a, 0x0a, 0xbe, 0x9d, 0x83, 0x39, 0x37, 0x8d,
    0xae, 0x11, 0x81, 0x45, 0xa2, 0x17, 0xb9, 0x9e, 0xd2, 0x97, 0x2d, 0x95, 0xb3, 0xd3, 0x30, 0xf4,
    0x42, 0x5c, 0x76, 0x77, 0xde, 0xcb, 0xcd, 0xaf, 0xd9, 0xfc, 0x8c, 0x5d, 0x7f, 0xff, 0x93, 0xb9,
    0xf6, 0x48, 0x23, 0x5c, 0x8a, 0xbd, 0xe4, 0x56, 0xbc, 0x39, 0xee, 0x3f, 0xb8, 0xe6, 0x52, 0x9f,
    0xaf, 0x79, 0xa9, 0x11, 0x86, 0xec, 0x4f, 0x82, 0xec, 0xc9, 0xf6, 0x6d, 0x5a, 0x78, 0x9d, 0x38,
    0x9d, 0x6a, 0x30, 0xc9, 0xd8, 0x93, 0x6d, 0x47, 0xb8, 0xc6, 0xfe, 0x12, 0x09, 0x39, 0xf0, 0xe4,
    0xf1, 0x85, 0xf9, 0x98, 0x4a, 0x4d, 0x5e, 0xf4, 0x18, 0xac, 0x35, 0x74, 0x35, 0x66, 0xb2, 0x0f,
    0x83, 0x76, 0x1e, 0x2d, 0x4c, 0x5a, 0xdc, 0xd7, 0x85, 0x7d, 0xc3, 0x4d, 0x02, 0x83, 0x81, 0x5d,
    0x2a, 0x78, 0x68, 0x05, 0xf1, 0xc8, 0x7b, 0xd3, 0x67, 0x00, 0xf9, 0x9c, 0x3b, 0xbc, 0xdf, 0x3f,
    0xc4, 0x7d, 0x95, 0x70, 0x32, 0xf7, 0x31, 0x80, 0x16, 0x94, 0x1a, 0x05, 0x93, 0xf8, 0xcf, 0x8e,
    0xf7, 0xe9, 0x68, 0xe2, 0x8e, 0x13, 0xb1, 0x4b, 0xed, 0x24, 0x90, 0x0a, 0x60, 0xc9, 0x99, 0x49,
    0x9d, 0xdd, 0x1f, 0x07, 0x3f, 0x11, 0xfc, 0x49, 0xb1, 0x35, 0xa6, 0xef, 0x7a, 0x94, 0x67, 0x0e,
    0xdb, 0x63, 0xca, 0x39, 0xd2, 0xed, 0x85, 0xc2, 0x16, 0x50, 0x8b, 0x44, 0xfc, 0xb7, 0xda, 0xb2,
    0xb7, 0xd7, 0x71, 0xd3, 0x87, 0x88, 0xfd, 0x85, 0xeb, 0x53, 0xb2, 0x3c, 0x0f, 0xa0, 0xb7, 0x1e,
    0x30, 0x52, 0x4b, 0xb0, 0x75, 0x78, 0x24, 0x05, 0x09, 0x79, 0xae, 0x8f, 0xa5, 0x86, 0x5c, 0xa1,
    0x3c, 0xf2, 0x3a, 0x50, 0x4a, 0x22, 0xe5, 0x85, 0xed, 0xa8, 0x37, 0xcd, 0x1e, 0x4d, 0x46, 0x0a,
    0x7d, 0x24, 0xdd, 0x2e, 0xd6, 0x0a, 0x44, 0xf9, 0x76, 0x4c, 0xbc, 0x04, 0x08, 0x04, 0xbb, 0x23,
    0x3f, 0x97, 0x8f, 0x92, 0xeb, 0x5b, 0x85, 0x4b, 0x73, 0x3e, 0xbc, 0x6d, 0x7d, 0x08, 0x7c, 0x5c,
    0x2f, 0xd3, 0xa1, 0xb8, 0x4a, 0x14, 0x6c, 0xe3, 0x98, 0x58, 0x1d, 0xb0, 0xc9, 0x38, 0x23, 0x54,
    0xb8, 0xff, 0x9e, 0xd2, 0x38, 0x68, 0xf4, 0x73, 0x43, 0x40, 0xa0, 0x0d, 0x9f, 0x9d, 0x74, 0x8d,
    0xc3, 0x02, 0x80, 0xb5, 0xd4, 0x68, 0x35, 0xef, 0x4f, 0x76, 0x46, 0x28, 0x6c, 0xc9, 0x36, 0xf9,
    0x26, 0x6c, 0x9b, 0xcd, 0x3d, 0xbf, 0xa8, 0xa4, 0x47, 0x98, 0x98, 0x05, 0xfd, 0x79, 0x66, 0xb2,
    0x25, 0x7c, 0x30, 0xcb, 0x2a, 0xa4, 0x96, 0xd6, 0x99, 0x53, 0x13, 0xba, 0xc3, 0x7f, 0xfe, 0xb2,
    0x41, 0x38, 0x5f, 0x88, 0xb3, 0xba, 0x2d, 0xc2, 0x30, 0x26, 0x4d, 0x94, 0xf6, 0xa2, 0x85, 0x66,
    0xa5, 0x0f, 0x76, 0x5c, 0xca, 0xa2, 0xb1, 0x46, 0xac, 0x0e, 0x3d, 0x4b, 0xcc, 0x90, 0x7d, 0xb8,
    0x75, 0xb3, 0xd6, 0x0f, 0x91, 0x09, 0xe4, 0x63, 0x35, 0x63, 0x3f, 0xdf, 0xea, 0x8e, 0xc7, 0x1b,
    0x65, 0x35, 0x54, 0x1c, 0xfe, 0x68, 0xcd, 0x62, 0xd2, 0x78, 0x2b, 0xc7, 0xfa, 0x29, 0x90, 0x86,
    0x36, 0xf3, 0x35, 0xd7, 0xc6, 0xa8, 0x32, 0x3e, 0x07, 0x61, 0x21, 0x35, 0xef, 0x0d, 0x80, 0x10,
    0x4f, 0xae, 0xce, 0x03, 0x32, 0x6b, 0x27, 0x82, 0xfd, 0x41, 0x82, 0x52, 0x58, 0x8b, 0xf8, 0xe8,
    0x34, 0xac, 0x4c, 0x43, 0x28, 0x7a, 0xdb, 0x77, 0x86, 0x43, 0x27, 0x7a, 0x60, 0x65, 0x5e, 0x0e,
    0x04, 0xf1, 0xc1, 0x54, 0x18, 0x89, 0x4c, 0x2a, 0x04, 0xf4, 0x8f, 0x68, 0x5f, 0xaf, 0x0a, 0x95,
    0x20, 0xb5, 0x8e, 0x0e, 0x53, 0x1b, 0x01, 0x74, 0x6b, 0xfa, 0x49, 0xed, 0xed, 0x0b, 0x96, 0x21,
    0xd3, 0x66, 0x7a, 0x4d, 0x89, 0x23, 0x94, 0xd1, 0x32, 0xd0, 0xf7, 0x09, 0xb8, 0x34, 0x6d, 0x8a,
    0x84, 0xd1, 0x57, 0x7a, 0x81, 0x7e, 0xce, 0x5e, 0x37, 0x8f, 0x80
};

#define AV1_SIZE 128
#define AV1_LUMA_CRC 0x34be3230
#define AV1_CHROMA_CRC 0xb0b67fd8

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11VideoDevice *Video;
static ID3D11VideoContext *VideoContext;

static BOOL CreateHardwareDevice(void)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter = NULL;
    DXGI_ADAPTER_DESC1 Desc;
    UINT Index;
    HRESULT hr;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory);
    if (FAILED(hr))
        return FALSE;
    for (Index = 0; IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter) == S_OK; ++Index)
    {
        hr = IDXGIAdapter1_GetDesc1(Adapter, &Desc);
        if (SUCCEEDED(hr) && Desc.VendorId != 0x1414 && !(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
        {
            hr = D3D11CreateDevice((IDXGIAdapter *)Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                   Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &Device, NULL, &Context);
            ok(hr == S_OK, "D3D11CreateDevice(VIDEO_SUPPORT) on %04x:%04x returned 0x%08lx\n",
               Desc.VendorId, Desc.DeviceId, hr);
            IDXGIAdapter1_Release(Adapter);
            IDXGIFactory1_Release(Factory);
            return hr == S_OK;
        }
        IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return FALSE;
}

static BOOL HasProfile(const GUID *Profile)
{
    UINT Count = ID3D11VideoDevice_GetVideoDecoderProfileCount(Video);
    BOOL Found = FALSE;
    GUID Guid;
    UINT i;
    HRESULT hr;

    hr = ID3D11VideoDevice_GetVideoDecoderProfile(Video, Count + 1, &Guid);
    ok(hr == E_INVALIDARG, "GetVideoDecoderProfile(%u) past the end returned 0x%08lx\n", Count + 1, hr);
    for (i = 0; i < Count; ++i)
    {
        hr = ID3D11VideoDevice_GetVideoDecoderProfile(Video, i, &Guid);
        ok(hr == S_OK, "GetVideoDecoderProfile(%u) returned 0x%08lx\n", i, hr);
        if (hr == S_OK && IsEqualGUID(&Guid, Profile))
            Found = TRUE;
    }
    return Found;
}

static void TestProfiles(void)
{
    UINT Count = ID3D11VideoDevice_GetVideoDecoderProfileCount(Video);

    ok(Count != 0, "the hardware device reports no decoder profile\n");
    ok(HasProfile(&H264Profile), "no H.264 VLD profile\n");
}

static void TestFormats(void)
{
    BOOL Supported;
    HRESULT hr;

    Supported = FALSE;
    hr = ID3D11VideoDevice_CheckVideoDecoderFormat(Video, &H264Profile, DXGI_FORMAT_NV12, &Supported);
    ok(hr == S_OK, "CheckVideoDecoderFormat(H.264, NV12) returned 0x%08lx\n", hr);
    ok(Supported, "H.264 does not decode to NV12\n");
    Supported = TRUE;
    hr = ID3D11VideoDevice_CheckVideoDecoderFormat(Video, &H264Profile, DXGI_FORMAT_R8G8B8A8_UNORM, &Supported);
    ok(hr == S_OK, "CheckVideoDecoderFormat(H.264, RGBA) returned 0x%08lx\n", hr);
    ok(!Supported, "H.264 decodes to RGBA\n");
}

static BOOL FindShortSliceConfig(const D3D11_VIDEO_DECODER_DESC *Desc, D3D11_VIDEO_DECODER_CONFIG *Config)
{
    D3D11_VIDEO_DECODER_CONFIG Candidate;
    UINT Count = 0, i;
    BOOL Found = FALSE;
    HRESULT hr;

    hr = ID3D11VideoDevice_GetVideoDecoderConfigCount(Video, Desc, &Count);
    ok(hr == S_OK, "GetVideoDecoderConfigCount returned 0x%08lx\n", hr);
    ok(Count != 0, "no H.264 decoder configuration\n");
    for (i = 0; i < Count; ++i)
    {
        hr = ID3D11VideoDevice_GetVideoDecoderConfig(Video, Desc, i, &Candidate);
        ok(hr == S_OK, "GetVideoDecoderConfig(%u) returned 0x%08lx\n", i, hr);
        if (hr == S_OK && Candidate.ConfigBitstreamRaw == 2 && !Found)
        {
            *Config = Candidate;
            Found = TRUE;
        }
    }
    hr = ID3D11VideoDevice_GetVideoDecoderConfig(Video, Desc, Count, &Candidate);
    ok(hr == E_INVALIDARG, "GetVideoDecoderConfig(count) returned 0x%08lx\n", hr);
    ok(Found, "no short slice H.264 configuration\n");
    return Found;
}

static BOOL FillBuffer(ID3D11VideoDecoder *Decoder, D3D11_VIDEO_DECODER_BUFFER_TYPE Type, const void *Data,
                       UINT Size, UINT Padded, D3D11_VIDEO_DECODER_BUFFER_DESC *Desc)
{
    void *Buffer = NULL, *Again = NULL;
    UINT BufferSize = 0, AgainSize = 0;
    HRESULT hr;

    hr = ID3D11VideoContext_GetDecoderBuffer(VideoContext, Decoder, Type, &BufferSize, &Buffer);
    ok(hr == S_OK, "GetDecoderBuffer(%u) returned 0x%08lx\n", Type, hr);
    if (hr != S_OK)
        return FALSE;
    ok(Buffer != NULL, "GetDecoderBuffer(%u) returned no memory\n", Type);
    ok(BufferSize >= Padded, "decoder buffer %u holds %u bytes, need %u\n", Type, BufferSize, Padded);
    if (Buffer && BufferSize >= Padded)
    {
        ZeroMemory(Buffer, Padded);
        memcpy(Buffer, Data, Size);
    }
    hr = ID3D11VideoContext_GetDecoderBuffer(VideoContext, Decoder, Type, &AgainSize, &Again);
    ok(hr == DXGI_ERROR_INVALID_CALL, "GetDecoderBuffer(%u) of a mapped buffer returned 0x%08lx\n", Type, hr);
    hr = ID3D11VideoContext_ReleaseDecoderBuffer(VideoContext, Decoder, Type);
    ok(hr == S_OK, "ReleaseDecoderBuffer(%u) returned 0x%08lx\n", Type, hr);
    hr = ID3D11VideoContext_ReleaseDecoderBuffer(VideoContext, Decoder, Type);
    ok(hr == DXGI_ERROR_INVALID_CALL, "second ReleaseDecoderBuffer(%u) returned 0x%08lx\n", Type, hr);
    ZeroMemory(Desc, sizeof(*Desc));
    Desc->BufferType = Type;
    Desc->DataSize = Padded;
    return Buffer && BufferSize >= Padded;
}

static void CheckDecodedFrame(ID3D11Texture2D *Output, UINT Size, DWORD ExpectedLuma, DWORD ExpectedChroma,
                              const char *Name)
{
    D3D11_TEXTURE2D_DESC Desc = { Size, Size, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_STAGING, 0,
                                  D3D11_CPU_ACCESS_READ, 0 };
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging = NULL;
    DWORD LumaCrc = 0, ChromaCrc = 0;
    const BYTE *Row;
    UINT y;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(hr == S_OK, "CreateTexture2D(%s NV12 staging) returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        return;
    ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource *)Staging, 0, 0, 0, 0,
                                              (ID3D11Resource *)Output, 0, NULL);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(hr == S_OK, "Map(%s NV12 staging) returned 0x%08lx\n", Name, hr);
    if (hr == S_OK)
    {
        ok(Mapped.RowPitch >= Size, "%s NV12 row pitch %u\n", Name, Mapped.RowPitch);
        for (y = 0; y < Size; ++y)
        {
            Row = (const BYTE *)Mapped.pData + (SIZE_T)y * Mapped.RowPitch;
            LumaCrc = Crc32(Row, Size, LumaCrc);
        }
        for (y = 0; y < Size / 2; ++y)
        {
            Row = (const BYTE *)Mapped.pData + (SIZE_T)(Size + y) * Mapped.RowPitch;
            ChromaCrc = Crc32(Row, Size, ChromaCrc);
        }
        ok(LumaCrc == ExpectedLuma, "%s luma CRC 0x%08lx, expected 0x%08lx, first bytes %u %u %u %u\n", Name,
           LumaCrc, ExpectedLuma, ((const BYTE *)Mapped.pData)[0], ((const BYTE *)Mapped.pData)[1],
           ((const BYTE *)Mapped.pData)[2], ((const BYTE *)Mapped.pData)[3]);
        ok(ChromaCrc == ExpectedChroma, "%s chroma CRC 0x%08lx, expected 0x%08lx\n", Name, ChromaCrc, ExpectedChroma);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

static void DecodeIdrFrame(ID3D11VideoDecoder *Decoder, ID3D11VideoDecoderOutputView *View, ID3D11Texture2D *Output)
{
    D3D11_VIDEO_DECODER_BUFFER_DESC Buffers[4];
    DXVA_PicParams_H264 Params;
    DXVA_Qmatrix_H264 Matrix;
    DXVA_Slice_H264_Short Slice;
    UINT Padded = (sizeof(IdrSlice) + 127) & ~127u;
    BOOL Filled = TRUE;
    HRESULT hr;

    FillPictureParameters(&Params);
    memset(&Matrix, 16, sizeof(Matrix));
    ZeroMemory(&Slice, sizeof(Slice));
    Slice.BSNALunitDataLocation = 0;
    Slice.SliceBytesInBuffer = Padded;

    hr = ID3D11VideoContext_DecoderBeginFrame(VideoContext, Decoder, View, 0, NULL);
    ok(hr == S_OK, "DecoderBeginFrame returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_PICTURE_PARAMETERS, &Params, sizeof(Params), sizeof(Params),
                         &Buffers[0]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_INVERSE_QUANTIZATION_MATRIX, &Matrix, sizeof(Matrix),
                         sizeof(Matrix), &Buffers[1]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_SLICE_CONTROL, &Slice, sizeof(Slice), sizeof(Slice),
                         &Buffers[2]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_BITSTREAM, IdrSlice, sizeof(IdrSlice), Padded, &Buffers[3]);
    Buffers[2].NumMBsInBuffer = FRAME_MBS;
    Buffers[3].NumMBsInBuffer = FRAME_MBS;
    if (Filled)
    {
        hr = ID3D11VideoContext_SubmitDecoderBuffers(VideoContext, Decoder, ARRAYSIZE(Buffers), Buffers);
        ok(hr == S_OK, "SubmitDecoderBuffers returned 0x%08lx\n", hr);
    }
    hr = ID3D11VideoContext_DecoderEndFrame(VideoContext, Decoder);
    ok(hr == S_OK, "DecoderEndFrame returned 0x%08lx\n", hr);
    if (Filled)
        CheckDecodedFrame(Output, FRAME_SIZE, IDR_LUMA_CRC, IDR_CHROMA_CRC, "H.264");
}

static void DecodeIdrFrame1(ID3D11VideoContext1 *Context1, ID3D11VideoContext3 *Context3, ID3D11VideoDecoder *Decoder,
                            ID3D11VideoDecoderOutputView *View, ID3D11Texture2D *Output)
{
    D3D11_VIDEO_DECODER_BUFFER_DESC1 Buffers1[4];
    D3D11_VIDEO_DECODER_BUFFER_DESC2 Buffers2[4];
    D3D11_VIDEO_DECODER_BUFFER_DESC Buffers[4] = {{0}};
    DXVA_PicParams_H264 Params;
    DXVA_Qmatrix_H264 Matrix;
    DXVA_Slice_H264_Short Slice;
    UINT Padded = (sizeof(IdrSlice) + 127) & ~127u;
    BOOL Filled = TRUE;
    UINT i;
    HRESULT hr;

    FillPictureParameters(&Params);
    Params.StatusReportFeedbackNumber = 2;
    memset(&Matrix, 16, sizeof(Matrix));
    ZeroMemory(&Slice, sizeof(Slice));
    Slice.SliceBytesInBuffer = Padded;
    if (Context3)
        hr = ID3D11VideoContext3_DecoderBeginFrame1(Context3, Decoder, View, 0, NULL, 0, NULL, NULL);
    else
        hr = ID3D11VideoContext1_DecoderBeginFrame(Context1, Decoder, View, 0, NULL);
    ok(hr == S_OK, "DecoderBeginFrame(context1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_PICTURE_PARAMETERS, &Params, sizeof(Params), sizeof(Params),
                         &Buffers[0]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_INVERSE_QUANTIZATION_MATRIX, &Matrix, sizeof(Matrix),
                         sizeof(Matrix), &Buffers[1]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_SLICE_CONTROL, &Slice, sizeof(Slice), sizeof(Slice),
                         &Buffers[2]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_BITSTREAM, IdrSlice, sizeof(IdrSlice), Padded, &Buffers[3]);
    ZeroMemory(Buffers1, sizeof(Buffers1));
    ZeroMemory(Buffers2, sizeof(Buffers2));
    for (i = 0; i < ARRAYSIZE(Buffers1); ++i)
    {
        Buffers1[i].BufferType = Buffers[i].BufferType;
        Buffers1[i].DataSize = Buffers[i].DataSize;
        Buffers2[i].BufferType = Buffers[i].BufferType;
        Buffers2[i].DataSize = Buffers[i].DataSize;
    }
    if (Filled)
    {
        if (Context3)
            hr = ID3D11VideoContext3_SubmitDecoderBuffers2(Context3, Decoder, ARRAYSIZE(Buffers2), Buffers2);
        else
            hr = ID3D11VideoContext1_SubmitDecoderBuffers1(Context1, Decoder, ARRAYSIZE(Buffers1), Buffers1);
        /* The runtime returns the answer of the driver, which may only decode through SubmitDecoderBuffers. */
        if (hr == E_NOTIMPL)
        {
            skip("the driver does not implement %s\n", Context3 ? "SubmitDecoderBuffers2" : "SubmitDecoderBuffers1");
            Filled = FALSE;
        }
        else
        {
            ok(hr == S_OK, "%s returned 0x%08lx\n", Context3 ? "SubmitDecoderBuffers2" : "SubmitDecoderBuffers1", hr);
        }
    }
    hr = ID3D11VideoContext1_DecoderEndFrame(Context1, Decoder);
    ok(hr == S_OK, "DecoderEndFrame(context1) returned 0x%08lx\n", hr);
    if (Filled)
        CheckDecodedFrame(Output, FRAME_SIZE, IDR_LUMA_CRC, IDR_CHROMA_CRC, Context3 ? "H.264 SubmitDecoderBuffers2" : "H.264 SubmitDecoderBuffers1");
}

static void TestSubmitBuffers1(ID3D11VideoDecoder *Decoder, const D3D11_TEXTURE2D_DESC *TextureDesc,
                               const D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC *ViewDesc, BOOL Newest)
{
    ID3D11VideoDecoderOutputView *View = NULL;
    ID3D11VideoContext1 *Context1 = NULL;
    ID3D11VideoContext3 *Context3 = NULL;
    ID3D11Texture2D *Texture = NULL;
    HRESULT hr;

    hr = ID3D11VideoContext_QueryInterface(VideoContext, &IID_ID3D11VideoContext1, (void **)&Context1);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    if (Newest)
    {
        hr = ID3D11VideoContext1_QueryInterface(Context1, &IID_ID3D11VideoContext3, (void **)&Context3);
        ok(hr == S_OK, "QueryInterface(ID3D11VideoContext3) returned 0x%08lx\n", hr);
        if (hr != S_OK)
        {
            ID3D11VideoContext1_Release(Context1);
            return;
        }
    }
    hr = ID3D11Device_CreateTexture2D(Device, TextureDesc, NULL, &Texture);
    ok(hr == S_OK, "CreateTexture2D(second NV12 decoder) returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        hr = ID3D11VideoDevice_CreateVideoDecoderOutputView(Video, (ID3D11Resource *)Texture, ViewDesc, &View);
        ok(hr == S_OK, "CreateVideoDecoderOutputView(second) returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            if (Context3)
            {
                hr = ID3D11VideoContext3_DecoderBeginFrame1(Context3, Decoder, View, 0, NULL, 5, NULL, NULL);
                ok(hr == E_INVALIDARG, "DecoderBeginFrame1 with five histograms returned 0x%08lx\n", hr);
                hr = ID3D11VideoContext3_SubmitDecoderBuffers2(Context3, Decoder, 0, NULL);
                ok(hr == E_INVALIDARG, "SubmitDecoderBuffers2 without buffers returned 0x%08lx\n", hr);
            }
            DecodeIdrFrame1(Context1, Context3, Decoder, View, Texture);
            ID3D11VideoDecoderOutputView_Release(View);
        }
        ID3D11Texture2D_Release(Texture);
    }
    if (Context3)
        ID3D11VideoContext3_Release(Context3);
    ID3D11VideoContext1_Release(Context1);
}

#define DECODER_CAPS_MASK (D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE | D3D11_VIDEO_DECODER_CAPS_NON_REAL_TIME | \
                           D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE_DYNAMIC | D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE_REQUIRED | \
                           D3D11_VIDEO_DECODER_CAPS_UNSUPPORTED)

static void TestVideoDevice1(void)
{
    static const DXGI_RATIONAL Rate = { 30, 1 };
    ID3D11VideoDevice1 *Video1 = NULL;
    UINT Caps = 0xcccccccc;
    HRESULT hr;

    hr = ID3D11VideoDevice_QueryInterface(Video, &IID_ID3D11VideoDevice1, (void **)&Video1);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoDevice1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = ID3D11VideoDevice1_GetVideoDecoderCaps(Video1, &H264Profile, 1920, 1080, &Rate, 8000000, NULL, &Caps);
    ok(hr == S_OK, "GetVideoDecoderCaps(H.264 1080p) returned 0x%08lx\n", hr);
    ok(!(Caps & ~DECODER_CAPS_MASK), "H.264 1080p decoder caps %#x\n", Caps);
    ok(!(Caps & D3D11_VIDEO_DECODER_CAPS_UNSUPPORTED), "H.264 1080p decoding is unsupported, caps %#x\n", Caps);
    Caps = 0xcccccccc;
    hr = ID3D11VideoDevice1_GetVideoDecoderCaps(Video1, &Vp9Profile0, 3840, 2160, &Rate, 20000000, NULL, &Caps);
    ok(hr == S_OK, "GetVideoDecoderCaps(VP9 2160p) returned 0x%08lx\n", hr);
    ok(!(Caps & ~DECODER_CAPS_MASK), "VP9 2160p decoder caps %#x\n", Caps);
    ID3D11VideoDevice1_Release(Video1);
}

static void TestH264Decoder(void)
{
    D3D11_VIDEO_DECODER_DESC Desc = { H264Profile, FRAME_SIZE, FRAME_SIZE, DXGI_FORMAT_NV12 }, OutDesc;
    D3D11_VIDEO_DECODER_CONFIG Config, OutConfig;
    D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC ViewDesc, OutViewDesc;
    D3D11_TEXTURE2D_DESC TextureDesc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                         D3D11_BIND_DECODER, 0, 0 };
    ID3D11VideoDecoderOutputView *View = NULL;
    ID3D11VideoDecoder *Decoder = NULL;
    ID3D11Texture2D *Texture = NULL;
    ID3D11Resource *Resource = NULL;
    HANDLE Handle = NULL;
    HRESULT hr;

    if (!FindShortSliceConfig(&Desc, &Config))
        return;
    hr = ID3D11VideoDevice_CreateVideoDecoder(Video, &Desc, &Config, &Decoder);
    ok(hr == S_OK, "CreateVideoDecoder(H.264) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = ID3D11VideoDecoder_GetCreationParameters(Decoder, &OutDesc, &OutConfig);
    ok(hr == S_OK, "GetCreationParameters returned 0x%08lx\n", hr);
    ok(!memcmp(&OutDesc, &Desc, sizeof(Desc)), "decoder description differs\n");
    ok(!memcmp(&OutConfig, &Config, sizeof(Config)), "decoder configuration differs\n");
    hr = ID3D11VideoDecoder_GetDriverHandle(Decoder, &Handle);
    ok(hr == S_OK, "GetDriverHandle returned 0x%08lx\n", hr);

    hr = ID3D11Device_CreateTexture2D(Device, &TextureDesc, NULL, &Texture);
    ok(hr == S_OK, "CreateTexture2D(NV12 decoder) returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        ZeroMemory(&ViewDesc, sizeof(ViewDesc));
        ViewDesc.DecodeProfile = H264Profile;
        ViewDesc.ViewDimension = D3D11_VDOV_DIMENSION_TEXTURE2D;
        ViewDesc.Texture2D.ArraySlice = 1;
        hr = ID3D11VideoDevice_CreateVideoDecoderOutputView(Video, (ID3D11Resource *)Texture, &ViewDesc, &View);
        ok(hr == E_INVALIDARG, "CreateVideoDecoderOutputView(slice past the array) returned 0x%08lx\n", hr);
        if (View)
            ID3D11VideoDecoderOutputView_Release(View);
        View = NULL;
        ViewDesc.Texture2D.ArraySlice = 0;
        hr = ID3D11VideoDevice_CreateVideoDecoderOutputView(Video, (ID3D11Resource *)Texture, &ViewDesc, &View);
        ok(hr == S_OK, "CreateVideoDecoderOutputView returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            ID3D11VideoDecoderOutputView_GetResource(View, &Resource);
            ok(Resource == (ID3D11Resource *)Texture, "view resource %p, expected %p\n", Resource, Texture);
            if (Resource)
                ID3D11Resource_Release(Resource);
            ID3D11VideoDecoderOutputView_GetDesc(View, &OutViewDesc);
            ok(!memcmp(&OutViewDesc, &ViewDesc, sizeof(ViewDesc)), "output view description differs\n");
            DecodeIdrFrame(Decoder, View, Texture);
            TestSubmitBuffers1(Decoder, &TextureDesc, &ViewDesc, FALSE);
            TestSubmitBuffers1(Decoder, &TextureDesc, &ViewDesc, TRUE);
            ID3D11VideoDecoderOutputView_Release(View);
        }
        ID3D11Texture2D_Release(Texture);
    }
    ID3D11VideoDecoder_Release(Decoder);
}

static void FillVp9Parameters(DXVA_PicParams_VP9 *Params)
{
    UINT i;

    ZeroMemory(Params, sizeof(*Params));
    Params->CurrPic.bPicEntry = 0;
    Params->profile = 0;
    Params->frame_type = 0;
    Params->show_frame = 1;
    Params->subsampling_x = 1;
    Params->subsampling_y = 1;
    Params->refresh_frame_context = 1;
    Params->frame_parallel_decoding_mode = 1;
    Params->width = VP9_SIZE;
    Params->height = VP9_SIZE;
    for (i = 0; i < ARRAYSIZE(Params->ref_frame_map); ++i)
        Params->ref_frame_map[i].bPicEntry = 0xff;
    for (i = 0; i < ARRAYSIZE(Params->frame_refs); ++i)
        Params->frame_refs[i].bPicEntry = 0xff;
    Params->filter_level = 11;
    Params->mode_ref_delta_enabled = 1;
    Params->mode_ref_delta_update = 1;
    Params->ref_deltas[0] = 1;
    Params->ref_deltas[2] = -1;
    Params->ref_deltas[3] = -1;
    Params->base_qindex = 145;
    Params->uncompressed_header_size_byte_aligned = VP9_UNCOMPRESSED_HEADER_SIZE;
    Params->first_partition_size = VP9_COMPRESSED_HEADER_SIZE;
    Params->StatusReportFeedbackNumber = 1;
}

static void DecodeVp9KeyFrame(ID3D11VideoDecoder *Decoder, ID3D11VideoDecoderOutputView *View, ID3D11Texture2D *Output)
{
    D3D11_VIDEO_DECODER_BUFFER_DESC Buffers[3];
    DXVA_PicParams_VP9 Params;
    DXVA_Slice_VPx_Short Slice;
    UINT Padded = (sizeof(Vp9KeyFrame) + 127) & ~127u;
    BOOL Filled = TRUE;
    HRESULT hr;

    FillVp9Parameters(&Params);
    ZeroMemory(&Slice, sizeof(Slice));
    Slice.SliceBytesInBuffer = sizeof(Vp9KeyFrame);
    hr = ID3D11VideoContext_DecoderBeginFrame(VideoContext, Decoder, View, 0, NULL);
    ok(hr == S_OK, "DecoderBeginFrame(VP9) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_PICTURE_PARAMETERS, &Params, sizeof(Params), sizeof(Params),
                         &Buffers[0]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_SLICE_CONTROL, &Slice, sizeof(Slice), sizeof(Slice),
                         &Buffers[1]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_BITSTREAM, Vp9KeyFrame, sizeof(Vp9KeyFrame), Padded,
                         &Buffers[2]);
    if (Filled)
    {
        hr = ID3D11VideoContext_SubmitDecoderBuffers(VideoContext, Decoder, ARRAYSIZE(Buffers), Buffers);
        ok(hr == S_OK, "SubmitDecoderBuffers(VP9) returned 0x%08lx\n", hr);
    }
    hr = ID3D11VideoContext_DecoderEndFrame(VideoContext, Decoder);
    ok(hr == S_OK, "DecoderEndFrame(VP9) returned 0x%08lx\n", hr);
    if (Filled)
        CheckDecodedFrame(Output, VP9_SIZE, VP9_LUMA_CRC, VP9_CHROMA_CRC, "VP9");
}

static void FillAv1Parameters(DXVA_PicParams_AV1 *Params)
{
    static const CHAR RefDeltas[8] = { 1, 0, 0, 0, -1, 0, -1, -1 };
    UINT i;

    ZeroMemory(Params, sizeof(*Params));
    Params->width = AV1_SIZE;
    Params->height = AV1_SIZE;
    Params->max_width = AV1_SIZE;
    Params->max_height = AV1_SIZE;
    Params->CurrPicTextureIndex = 0;
    Params->superres_denom = 8;
    Params->bitdepth = 8;
    Params->seq_profile = 0;
    Params->tiles.cols = 1;
    Params->tiles.rows = 1;
    Params->tiles.widths[0] = AV1_SIZE / 64;
    Params->tiles.heights[0] = AV1_SIZE / 64;
    Params->coding.intra_edge_filter = 1;
    Params->coding.masked_compound = 1;
    Params->coding.screen_content_tools = 1;
    Params->coding.integer_mv = 1;
    Params->coding.tx_mode = 2;
    Params->coding.enable_ref_frame_mvs = 1;
    Params->coding.reference_frame_update = 1;
    Params->format.frame_type = 0;
    Params->format.show_frame = 1;
    Params->format.subsampling_x = 1;
    Params->format.subsampling_y = 1;
    Params->primary_ref_frame = 7;
    Params->order_hint_bits = 7;
    for (i = 0; i < ARRAYSIZE(Params->frame_refs); ++i)
        Params->frame_refs[i].Index = 0xff;
    for (i = 0; i < ARRAYSIZE(Params->RefFrameMapTextureIndex); ++i)
        Params->RefFrameMapTextureIndex[i] = 0xff;
    Params->loop_filter.filter_level[0] = 16;
    Params->loop_filter.filter_level[1] = 16;
    Params->loop_filter.filter_level_u = 17;
    Params->loop_filter.filter_level_v = 24;
    Params->loop_filter.mode_ref_delta_enabled = 1;
    memcpy(Params->loop_filter.ref_deltas, RefDeltas, sizeof(RefDeltas));
    for (i = 0; i < ARRAYSIZE(Params->loop_filter.log2_restoration_unit_size); ++i)
        Params->loop_filter.log2_restoration_unit_size[i] = 8;
    Params->quantization.base_qindex = 200;
    Params->quantization.qm_y = 0xff;
    Params->quantization.qm_u = 0xff;
    Params->quantization.qm_v = 0xff;
    Params->StatusReportFeedbackNumber = 1;
}

static void DecodeAv1KeyFrame(ID3D11VideoDecoder *Decoder, ID3D11VideoDecoderOutputView *View, ID3D11Texture2D *Output)
{
    D3D11_VIDEO_DECODER_BUFFER_DESC Buffers[3];
    DXVA_PicParams_AV1 Params;
    DXVA_Tile_AV1 Tile;
    BOOL Filled = TRUE;
    HRESULT hr;

    FillAv1Parameters(&Params);
    ZeroMemory(&Tile, sizeof(Tile));
    Tile.DataSize = sizeof(Av1KeyFrameTile);
    Tile.anchor_frame = 0xff;
    hr = ID3D11VideoContext_DecoderBeginFrame(VideoContext, Decoder, View, 0, NULL);
    ok(hr == S_OK, "DecoderBeginFrame(AV1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_PICTURE_PARAMETERS, &Params, sizeof(Params), sizeof(Params),
                         &Buffers[0]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_SLICE_CONTROL, &Tile, sizeof(Tile), sizeof(Tile),
                         &Buffers[1]);
    Filled &= FillBuffer(Decoder, D3D11_VIDEO_DECODER_BUFFER_BITSTREAM, Av1KeyFrameTile, sizeof(Av1KeyFrameTile),
                         sizeof(Av1KeyFrameTile), &Buffers[2]);
    if (Filled)
    {
        hr = ID3D11VideoContext_SubmitDecoderBuffers(VideoContext, Decoder, ARRAYSIZE(Buffers), Buffers);
        ok(hr == S_OK, "SubmitDecoderBuffers(AV1) returned 0x%08lx\n", hr);
    }
    hr = ID3D11VideoContext_DecoderEndFrame(VideoContext, Decoder);
    ok(hr == S_OK, "DecoderEndFrame(AV1) returned 0x%08lx\n", hr);
    if (Filled)
        CheckDecodedFrame(Output, AV1_SIZE, AV1_LUMA_CRC, AV1_CHROMA_CRC, "AV1");
}

static void TestKeyFrameDecoder(const GUID *Profile, UINT Size, const char *Name,
                                void (*Decode)(ID3D11VideoDecoder *, ID3D11VideoDecoderOutputView *, ID3D11Texture2D *))
{
    D3D11_VIDEO_DECODER_DESC Desc = { *Profile, Size, Size, DXGI_FORMAT_NV12 };
    D3D11_TEXTURE2D_DESC TextureDesc = { Size, Size, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                         D3D11_BIND_DECODER, 0, 0 };
    D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC ViewDesc;
    ID3D11VideoDecoderOutputView *View = NULL;
    D3D11_VIDEO_DECODER_CONFIG Config;
    ID3D11VideoDecoder *Decoder = NULL;
    ID3D11Texture2D *Texture = NULL;
    UINT Count = 0;
    HRESULT hr;

    if (!HasProfile(Profile))
    {
        skip("no %s decoder profile\n", Name);
        return;
    }
    hr = ID3D11VideoDevice_GetVideoDecoderConfigCount(Video, &Desc, &Count);
    ok(hr == S_OK && Count, "GetVideoDecoderConfigCount(%s %u) returned 0x%08lx, %u configs\n", Name, Size, hr, Count);
    if (hr != S_OK || !Count)
        return;
    hr = ID3D11VideoDevice_GetVideoDecoderConfig(Video, &Desc, 0, &Config);
    ok(hr == S_OK, "GetVideoDecoderConfig(%s) returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        return;
    hr = ID3D11VideoDevice_CreateVideoDecoder(Video, &Desc, &Config, &Decoder);
    ok(hr == S_OK, "CreateVideoDecoder(%s %u) returned 0x%08lx\n", Name, Size, hr);
    if (hr != S_OK)
        return;
    hr = ID3D11Device_CreateTexture2D(Device, &TextureDesc, NULL, &Texture);
    ok(hr == S_OK, "CreateTexture2D(%s NV12 decoder) returned 0x%08lx\n", Name, hr);
    if (hr == S_OK)
    {
        ZeroMemory(&ViewDesc, sizeof(ViewDesc));
        ViewDesc.DecodeProfile = *Profile;
        ViewDesc.ViewDimension = D3D11_VDOV_DIMENSION_TEXTURE2D;
        hr = ID3D11VideoDevice_CreateVideoDecoderOutputView(Video, (ID3D11Resource *)Texture, &ViewDesc, &View);
        ok(hr == S_OK, "CreateVideoDecoderOutputView(%s) returned 0x%08lx\n", Name, hr);
        if (hr == S_OK)
        {
            Decode(Decoder, View, Texture);
            ID3D11VideoDecoderOutputView_Release(View);
        }
        ID3D11Texture2D_Release(Texture);
    }
    ID3D11VideoDecoder_Release(Decoder);
}

static void TestOptionalDecoder(const GUID *Profile, const char *Name)
{
    D3D11_VIDEO_DECODER_DESC Desc = { *Profile, 256, 256, DXGI_FORMAT_NV12 };
    D3D11_VIDEO_DECODER_CONFIG Config;
    ID3D11VideoDecoder *Decoder = NULL;
    BOOL Supported = FALSE;
    UINT Count = 0;
    HRESULT hr;

    if (!HasProfile(Profile))
    {
        skip("no %s decoder profile\n", Name);
        return;
    }
    hr = ID3D11VideoDevice_CheckVideoDecoderFormat(Video, Profile, DXGI_FORMAT_NV12, &Supported);
    ok(hr == S_OK, "CheckVideoDecoderFormat(%s, NV12) returned 0x%08lx\n", Name, hr);
    ok(Supported, "%s does not decode to NV12\n", Name);
    hr = ID3D11VideoDevice_GetVideoDecoderConfigCount(Video, &Desc, &Count);
    ok(hr == S_OK, "GetVideoDecoderConfigCount(%s) returned 0x%08lx\n", Name, hr);
    ok(Count != 0, "no %s decoder configuration\n", Name);
    if (hr != S_OK || !Count)
        return;
    hr = ID3D11VideoDevice_GetVideoDecoderConfig(Video, &Desc, 0, &Config);
    ok(hr == S_OK, "GetVideoDecoderConfig(%s) returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
        return;
    hr = ID3D11VideoDevice_CreateVideoDecoder(Video, &Desc, &Config, &Decoder);
    ok(hr == S_OK, "CreateVideoDecoder(%s) returned 0x%08lx\n", Name, hr);
    if (Decoder)
        ID3D11VideoDecoder_Release(Decoder);
}

static void TestVideoDevice2(void)
{
    D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM Histogram;
    ID3D11VideoDevice2 *Video2 = NULL;
    HRESULT hr;

    hr = ID3D11VideoDevice_QueryInterface(Video, &IID_ID3D11VideoDevice2, (void **)&Video2);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoDevice2) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    memset(&Histogram, 0xcc, sizeof(Histogram));
    Histogram.DecoderDesc.Guid = H264Profile;
    Histogram.DecoderDesc.SampleWidth = 1920;
    Histogram.DecoderDesc.SampleHeight = 1080;
    Histogram.DecoderDesc.OutputFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
    hr = ID3D11VideoDevice2_CheckFeatureSupport(Video2, D3D11_FEATURE_VIDEO_DECODER_HISTOGRAM, &Histogram, sizeof(Histogram));
    ok(hr == S_OK, "CheckFeatureSupport(BGRA histogram) returned 0x%08lx\n", hr);
    ok(!Histogram.Components && !Histogram.BinCount && !Histogram.CounterBitDepth,
       "BGRA histogram: components %#x, %u bins, %u bits\n", Histogram.Components, Histogram.BinCount,
       Histogram.CounterBitDepth);
    memset(&Histogram.Components, 0xcc, sizeof(Histogram) - FIELD_OFFSET(D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM, Components));
    Histogram.DecoderDesc.OutputFormat = DXGI_FORMAT_NV12;
    hr = ID3D11VideoDevice2_CheckFeatureSupport(Video2, D3D11_FEATURE_VIDEO_DECODER_HISTOGRAM, &Histogram, sizeof(Histogram));
    ok(hr == S_OK, "CheckFeatureSupport(NV12 histogram) returned 0x%08lx\n", hr);
    ok(!(Histogram.Components & ~0xf), "NV12 histogram components %#x\n", Histogram.Components);
    ok(Histogram.Components ? Histogram.BinCount >= 64 : !Histogram.BinCount && !Histogram.CounterBitDepth,
       "NV12 histogram: components %#x, %u bins, %u bits\n", Histogram.Components, Histogram.BinCount,
       Histogram.CounterBitDepth);
    hr = ID3D11VideoDevice2_CheckFeatureSupport(Video2, D3D11_FEATURE_VIDEO_DECODER_HISTOGRAM, &Histogram,
                                                sizeof(Histogram) - sizeof(UINT));
    ok(hr == E_INVALIDARG, "CheckFeatureSupport with a short buffer returned 0x%08lx\n", hr);
    hr = ID3D11VideoDevice2_CheckFeatureSupport(Video2, (D3D11_FEATURE_VIDEO)1, &Histogram, sizeof(Histogram));
    ok(hr == E_INVALIDARG, "CheckFeatureSupport of an unknown feature returned 0x%08lx\n", hr);
    hr = ID3D11VideoDevice2_NegotiateCryptoSessionKeyExchangeMT(Video2, NULL, D3D11_CRYPTO_SESSION_KEY_EXCHANGE_FLAG_NONE,
                                                                0, NULL);
    ok(hr == E_INVALIDARG, "NegotiateCryptoSessionKeyExchangeMT without a session returned 0x%08lx\n", hr);
    ID3D11VideoDevice2_Release(Video2);
}

static void TestContextInterfaces(void)
{
    static const struct { const char *Name; const GUID *Iid; } Cases[] =
    {
        { "ID3D11VideoContext", &IID_ID3D11VideoContext },
        { "ID3D11VideoContext1", &IID_ID3D11VideoContext1 },
        { "ID3D11VideoContext2", &IID_ID3D11VideoContext2 },
        { "ID3D11VideoContext3", &IID_ID3D11VideoContext3 },
    };
    ID3D11DeviceContext *Immediate = NULL, *Deferred = NULL;
    ID3D11VideoContext3 *Context3 = NULL;
    ID3D11Device *Plain = NULL;
    IUnknown *Face;
    UINT Index;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Plain, NULL, &Immediate);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = ID3D11Device_CreateDeferredContext(Plain, 0, &Deferred);
    ok(hr == S_OK, "CreateDeferredContext returned 0x%08lx\n", hr);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Face = NULL;
        hr = ID3D11DeviceContext_QueryInterface(Immediate, Cases[Index].Iid, (void **)&Face);
        ok(hr == S_OK, "immediate %s: 0x%08lx\n", Cases[Index].Name, hr);
        if (Face)
            IUnknown_Release(Face);
        if (!Deferred)
            continue;
        Face = NULL;
        hr = ID3D11DeviceContext_QueryInterface(Deferred, Cases[Index].Iid, (void **)&Face);
        ok(hr == E_NOINTERFACE, "deferred %s: 0x%08lx\n", Cases[Index].Name, hr);
        if (Face)
            IUnknown_Release(Face);
    }
    hr = ID3D11DeviceContext_QueryInterface(Immediate, &IID_ID3D11VideoContext3, (void **)&Context3);
    if (hr == S_OK)
    {
        hr = ID3D11VideoContext3_DecoderBeginFrame1(Context3, NULL, NULL, 0, NULL, 0, NULL, NULL);
        ok(hr == E_INVALIDARG, "DecoderBeginFrame1 without a decoder returned 0x%08lx\n", hr);
        hr = ID3D11VideoContext3_SubmitDecoderBuffers2(Context3, NULL, 0, NULL);
        ok(hr == E_INVALIDARG, "SubmitDecoderBuffers2 without a decoder returned 0x%08lx\n", hr);
        ID3D11VideoContext3_Release(Context3);
    }
    if (Deferred)
        ID3D11DeviceContext_Release(Deferred);
    ID3D11DeviceContext_Release(Immediate);
    ID3D11Device_Release(Plain);
}

START_TEST(video_decode)
{
    HRESULT hr;

    TestContextInterfaces();
    if (!CreateHardwareDevice())
    {
        skip("no hardware video adapter\n");
        return;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_ID3D11VideoDevice, (void **)&Video);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoDevice) returned 0x%08lx\n", hr);
    hr = ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11VideoContext, (void **)&VideoContext);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext) returned 0x%08lx\n", hr);
    if (Video && VideoContext)
    {
        TestProfiles();
        TestFormats();
        TestH264Decoder();
        TestVideoDevice1();
        TestVideoDevice2();
        TestKeyFrameDecoder(&Vp9Profile0, VP9_SIZE, "VP9", DecodeVp9KeyFrame);
        TestKeyFrameDecoder(&Av1Profile0, AV1_SIZE, "AV1", DecodeAv1KeyFrame);
        TestOptionalDecoder(&Vp9Profile0, "VP9 profile 0");
        TestOptionalDecoder(&Av1Profile0, "AV1 profile 0");
    }
    if (VideoContext)
        ID3D11VideoContext_Release(VideoContext);
    if (Video)
        ID3D11VideoDevice_Release(Video);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}
