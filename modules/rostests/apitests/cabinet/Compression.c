/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the Compression API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <compressapi.h>

static BOOL (WINAPI *pCreateCompressor)(DWORD, COMPRESS_ALLOCATION_ROUTINES *, COMPRESSOR_HANDLE *);
static BOOL (WINAPI *pSetCompressorInformation)(COMPRESSOR_HANDLE, COMPRESS_INFORMATION_CLASS, LPCVOID, SIZE_T);
static BOOL (WINAPI *pQueryCompressorInformation)(COMPRESSOR_HANDLE, COMPRESS_INFORMATION_CLASS, PVOID, SIZE_T);
static BOOL (WINAPI *pCompress)(COMPRESSOR_HANDLE, LPCVOID, SIZE_T, PVOID, SIZE_T, SIZE_T *);
static BOOL (WINAPI *pResetCompressor)(COMPRESSOR_HANDLE);
static BOOL (WINAPI *pCloseCompressor)(COMPRESSOR_HANDLE);
static BOOL (WINAPI *pCreateDecompressor)(DWORD, COMPRESS_ALLOCATION_ROUTINES *, DECOMPRESSOR_HANDLE *);
static BOOL (WINAPI *pSetDecompressorInformation)(DECOMPRESSOR_HANDLE, COMPRESS_INFORMATION_CLASS, LPCVOID, SIZE_T);
static BOOL (WINAPI *pQueryDecompressorInformation)(DECOMPRESSOR_HANDLE, COMPRESS_INFORMATION_CLASS, PVOID, SIZE_T);
static BOOL (WINAPI *pDecompress)(DECOMPRESSOR_HANDLE, LPCVOID, SIZE_T, PVOID, SIZE_T, SIZE_T *);
static BOOL (WINAPI *pResetDecompressor)(DECOMPRESSOR_HANDLE);
static BOOL (WINAPI *pCloseDecompressor)(DECOMPRESSOR_HANDLE);

#define UNTOUCHED   0x1234
#define HEADER_SIZE 24
#define GUARD_PAGE  0x1000
#define MAX_DATA    300000
#define MAX_BUFFER  (MAX_DATA + 1000)

