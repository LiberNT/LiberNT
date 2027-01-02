/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shaders of descriptor_tables.h, compiled with fxc 10.0.26100.0 and
 *              /Qstrip_reflect /Qstrip_debug /enable_unbounded_descriptor_tables
 *              TablesCompute:          /T cs_5_1 /E compute
 *              TablesComputeUnbounded: /T cs_5_1 /E compute /DUNBOUNDED
 *              TablesVertex:           /T vs_5_1 /E vertex
 *              TablesPixel:            /T ps_5_1 /E pixel
 *              TablesPixelUnbounded:   /T ps_5_1 /E pixel /DUNBOUNDED
 *              TablesMore:             /T cs_5_1 /E more /DMORE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef MORE
Texture2D<float> replaced : register(t0);
#define T1(n) Texture2D<float> single##n : register(t##n, space2);
T1(0) T1(1) T1(2) T1(3) T1(4) T1(5) T1(6) T1(7) T1(8) T1(9) T1(10) T1(11) T1(12)
T1(13) T1(14) T1(15) T1(16) T1(17) T1(18) T1(19) T1(20) T1(21) T1(22) T1(23) T1(24) T1(25)
T1(26) T1(27) T1(28) T1(29) T1(30) T1(31) T1(32) T1(33) T1(34) T1(35) T1(36) T1(37) T1(38)
T1(39) T1(40) T1(41) T1(42) T1(43) T1(44) T1(45) T1(46) T1(47) T1(48) T1(49) T1(50) T1(51)
T1(52) T1(53) T1(54) T1(55) T1(56) T1(57) T1(58) T1(59) T1(60) T1(61) T1(62) T1(63) T1(64)
T1(65) T1(66) T1(67) T1(68) T1(69) T1(70) T1(71) T1(72) T1(73) T1(74) T1(75) T1(76) T1(77)
T1(78) T1(79) T1(80) T1(81) T1(82) T1(83) T1(84) T1(85) T1(86) T1(87) T1(88) T1(89) T1(90)
T1(91) T1(92) T1(93) T1(94) T1(95) T1(96) T1(97) T1(98) T1(99) T1(100) T1(101) T1(102) T1(103)
T1(104) T1(105) T1(106) T1(107) T1(108) T1(109) T1(110) T1(111) T1(112) T1(113) T1(114) T1(115) T1(116)
T1(117) T1(118) T1(119) T1(120) T1(121) T1(122) T1(123) T1(124) T1(125) T1(126) T1(127) T1(128) T1(129)
Texture2D<float> mips[3] : register(t0, space1);
ByteAddressBuffer root : register(t0, space3);
SamplerState late[] : register(s0);
RWByteAddressBuffer result : register(u0);
cbuffer constants : register(b0) { uint count; uint read_replaced; };

