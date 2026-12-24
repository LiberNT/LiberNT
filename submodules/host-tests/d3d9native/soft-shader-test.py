#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Execute the software pixel pipeline with the SDK token definitions
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
args = parser.parse_args()
sdk = (args.root / 'sdk/include/psdk/d3d9types.h').read_text()

def enum(header, name):
    start = header.index('typedef enum _' + name)
    end = header.index('} ' + name + ';', start)
    return header[start:header.index(';', end) + 1] + '\n'


tokens = enum(sdk, 'D3DTEXTURETRANSFORMFLAGS')
tokens += sdk[sdk.index('#define D3DSI_OPCODE_MASK'):sdk.index('#define D3DSHADER_COMMENT')]
ddi = (args.root / 'sdk/include/ddk/d3dumddi.h').read_text()
tokens += enum(ddi, 'D3DDDITEXTURESTAGESTATETYPE')
formats = (args.root / 'sdk/include/psdk/d3dukmdt.h').read_text()
tokens += formats[formats.index('#ifndef MAKEFOURCC'):formats.index('typedef enum _D3DDDIFORMAT')]
tokens += enum(formats, 'D3DDDIFORMAT')
driver = args.root / 'dll/directx/softgpud3d9'
texture = (driver / 'texture.cpp').read_text()
tokens += texture[texture.index('static\nFLOAT\nSgHalf('):texture.index('static\nUSHORT\nSgToHalf(')]
tokens += texture[texture.index('static\nBOOLEAN\nSgDecodePixel('):texture.index('BOOLEAN\nSgUnpackTarget(')]
source = args.root / 'dll/directx/softgpud3d9/pixel.hpp'
if not source.exists():
    raise SystemExit('Software driver has no executable pixel shader pipeline')