/* Buffers made by Windows 11 26100.1742: 600 bytes of FillText and 140000 zeroes */
static const BYTE MszipText[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0xf0, 0x02, 0x58, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x8c, 0x00, 0x00, 0x00, 0x43, 0x4b, 0x6d, 0xd0, 0x3b, 0x0e, 0x02, 0x31, 0x0c, 0x05, 0xc0, 0x9e,
    0x53, 0xf8, 0x08, 0x79, 0x49, 0x1c, 0xc7, 0xc7, 0xa1, 0x08, 0x5a, 0xa4, 0xe5, 0x23, 0xb1, 0x05, 0xc7, 0x47, 0xc2, 0xa6,
    0xe2, 0xd5, 0xd3, 0xcd, 0x7e, 0xbd, 0x2f, 0x29, 0xf2, 0xb8, 0xc8, 0xb1, 0x2d, 0x79, 0x9d, 0x6f, 0xcf, 0x7d, 0xc9, 0xb1,
    0xde, 0x87, 0x94, 0xd3, 0xd7, 0xc0, 0xcc, 0xe1, 0xa1, 0x95, 0xe9, 0x6c, 0x33, 0xb4, 0x31, 0x35, 0xb5, 0xd0, 0xce, 0x74,
    0xd8, 0x08, 0x55, 0xa6, 0xea, 0x1a, 0x3a, 0xa8, 0xa2, 0x87, 0x1a, 0xd3, 0xde, 0x5a, 0xe8, 0x64, 0xda, 0xb4, 0x86, 0x3a,
    0xd3, 0x6a, 0xc8, 0x0d, 0x5a, 0x05, 0xff, 0x65, 0xd1, 0x2d, 0x94, 0xdc, 0x02, 0xed, 0xaa, 0xb9, 0x05, 0xda, 0xe5, 0x3d,
    0xbb, 0x40, 0xbf, 0xe6, 0xc8, 0x2f, 0xd0, 0x30, 0x9b, 0x19, 0x06, 0x3a, 0x66, 0x25, 0xc7, 0x40, 0xcb, 0x46, 0xcd, 0x32,
    0xd0, 0x33, 0xed, 0x79, 0x86, 0xff, 0xb4, 0x0f,
};
static const BYTE XpressText[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0xb3, 0x03, 0x58, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xd8, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x6c, 0x69, 0x6e, 0x65, 0x20, 0x30, 0x20, 0x6f,
    0x66, 0x20, 0x74, 0x68, 0x65, 0x20, 0x73, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x30, 0x0a,
    0x6c, 0xd9, 0x00, 0x31, 0xdf, 0x00, 0xaa, 0x14, 0x45, 0x51, 0x14, 0x39, 0x31, 0x39, 0xeb, 0x00, 0x32, 0xef, 0x00, 0x38,
    0x33, 0x38, 0xeb, 0x00, 0x33, 0xef, 0x00, 0xaa, 0x37, 0x35, 0x37, 0xeb, 0x00, 0x34, 0xef, 0x00, 0x36, 0x37, 0x36, 0xeb,
    0x00, 0x35, 0xef, 0x00, 0xba, 0x35, 0x39, 0x35, 0xeb, 0x00, 0x36, 0xef, 0x00, 0x31, 0x34, 0x95, 0x29, 0x8a, 0xa2, 0xeb,
    0x00, 0x37, 0xef, 0x00, 0xaa, 0x34, 0x33, 0x33, 0xeb, 0x00, 0x38, 0xef, 0x00, 0x33, 0x35, 0x32, 0xeb, 0x00, 0x39, 0xef,
    0x00, 0xba, 0x32, 0x37, 0x31, 0xeb, 0x00, 0x31, 0x57, 0x09, 0x31, 0x39, 0x65, 0x09, 0x6f, 0x09, 0xbb, 0x31, 0x30, 0x6c,
    0x09, 0x31, 0x77, 0x09, 0x32, 0x6c, 0x09, 0xa0, 0x94, 0x52, 0x4a, 0x31, 0x77, 0x09, 0xbb, 0x39, 0x34, 0x74, 0x09, 0x31,
    0x7f, 0x09, 0x38, 0x36, 0x7c, 0x09, 0x31, 0x87, 0x09, 0xbb, 0x37, 0x38, 0x84, 0x09, 0x31, 0x8f, 0x09, 0x37, 0x30, 0x8c,
    0x09, 0x31, 0x97, 0x09, 0xbb, 0x36, 0x32, 0x94, 0x09, 0x31, 0x9f, 0x09, 0x35, 0x34, 0x32, 0x0a, 0x6c, 0xff, 0x01, 0x00,
    0x00, 0x69, 0x6e, 0x65, 0x20, 0x31, 0x39, 0x20, 0x6f, 0x66, 0x20, 0x74, 0x68, 0x65, 0x20, 0x73, 0x61, 0x6d, 0x70, 0x6c,
    0x65, 0x20, 0x74, 0x65,
};
static const BYTE HuffText[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0xf8, 0x04, 0x58, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x88, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x35, 0x55, 0x55, 0x55, 0x55, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x00, 0x40, 0x06,
    0x66, 0x00, 0x65, 0x66, 0x06, 0x60, 0x05, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x75, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x1d, 0xbf, 0x38, 0x19, 0xd8, 0xbb, 0xb9, 0xb1, 0xba, 0x97, 0xe5, 0xf3, 0xb0, 0xcc, 0x30, 0x7f,
    0xd2, 0x4e, 0xb0, 0xff, 0x58, 0x2e, 0x39, 0x59, 0x02, 0xd5, 0xeb, 0x53, 0x85, 0x02, 0xbd, 0xa0, 0x51, 0x49, 0x02, 0x2b,
    0x3a, 0xa4, 0xd3, 0x02, 0xa4, 0xd3, 0x2b, 0xbd, 0x3a, 0x49, 0x02, 0xc2, 0x6b, 0xd4, 0x29, 0x03, 0x8c, 0x5e, 0x9d, 0x20,
    0x02, 0xe8, 0x55, 0xe9, 0x49, 0x02, 0x5e, 0xd6, 0x02, 0x7d, 0x02, 0x62, 0x70, 0x6f, 0xb1, 0x03, 0xac, 0xe5, 0x1d, 0x5c,
    0x03, 0xe0, 0x92, 0xef, 0xc5, 0x70, 0xc9, 0x03, 0xfb, 0x62, 0x25, 0x47, 0x03, 0x8c, 0xe1, 0x3c, 0x2b, 0x03, 0x06, 0x98,
    0xa5, 0x31, 0x03, 0x62, 0x72, 0xca, 0x18, 0xc9, 0x8e, 0x03, 0x63, 0x90, 0xbf, 0x39, 0x03, 0x61, 0x26, 0x25, 0x8d, 0xe9,
    0x17, 0x03, 0x3a, 0x7e, 0x16, 0x32, 0xf6, 0x2e, 0x6e, 0x2c, 0xee, 0x65, 0xf9, 0xbc, 0x2c, 0x73, 0xd0, 0x1f, 0x00, 0x00,
};
static const BYTE LzmsText[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0xbb, 0x05, 0x58, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xa2, 0x00, 0x00, 0x00, 0x49, 0x06, 0x12, 0x65, 0x79, 0x70, 0x55, 0xf2, 0x0c, 0x1f, 0x41, 0xab,
    0x2c, 0x7c, 0xb9, 0x24, 0xd6, 0x17, 0x1a, 0x16, 0x6d, 0x70, 0x15, 0x98, 0x6e, 0x94, 0x00, 0x64, 0xa4, 0xb9, 0x80, 0xcc,
    0xd1, 0x64, 0x68, 0xd0, 0xb5, 0x70, 0xb4, 0x19, 0x19, 0x14, 0xb1, 0x1b, 0x8d, 0x06, 0x06, 0xb5, 0xd1, 0x6a, 0x70, 0x50,
    0xb4, 0x6a, 0x34, 0x1b, 0x1b, 0xf4, 0x2c, 0x1a, 0xcd, 0xf9, 0x86, 0x06, 0x35, 0x6b, 0x46, 0x6b, 0xc6, 0x41, 0xd1, 0xcb,
    0x68, 0x39, 0x30, 0xa8, 0x73, 0xcc, 0x86, 0x52, 0x85, 0x9a, 0xa4, 0x25, 0x14, 0x73, 0x23, 0x73, 0xe6, 0x64, 0x32, 0x35,
    0x33, 0x27, 0x4e, 0x36, 0x33, 0x43, 0x73, 0xde, 0x64, 0x34, 0x31, 0xa8, 0x4d, 0x56, 0x93, 0x53, 0x73, 0xd6, 0x64, 0x36,
    0x37, 0x36, 0x27, 0x4d, 0x76, 0x53, 0x73, 0x73, 0xce, 0x64, 0x38, 0x33, 0x38, 0xa7, 0x4c, 0xd6, 0x9c, 0x13, 0x93, 0x73,
    0xc6, 0x60, 0xcb, 0x0a, 0x15, 0x31, 0x1d, 0x5e, 0x19, 0x5d, 0xc5, 0xb2, 0xc1, 0xb5, 0x85, 0xcd, 0x55, 0xb8, 0x68, 0x74,
    0x20, 0x66, 0x6f, 0x20, 0x30, 0x20, 0x65, 0x6e, 0x69, 0x6c,
};
static const BYTE MszipZero[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0x33, 0x02, 0xe0, 0x22, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x43, 0x4b, 0xed, 0xc1, 0x01, 0x01, 0x00, 0x00, 0x00, 0x80, 0x90, 0xfe,
    0xaf, 0xee, 0x08, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1a, 0x32, 0x00, 0x00, 0x00,
    0x43, 0x4b, 0xed, 0xd0, 0x81, 0x00, 0x00, 0x00, 0x00, 0x80, 0xa0, 0xfd, 0xa9, 0x17, 0x29, 0x84, 0x0c, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x0d, 0x32, 0x00, 0x00, 0x00, 0x43, 0x4b, 0xed, 0xd0, 0x81, 0x00,
    0x00, 0x00, 0x00, 0x80, 0xa0, 0xfd, 0xa9, 0x17, 0x29, 0x84, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x40, 0x0d, 0x32, 0x00, 0x00, 0x00, 0x43, 0x4b, 0xed, 0xd0, 0x81, 0x00, 0x00, 0x00, 0x00, 0x80, 0xa0, 0xfd,
    0xa9, 0x17, 0x29, 0x84, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x0d, 0x1c, 0x00,
    0x00, 0x00, 0x43, 0x4b, 0xed, 0xd0, 0xb1, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x20, 0x7f, 0xeb, 0x69, 0xec, 0x28, 0x84, 0x14,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x16,
};
static const BYTE XpressZero[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0x5d, 0x03, 0xe0, 0x22, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0, 0x22, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0x7f, 0x00, 0x07, 0x00, 0x0f, 0xff, 0x00, 0x00, 0xdc,
    0x22, 0x02, 0x00,
};
static const BYTE HuffZero[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0x16, 0x04, 0xe0, 0x22, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0, 0x22, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0b, 0x01, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x98, 0x00, 0x00, 0xff, 0x00, 0x00, 0xdc, 0x22, 0x02, 0x00,
};
static const BYTE LzmsZero[] =
{
    0x0a, 0x51, 0xe5, 0xc0, 0x18, 0x00, 0x2f, 0x05, 0xe0, 0x22, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00, 0xff, 0xaa, 0xd0, 0xff, 0x30, 0x20, 0xa0, 0xba, 0x47, 0x00, 0x0a, 0x00,
    0x00, 0x00, 0xff, 0xaa, 0xd0, 0xff, 0x00, 0x00, 0xa0, 0xba, 0x47, 0x00, 0x0a, 0x00, 0x00, 0x00, 0xff, 0xaa, 0xd0, 0xff,
    0x03, 0xd0, 0xa0, 0xd1, 0x40, 0x00,
};

