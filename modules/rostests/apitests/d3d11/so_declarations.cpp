/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which stream output declarations Direct3D 10 and 11 take
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <wine/test.h>
#define SO_ENTRY D3D11_SO_DECLARATION_ENTRY
#include "../d3d12/so_streams.h"
#include "../d3d12/so_declarations.h"

static void CheckLevel(D3D_FEATURE_LEVEL Level)
{
    const BOOL Old = Level < D3D_FEATURE_LEVEL_11_0;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT Index = 0; Index < ARRAYSIZE(Declarations); Index++)
    {
        const void *Code = Old ? StreamPlainGeometry40 : StreamGeometryA;
        SIZE_T Size = Old ? sizeof(StreamPlainGeometry40) : sizeof(StreamGeometryA);
        ID3D11GeometryShader *Shader = NULL;

        if (Declarations[Index].Vertex)
        {
            Code = Old ? StreamPlainVertex40 : StreamPlainVertex;
            Size = Old ? sizeof(StreamPlainVertex40) : sizeof(StreamPlainVertex);
        }
        Hr = Device->CreateGeometryShaderWithStreamOutput(Code, Size, Declarations[Index].Entries, Declarations[Index].Count, Declarations[Index].Strides,
                                                          Declarations[Index].StrideCount, Declarations[Index].Rasterized, NULL, &Shader);
        if (Old)
            ok(Hr == Declarations[Index].ResultLevel10, "level 10: %s: %#lx\n", Declarations[Index].Name, Hr);
        else
            ok(Hr == Declarations[Index].Result11, "%s: %#lx\n", Declarations[Index].Name, Hr);
        if (Shader)
            Shader->Release();
    }
    Device->Release();
}

/* This interface has one stride and no streams. */
static void CheckDirect3D10(void)
{
    ID3D10Device1 *Device = NULL;
    HRESULT Hr;

    Hr = D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &Device);
    ok(Hr == S_OK, "Direct3D 10 device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT Index = 0; Index < ARRAYSIZE(Declarations); Index++)
    {
        const UINT Stride = Declarations[Index].StrideCount && Declarations[Index].Strides ? Declarations[Index].Strides[0] : 0;
        BOOL Skip = Declarations[Index].Rasterized || Declarations[Index].StrideCount > 1
            || !Declarations[Index].Strides != !Declarations[Index].StrideCount;
        D3D10_SO_DECLARATION_ENTRY Entries[8] = {};
        ID3D10GeometryShader *Shader = NULL;

        for (UINT i = 0; !Skip && i < Declarations[Index].Count; ++i)
        {
            const SO_ENTRY *Entry = &Declarations[Index].Entries[i];

            Entries[i] = { Entry->SemanticName, Entry->SemanticIndex, Entry->StartComponent, Entry->ComponentCount, Entry->OutputSlot };
            Skip = Entry->Stream != 0;
        }
        if (Skip)
            continue;
        Hr = Device->CreateGeometryShaderWithStreamOutput(Declarations[Index].Vertex ? StreamPlainVertex40 : StreamPlainGeometry40,
                                                          Declarations[Index].Vertex ? sizeof(StreamPlainVertex40) : sizeof(StreamPlainGeometry40),
                                                          Declarations[Index].Entries ? Entries : NULL, Declarations[Index].Count, Stride, &Shader);
        ok(Hr == Declarations[Index].Result10, "Direct3D 10: %s: %#lx\n", Declarations[Index].Name, Hr);
        if (Shader)
            Shader->Release();
    }
    Device->Release();
}

START_TEST(so_declarations)
{
    CheckLevel(D3D_FEATURE_LEVEL_11_0);
    CheckLevel(D3D_FEATURE_LEVEL_10_1);
    CheckDirect3D10();
}
