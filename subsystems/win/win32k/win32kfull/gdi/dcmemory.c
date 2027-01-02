/*
 * GDI device contexts over D3DKMT memory
 *
 * Copyright 1993,1994  Alexandre Julliard
 * Copyright 2026 LiberNT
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
 */

#include "dibinfo.h"
#include <d3dkmthk.h>

typedef struct _W32K_D3DDDI_FORMAT_INFO
{
    D3DDDIFORMAT Format;
    UINT BitCount;
    DWORD Compression;
    UINT PaletteSize;
    DWORD Masks[3];
} W32K_D3DDDI_FORMAT_INFO;

static const W32K_D3DDDI_FORMAT_INFO W32kD3dddiFormats[] =
{
    { D3DDDIFMT_R8G8B8,   24, BI_RGB,       0,   { 0x00000000, 0x00000000, 0x00000000 } },
    { D3DDDIFMT_A8R8G8B8, 32, BI_RGB,       0,   { 0x00000000, 0x00000000, 0x00000000 } },
    { D3DDDIFMT_X8R8G8B8, 32, BI_RGB,       0,   { 0x00000000, 0x00000000, 0x00000000 } },
    { D3DDDIFMT_R5G6B5,   16, BI_BITFIELDS, 0,   { 0x0000f800, 0x000007e0, 0x0000001f } },
    { D3DDDIFMT_X1R5G5B5, 16, BI_BITFIELDS, 0,   { 0x00007c00, 0x000003e0, 0x0000001f } },
    { D3DDDIFMT_A1R5G5B5, 16, BI_BITFIELDS, 0,   { 0x00007c00, 0x000003e0, 0x0000001f } },
    { D3DDDIFMT_A4R4G4B4, 16, BI_BITFIELDS, 0,   { 0x00000f00, 0x000000f0, 0x0000000f } },
    { D3DDDIFMT_X4R4G4B4, 16, BI_BITFIELDS, 0,   { 0x00000f00, 0x000000f0, 0x0000000f } },
    { D3DDDIFMT_P8,       8,  BI_RGB,       256, { 0x00000000, 0x00000000, 0x00000000 } },
};

NTSTATUS
APIENTRY
NtGdiDdDDICreateDCFromMemory(
    _Inout_ D3DKMT_CREATEDCFROMMEMORY *UserDesc)
{
    const W32K_D3DDDI_FORMAT_INFO *Format = NULL;
    D3DKMT_CREATEDCFROMMEMORY Desc;
    PALETTEENTRY Colors[256];
    W32K_DIB_INFO Info;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN HasColors = FALSE;
    HBITMAP Bitmap;
    HDC Dc;
    ULONG Index;

    if (UserDesc == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(UserDesc, sizeof(*UserDesc), sizeof(ULONG_PTR));
        Desc = *UserDesc;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Desc.pMemory == NULL)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < RTL_NUMBER_OF(W32kD3dddiFormats); Index++)
    {
        if (W32kD3dddiFormats[Index].Format == Desc.Format)
        {
            Format = &W32kD3dddiFormats[Index];
            break;
        }
    }
    if (Format == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Desc.Width > (UINT_MAX & ~3U) / (Format->BitCount / 8) || Desc.Pitch == 0 ||
        Desc.Pitch < W32kDibStride((LONG)Desc.Width, Format->BitCount) || Desc.Height == 0 ||
        Desc.Height > UINT_MAX / Desc.Pitch || Desc.Width > MAXLONG || Desc.Height > MAXLONG)
        return STATUS_INVALID_PARAMETER;
    if (Format->PaletteSize != 0 && Desc.pColorTable != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Desc.pColorTable, Format->PaletteSize * sizeof(PALETTEENTRY), sizeof(BYTE));
            RtlCopyMemory(Colors, Desc.pColorTable, Format->PaletteSize * sizeof(PALETTEENTRY));
            HasColors = TRUE;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.Info.bmiHeader.biWidth = (LONG)Desc.Width;
    Info.Info.bmiHeader.biHeight = -(LONG)Desc.Height;
    Info.Info.bmiHeader.biPlanes = 1;
    Info.Info.bmiHeader.biBitCount = (WORD)Format->BitCount;
    Info.Info.bmiHeader.biCompression = Format->Compression;
    Info.Info.bmiHeader.biClrUsed = Format->PaletteSize;
    Info.Info.bmiHeader.biClrImportant = Format->PaletteSize;
    if (Format->Compression == BI_BITFIELDS)
    {
        RtlCopyMemory(Info.Info.bmiColors, Format->Masks, sizeof(Format->Masks));
    }
    else if (Format->PaletteSize != 0)
    {
        for (Index = 0; Index < Format->PaletteSize; Index++)
        {
            if (HasColors)
            {
                Info.Info.bmiColors[Index].rgbRed = Colors[Index].peRed;
                Info.Info.bmiColors[Index].rgbGreen = Colors[Index].peGreen;
                Info.Info.bmiColors[Index].rgbBlue = Colors[Index].peBlue;
                Info.Info.bmiColors[Index].rgbReserved = 0;
            }
            else
            {
                Info.Info.bmiColors[Index] = W32kDefaultColorTable(Format->BitCount)[Index];
            }
        }
    }

    if (Desc.hDeviceDc == NULL)
        return STATUS_INVALID_PARAMETER;
    Dc = NtGdiCreateCompatibleDC(Desc.hDeviceDc);
    if (Dc == NULL)
        return STATUS_INVALID_PARAMETER;
    Bitmap = W32kCreateDibOverMemory(&Info.Info, Desc.pMemory, Desc.Pitch);
    if (Bitmap == NULL)
    {
        NtGdiDeleteObjectApp(Dc);
        return STATUS_INVALID_PARAMETER;
    }
    NtGdiSelectBitmap(Dc, Bitmap);
    _SEH2_TRY
    {
        ProbeForWrite(UserDesc, sizeof(*UserDesc), sizeof(ULONG_PTR));
        UserDesc->hDc = Dc;
        UserDesc->hBitmap = Bitmap;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        NtGdiDeleteObjectApp(Dc);
        NtGdiDeleteObjectApp(Bitmap);
    }
    return Status;
}

NTSTATUS
APIENTRY
NtGdiDdDDIDestroyDCFromMemory(
    _In_ const D3DKMT_DESTROYDCFROMMEMORY *UserDesc)
{
    D3DKMT_DESTROYDCFROMMEMORY Desc;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Memory;
    PW32K_DC Dc;

    if (UserDesc == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(UserDesc, sizeof(*UserDesc), sizeof(ULONG_PTR));
        Desc = *UserDesc;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (W32K_GDI_HANDLE_TYPE(Desc.hBitmap) != W32kGdiTypeBitmap)
        return STATUS_INVALID_PARAMETER;
    Dc = W32kReferenceDc(Desc.hDc);
    if (Dc == NULL)
        return STATUS_INVALID_PARAMETER;
    Memory = (Dc->Kind == W32kDcMemory);
    W32kDereferenceGdiObject(Dc);
    if (!Memory)
        return STATUS_INVALID_PARAMETER;
    if (!NtGdiDeleteObjectApp(Desc.hBitmap))
        return STATUS_INVALID_PARAMETER;
    return NtGdiDeleteObjectApp(Desc.hDc) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}