static const struct
{
    DWORD Algorithm;
    const BYTE *Text;
    SIZE_T TextSize;
    const BYTE *Zero;
    SIZE_T ZeroSize;
} Samples[] =
{
    { COMPRESS_ALGORITHM_MSZIP, MszipText, sizeof(MszipText), MszipZero, sizeof(MszipZero) },
    { COMPRESS_ALGORITHM_XPRESS, XpressText, sizeof(XpressText), XpressZero, sizeof(XpressZero) },
    { COMPRESS_ALGORITHM_XPRESS_HUFF, HuffText, sizeof(HuffText), HuffZero, sizeof(HuffZero) },
    { COMPRESS_ALGORITHM_LZMS, LzmsText, sizeof(LzmsText), LzmsZero, sizeof(LzmsZero) },
};

static BYTE *Input, *Output, *Result;

#define ok_call(Call, Expected) \
    do \
    { \
        BOOL Success_; \
        DWORD Error_; \
        SetLastError(0xBEEF); \
        Success_ = (Call); \
        Error_ = Success_ ? ERROR_SUCCESS : GetLastError(); \
        ok(Error_ == (Expected), "%s: error %lu, expected %lu\n", #Call, Error_, (DWORD)(Expected)); \
    } while (0)

#define ok_failure(Call, Expected, Size, ExpectedSize) \
    do \
    { \
        Size = UNTOUCHED; \
        ok_call(Call, Expected); \
        ok_eq_size(Size, (SIZE_T)(ExpectedSize)); \
    } while (0)

static VOID
FillText(BYTE *Data, SIZE_T Size)
{
    char Line[64];
    int Length = 0, Position = 0, Count = 0;

    while (Size--)
    {
        if (Position == Length)
        {
            Length = sprintf(Line, "line %d of the sample text %d\n", Count, (Count * 7919) % 1000);
            Count++;
            Position = 0;
        }
        *Data++ = Line[Position++];
    }
}

static VOID
FillNoise(BYTE *Data, SIZE_T Size)
{
    ULONG Seed = 12345;

    while (Size--)
    {
        Seed = Seed * 1103515245 + 12345;
        *Data++ = (BYTE)(Seed >> 16);
    }
}

static VOID
FillRecords(BYTE *Data, SIZE_T Size)
{
    SIZE_T i;

    /* Calls to one address and a counter: input for the x86 filter and the delta matches of LZMS */
    for (i = 0; i < Size; i++)
    {
        SIZE_T Record = i / 16;
        ULONG Target = 0x401000 - (ULONG)(Record * 16);

        switch (i % 16)
        {
            case 0: Data[i] = 0xE8; break;
            case 1: case 2: case 3: case 4: Data[i] = (BYTE)(Target >> (i % 16 - 1) * 8); break;
            case 8: Data[i] = (BYTE)(Record * 3); break;
            case 9: Data[i] = (BYTE)(Record * 3 >> 8); break;
            default: Data[i] = (BYTE)(Record % 5); break;
        }
    }
}

static VOID
FillRepeats(BYTE *Data, SIZE_T Size)
{
    SIZE_T i;

    /* 100 records with the same start: only a deep search finds the earlier copy of a record */
    FillNoise(Data, Size);
    for (i = 0; i < Size; i++)
    {
        if (i >= 6400)
            Data[i] = Data[i - 6400];
        else if (i % 64 < 3)
            Data[i] = 'x';
    }
}

static COMPRESSOR_HANDLE
OpenCompressor(DWORD Algorithm)
{
    COMPRESSOR_HANDLE Handle = NULL;

    ok_call(pCreateCompressor(Algorithm, NULL, &Handle), ERROR_SUCCESS);
    ok(Handle != NULL, "No handle for algorithm %lx\n", Algorithm);
    return Handle;
}

static DECOMPRESSOR_HANDLE
OpenDecompressor(DWORD Algorithm)
{
    DECOMPRESSOR_HANDLE Handle = NULL;

    ok_call(pCreateDecompressor(Algorithm, NULL, &Handle), ERROR_SUCCESS);
    ok(Handle != NULL, "No handle for algorithm %lx\n", Algorithm);
    return Handle;
}

static VOID
Test_Exports(HMODULE Module)
{
    static const struct { WORD Ordinal; const char *Name; } Exports[] =
    {
        { 30, "CreateCompressor" }, { 31, "SetCompressorInformation" }, { 32, "QueryCompressorInformation" },
        { 33, "Compress" }, { 34, "ResetCompressor" }, { 35, "CloseCompressor" },
        { 40, "CreateDecompressor" }, { 41, "SetDecompressorInformation" }, { 42, "QueryDecompressorInformation" },
        { 43, "Decompress" }, { 44, "ResetDecompressor" }, { 45, "CloseDecompressor" },
    };
    ULONG i;

    for (i = 0; i < _countof(Exports); i++)
    {
        FARPROC Function = GetProcAddress(Module, Exports[i].Name);

        ok(Function != NULL, "%s is missing\n", Exports[i].Name);
        ok(Function == GetProcAddress(Module, (LPCSTR)(ULONG_PTR)Exports[i].Ordinal), "%s is not ordinal %u\n", Exports[i].Name, Exports[i].Ordinal);
    }
}

typedef struct _ALLOCATOR
{
    LONG Count;
    LONG Live;
    LONG FailAt;
} ALLOCATOR;

static PVOID CDECL
CountingAllocate(PVOID Context, SIZE_T Size)
{
    ALLOCATOR *Allocator = Context;
    PVOID Memory;

    if (++Allocator->Count == Allocator->FailAt)
        return NULL;
    Memory = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Memory)
        Allocator->Live++;
    return Memory;
}

static VOID CDECL
CountingFree(PVOID Context, PVOID Memory)
{
    ALLOCATOR *Allocator = Context;

    ok(Memory != NULL, "Free called with NULL\n");
    Allocator->Live--;
    HeapFree(GetProcessHeap(), 0, Memory);
}