[numthreads(1, 1, 1)]
void more()
{
    float value = 7;

#define R1(n) result.Store(n * 4, asuint(single##n.Load(int3(0, 0, 0))));
R1(0) R1(1) R1(2) R1(3) R1(4) R1(5) R1(6) R1(7) R1(8) R1(9) R1(10) R1(11) R1(12)
R1(13) R1(14) R1(15) R1(16) R1(17) R1(18) R1(19) R1(20) R1(21) R1(22) R1(23) R1(24) R1(25)
R1(26) R1(27) R1(28) R1(29) R1(30) R1(31) R1(32) R1(33) R1(34) R1(35) R1(36) R1(37) R1(38)
R1(39) R1(40) R1(41) R1(42) R1(43) R1(44) R1(45) R1(46) R1(47) R1(48) R1(49) R1(50) R1(51)
R1(52) R1(53) R1(54) R1(55) R1(56) R1(57) R1(58) R1(59) R1(60) R1(61) R1(62) R1(63) R1(64)
R1(65) R1(66) R1(67) R1(68) R1(69) R1(70) R1(71) R1(72) R1(73) R1(74) R1(75) R1(76) R1(77)
R1(78) R1(79) R1(80) R1(81) R1(82) R1(83) R1(84) R1(85) R1(86) R1(87) R1(88) R1(89) R1(90)
R1(91) R1(92) R1(93) R1(94) R1(95) R1(96) R1(97) R1(98) R1(99) R1(100) R1(101) R1(102) R1(103)
R1(104) R1(105) R1(106) R1(107) R1(108) R1(109) R1(110) R1(111) R1(112) R1(113) R1(114) R1(115) R1(116)
R1(117) R1(118) R1(119) R1(120) R1(121) R1(122) R1(123) R1(124) R1(125) R1(126) R1(127) R1(128) R1(129)
    result.Store(520, root.Load(0));
    [branch] if (read_replaced) value = replaced.Load(int3(0, 0, 0));
    result.Store(524, asuint(value));
    for (uint i = 0; i < 3; ++i) result.Store(528 + i * 4, asuint(mips[i].SampleLevel(late[0], 0.5, 0)));
    for (uint k = 0; k < count; ++k)
        result.Store(540 + k * 4, asuint(single1.SampleLevel(late[NonUniformResourceIndex(k)], float2(5, 0.5), 0)));
}
#else
#ifdef UNBOUNDED
Texture2D<float> images[] : register(t0);
SamplerState filters[] : register(s0);
#else
Texture2D<float> images[200] : register(t0);
SamplerState filters[40] : register(s0);
#endif
Buffer<float> buffers[] : register(t0, space1);
Texture2D<float> unused : register(t0, space2);
Texture2D<uint> numbers[2] : register(t0, space3);
Texture2D<float> constant[8] : register(t0, space4);
Texture2D<float> high[] : register(t0, space5);
Texture2D<float> higher[] : register(t0, space6);
SamplerState fixed : register(s0, space1);
RWByteAddressBuffer result : register(u0);
cbuffer constants : register(b0) { uint skipped; uint read_unused; };

#define at(i) NonUniformResourceIndex(i)

[numthreads(64, 1, 1)]
void compute(uint t : SV_DispatchThreadID)
{
    uint width, height, size;
    float value = 7;

    [branch] if (t >= 200 || t == skipped) return;
    [branch] if (read_unused) value = unused.Load(int3(0, 0, 0));
    images[at(t)].GetDimensions(width, height);
    buffers[at(t % 100)].GetDimensions(size);
    result.Store4(t * 48, asuint(float4(images[at(t)].Load(int3(0, 0, 0)), images[at(t)].SampleLevel(filters[at(t % 40)], 5, 0),
                                        images[at(t)].SampleLevel(fixed, 5, 0), width * 100 + height)));
    result.Store4(t * 48 + 16, asuint(float4(images[at(t)].Gather(filters[at(t % 40)], 5).x, buffers[at(t % 100)][0], size,
                                             value)));
    result.Store3(t * 48 + 32, asuint(float3(numbers[at(t % 2)].Gather(filters[at(t % 40)], 0.5).w,
                                             constant[1].Load(int3(0, 0, 0)) + constant[3].SampleLevel(fixed, 0.5, 0) +
                                             high[70].Load(int3(0, 0, 0)) + higher[130].Load(int3(0, 0, 0)),
                                             constant[2].SampleLevel(filters[at(t % 40)], 5, 0))));
}

float4 vertex(uint i : SV_VertexID) : SV_Position
{
    return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1);
}

float4 pixel(float4 p : SV_Position) : SV_Target
{
    uint i = (uint)p.x + (uint)p.y * 16;
    float4 color = 0;

    [branch] if (i < 200 && i != skipped)
        color = float4(images[at(i)].Load(int3(0, 0, 0)), images[at(i)].SampleLevel(filters[at(i % 40)], 5, 0),
                       images[at(i)].SampleLevel(fixed, 5, 0), buffers[at(i % 100)][0]);
    return color;
}
#endif
