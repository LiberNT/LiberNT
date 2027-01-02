/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the shader compiler declares the inputs of a pixel shader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3dcompiler.h>

#define TOKEN_OPCODE(Token) ((Token) & 0x7ff)
#define TOKEN_LENGTH(Token) (((Token) >> 24) & 0x7f)
#define TOKEN_INTERPOLATION(Token) (((Token) >> 11) & 0xf)
#define OPERAND_MASK(Token) (((Token) >> 4) & 0xf)
#define CHUNK_SHDR 0x52444853
#define CHUNK_SHEX 0x58454853
#define OPCODE_CUSTOM_DATA 0x35
#define OPCODE_INPUT_PS 0x62
#define OPCODE_INPUT_PS_SGV 0x63
#define OPCODE_INPUT_PS_SIV 0x64

/* The modes are those of D3D10_SB_INTERPOLATION_MODE: 1 constant, 2 linear, 3 linear centroid, 4 linear noperspective,
   5 linear noperspective centroid, 6 linear sample, 7 linear noperspective sample. */
static const struct
{
    const char *Inputs;
    const char *Result;
    const char *Declarations;
} Tests[] =
{
    /* register.mask kind(system value) mode, NULL when the inputs are refused */
    { "uint n : SV_PrimitiveID", "n", "0.1 sgv(7) 1" },
    { "float4 p : SV_Position, uint n : SV_PrimitiveID", "p + n", "0.f siv(1) 4, 1.1 sgv(7) 1" },
    { "nointerpolation float4 p : A, uint n : SV_PrimitiveID", "p + n", "0.f ps(0) 1, 1.1 sgv(7) 1" },
    { "float4 p : A, nointerpolation uint n : SV_PrimitiveID", "p + n", "0.f ps(0) 2, 1.1 sgv(7) 1" },
    { "float4 p : SV_Position, uint s : SV_SampleIndex", "p + s", "0.f siv(1) 4, 1.1 sgv(10) 1" },
    { "float4 p : SV_Position, bool f : SV_IsFrontFace", "f ? p : 0", "0.f siv(1) 4, 1.1 sgv(9) 1" },
    { "float4 p : SV_Position, uint f : SV_IsFrontFace", "p + f", "0.f siv(1) 4, 1.1 sgv(9) 1" },
    { "uint a : SV_RenderTargetArrayIndex", "a", "0.1 siv(4) 1" },
    { "uint v : SV_ViewportArrayIndex", "v", "0.1 siv(5) 1" },
    { "float4 p : SV_Position", "p", "0.f siv(1) 4" },
    { "linear float4 p : SV_Position", "p", "0.f siv(1) 4" },
    { "noperspective float4 p : SV_Position", "p", "0.f siv(1) 4" },
    { "centroid float4 p : SV_Position", "p", "0.f siv(1) 5" },
    { "sample float4 p : SV_Position", "p", "0.f siv(1) 7" },
    { "linear noperspective centroid float4 p : SV_Position", "p", "0.f siv(1) 5" },
    { "linear noperspective sample float4 p : SV_Position", "p", "0.f siv(1) 7" },
    { "nointerpolation float4 p : SV_Position", "p", NULL },
    { "nointerpolation float4 p : SV_Position, float4 a : A", "a", "1.f ps(0) 2" },
    { "float4 a : A", "a", "0.f ps(0) 2" },
    { "noperspective float4 a : A", "a", "0.f ps(0) 4" },
    { "centroid float4 a : A", "a", "0.f ps(0) 3" },
    { "sample float4 a : A", "a", "0.f ps(0) 6" },
    { "uint4 a : A", "a", "0.f ps(0) 1" },
    { "linear float4 c : SV_ClipDistance", "c", "0.f siv(2) 2" },
};

static void Declarations(const DWORD *Code, char *Text, size_t Size)
{
    static const char *const Kinds[] = { "ps", "sgv", "siv" };
    const DWORD Tokens = Code[1];
    char Found[8][32] = { "" };
    DWORD At, Length;

    for (At = 2; At < Tokens; At += Length)
    {
        const DWORD Opcode = TOKEN_OPCODE(Code[At]);

        Length = Opcode == OPCODE_CUSTOM_DATA ? Code[At + 1] : TOKEN_LENGTH(Code[At]);
        if (!Length)
            break;
        if (Opcode < OPCODE_INPUT_PS || Opcode > OPCODE_INPUT_PS_SIV || Code[At + 2] >= ARRAYSIZE(Found))
            continue;
        sprintf(Found[Code[At + 2]], "%lu.%lx %s(%lu) %lu", Code[At + 2], OPERAND_MASK(Code[At + 1]), Kinds[Opcode - OPCODE_INPUT_PS],
                Opcode == OPCODE_INPUT_PS ? 0 : Code[At + 3], TOKEN_INTERPOLATION(Code[At]));
    }
    Text[0] = 0;
    for (At = 0; At < ARRAYSIZE(Found); At++)
    {
        if (!Found[At][0])
            continue;
        if (Text[0])
            strncat(Text, ", ", Size - strlen(Text) - 1);
        strncat(Text, Found[At], Size - strlen(Text) - 1);
    }
}

static void Check(UINT Index, const char *Target)
{
    char Source[256], Text[256];
    ID3DBlob *Code = NULL, *Messages = NULL;
    const DWORD *Container, *Program = NULL;
    HRESULT Hr;
    DWORD Part;

    snprintf(Source, sizeof(Source), "float4 main(%s) : SV_Target { return %s; }", Tests[Index].Inputs, Tests[Index].Result);
    Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Target, 0, 0, &Code, &Messages);
    ok(Hr == (Tests[Index].Declarations ? S_OK : E_FAIL), "%s, %s: %#lx %s\n", Target, Tests[Index].Inputs, Hr, Messages ? (char *)ID3D10Blob_GetBufferPointer(Messages) : "");
    if (Messages)
        ID3D10Blob_Release(Messages);
    if (FAILED(Hr))
        return;
    if (!Tests[Index].Declarations)
    {
        ID3D10Blob_Release(Code);
        return;
    }
    Container = ID3D10Blob_GetBufferPointer(Code);
    for (Part = 0; Part < Container[7]; Part++)
    {
        const DWORD *Chunk = (const DWORD *)((const BYTE *)Container + Container[8 + Part]);

        if (Chunk[0] == CHUNK_SHDR || Chunk[0] == CHUNK_SHEX)
            Program = Chunk + 2;
    }
    ok(Program != NULL, "%s, %s: no program\n", Target, Tests[Index].Inputs);
    if (Program)
    {
        Declarations(Program, Text, sizeof(Text));
        ok(!strcmp(Text, Tests[Index].Declarations), "%s, %s: declared %s, expected %s\n", Target, Tests[Index].Inputs, Text, Tests[Index].Declarations);
    }
    ID3D10Blob_Release(Code);
}

START_TEST(InputDeclarations)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        /* The sample modifier and the sample index exist from shader model 4.1 on. */
        if (!strstr(Tests[Index].Inputs, "sample") && !strstr(Tests[Index].Inputs, "SV_SampleIndex"))
            Check(Index, "ps_4_0");
        Check(Index, "ps_4_1");
        Check(Index, "ps_5_0");
    }
}