static VOID
Test_Create(VOID)
{
    static const DWORD Bad[] =
    {
        0, 6, 7, 0x102, 0x10002, 0x10000002, 0x40000002, 0x80000002, 0xFFFFFFFF,
        COMPRESS_RAW, COMPRESS_RAW | 6
    };
    const COMPRESSOR_HANDLE Marker = (COMPRESSOR_HANDLE)(ULONG_PTR)UNTOUCHED;
    ALLOCATOR Allocator = { 0 };
    COMPRESS_ALLOCATION_ROUTINES Routines = { CountingAllocate, CountingFree, &Allocator };
    COMPRESS_ALLOCATION_ROUTINES Partial = { 0 };
    COMPRESSOR_HANDLE Compressor;
    DECOMPRESSOR_HANDLE Decompressor;
    SIZE_T Size, Packed;
    DWORD Algorithm, Raw;
    ULONG i;

    for (i = 0; i < _countof(Bad); i++)
    {
        Compressor = Marker;
        ok_call(pCreateCompressor(Bad[i], NULL, &Compressor), ERROR_INVALID_PARAMETER);
        ok(Compressor == Marker, "%lx: handle changed\n", Bad[i]);
        Decompressor = (DECOMPRESSOR_HANDLE)Marker;
        ok_call(pCreateDecompressor(Bad[i], NULL, &Decompressor), ERROR_INVALID_PARAMETER);
        ok(Decompressor == (DECOMPRESSOR_HANDLE)Marker, "%lx: handle changed\n", Bad[i]);
    }
    ok_call(pCreateCompressor(COMPRESS_ALGORITHM_MSZIP, NULL, NULL), ERROR_INVALID_PARAMETER);
    ok_call(pCreateDecompressor(COMPRESS_ALGORITHM_MSZIP, NULL, NULL), ERROR_INVALID_PARAMETER);
    ok_call(pCreateCompressor(COMPRESS_ALGORITHM_MSZIP, &Partial, &Compressor), ERROR_INVALID_PARAMETER);
    Partial.Allocate = CountingAllocate;
    ok_call(pCreateCompressor(COMPRESS_ALGORITHM_MSZIP, &Partial, &Compressor), ERROR_INVALID_PARAMETER);
    Partial.Allocate = NULL;
    Partial.Free = CountingFree;
    ok_call(pCreateDecompressor(COMPRESS_ALGORITHM_MSZIP, &Partial, &Decompressor), ERROR_INVALID_PARAMETER);

    FillText(Input, 5000);
    for (Algorithm = COMPRESS_ALGORITHM_NULL; Algorithm < COMPRESS_ALGORITHM_MAX; Algorithm++)
    {
        for (Raw = 0; Raw <= COMPRESS_RAW; Raw += COMPRESS_RAW)
        {
            LONG Compressions, Decompressions, Fail;

            winetest_push_context("algorithm %lx", Algorithm | Raw);
            memset(&Allocator, 0, sizeof(Allocator));
            Compressor = NULL;
            ok_call(pCreateCompressor(Algorithm | Raw, &Routines, &Compressor), ERROR_SUCCESS);
            Compressions = Allocator.Count;
            ok(Compressions > 0, "The allocator was not used\n");
            Packed = 0;
            ok_call(pCompress(Compressor, Input, 5000, Output, MAX_BUFFER, &Packed), ERROR_SUCCESS);
            ok_call(pCloseCompressor(Compressor), ERROR_SUCCESS);
            ok_long(Allocator.Live, 0);

            Allocator.Count = 0;
            Decompressor = NULL;
            ok_call(pCreateDecompressor(Algorithm | Raw, &Routines, &Decompressor), ERROR_SUCCESS);
            Decompressions = Allocator.Count;
            ok(Decompressions > 0, "The allocator was not used\n");
            ok_call(pDecompress(Decompressor, Output, Packed, Result, 5000, &Size), ERROR_SUCCESS);
            ok_call(pCloseDecompressor(Decompressor), ERROR_SUCCESS);
            ok_long(Allocator.Live, 0);

            for (Fail = 1; Fail <= Compressions; Fail++)
            {
                memset(&Allocator, 0, sizeof(Allocator));
                Allocator.FailAt = Fail;
                Compressor = Marker;
                ok_call(pCreateCompressor(Algorithm | Raw, &Routines, &Compressor), ERROR_NOT_ENOUGH_MEMORY);
                ok(Compressor == Marker, "Handle changed\n");
                ok_long(Allocator.Live, 0);
            }
            for (Fail = 1; Fail <= Decompressions; Fail++)
            {
                memset(&Allocator, 0, sizeof(Allocator));
                Allocator.FailAt = Fail;
                Decompressor = (DECOMPRESSOR_HANDLE)Marker;
                ok_call(pCreateDecompressor(Algorithm | Raw, &Routines, &Decompressor), ERROR_NOT_ENOUGH_MEMORY);
                ok(Decompressor == (DECOMPRESSOR_HANDLE)Marker, "Handle changed\n");
                ok_long(Allocator.Live, 0);
            }
            winetest_pop_context();
        }
    }
}

static VOID
Test_Handles(VOID)
{
    COMPRESSOR_HANDLE Compressor = OpenCompressor(COMPRESS_ALGORITHM_MSZIP);
    DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(COMPRESS_ALGORITHM_MSZIP);
    COMPRESSOR_HANDLE BadCompressors[] = { NULL, (COMPRESSOR_HANDLE)Decompressor };
    DECOMPRESSOR_HANDLE BadDecompressors[] = { NULL, (DECOMPRESSOR_HANDLE)Compressor };
    DWORD Value = 0;
    SIZE_T Size;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        ok_call(pCloseCompressor(BadCompressors[i]), ERROR_INVALID_HANDLE);
        ok_call(pCloseDecompressor(BadDecompressors[i]), ERROR_INVALID_HANDLE);
        ok_call(pResetCompressor(BadCompressors[i]), ERROR_INVALID_HANDLE);
        ok_call(pResetDecompressor(BadDecompressors[i]), ERROR_INVALID_HANDLE);
        ok_call(pSetCompressorInformation(BadCompressors[i], COMPRESS_INFORMATION_CLASS_LEVEL, &Value, sizeof(Value)), ERROR_INVALID_HANDLE);
        ok_call(pSetDecompressorInformation(BadDecompressors[i], COMPRESS_INFORMATION_CLASS_LEVEL, &Value, sizeof(Value)), ERROR_INVALID_HANDLE);
        ok_call(pQueryCompressorInformation(BadCompressors[i], COMPRESS_INFORMATION_CLASS_LEVEL, &Value, sizeof(Value)), ERROR_INVALID_HANDLE);
        ok_call(pQueryDecompressorInformation(BadDecompressors[i], COMPRESS_INFORMATION_CLASS_LEVEL, &Value, sizeof(Value)), ERROR_INVALID_HANDLE);
        ok_failure(pCompress(BadCompressors[i], Input, 10, Output, 100, &Size), ERROR_INVALID_HANDLE, Size, UNTOUCHED);
        ok_failure(pDecompress(BadDecompressors[i], Input, 10, Output, 100, &Size), ERROR_INVALID_HANDLE, Size, UNTOUCHED);
    }
    ok_call(pCloseCompressor(Compressor), ERROR_SUCCESS);
    ok_call(pCloseDecompressor(Decompressor), ERROR_SUCCESS);
}

