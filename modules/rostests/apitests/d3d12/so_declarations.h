/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream output declarations and whether Direct3D takes them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static const SO_ENTRY EntriesOne[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT StridesOne[] = { 8 };
static const SO_ENTRY Entries0[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides0[] = { 8 };
static const UINT Strides3[] = { 8 };
static const SO_ENTRY Entries9[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides9[] = { 8 };
static const SO_ENTRY Entries10[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides10[] = { 8 };
static const SO_ENTRY Entries11[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides11[] = { 8 };
static const SO_ENTRY Entries12[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides12[] = { 8 };
static const SO_ENTRY Entries13[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides13[] = { 8 };
static const SO_ENTRY Entries14[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides14[] = { 8 };
static const SO_ENTRY Entries15[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides15[] = { 8 };
static const SO_ENTRY Entries16[] = { { 1, "A", 0, 0, 2, 0 } };
static const UINT Strides16[] = { 8 };
static const SO_ENTRY Entries17[] = { { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries18[] = { { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries19[] = { { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries20[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides20[] = { 0 };
static const SO_ENTRY Entries21[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides21[] = { 4 };
static const SO_ENTRY Entries22[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides22[] = { 64 };
static const SO_ENTRY Entries23[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides23[] = { 10 };
static const SO_ENTRY Entries24[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides24[] = { 2048 };
static const SO_ENTRY Entries25[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides25[] = { 2052 };
static const SO_ENTRY Entries26[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides26[] = { 2044 };
static const SO_ENTRY Entries27[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides27[] = { 8, 4 };
static const SO_ENTRY Entries28[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides28[] = { 8, 0 };
static const SO_ENTRY Entries29[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides29[] = { 8, 3 };
static const SO_ENTRY Entries30[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides30[] = { 8, 4096 };
static const SO_ENTRY Entries31[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides31[] = { 8, 8, 8, 8 };
static const SO_ENTRY Entries32[] = { { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides32[] = { 8, 8, 8, 8, 8 };
static const SO_ENTRY Entries33[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const UINT Strides33[] = { 8 };
static const SO_ENTRY Entries34[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const UINT Strides34[] = { 8, 16 };
static const SO_ENTRY Entries35[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const SO_ENTRY Entries36[] = { { 0, "A", 0, 0, 2, 1 } };
static const UINT Strides36[] = { 0, 8 };
static const SO_ENTRY Entries37[] = { { 0, "A", 0, 0, 2, 1 } };
static const UINT Strides37[] = { 4, 8 };
static const SO_ENTRY Entries38[] = { { 0, "A", 0, 0, 2, 1 } };
static const UINT Strides38[] = { 3, 8 };
static const SO_ENTRY Entries39[] = { { 0, "A", 0, 0, 2, 1 } };
static const UINT Strides39[] = { 4096, 8 };
static const SO_ENTRY Entries40[] = { { 0, "A", 0, 0, 2, 3 } };
static const UINT Strides40[] = { 0, 0, 0, 8 };
static const SO_ENTRY Entries41[] = { { 0, "A", 0, 0, 2, 4 } };
static const UINT Strides41[] = { 8 };
static const SO_ENTRY Entries42[] = { { 0, "A", 0, 0, 2, 4 } };
static const SO_ENTRY Entries43[] = { { 4, "A", 0, 0, 2, 0 } };
static const UINT Strides43[] = { 8 };
static const SO_ENTRY Entries44[] = { { 1, "B", 0, 0, 3, 0 } };
static const UINT Strides44[] = { 12 };
static const SO_ENTRY Entries45[] = { { 1, "A", 0, 0, 2, 0 } };
static const UINT Strides45[] = { 8 };
static const SO_ENTRY Entries46[] = { { 0, "X", 0, 0, 2, 0 } };
static const UINT Strides46[] = { 8 };
static const SO_ENTRY Entries47[] = { { 0, "A", 1, 0, 2, 0 } };
static const UINT Strides47[] = { 8 };
static const SO_ENTRY Entries48[] = { { 0, "a", 0, 0, 2, 0 } };
static const UINT Strides48[] = { 8 };
static const SO_ENTRY Entries49[] = { { 0, "sv_position", 0, 0, 4, 0 } };
static const UINT Strides49[] = { 16 };
static const SO_ENTRY Entries50[] = { { 2, "C1", 0, 0, 4, 0 } };
static const UINT Strides50[] = { 16 };
static const SO_ENTRY Entries51[] = { { 2, "C", 1, 0, 4, 0 } };
static const UINT Strides51[] = { 16 };
static const SO_ENTRY Entries52[] = { { 0, "", 0, 0, 2, 0 } };
static const UINT Strides52[] = { 8 };
static const SO_ENTRY Entries53[] = { { 0, "A", 0, 0, 0, 0 } };
static const UINT Strides53[] = { 8 };
static const SO_ENTRY Entries54[] = { { 0, "A", 0, 0, 0, 0 } };
static const SO_ENTRY Entries55[] = { { 0, "A", 0, 0, 3, 0 } };
static const UINT Strides55[] = { 12 };
static const SO_ENTRY Entries56[] = { { 0, "A", 0, 1, 1, 0 } };
static const UINT Strides56[] = { 4 };
static const SO_ENTRY Entries57[] = { { 0, "A", 0, 1, 2, 0 } };
static const UINT Strides57[] = { 8 };
static const SO_ENTRY Entries58[] = { { 0, "A", 0, 2, 1, 0 } };
static const UINT Strides58[] = { 4 };
static const SO_ENTRY Entries59[] = { { 0, "SV_Position", 0, 4, 1, 0 } };
static const UINT Strides59[] = { 4 };
static const SO_ENTRY Entries60[] = { { 0, "SV_Position", 0, 0, 5, 0 } };
static const UINT Strides60[] = { 20 };
static const SO_ENTRY Entries61[] = { { 0, "SV_Position", 0, 3, 2, 0 } };
static const UINT Strides61[] = { 8 };
static const SO_ENTRY Entries62[] = { { 1, "SV_RenderTargetArrayIndex", 0, 0, 1, 0 } };
static const UINT Strides62[] = { 4 };
static const SO_ENTRY Entries63[] = { { 1, "SV_RenderTargetArrayIndex", 0, 3, 1, 0 } };
static const UINT Strides63[] = { 4 };
static const SO_ENTRY Entries64[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides64[] = { 16 };
static const SO_ENTRY Entries65[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "A", 0, 0, 2, 1 } };
static const UINT Strides65[] = { 8, 8 };
static const SO_ENTRY Entries66[] = { { 0, "SV_Position", 0, 0, 3, 0 }, { 0, "SV_Position", 0, 2, 2, 0 } };
static const UINT Strides66[] = { 20 };
static const SO_ENTRY Entries67[] = { { 0, "SV_Position", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 2, 2, 0 } };
static const UINT Strides67[] = { 16 };
static const SO_ENTRY Entries68[] = { { 0, "SV_Position", 0, 2, 2, 0 }, { 0, "SV_Position", 0, 0, 2, 0 } };
static const UINT Strides68[] = { 16 };
static const SO_ENTRY Entries69[] = { { 0, "SV_Position", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 2, 2, 1 } };
static const UINT Strides69[] = { 8, 8 };
static const SO_ENTRY Entries70[] = { { 0, "A", 0, 0, 2, 0 }, { 1, "B", 0, 0, 3, 0 } };
static const UINT Strides70[] = { 20 };
static const SO_ENTRY Entries71[] = { { 0, "A", 0, 0, 2, 0 }, { 1, "B", 0, 0, 3, 1 } };
static const UINT Strides71[] = { 8, 12 };
static const SO_ENTRY Entries72[] = { { 0, NULL, 0, 0, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides72[] = { 16 };
static const SO_ENTRY Entries73[] = { { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 2, 0 } };
static const UINT Strides73[] = { 16 };
static const SO_ENTRY Entries74[] = { { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 2, 0 } };
static const UINT Strides74[] = { 8 };
static const SO_ENTRY Entries75[] = { { 0, NULL, 0, 0, 2, 0 } };
static const UINT Strides75[] = { 8 };
static const SO_ENTRY Entries76[] = { { 0, NULL, 0, 0, 2, 0 } };
static const SO_ENTRY Entries77[] = { { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 2, 1 } };
static const UINT Strides77[] = { 8, 8 };
static const SO_ENTRY Entries78[] = { { 0, NULL, 1, 0, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides78[] = { 16 };
static const SO_ENTRY Entries79[] = { { 0, NULL, 0, 1, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides79[] = { 16 };
static const SO_ENTRY Entries80[] = { { 0, NULL, 0, 0, 0, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides80[] = { 8 };
static const SO_ENTRY Entries81[] = { { 0, NULL, 0, 0, 5, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides81[] = { 28 };
static const SO_ENTRY Entries82[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides82[] = { 1028 };
static const SO_ENTRY Entries83[] = { { 1, NULL, 0, 0, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides83[] = { 16 };
static const SO_ENTRY Entries84[] = { { 4, NULL, 0, 0, 2, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides84[] = { 16 };
static const SO_ENTRY Entries85[] = { { 4, NULL, 0, 0, 2, 1 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides85[] = { 8, 8 };
static const SO_ENTRY Entries86[] = { { 0, NULL, 0, 0, 2, 4 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides86[] = { 8 };
static const SO_ENTRY Entries87[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides87[] = { 2048 };
static const SO_ENTRY Entries88[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides88[] = { 2048 };
static const SO_ENTRY Entries89[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries90[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries91[] = { { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 255, 0 }, { 0, NULL, 0, 0, 1, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries92[] = { { 0, NULL, 0, 0, 62, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries93[] = { { 0, NULL, 0, 0, 63, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries94[] = { { 0, NULL, 0, 0, 62, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides94[] = { 256 };
static const SO_ENTRY Entries95[] = { { 0, NULL, 0, 0, 63, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides95[] = { 260 };
static const SO_ENTRY Entries96[] = { { 0, NULL, 0, 0, 126, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries97[] = { { 0, NULL, 0, 0, 127, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries98[] = { { 0, NULL, 0, 0, 128, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const SO_ENTRY Entries99[] = { { 0, NULL, 0, 0, 126, 0 }, { 0, "A", 0, 0, 2, 0 } };
static const UINT Strides99[] = { 2048 };
static const SO_ENTRY Entries100[] = { { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 126, 0 } };
static const SO_ENTRY Entries101[] = { { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 127, 0 } };
static const SO_ENTRY Entries102[] = { { 0, NULL, 0, 0, 63, 0 }, { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 63, 0 } };
static const SO_ENTRY Entries103[] = { { 0, NULL, 0, 0, 63, 0 }, { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 64, 0 } };
static const SO_ENTRY Entries104[] = { { 0, NULL, 0, 0, 62, 0 }, { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 60, 1 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const SO_ENTRY Entries105[] = { { 0, NULL, 0, 0, 62, 0 }, { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 61, 1 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const SO_ENTRY Entries106[] = { { 0, NULL, 0, 0, 126, 0 }, { 0, "A", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 124, 1 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const SO_ENTRY Entries107[] = { { 0, NULL, 0, 0, 126, 0 }, { 0, "A", 0, 0, 2, 0 }, { 1, NULL, 0, 0, 125, 1 }, { 1, "B", 0, 0, 3, 1 } };
static const SO_ENTRY Entries108[] = { { 0, "A", 0, 0, 1, 1 }, { 0, "A", 0, 1, 1, 1 } };
static const SO_ENTRY Entries109[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const SO_ENTRY Entries110[] = { { 0, NULL, 0, 0, 2, 1 }, { 0, "A", 0, 0, 2, 1 } };
static const SO_ENTRY Entries111[] = { { 0, NULL, 0, 0, 2, 0 }, { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 1 } };
static const SO_ENTRY Entries112[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 1 }, { 0, "SV_Position", 0, 0, 2, 2 }, { 0, "SV_Position", 0, 2, 2, 3 } };
static const SO_ENTRY Entries113[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 1 }, { 0, "SV_Position", 0, 0, 2, 2 }, { 0, "SV_Position", 0, 2, 2, 3 } };
static const UINT Strides113[] = { 4, 4, 8, 8 };
static const SO_ENTRY Entries114[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const UINT Strides114[] = { 0 };
static const SO_ENTRY Entries115[] = { { 0, "A", 0, 0, 2, 0 }, { 0, "SV_Position", 0, 0, 4, 1 } };
static const UINT Strides115[] = { 0, 0 };
static const SO_ENTRY Entries116[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 0, 1, 0 }, { 0, "SV_Position", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 2, 1, 0 }, { 0, "SV_Position", 0, 3, 1, 0 } };
static const SO_ENTRY Entries117[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 0, 1, 0 }, { 0, "SV_Position", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 2, 1, 0 }, { 0, "SV_Position", 0, 3, 1, 0 } };
static const UINT Strides117[] = { 24 };
static const SO_ENTRY Entries118[] = { { 0, "A", 0, 0, 1, 0 }, { 0, "A", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 0, 1, 0 }, { 0, "SV_Position", 0, 1, 1, 0 }, { 0, "SV_Position", 0, 2, 1, 0 }, { 0, "SV_Position", 0, 3, 1, 1 } };
static const SO_ENTRY Entries119[] = { { 0, "A0", 0, 0, 2, 0 } };
static const UINT Strides119[] = { 8 };
static const SO_ENTRY Entries120[] = { { 0, "A", 0, 0, 2, 0 }, { 1, "B", 0, 0, 3, 1 }, { 2, "C", 0, 0, 4, 2 }, { 3, "D", 0, 0, 4, 3 } };
static const UINT Strides120[] = { 8, 12, 16, 16 };
static const SO_ENTRY Entries121[] = { { 0, "A", 0, 0, 2, 0 }, { 1, "B", 0, 0, 3, 1 }, { 2, "C", 0, 0, 4, 2 }, { 3, "D", 0, 0, 4, 3 } };
static const UINT Strides121[] = { 8, 12, 16 };
static const SO_ENTRY Entries122[] = { { 0, "A", 0, 0, 2, 0 }, { 1, "B", 0, 0, 3, 1 }, { 2, "C", 0, 0, 4, 2 }, { 3, "D", 0, 0, 4, 3 } };
static const UINT Strides122[] = { 8, 0, 16, 16 };
static const SO_ENTRY Entries123[] = { { 2, "SV_ClipDistance", 0, 0, 1, 0 } };
static const UINT Strides123[] = { 4 };
static const SO_ENTRY Entries124[] = { { 3, "SV_PrimitiveID", 0, 0, 1, 0 } };
static const UINT Strides124[] = { 4 };
static const SO_ENTRY Entries125[] = { { 1, "SV_Position", 0, 0, 4, 0 } };
static const UINT Strides125[] = { 16 };

/* The shaders are those of so_streams.hlsl. A NULL name is a gap. */
static const struct
{
    const char *Name;
    BOOL Vertex;
    UINT Rasterized;
    UINT Count;
    const SO_ENTRY *Entries;
    UINT StrideCount;
    const UINT *Strides;
    HRESULT Result11;
    HRESULT Result12;
    /* Direct3D 11 at feature level 10.1. */
    HRESULT ResultLevel10;
    /* Direct3D 10, for the declarations that its interface can express. */
    HRESULT Result10;
} Declarations[] =
{
    { "one entry", FALSE, 0, 1, Entries0, 1, Strides0, S_OK, S_OK, S_OK, S_OK },
    { "no entries, no strides", FALSE, 0, 0, NULL, 0, NULL, S_OK, S_OK, S_OK, S_OK },
    { "no entries, a pointer", FALSE, 0, 0, EntriesOne, 0, NULL, E_INVALIDARG, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "no entries, a stride", FALSE, 0, 0, NULL, 1, Strides3, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "no entries, a vertex shader", TRUE, 0, 0, NULL, 0, NULL, E_INVALIDARG, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "no entries, stream 1", FALSE, 1, 0, NULL, 0, NULL, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "no entries, stream 3", FALSE, 3, 0, NULL, 0, NULL, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "no entries, stream 4", FALSE, 4, 0, NULL, 0, NULL, E_INVALIDARG, S_OK, E_INVALIDARG, S_OK },
    { "no entries, nothing drawn", FALSE, ~0u, 0, NULL, 0, NULL, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "stream 4 drawn", FALSE, 4, 1, Entries9, 1, Strides9, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "stream 0xfffffffe drawn", FALSE, 4294967294u, 1, Entries10, 1, Strides10, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "stream 3 drawn", FALSE, 3, 1, Entries11, 1, Strides11, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "nothing drawn", FALSE, ~0u, 1, Entries12, 1, Strides12, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "vertex shader", TRUE, 0, 1, Entries13, 1, Strides13, S_OK, S_OK, S_OK, S_OK },
    { "vertex shader, nothing drawn", TRUE, ~0u, 1, Entries14, 1, Strides14, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "vertex shader, stream 1 drawn", TRUE, 1, 1, Entries15, 1, Strides15, S_OK, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "vertex shader, stream 1 captured", TRUE, 0, 1, Entries16, 1, Strides16, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "null strides", FALSE, 0, 1, Entries17, 0, NULL, S_OK, S_OK, S_OK, E_INVALIDARG },
    { "null strides, count 1", FALSE, 0, 1, Entries18, 1, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "strides without a count", FALSE, 0, 1, Entries19, 0, StridesOne, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "stride 0", FALSE, 0, 1, Entries20, 1, Strides20, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "stride too small", FALSE, 0, 1, Entries21, 1, Strides21, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "stride larger", FALSE, 0, 1, Entries22, 1, Strides22, S_OK, S_OK, S_OK, S_OK },
    { "stride not a multiple of 4", FALSE, 0, 1, Entries23, 1, Strides23, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "stride 2048", FALSE, 0, 1, Entries24, 1, Strides24, S_OK, S_OK, S_OK, S_OK },
    { "stride 2052", FALSE, 0, 1, Entries25, 1, Strides25, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "stride 2044", FALSE, 0, 1, Entries26, 1, Strides26, S_OK, S_OK, S_OK, S_OK },
    { "stride of an unused slot", FALSE, 0, 1, Entries27, 2, Strides27, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "stride 0 of an unused slot", FALSE, 0, 1, Entries28, 2, Strides28, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "odd stride of an unused slot", FALSE, 0, 1, Entries29, 2, Strides29, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "large stride of an unused slot", FALSE, 0, 1, Entries30, 2, Strides30, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "four strides", FALSE, 0, 1, Entries31, 4, Strides31, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "five strides", FALSE, 0, 1, Entries32, 5, Strides32, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "second slot without its stride", FALSE, 0, 2, Entries33, 1, Strides33, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "second slot with both strides", FALSE, 0, 2, Entries34, 2, Strides34, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "second slot, null strides", FALSE, 0, 2, Entries35, 0, NULL, S_OK, S_OK, S_OK, S_OK },
    { "only the second slot", FALSE, 0, 1, Entries36, 2, Strides36, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "only the second slot, first stride 4", FALSE, 0, 1, Entries37, 2, Strides37, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "only the second slot, first stride 3", FALSE, 0, 1, Entries38, 2, Strides38, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "only the second slot, first stride 4096", FALSE, 0, 1, Entries39, 2, Strides39, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "only the last slot", FALSE, 0, 1, Entries40, 4, Strides40, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "slot 4", FALSE, 0, 1, Entries41, 1, Strides41, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "slot 4, null strides", FALSE, 0, 1, Entries42, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "stream 4", FALSE, 0, 1, Entries43, 1, Strides43, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "stream 1", FALSE, 0, 1, Entries44, 1, Strides44, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "wrong stream", FALSE, 0, 1, Entries45, 1, Strides45, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "unknown name", FALSE, 0, 1, Entries46, 1, Strides46, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "unknown index", FALSE, 0, 1, Entries47, 1, Strides47, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "lower case", FALSE, 0, 1, Entries48, 1, Strides48, S_OK, S_OK, S_OK, S_OK },
    { "lower case position", FALSE, 0, 1, Entries49, 1, Strides49, S_OK, S_OK, S_OK, S_OK },
    { "index in the name", FALSE, 0, 1, Entries50, 1, Strides50, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "index", FALSE, 0, 1, Entries51, 1, Strides51, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "empty name", FALSE, 0, 1, Entries52, 1, Strides52, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "no components", FALSE, 0, 1, Entries53, 1, Strides53, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "no components, null strides", FALSE, 0, 1, Entries54, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "more components than declared", FALSE, 0, 1, Entries55, 1, Strides55, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "second component", FALSE, 0, 1, Entries56, 1, Strides56, S_OK, S_OK, S_OK, S_OK },
    { "past the last component", FALSE, 0, 1, Entries57, 1, Strides57, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "start 2", FALSE, 0, 1, Entries58, 1, Strides58, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "start 4", FALSE, 0, 1, Entries59, 1, Strides59, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "five components", FALSE, 0, 1, Entries60, 1, Strides60, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "start 3 count 2", FALSE, 0, 1, Entries61, 1, Strides61, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "packed value", FALSE, 0, 1, Entries62, 1, Strides62, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "packed value, start 3", FALSE, 0, 1, Entries63, 1, Strides63, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "same twice", FALSE, 0, 2, Entries64, 1, Strides64, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "same twice, two slots", FALSE, 0, 2, Entries65, 2, Strides65, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "overlap", FALSE, 0, 2, Entries66, 1, Strides66, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "split", FALSE, 0, 2, Entries67, 1, Strides67, S_OK, S_OK, S_OK, S_OK },
    { "split backwards", FALSE, 0, 2, Entries68, 1, Strides68, S_OK, S_OK, S_OK, S_OK },
    { "split over slots", FALSE, 0, 2, Entries69, 2, Strides69, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "two streams in one slot", FALSE, 0, 2, Entries70, 1, Strides70, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "two streams in two slots", FALSE, 0, 2, Entries71, 2, Strides71, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "gap first", FALSE, 0, 2, Entries72, 1, Strides72, S_OK, S_OK, S_OK, S_OK },
    { "gap last", FALSE, 0, 2, Entries73, 1, Strides73, S_OK, S_OK, S_OK, S_OK },
    { "gap last, stride too small", FALSE, 0, 2, Entries74, 1, Strides74, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "only a gap", FALSE, 0, 1, Entries75, 1, Strides75, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "only a gap, null strides", FALSE, 0, 1, Entries76, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "only a gap in the second slot", FALSE, 0, 2, Entries77, 2, Strides77, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "gap with an index", FALSE, 0, 2, Entries78, 1, Strides78, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap with a start", FALSE, 0, 2, Entries79, 1, Strides79, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap of nothing", FALSE, 0, 2, Entries80, 1, Strides80, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap of 5", FALSE, 0, 2, Entries81, 1, Strides81, S_OK, S_OK, S_OK, S_OK },
    { "gap of 255", FALSE, 0, 2, Entries82, 1, Strides82, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap in another stream", FALSE, 0, 2, Entries83, 1, Strides83, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "gap in stream 4", FALSE, 0, 2, Entries84, 1, Strides84, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "gap in stream 4 alone in its slot", FALSE, 0, 2, Entries85, 2, Strides85, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "gap in slot 4", FALSE, 0, 2, Entries86, 1, Strides86, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "two gaps of 255", FALSE, 0, 3, Entries87, 1, Strides87, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "three gaps of 255", FALSE, 0, 4, Entries88, 1, Strides88, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "three gaps of 255, null strides", FALSE, 0, 4, Entries89, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gaps up to 2048 bytes", FALSE, 0, 3, Entries90, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gaps past 2048 bytes", FALSE, 0, 4, Entries91, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap of 62", FALSE, 0, 2, Entries92, 0, NULL, S_OK, S_OK, S_OK, E_INVALIDARG },
    { "gap of 63", FALSE, 0, 2, Entries93, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap of 62, stride", FALSE, 0, 2, Entries94, 1, Strides94, S_OK, S_OK, S_OK, S_OK },
    { "gap of 63, stride", FALSE, 0, 2, Entries95, 1, Strides95, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap of 126", FALSE, 0, 2, Entries96, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap of 127", FALSE, 0, 2, Entries97, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap of 128", FALSE, 0, 2, Entries98, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "gap of 126, larger stride", FALSE, 0, 2, Entries99, 1, Strides99, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap of 126 behind", FALSE, 0, 2, Entries100, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap of 127 behind", FALSE, 0, 2, Entries101, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "two gaps, 128 components", FALSE, 0, 3, Entries102, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "two gaps, 129 components", FALSE, 0, 3, Entries103, 0, NULL, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "two slots, 128 components", FALSE, 0, 4, Entries104, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "two slots, 129 components", FALSE, 0, 4, Entries105, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "two slots, 128 components each", FALSE, 0, 4, Entries106, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "two streams, 128 components each", FALSE, 0, 4, Entries107, 0, NULL, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "two values in the second slot", FALSE, 0, 2, Entries108, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "two values in the first slot, one in the second", FALSE, 0, 3, Entries109, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap in the second slot", FALSE, 0, 2, Entries110, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "gap in the first slot, data in the second", FALSE, 0, 3, Entries111, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "one value in every slot", FALSE, 0, 4, Entries112, 0, NULL, S_OK, S_OK, S_OK, S_OK },
    { "one value in every slot, strides", FALSE, 0, 4, Entries113, 4, Strides113, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "one value in two slots, stride 0", FALSE, 0, 2, Entries114, 1, Strides114, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "one value in two slots, two strides 0", FALSE, 0, 2, Entries115, 2, Strides115, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "six values in one slot", FALSE, 0, 6, Entries116, 0, NULL, S_OK, S_OK, S_OK, E_INVALIDARG },
    { "six values in one slot, stride", FALSE, 0, 6, Entries117, 1, Strides117, S_OK, S_OK, S_OK, S_OK },
    { "six values, the last in the second slot", FALSE, 0, 6, Entries118, 0, NULL, S_OK, S_OK, E_INVALIDARG, E_INVALIDARG },
    { "name that ends with a digit, gap shape", FALSE, 0, 1, Entries119, 1, Strides119, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG },
    { "every stream in one slot each", FALSE, 0, 4, Entries120, 4, Strides120, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "every stream, one stride missing", FALSE, 0, 4, Entries121, 3, Strides121, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "every stream, one stride 0", FALSE, 0, 4, Entries122, 4, Strides122, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
    { "clip distance", FALSE, 0, 1, Entries123, 1, Strides123, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "primitive id", FALSE, 0, 1, Entries124, 1, Strides124, S_OK, S_OK, E_INVALIDARG, S_OK },
    { "position of another stream", FALSE, 0, 1, Entries125, 1, Strides125, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, S_OK },
};