fixture = r'''
#include <cassert>
#include <cstring>
using DWORD = unsigned;
using UINT = unsigned;
using FLOAT = float;
using BOOLEAN = bool;
#define FALSE false
#define TRUE true
#define CopyMemory memcpy
struct SgFragment { float Diffuse[4], Specular[4], Tex[8][4]; };
#define _In_
#define _In_opt_
#define _Out_writes_(n)
using BYTE = unsigned char;
using USHORT = unsigned short;
struct PALETTEENTRY { BYTE peRed, peGreen, peBlue, peFlags; };
struct SgDevice { float PixelConstants[8][4]; DWORD StageStates[8][35]; };
float input[4] = {.25f, .5f, 1, .75f};
void SgSampleStage(const SgDevice*, const SgFragment* fragment, UINT stage, const FLOAT* coords, FLOAT* out)
{
    if (!stage)
    {
        memcpy(out, input, sizeof(input));
        return;
    }
    if (coords != fragment->Tex[stage])
    {
        memcpy(out, coords, 3 * sizeof(float));
        out[3] = 1;
        return;
    }
    assert(stage == 1);
    out[0] = .25f; out[1] = .5f; out[2] = 1; out[3] = 0;
}
'''
checks = r'''
int main()
{
    SgDevice device{};
    SgFragment f{{1, .5f, .25f, .75f}};
    float color[4]{};
    float depth = 0;
    const DWORD sample[] = {0xffff0101, D3DSIO_TEX, 0xb00f0001,
        D3DSIO_MUL, 0x80070000, 0x90e40000, 0xb0e40001,
        D3DSIO_MOV, 0x80080000, 0x90ff0000, D3DSIO_END};
    SgPixelProgram p{};
    for (UINT n = 0; n < 11; ++n)
        assert(!p.Compile(sample, n));
    assert(p.Compile(sample, 11) && p.Run(&device, &f, color, &depth));
    assert(color[0] == .25f && color[1] == .25f && color[2] == .25f && color[3] == .75f);
    const DWORD select[] = {0xffff0101, D3DSIO_DEF, 0xa00f0000, 0x3f800000, 0, 0, 0,
        D3DSIO_MOV, 0x800f0000, 0x90e40000,
        D3DSIO_CND, 0x800f0000, 0x80ff0000, 0xa0e40000, 0x90e40001, D3DSIO_END};
    assert(p.Compile(select, 16) && p.Run(&device, &f, color, &depth));
    assert(color[0] == 1 && color[1] == 0 && device.PixelConstants[0][0] == 0);
    f.Diffuse[3] = .5f;
    assert(p.Run(&device, &f, color, &depth) && color[0] == 0);
    const DWORD kill[] = {0xffff0101, D3DSIO_TEXKILL, 0xb00f0000,
        D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_END};
    f.Tex[0][2] = -1;
    assert(p.Compile(kill, 7) && !p.Run(&device, &f, color, &depth));
    const DWORD bad[] = {0xffff0101, D3DSIO_MOV, 0x800f0000, 0xa0e40008, D3DSIO_END};
    const DWORD texbem13[] = {0xffff0103, D3DSIO_TEX, 0xb00f0000, D3DSIO_TEXBEM, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEX, 0xb00f0002, D3DSIO_TEXBEM, 0xb00f0003, 0xb0e40002, D3DSIO_ADD, 0x800f0000, 0xb0e40001,
        0xb0e40003, D3DSIO_END};
    assert(p.Compile(texbem13, 16));
    DWORD versioned[] = {0xffff0100, D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_END};
    assert(p.Compile(versioned, 5));
    versioned[0] = 0xffff0104;
    assert(p.Compile(versioned, 5));
    const SgFragment saved = f;
    const DWORD arithmeticTexture[] = {0xffff0101, D3DSIO_DEF, 0xa00f0000, 0x3f000000, 0x3f000000, 0x3f000000, 0x3f000000,
        D3DSIO_TEX, 0xb00f0000, D3DSIO_MUL, 0xb00f0000, 0xa0e40000, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40000, D3DSIO_END};
    assert(p.Compile(arithmeticTexture, 17) && p.Run(&device, &f, color, &depth));
    assert(color[0] == .125f && color[1] == .25f && color[2] == .5f && color[3] == .375f);
    f.Tex[1][0] = .5f; f.Tex[1][1] = .25f; f.Tex[1][2] = .125f;
    const DWORD dependent14[] = {0xffff0104, D3DSIO_TEXCOORD, 0x80070000, 0xb0e40001, D3DSIO_PHASE,
        D3DSIO_TEX, 0x800f0001, 0x80e40000, D3DSIO_ADD, 0x800f0000, 0x80e40001, 0x90e40000, D3DSIO_END};
    for (UINT n = 0; n < 13; ++n)
        assert(!p.Compile(dependent14, n));
    assert(p.Compile(dependent14, 13) && p.Run(&device, &f, color, &depth));
    for (UINT k = 0; k < 3; ++k)
        assert(color[k] == f.Tex[1][k] + f.Diffuse[k]);
    assert(color[3] == 1 + f.Diffuse[3]);
    const DWORD early14[] = {0xffff0104, D3DSIO_TEX, 0x800f0001, 0x80e40000, D3DSIO_PHASE,
        D3DSIO_MOV, 0x800f0000, 0x80e40001, D3DSIO_END};
    assert(!p.Compile(early14, 9));
    const DWORD colorPhase14[] = {0xffff0104, D3DSIO_TEXCOORD, 0x80070000, 0xb0e40001,
        D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_PHASE, D3DSIO_MOV, 0x800f0000, 0x80e40000, D3DSIO_END};
    assert(!p.Compile(colorPhase14, 12));
    const DWORD projected14[] = {0xffff0104, D3DSIO_TEXCOORD, 0x80070000, 0xb9e40001, D3DSIO_END};
    f.Tex[1][2] = .5f;
    assert(p.Compile(projected14, 5) && p.Run(&device, &f, color, &depth));
    assert(color[0] == 1 && color[1] == .5f && color[2] == 1);
    const DWORD depth14[] = {0xffff0104, D3DSIO_DEF, 0xa00f0000, 0x3e800000, 0x3f800000, 0, 0,
        D3DSIO_MOV, 0x800f0005, 0xa0e40000, D3DSIO_TEXDEPTH, 0x800f0005, D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_END};
    assert(!p.Compile(depth14, 16));
    const DWORD depthPhase14[] = {0xffff0104, D3DSIO_DEF, 0xa00f0000, 0x3e800000, 0x3f800000, 0, 0,
        D3DSIO_TEXCOORD, 0x80070005, 0xb0e40001, D3DSIO_MOV, 0x800f0005, 0xa0e40000, D3DSIO_PHASE,
        D3DSIO_TEXDEPTH, 0x800f0005, D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_END};
    assert(p.Compile(depthPhase14, 20) && p.Run(&device, &f, color, &depth) && depth == .25f);
    f = saved;
    depth = 0;
    versioned[0] = 0xffff0200;
    assert(!p.Compile(versioned, 5));
    assert(!p.Compile(bad, 5));
    DWORD read[] = {0xffff0101, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXREG2AR, 0xb00f0001, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40001, D3DSIO_END};
    auto run = [&](const auto& code) {
        const UINT length = sizeof(code) / sizeof(DWORD);
        for (UINT n = 0; n < length; ++n)
            assert(!p.Compile(code, n));
        assert(p.Compile(code, length) && p.Run(&device, &f, color, &depth));
    };
    run(read);
    assert(color[0] == .75f && color[1] == .25f);
    read[3] = D3DSIO_TEXREG2GB;
    run(read);
    assert(color[0] == .5f && color[1] == 1);
    read[5] = 0xb0e40001;
    assert(!p.Compile(read, 10));
    read[5] = 0xa0e40000;
    assert(!p.Compile(read, 10));
    read[5] = 0xb0e40000;
    const BYTE signedData[] = {128, 127, 85, 0};
    assert(SgDecodePixel(D3DDDIFMT_V8U8, signedData, nullptr, input));
    assert(input[0] == -1 && input[1] == 1);
    auto& state = device.StageStates[1];
    auto set = [&](UINT i, float value) { memcpy(&state[i], &value, sizeof(value)); };
    set(D3DDDITSS_BUMPENVMAT01, .25f);
    set(D3DDDITSS_BUMPENVMAT10, -.125f);
    f.Tex[1][0] = .375f;
    f.Tex[1][1] = .75f;
    read[3] = D3DSIO_TEXBEM;
    run(read);
    assert(color[0] == .25f && color[1] == .5f && color[3] == 1);
    state[D3DDDITSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_PROJECTED;
    f.Tex[1][0] = .75f;
    f.Tex[1][1] = 1.5f;
    f.Tex[1][3] = 2;
    run(read);
    assert(color[0] == .25f && color[1] == .5f && color[3] == 1);
    const DWORD projectedTex[] = {0xffff0101, D3DSIO_TEX, 0xb00f0001, D3DSIO_MOV, 0x800f0000, 0xb0e40001, D3DSIO_END};
    state[D3DDDITSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_COUNT2 | D3DTTFF_PROJECTED;
    f.Tex[1][0] = 1.5f;
    f.Tex[1][1] = .5f;
    f.Tex[1][2] = 0;
    f.Tex[1][3] = 2;
    run(projectedTex);
    assert(color[0] == .75f && color[1] == .25f && color[2] == 0);
    state[D3DDDITSS_TEXTURETRANSFORMFLAGS] = 0;
    f.Tex[1][0] = .375f;
    f.Tex[1][1] = .75f;
    f.Tex[1][3] = 0;
    assert(SgDecodePixel(D3DDDIFMT_X8L8V8U8, signedData, nullptr, input));
    assert(input[0] == -1 && input[1] == 1 && input[2] == 85 / 255.f);
    set(D3DDDITSS_BUMPENVLSCALE, .75f);
    set(D3DDDITSS_BUMPENVLOFFSET, .25f);
    read[3] = D3DSIO_TEXBEML;
    run(read);
    assert(color[0] == .125f && color[1] == .25f && color[3] == .5f);
    state[D3DDDITSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_PROJECTED | D3DTTFF_COUNT4;
    f.Tex[1][0] *= 2;
    f.Tex[1][1] *= 2;
    f.Tex[1][3] = 2;
    run(read);
    assert(color[0] == .125f && color[1] == .25f);
    state[D3DDDITSS_TEXTURETRANSFORMFLAGS] = 0;
    const BYTE packed[] = {0xf0, 0xfd};
    assert(SgDecodePixel(D3DDDIFMT_L6V5U5, packed, nullptr, input));
    assert(input[0] == -1 && input[1] == 1 && input[2] == 1);
    f.Tex[1][0] = 0;
    f.Tex[1][1] = 1;
    f.Tex[2][0] = 1;
    f.Tex[3][2] = 2;
    DWORD matrix[] = {0xffff0101, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x2PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x2TEX, 0xb00f0002, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40002, D3DSIO_END};
    run(matrix);
    assert(color[0] == 1 && color[1] == -1);
    matrix[7] = 0xb00f0003;
    assert(!p.Compile(matrix, 13));
    matrix[7] = 0xb00f0002;
    matrix[3] = D3DSIO_TEXM3x3PAD;
    assert(!p.Compile(matrix, 13));
    DWORD reflect[] = {0xffff0101, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb0e40000,
        D3DSIO_TEXM3x3SPEC, 0xb00f0003, 0xb0e40000, 0xa0e40001,
        D3DSIO_MOV, 0x800f0000, 0xb0e40003, D3DSIO_END};
    auto near = [](float a, float b) { return a - b < 1e-6f && b - a < 1e-6f; };
    device.PixelConstants[1][0] = 1;
    run(reflect);
    assert(near(color[0], -2.f / 3) && near(color[1], -1.f / 3) && near(color[2], 2.f / 3));
    device.PixelConstants[1][0] = 3;
    run(reflect);
    assert(near(color[0], -2.f / 3) && near(color[1], -1.f / 3) && near(color[2], 2.f / 3));
    const DWORD clamp11[] = {0xffff0101, D3DSIO_DEF, 0xa00f0000, 0x40000000, 0xc0400000, 0x3f000000, 0x3f800000,
        D3DSIO_MOV, 0x800f0000, 0xa0e40000, D3DSIO_END};
    run(clamp11);
    assert(color[0] == 1 && color[1] == -1 && color[2] == .5f && color[3] == 1);
    DWORD clamp14[] = {0xffff0104, D3DSIO_MOV, 0x800f0000, 0xa0e40003, D3DSIO_END};
    device.PixelConstants[3][0] = 1.25f;
    device.PixelConstants[3][1] = -1.5f;
    run(clamp14);
    assert(color[0] == 1 && color[1] == -1);
    device.PixelConstants[3][0] = device.PixelConstants[3][1] = 0;
    reflect[12] = 0xa0e40008;
    assert(!p.Compile(reflect, 17));
    reflect[12] = D3DSIO_NOP;
    reflect[9] = D3DSIO_TEXM3x3TEX;
    run(reflect);
    assert(color[0] == 1 && color[1] == -1 && color[2] == 2);
    reflect[9] = D3DSIO_TEXM3x3VSPEC;
    f.Tex[1][3] = 0;
    f.Tex[2][3] = 3;
    run(reflect);
    assert(color[0] == -1 && color[1] == -2 && color[2] == -2);

    input[0] = .25f; input[1] = .5f; input[2] = 1; input[3] = .75f;
    f.Tex[1][0] = 1; f.Tex[1][1] = 2; f.Tex[1][2] = 3;
    DWORD dp3[] = {0xffff0102, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXDP3, 0xb00f0001, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40001, D3DSIO_END};
    run(dp3);
    assert(color[0] == 4.25f && color[1] == 4.25f && color[2] == 4.25f && color[3] == 4.25f);
    dp3[0] = 0xffff0101;
    assert(!p.Compile(dp3, 10));
    dp3[0] = 0xffff0102;
    dp3[3] = D3DSIO_TEXDP3TEX;
    run(dp3);
    assert(color[0] == 4.25f && color[1] == 0 && color[2] == 0 && color[3] == 1);
    dp3[3] = D3DSIO_TEXREG2RGB;
    run(dp3);
    assert(color[0] == .25f && color[1] == .5f && color[2] == 1 && color[3] == 1);
    dp3[5] = 0xb4e40000;
    assert(!p.Compile(dp3, 10));

    f.Tex[2][0] = 0; f.Tex[2][1] = 1; f.Tex[2][2] = 0;
    f.Tex[3][0] = 0; f.Tex[3][1] = 0; f.Tex[3][2] = 2;
    DWORD m3x3[] = {0xffff0102, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb0e40000,
        D3DSIO_TEXM3x3, 0xb00f0003, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40003, D3DSIO_END};
    run(m3x3);
    assert(color[0] == 4.25f && color[1] == .5f && color[2] == 2 && color[3] == 1);
    m3x3[6] = D3DSIO_NOP;
    assert(!p.Compile(m3x3, 16));

    DWORD m3x2depth[] = {0xffff0103, D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x2PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x2DEPTH, 0xb00f0002, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DSIO_END};
    depth = .5f;
    run(m3x2depth);
    assert(depth == 8.5f && color[0] == 1);
    f.Tex[2][1] = 0;
    run(m3x2depth);
    assert(depth == 1);
    m3x2depth[0] = 0xffff0102;
    assert(!p.Compile(m3x2depth, 13));
    m3x2depth[0] = 0xffff0103;
    m3x2depth[11] = 0xb0e40002;
    assert(!p.Compile(m3x2depth, 13));

    f.Diffuse[3] = .75f;
    f.Specular[0] = .125f; f.Specular[1] = .375f; f.Specular[2] = .625f; f.Specular[3] = .875f;
    const DWORD cmp[] = {0xffff0102, D3DSIO_DEF, 0xa00f0000, 0xbf800000, 0, 0x3f800000, 0xbf000000,
        D3DSIO_CMP, 0x800f0000, 0xa0e40000, 0x90e40000, 0x90e40001, D3DSIO_END};
    run(cmp);
    assert(color[0] == .125f && color[1] == .5f && color[2] == .25f && color[3] == .875f);
    const DWORD dp4[] = {0xffff0102, D3DSIO_DP4, 0x800f0000, 0x90e40000, 0x90e40000, D3DSIO_END};
    run(dp4);
    assert(color[0] == 1.875f && color[1] == 1.875f && color[2] == 1.875f && color[3] == 1.875f);
}
'''
with tempfile.TemporaryDirectory() as temp:
    binary = pathlib.Path(temp) / 'test'
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Werror', '-x', 'c++', '-', '-o', binary],
                   input=fixture + tokens + '\n#include "' + str(source) + '"\n' + checks,
                   text=True, check=True)
    subprocess.run([binary], check=True)