static VOID
Test_Information(VOID)
{
    static const struct { DWORD Value; DWORD Error; } BlockSizes[] =
    {
        { 0, ERROR_INVALID_DATA }, { 0xFFFF, ERROR_INVALID_DATA }, { 0x10000, ERROR_SUCCESS }, { 0x10001, ERROR_SUCCESS },
        { 0x100000, ERROR_SUCCESS }, { 0x4000001, ERROR_INVALID_DATA }, { 0xFFFFFFFF, ERROR_INVALID_DATA },
    };
    static const struct { DWORD Value; DWORD Error; } Levels[] =
    {
        { 1, ERROR_SUCCESS }, { 2, ERROR_INVALID_DATA }, { 0xFFFFFFFF, ERROR_INVALID_DATA }, { 0, ERROR_SUCCESS },
    };
    const COMPRESS_INFORMATION_CLASS BlockSize = COMPRESS_INFORMATION_CLASS_BLOCK_SIZE;
    const COMPRESS_INFORMATION_CLASS Level = COMPRESS_INFORMATION_CLASS_LEVEL;
    DWORD Algorithm, Raw, Value, Last;
    ULONGLONG Large;
    ULONG i;

    for (Algorithm = COMPRESS_ALGORITHM_NULL; Algorithm < COMPRESS_ALGORITHM_MAX; Algorithm++)
    {
        for (Raw = 0; Raw <= COMPRESS_RAW; Raw += COMPRESS_RAW)
        {
            BOOL HasBlockSize = Algorithm == COMPRESS_ALGORITHM_LZMS;
            BOOL HasLevel = Algorithm == COMPRESS_ALGORITHM_XPRESS || Algorithm == COMPRESS_ALGORITHM_XPRESS_HUFF;
            COMPRESSOR_HANDLE Compressor = OpenCompressor(Algorithm | Raw);
            DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Algorithm | Raw);

            winetest_push_context("algorithm %lx", Algorithm | Raw);
            Value = UNTOUCHED;
            ok_call(pQueryCompressorInformation(Compressor, BlockSize, &Value, sizeof(Value)), HasBlockSize ? ERROR_SUCCESS : ERROR_UNSUPPORTED_TYPE);
            ok_long(Value, HasBlockSize ? 0x10000 : UNTOUCHED);
            Value = UNTOUCHED;
            ok_call(pQueryCompressorInformation(Compressor, Level, &Value, sizeof(Value)), HasLevel ? ERROR_SUCCESS : ERROR_UNSUPPORTED_TYPE);
            ok_long(Value, HasLevel ? 0 : UNTOUCHED);
            ok_call(pQueryCompressorInformation(Compressor, BlockSize, NULL, sizeof(Value)), ERROR_INVALID_PARAMETER);
            ok_call(pQueryCompressorInformation(Compressor, BlockSize, &Value, 0), ERROR_INVALID_PARAMETER);
            ok_call(pQueryCompressorInformation(Compressor, BlockSize, &Value, 3), HasBlockSize ? ERROR_BAD_LENGTH : ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryCompressorInformation(Compressor, BlockSize, &Large, 8), HasBlockSize ? ERROR_BAD_LENGTH : ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryCompressorInformation(Compressor, 0, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryCompressorInformation(Compressor, 3, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pSetCompressorInformation(Compressor, BlockSize, NULL, sizeof(Value)), ERROR_INVALID_PARAMETER);
            ok_call(pSetCompressorInformation(Compressor, 0, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);

            Last = 0x10000;
            for (i = 0; i < _countof(BlockSizes); i++)
            {
                ok_call(pSetCompressorInformation(Compressor, BlockSize, &BlockSizes[i].Value, sizeof(DWORD)), HasBlockSize ? BlockSizes[i].Error : ERROR_UNSUPPORTED_TYPE);
                if (!BlockSizes[i].Error)
                    Last = BlockSizes[i].Value;
                Value = UNTOUCHED;
                pQueryCompressorInformation(Compressor, BlockSize, &Value, sizeof(Value));
                ok_long(Value, HasBlockSize ? Last : UNTOUCHED);
            }
            Last = 0;
            for (i = 0; i < _countof(Levels); i++)
            {
                ok_call(pSetCompressorInformation(Compressor, Level, &Levels[i].Value, sizeof(DWORD)), HasLevel ? Levels[i].Error : ERROR_UNSUPPORTED_TYPE);
                if (!Levels[i].Error)
                    Last = Levels[i].Value;
                Value = UNTOUCHED;
                pQueryCompressorInformation(Compressor, Level, &Value, sizeof(Value));
                ok_long(Value, HasLevel ? Last : UNTOUCHED);
            }

            Value = 0x10000;
            ok_call(pSetDecompressorInformation(Decompressor, BlockSize, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pSetDecompressorInformation(Decompressor, Level, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryDecompressorInformation(Decompressor, BlockSize, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryDecompressorInformation(Decompressor, Level, &Value, sizeof(Value)), ERROR_UNSUPPORTED_TYPE);
            ok_call(pQueryDecompressorInformation(Decompressor, Level, NULL, sizeof(Value)), ERROR_INVALID_PARAMETER);

            ok_call(pCloseCompressor(Compressor), ERROR_SUCCESS);
            ok_call(pCloseDecompressor(Decompressor), ERROR_SUCCESS);
            winetest_pop_context();
        }
    }
}

static SIZE_T
MaxPacked(DWORD Algorithm, SIZE_T Size)
{
    SIZE_T Block = 0x4000000, Overhead = 0;

    if ((Algorithm & ~COMPRESS_RAW) == COMPRESS_ALGORITHM_MSZIP)
    {
        Block = 0x8000;
        Overhead = 12;
    }
    else if ((Algorithm & ~COMPRESS_RAW) == COMPRESS_ALGORITHM_LZMS)
    {
        Block = 0x10000;
    }
    if (Algorithm & COMPRESS_RAW)
        return Size + Overhead;
    return HEADER_SIZE + 8 + Size + (Size + Block - 1) / Block * (Overhead + 8);
}

static VOID
Test_Sizes(VOID)
{
    static const SIZE_T Sizes[] = { 1, 2, 3, 4, 24, 100, 1000, 32767, 32768, 32769, 65535, 65536, 65537, 131073, MAX_DATA };
    static VOID (*const Fillers[])(BYTE *, SIZE_T) = { FillText, FillNoise, FillRecords };
    DWORD Algorithm, Raw, Pass;
    ULONG i, Filler;

    for (Algorithm = COMPRESS_ALGORITHM_NULL; Algorithm < COMPRESS_ALGORITHM_MAX; Algorithm++)
    {
        for (Raw = 0; Raw <= COMPRESS_RAW; Raw += COMPRESS_RAW)
        {
            SIZE_T Limit = MAX_DATA;

            if (Raw && Algorithm == COMPRESS_ALGORITHM_MSZIP)
                Limit = 0x8000;
            else if (Raw && Algorithm == COMPRESS_ALGORITHM_LZMS)
                Limit = 0x10000;

            for (Pass = 0; Pass < _countof(Fillers) * _countof(Sizes); Pass++)
            {
                COMPRESSOR_HANDLE Compressor = OpenCompressor(Algorithm | Raw);
                DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Algorithm | Raw);
                SIZE_T Size, Packed;

                Filler = Pass / _countof(Sizes);
                i = Pass % _countof(Sizes);
                winetest_push_context("algorithm %lx filler %lu size %Iu", Algorithm | Raw, Filler, (size_t)Sizes[i]);
                Fillers[Filler](Input, Sizes[i]);

                if (Sizes[i] > Limit)
                {
                    ok_failure(pCompress(Compressor, Input, Sizes[i], NULL, 0, &Size), ERROR_BUFFER_OVERFLOW, Size, Limit);
                    ok_failure(pCompress(Compressor, Input, Sizes[i], Output, MAX_BUFFER, &Size), ERROR_BUFFER_OVERFLOW, Size, Limit);
                }
                else
                {
                    ok_failure(pCompress(Compressor, Input, Sizes[i], NULL, 0, &Size), ERROR_INSUFFICIENT_BUFFER, Size, MaxPacked(Algorithm | Raw, Sizes[i]));
                    ok_failure(pCompress(Compressor, Input, Sizes[i], Output, 0, &Size), ERROR_INSUFFICIENT_BUFFER, Size, MaxPacked(Algorithm | Raw, Sizes[i]));

                    Packed = 0;
                    ok_call(pCompress(Compressor, Input, Sizes[i], Output, Size, &Packed), ERROR_SUCCESS);
                    ok(Packed && Packed <= Size, "Compressed size %Iu\n", (size_t)Packed);
                    if (Filler != 1 && Sizes[i] >= 1000 && Algorithm != COMPRESS_ALGORITHM_NULL)
                        ok(Packed < Sizes[i] / 2 + 300, "Compressed size %Iu\n", (size_t)Packed);

                    if (!Raw)
                    {
                        ok_failure(pDecompress(Decompressor, Output, Packed, NULL, 0, &Size), ERROR_INSUFFICIENT_BUFFER, Size, Sizes[i]);
                        ok_failure(pDecompress(Decompressor, Output, Packed, Result, Sizes[i] - 1, &Size), ERROR_INSUFFICIENT_BUFFER, Size, Sizes[i]);
                    }
                    else
                    {
                        ok_failure(pDecompress(Decompressor, Output, Packed, NULL, 0, &Size), ERROR_INVALID_PARAMETER, Size, UNTOUCHED);
                        ok_failure(pDecompress(Decompressor, Output, Packed, Result, 0, &Size), ERROR_INVALID_PARAMETER, Size, UNTOUCHED);
                    }
                    memset(Result, 0xCC, Sizes[i] + 1);
                    Size = UNTOUCHED;
                    ok_call(pDecompress(Decompressor, Output, Packed, Result, Sizes[i] + (Raw ? 0 : 1), &Size), ERROR_SUCCESS);
                    ok_eq_size(Size, Sizes[i]);
                    ok(!memcmp(Input, Result, Sizes[i]), "The data changed\n");
                    ok(Result[Sizes[i]] == 0xCC, "Wrote past the data\n");
                }
                pCloseCompressor(Compressor);
                pCloseDecompressor(Decompressor);
                winetest_pop_context();
            }
        }
    }
}

static VOID
Test_Settings(VOID)
{
    static const struct { DWORD Algorithm; COMPRESS_INFORMATION_CLASS Class; DWORD Value; } Settings[] =
    {
        { COMPRESS_ALGORITHM_XPRESS, COMPRESS_INFORMATION_CLASS_LEVEL, 1 },
        { COMPRESS_ALGORITHM_XPRESS_HUFF, COMPRESS_INFORMATION_CLASS_LEVEL, 1 },
        { COMPRESS_ALGORITHM_LZMS, COMPRESS_INFORMATION_CLASS_BLOCK_SIZE, 100000 },
        { COMPRESS_ALGORITHM_LZMS, COMPRESS_INFORMATION_CLASS_BLOCK_SIZE, 0x100000 },
    };
    ULONG i;

    for (i = 0; i < _countof(Settings); i++)
    {
        COMPRESSOR_HANDLE Compressor = OpenCompressor(Settings[i].Algorithm);
        DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Settings[i].Algorithm);
        SIZE_T Before = 0, After = 0, Size = 0;
        ULONGLONG BlockSize;

        winetest_push_context("setting %lu", i);
        if (Settings[i].Class == COMPRESS_INFORMATION_CLASS_LEVEL)
            FillRepeats(Input, MAX_DATA);
        else
            FillText(Input, MAX_DATA);
        ok_call(pCompress(Compressor, Input, MAX_DATA, Output, MAX_BUFFER, &Before), ERROR_SUCCESS);
        ok_call(pSetCompressorInformation(Compressor, Settings[i].Class, &Settings[i].Value, sizeof(DWORD)), ERROR_SUCCESS);
        ok_call(pCompress(Compressor, Input, MAX_DATA, Output, MAX_BUFFER, &After), ERROR_SUCCESS);
        ok(After < Before, "%Iu bytes, %Iu without the setting\n", (size_t)After, (size_t)Before);
        if (Settings[i].Class == COMPRESS_INFORMATION_CLASS_BLOCK_SIZE)
        {
            memcpy(&BlockSize, Output + 16, sizeof(BlockSize));
            ok_eq_ulonglong(BlockSize, (ULONGLONG)min(Settings[i].Value, MAX_DATA));
        }
        memset(Result, 0xCC, MAX_DATA);
        ok_call(pDecompress(Decompressor, Output, After, Result, MAX_DATA, &Size), ERROR_SUCCESS);
        ok_eq_size(Size, (SIZE_T)MAX_DATA);
        ok(!memcmp(Input, Result, MAX_DATA), "The data changed\n");
        pCloseCompressor(Compressor);
        pCloseDecompressor(Decompressor);
        winetest_pop_context();
    }
}

static VOID
CheckSample(DWORD Algorithm, const BYTE *Sample, SIZE_T SampleSize, SIZE_T Size)
{
    COMPRESSOR_HANDLE Compressor = OpenCompressor(Algorithm);
    DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Algorithm);
    SIZE_T Done = 0;

    memset(Result, 0xCC, Size);
    ok_call(pDecompress(Decompressor, Sample, SampleSize, Result, Size, &Done), ERROR_SUCCESS);
    ok_eq_size(Done, Size);
    ok(!memcmp(Input, Result, Size), "Wrong data\n");
    pCloseDecompressor(Decompressor);

    ok_call(pCompress(Compressor, Input, Size, Output, MAX_BUFFER, &Done), ERROR_SUCCESS);
    ok(!memcmp(Output, Sample, HEADER_SIZE), "Wrong header\n");
    pCloseCompressor(Compressor);

    if (Size <= 0x8000)
    {
        Decompressor = OpenDecompressor(Algorithm | COMPRESS_RAW);
        memset(Result, 0xCC, Size);
        ok_call(pDecompress(Decompressor, Sample + HEADER_SIZE + 4, SampleSize - HEADER_SIZE - 4, Result, Size, &Done), ERROR_SUCCESS);
        ok_eq_size(Done, Size);
        ok(!memcmp(Input, Result, Size), "Wrong data\n");
        pCloseDecompressor(Decompressor);
    }
}

static VOID
Test_Samples(VOID)
{
    ULONG i;

    for (i = 0; i < _countof(Samples); i++)
    {
        winetest_push_context("algorithm %lx", Samples[i].Algorithm);
        FillText(Input, 600);
        CheckSample(Samples[i].Algorithm, Samples[i].Text, Samples[i].TextSize, 600);
        memset(Input, 0, 140000);
        CheckSample(Samples[i].Algorithm, Samples[i].Zero, Samples[i].ZeroSize, 140000);
        winetest_pop_context();
    }
}

static BYTE *
AllocateGuarded(SIZE_T Size)
{
    BYTE *Memory = VirtualAlloc(NULL, 3 * GUARD_PAGE, MEM_RESERVE, PAGE_NOACCESS);

    if (!Memory || !VirtualAlloc(Memory + GUARD_PAGE, GUARD_PAGE, MEM_COMMIT, PAGE_READWRITE))
    {
        ok(FALSE, "No guarded memory\n");
        ExitProcess(1);
    }
    return Memory + 2 * GUARD_PAGE - Size;
}

static VOID
FreeGuarded(BYTE *Memory)
{
    VirtualFree((PVOID)(((ULONG_PTR)Memory & ~(ULONG_PTR)(GUARD_PAGE - 1)) - GUARD_PAGE), 0, MEM_RELEASE);
}

static VOID
Test_Damaged(VOID)
{
    BYTE *Target = AllocateGuarded(600);
    SIZE_T Size, Length, Position;
    ULONG i, Bit, Wrong;

    for (i = 0; i < _countof(Samples); i++)
    {
        const BYTE *Sample = Samples[i].Text;
        SIZE_T SampleSize = Samples[i].TextSize;
        DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Samples[i].Algorithm);
        DECOMPRESSOR_HANDLE Raw = OpenDecompressor(Samples[i].Algorithm | COMPRESS_RAW);
        DWORD Other;

        winetest_push_context("algorithm %lx", Samples[i].Algorithm);
        for (Length = 1; Length < SampleSize; Length++)
        {
            BYTE *Source = AllocateGuarded(Length);

            memcpy(Source, Sample, Length);
            ok_failure(pDecompress(Decompressor, Source, Length, Target, 600, &Size), ERROR_BAD_COMPRESSION_BUFFER, Size, UNTOUCHED);
            FreeGuarded(Source);
        }

        memcpy(Output, Sample, SampleSize);
        for (Position = 0; Position < HEADER_SIZE; Position++)
        {
            Output[Position] ^= 1;
            ok_failure(pDecompress(Decompressor, Output, SampleSize, NULL, 0, &Size), ERROR_BAD_COMPRESSION_BUFFER, Size, UNTOUCHED);
            ok_failure(pDecompress(Decompressor, Output, SampleSize, Target, 600, &Size), ERROR_BAD_COMPRESSION_BUFFER, Size, UNTOUCHED);
            Output[Position] ^= 1;
        }

        memset(Output + SampleSize, 0, 100);
        Size = 0;
        ok_call(pDecompress(Decompressor, Output, SampleSize + 100, Target, 600, &Size), ERROR_SUCCESS);
        ok_eq_size(Size, (SIZE_T)600);

        for (Other = COMPRESS_ALGORITHM_NULL; Other < COMPRESS_ALGORITHM_MAX; Other++)
        {
            DECOMPRESSOR_HANDLE Mismatched;

            if (Other == Samples[i].Algorithm)
                continue;
            Mismatched = OpenDecompressor(Other);
            ok_failure(pDecompress(Mismatched, Sample, SampleSize, Target, 600, &Size), ERROR_BAD_COMPRESSION_BUFFER, Size, UNTOUCHED);
            pCloseDecompressor(Mismatched);
        }

        /* The formats have no checksum: damaged data may decode, but never outside of the buffers */
        Wrong = 0;
        for (Position = HEADER_SIZE + 4; Position < SampleSize; Position++)
        {
            for (Bit = 0; Bit < 8; Bit++)
            {
                BYTE *Source = AllocateGuarded(SampleSize - HEADER_SIZE - 4);

                Length = SampleSize - HEADER_SIZE - 4;
                memcpy(Source, Sample + HEADER_SIZE + 4, Length);
                Source[Position - HEADER_SIZE - 4] ^= 1 << Bit;
                pResetDecompressor(Raw);
                SetLastError(0xBEEF);
                if (!pDecompress(Raw, Source, Length, Target, 600, NULL) && GetLastError() != ERROR_BAD_COMPRESSION_BUFFER)
                    Wrong++;
                FreeGuarded(Source);
            }
        }
        ok(!Wrong, "%lu errors other than ERROR_BAD_COMPRESSION_BUFFER\n", Wrong);

        pCloseDecompressor(Decompressor);
        pCloseDecompressor(Raw);
        winetest_pop_context();
    }
    FreeGuarded(Target);
}

static VOID
Test_Parameters(VOID)
{
    DWORD Algorithm, Raw;
    SIZE_T Size, Packed;

    FillText(Input, 5000);
    for (Algorithm = COMPRESS_ALGORITHM_NULL; Algorithm < COMPRESS_ALGORITHM_MAX; Algorithm++)
    {
        BOOL Mszip = Algorithm == COMPRESS_ALGORITHM_MSZIP;

        for (Raw = 0; Raw <= COMPRESS_RAW; Raw += COMPRESS_RAW)
        {
            COMPRESSOR_HANDLE Compressor = OpenCompressor(Algorithm | Raw);
            DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Algorithm | Raw);

            winetest_push_context("algorithm %lx", Algorithm | Raw);
            ok_failure(pCompress(Compressor, NULL, 0, NULL, 0, &Size), ERROR_INVALID_PARAMETER, Size, UNTOUCHED);
            ok_failure(pCompress(Compressor, Input, 0, Output, 5000, &Size), ERROR_INVALID_PARAMETER, Size, UNTOUCHED);
            ok_call(pCompress(Compressor, Input, 5000, NULL, 0, NULL), ERROR_INSUFFICIENT_BUFFER);
            Packed = 0;
            ok_call(pCompress(Compressor, Input, 5000, Output, MAX_BUFFER, &Packed), ERROR_SUCCESS);
            ok_call(pCompress(Compressor, Input, 5000, Output, MAX_BUFFER, NULL), ERROR_SUCCESS);

            ok_call(pDecompress(Decompressor, Output, Packed, Result, 0, NULL), Raw ? ERROR_INVALID_PARAMETER : ERROR_INSUFFICIENT_BUFFER);
            ok_failure(pDecompress(Decompressor, NULL, 0, Result, 5000, &Size), ERROR_INSUFFICIENT_BUFFER, Size,
                       (Raw ? 5000 : 0xFFFF + 8 + 5000 + 5000 * (Mszip ? 20 : 8)) + (Raw && Mszip ? 12 : 0));
            memset(Result, 0xCC, 5000);
            ok_call(pDecompress(Decompressor, Output, Packed, Result, 5000, NULL), ERROR_SUCCESS);
            ok(!memcmp(Input, Result, 5000), "The data changed\n");

            pCloseCompressor(Compressor);
            pCloseDecompressor(Decompressor);
            winetest_pop_context();
        }
    }
}

