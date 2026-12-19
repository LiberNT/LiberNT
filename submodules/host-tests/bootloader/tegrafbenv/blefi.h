/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The UEFI and boot library definitions the Tegra framebuffer shim core uses, on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t UCHAR, *PUCHAR, UINT8, BOOLEAN;
typedef char CHAR;
typedef uint32_t ULONG, UINT32;
typedef uint64_t ULONGLONG;
typedef uintptr_t ULONG_PTR, UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;

#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFu
#define MAXULONG_PTR UINTPTR_MAX
#define _In_
#define _Out_
#define _Inout_opt_
#define _In_reads_bytes_(Size)

#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 2)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)

#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlEqualMemory(Left, Right, Length) (memcmp((Left), (Right), (Length)) == 0)
#define ASSERT(Condition) \
    do { if (!(Condition)) { printf("ASSERT %s at %s:%d\n", #Condition, __FILE__, __LINE__); abort(); } } while (0)

static inline ULONG
LeUlong(const UCHAR* Data)
{
    return Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static inline ULONGLONG
LeUlonglong(const UCHAR* Data)
{
    return LeUlong(Data) | ((ULONGLONG)LeUlong(Data + 4) << 32);
}

typedef enum
{
    PixelRedGreenBlueReserved8BitPerColor,
    PixelBlueGreenRedReserved8BitPerColor,
    PixelBitMask,
    PixelBltOnly,
    PixelFormatMax
} EFI_GRAPHICS_PIXEL_FORMAT;

typedef struct
{
    UINT32 RedMask;
    UINT32 GreenMask;
    UINT32 BlueMask;
    UINT32 ReservedMask;
} EFI_PIXEL_BITMASK;

typedef struct
{
    UINT32 Version;
    UINT32 HorizontalResolution;
    UINT32 VerticalResolution;
    EFI_GRAPHICS_PIXEL_FORMAT PixelFormat;
    EFI_PIXEL_BITMASK PixelInformation;
    UINT32 PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct
{
    UINT8 Blue;
    UINT8 Green;
    UINT8 Red;
    UINT8 Reserved;
} EFI_GRAPHICS_OUTPUT_BLT_PIXEL;

typedef enum
{
    EfiBltVideoFill,
    EfiBltVideoToBltBuffer,
    EfiBltBufferToVideo,
    EfiBltVideoToVideo,
    EfiGraphicsOutputBltOperationMax
} EFI_GRAPHICS_OUTPUT_BLT_OPERATION;
