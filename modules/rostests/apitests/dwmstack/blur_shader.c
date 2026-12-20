/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Kawase blur shader samples its source in one place, whatever the number of taps
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3dcompiler.h>
#include "../../../../base/system/dwm/gpud3dshader.h"
#include "../../../../base/system/dwm/kawase.h"

#define CHUNK_SHDR          0x52444853
#define OPCODE_CUSTOMDATA   0x35
#define OPCODE_SAMPLE_FIRST 0x45
#define OPCODE_SAMPLE_LAST  0x4a

static ULONG
CountSamples(const DWORD *Code, SIZE_T Bytes)
{
    const BYTE *Base = (const BYTE *)Code;
    ULONG Chunk, Samples = 0;

    for (Chunk = 0; Chunk < Code[7]; Chunk++)
    {
        const DWORD *Part = (const DWORD *)(Base + Code[8 + Chunk]), *Token, *End;

        if (Part[0] != CHUNK_SHDR)
            continue;
        ok((SIZE_T)((const BYTE *)(Part + 2) - Base) + Part[1] <= Bytes, "The shader code ends after its container\n");
        End = Part + 2 + Part[3];
        for (Token = Part + 4; Token < End;)
        {
            DWORD Opcode = Token[0] & 0x7ff, Length = Opcode == OPCODE_CUSTOMDATA ? Token[1] : (Token[0] >> 24) & 0x7f;

            if (Opcode >= OPCODE_SAMPLE_FIRST && Opcode <= OPCODE_SAMPLE_LAST)
                Samples++;
            if (Length == 0)
            {
                ok(0, "An instruction has no length\n");
                return 0;
            }
            Token += Length;
        }
    }
    return Samples;
}

static VOID
TestTaps(BOOL Down, ULONG Expected)
{
    float Taps[33][4], Weight = 0, X = 0, Y = 0;
    ULONG Count = DwmKawaseTaps(Down, Taps), Index;

    ok(Count == Expected, "The pass has %lu taps instead of %lu\n", Count, Expected);
    for (Index = 0; Index < Count; Index++)
    {
        X += Taps[Index][0] * Taps[Index][2];
        Y += Taps[Index][1] * Taps[Index][2];
        Weight += Taps[Index][2];
    }
    ok(fabsf(Weight - 1.0f) < 0.00001f, "The taps weigh %d millionths\n", (int)(Weight * 1000000.0f));
    ok(fabsf(X) < 0.00001f && fabsf(Y) < 0.00001f, "The taps move the picture\n");
}

START_TEST(blur_shader)
{
    HMODULE Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    pD3DCompile pCompile = Compiler ? (pD3DCompile)GetProcAddress(Compiler, "D3DCompile") : NULL;
    ID3DBlob *Code = NULL;
    ULONG Samples;
    HRESULT hr;

    TestTaps(TRUE, 5);
    TestTaps(FALSE, 8);
    if (!pCompile)
    {
        skip("d3dcompiler_47 is not available\n");
        return;
    }
    hr = pCompile(DwmD3dShaderSource, sizeof(DwmD3dShaderSource) - 1, "DwmCompositor", NULL, NULL, "KawasePS", "ps_4_0",
                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &Code, NULL);
    ok(hr == S_OK, "The Kawase blur shader does not compile: %#lx\n", hr);
    if (FAILED(hr))
        return;
    Samples = CountSamples(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code));
    ok(Samples == 1, "The Kawase blur samples its source in %lu places\n", Samples);
    ID3D10Blob_Release(Code);
}