static VOID
Test_RawLimit(VOID)
{
    BYTE *Target = AllocateGuarded(600);
    DWORD Algorithm;
    SIZE_T Size, Packed;

    FillText(Input, 600);
    for (Algorithm = COMPRESS_ALGORITHM_NULL; Algorithm < COMPRESS_ALGORITHM_MAX; Algorithm++)
    {
        SIZE_T Limit = Algorithm == COMPRESS_ALGORITHM_MSZIP ? 0x8000 : 0x40000000;
        COMPRESSOR_HANDLE Compressor = OpenCompressor(Algorithm | COMPRESS_RAW);
        DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(Algorithm | COMPRESS_RAW);

        winetest_push_context("algorithm %lx", Algorithm);
        Packed = 0;
        ok_call(pCompress(Compressor, Input, 600, Output, MAX_BUFFER, &Packed), ERROR_SUCCESS);
        if (Algorithm == COMPRESS_ALGORITHM_NULL)
        {
            ok_call(pDecompress(Decompressor, Output, Packed, Target, 0x50000000, NULL), ERROR_BAD_COMPRESSION_BUFFER);
        }
        else
        {
            ok_failure(pDecompress(Decompressor, Output, Packed, Target, Limit + 1, &Size), ERROR_BUFFER_OVERFLOW, Size, Limit);
            ok_failure(pDecompress(Decompressor, Output, Packed, Target, 0x50000000, &Size), ERROR_BUFFER_OVERFLOW, Size, Limit);
        }
        pCloseCompressor(Compressor);
        pCloseDecompressor(Decompressor);
        winetest_pop_context();
    }
    FreeGuarded(Target);
}

static VOID
Test_LargeBlocks(VOID)
{
    const SIZE_T Size = 0x4000000 + 5;
    COMPRESSOR_HANDLE Compressor = OpenCompressor(COMPRESS_ALGORITHM_XPRESS);
    DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(COMPRESS_ALGORITHM_XPRESS);
    BYTE *Source = VirtualAlloc(NULL, Size, MEM_COMMIT, PAGE_READWRITE);
    BYTE *Target = VirtualAlloc(NULL, Size, MEM_COMMIT, PAGE_READWRITE);
    ULONGLONG BlockSize = 0;
    SIZE_T Packed = 0, Done = 0;

    ok(Source && Target, "No memory\n");
    if (Source && Target)
    {
        memcpy(Source + Size - 5, "12345", 5);
        ok_call(pCompress(Compressor, Source, Size, Output, MAX_BUFFER, &Packed), ERROR_SUCCESS);
        memcpy(&BlockSize, Output + 16, sizeof(BlockSize));
        ok_eq_ulonglong(BlockSize, 0x4000000ULL);
        ok_call(pDecompress(Decompressor, Output, Packed, Target, Size, &Done), ERROR_SUCCESS);
        ok_eq_size(Done, Size);
        ok(!memcmp(Source, Target, Size), "The data changed\n");
    }
    VirtualFree(Source, 0, MEM_RELEASE);
    VirtualFree(Target, 0, MEM_RELEASE);
    pCloseCompressor(Compressor);
    pCloseDecompressor(Decompressor);
}

static VOID
Test_RawMszip(VOID)
{
    COMPRESSOR_HANDLE Compressor = OpenCompressor(COMPRESS_ALGORITHM_MSZIP | COMPRESS_RAW);
    DECOMPRESSOR_HANDLE Decompressor = OpenDecompressor(COMPRESS_ALGORITHM_MSZIP | COMPRESS_RAW);
    BYTE *Second = Output + 100000;
    SIZE_T First = 0, Next = 0, Alone = 0, Size;

    FillText(Input, 40000);
    ok_call(pCompress(Compressor, Input + 0x8000, 7232, Second, 100000, &Alone), ERROR_SUCCESS);

    /* A block uses the full block before it, whatever failed in between */
    ok_call(pCompress(Compressor, Input, 0x8000, Output, 100000, &First), ERROR_SUCCESS);
    ok_failure(pCompress(Compressor, Input + 0x8000, 7232, Second, 100, &Size), ERROR_INSUFFICIENT_BUFFER, Size, 7232 + 12);
    ok_call(pCompress(Compressor, Input + 0x8000, 7232, Second, 100000, &Next), ERROR_SUCCESS);
    ok(Next < Alone * 3 / 4, "%Iu bytes, %Iu without history\n", (size_t)Next, (size_t)Alone);

    ok_call(pDecompress(Decompressor, Output, First, Result, 0x8000, &Size), ERROR_SUCCESS);
    ok_eq_size(Size, (SIZE_T)0x8000);
    memset(Result, 0, 0x8000);
    ok_call(pDecompress(Decompressor, Second, Next, Result, 7232, &Size), ERROR_SUCCESS);
    ok_eq_size(Size, (SIZE_T)7232);
    ok(!memcmp(Result, Input + 0x8000, 7232), "The data changed\n");

    ok_call(pCompress(Compressor, Input, 0x8000, Output, 100000, &First), ERROR_SUCCESS);
    ok_call(pResetCompressor(Compressor), ERROR_SUCCESS);
    ok_call(pCompress(Compressor, Input + 0x8000, 7232, Second, 100000, &Next), ERROR_SUCCESS);
    ok_eq_size(Next, Alone);

    /* An error stays until the reset, a size above the block size is no such error */
    ok_failure(pDecompress(Decompressor, Output, First, Result, 0x8001, &Size), ERROR_BUFFER_OVERFLOW, Size, 0x8000);
    ok_call(pDecompress(Decompressor, Output, First, Result, 100, &Size), ERROR_SUCCESS);
    ok_eq_size(Size, (SIZE_T)100);
    Output[0] ^= 1;
    ok_call(pDecompress(Decompressor, Output, First, Result, 0x8000, NULL), ERROR_BAD_COMPRESSION_BUFFER);
    Output[0] ^= 1;
    ok_call(pDecompress(Decompressor, Output, First, Result, 0x8000, NULL), ERROR_ERRORS_ENCOUNTERED);
    ok_call(pResetDecompressor(Decompressor), ERROR_SUCCESS);
    ok_call(pDecompress(Decompressor, Output, First, Result, 0x8000, &Size), ERROR_SUCCESS);
    ok(!memcmp(Result, Input, 0x8000), "The data changed\n");

    pCloseCompressor(Compressor);
    pCloseDecompressor(Decompressor);
}

START_TEST(Compression)
{
    HMODULE Module = LoadLibraryW(L"cabinet.dll");
    COMPRESSOR_HANDLE Handle = NULL;

    ok(Module != NULL, "No cabinet.dll\n");
    if (!Module)
        return;
    Test_Exports(Module);

#define GET_FUNCTION(Name) p##Name = (PVOID)GetProcAddress(Module, #Name)
    GET_FUNCTION(CreateCompressor);
    GET_FUNCTION(SetCompressorInformation);
    GET_FUNCTION(QueryCompressorInformation);
    GET_FUNCTION(Compress);
    GET_FUNCTION(ResetCompressor);
    GET_FUNCTION(CloseCompressor);
    GET_FUNCTION(CreateDecompressor);
    GET_FUNCTION(SetDecompressorInformation);
    GET_FUNCTION(QueryDecompressorInformation);
    GET_FUNCTION(Decompress);
    GET_FUNCTION(ResetDecompressor);
    GET_FUNCTION(CloseDecompressor);
#undef GET_FUNCTION

    ok(pCreateCompressor && pCreateCompressor(COMPRESS_ALGORITHM_XPRESS, NULL, &Handle) && Handle, "No compressor\n");
    if (!Handle || !pResetDecompressor)
    {
        skip("The Compression API is not implemented\n");
        return;
    }
    pCloseCompressor(Handle);

    Input = HeapAlloc(GetProcessHeap(), 0, MAX_BUFFER);
    Output = HeapAlloc(GetProcessHeap(), 0, MAX_BUFFER);
    Result = HeapAlloc(GetProcessHeap(), 0, MAX_BUFFER);

    Test_Create();
    Test_Handles();
    Test_Information();
    Test_Parameters();
    Test_Sizes();
    Test_Settings();
    Test_Samples();
    Test_Damaged();
    Test_RawLimit();
    Test_LargeBlocks();
    Test_RawMszip();

    HeapFree(GetProcessHeap(), 0, Input);
    HeapFree(GetProcessHeap(), 0, Output);
    HeapFree(GetProcessHeap(), 0, Result);
}
