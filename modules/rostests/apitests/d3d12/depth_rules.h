/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Depth bias, depth clip and depth clamp cases shared by the Direct3D 11 and 12 tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>

#define DEPTH_RULES_SIZE 16u

enum { DEPTH_SOLID, DEPTH_WIRE, DEPTH_LINE, DEPTH_POINT, DEPTH_SHAPES };
enum { DEPTH_D16, DEPTH_D24, DEPTH_D32, DEPTH_FORMATS };

static const char *const depth_shape_names[DEPTH_SHAPES] = { "solid", "wire", "line", "point" };
static const char *const depth_format_names[DEPTH_FORMATS] = { "D16", "D24", "D32" };

/* The shapes span x 2.5 to 12.5; the probed pixels lie on every shape, or on its outline for a wireframe. */
static const char depth_rules_source[] =
    "cbuffer constants : register(b0) { float z, slope, written; uint shape; };\n"
    "float4 at(float x, float y) { return float4(x / 8 - 1, 1 - y / 8, z + slope * x, 1); }\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{\n"
    "    if (shape == 2) return at(id ? 12.5 : 2.5, 2.5);\n"
    "    if (shape == 3) return at(6.5, 2.5);\n"
    "    return at(id & 1 ? 12.5 : 2.5, id & 2 ? 12.5 : 2.5);\n"
    "}\n"
    "float ps(float4 p : SV_Position) : SV_Target { return p.z; }\n"
    "float ps_depth(float4 p : SV_Position, out float depth : SV_Depth) : SV_Target { depth = written; return p.z; }\n";

static const struct
{
    const char *name;
    float z, slope;
    INT bias;
    float slope_bias, bias_clamp;
    BOOL clip;
    float min_depth, max_depth;
    BOOL writes;
    float written;
} depth_cases[] =
{
    { "plain",                  0.5f,    0,      0,       0,    0,      TRUE,  0,     1 },
    { "sloped",                 0.25f,   0.03f,  0,       0,    0,      TRUE,  0,     1 },
    { "viewport range",         0.5f,    0,      0,       0,    0,      TRUE,  0.25f, 0.75f },
    { "bias 1",                 0.5f,    0,      1,       0,    0,      TRUE,  0,     1 },
    { "bias 1000",              0.5f,    0,      1000,    0,    0,      TRUE,  0,     1 },
    { "bias -1000",             0.5f,    0,      -1000,   0,    0,      TRUE,  0,     1 },
    { "bias 100000",            0.3f,    0,      100000,  0,    0,      TRUE,  0,     1 },
    { "bias in a range",        0.5f,    0,      1000,    0,    0,      TRUE,  0.25f, 0.75f },
    { "bias on a slope",        0.25f,   0.03f,  1000,    0,    0,      TRUE,  0,     1 },
    { "slope bias",             0.25f,   0.03f,  0,       2,    0,      TRUE,  0,     1 },
    { "negative slope bias",    0.25f,   0.03f,  0,       -2,   0,      TRUE,  0,     1 },
    { "slope bias, falling",    0.75f,   -0.03f, 0,       2,    0,      TRUE,  0,     1 },
    { "slope bias, flat",       0.5f,    0,      0,       4,    0,      TRUE,  0,     1 },
    { "both biases",            0.25f,   0.03f,  1000,    1.5f, 0,      TRUE,  0,     1 },
    { "clamped bias",           0.25f,   0.03f,  0,       4,    0.02f,  TRUE,  0,     1 },
    { "clamped negative bias",  0.25f,   0.03f,  0,       -4,   -0.02f, TRUE,  0,     1 },
    { "clamp of another sign",  0.25f,   0.03f,  0,       2,    -0.02f, TRUE,  0,     1 },
    { "clamp without bias",     0.5f,    0,      0,       0,    0.02f,  TRUE,  0,     1 },
    { "bias beyond the range",  0.5f,    0.01f,  0,       60,   0,      TRUE,  0.25f, 0.625f },
    { "bias below the range",   0.5f,    0.01f,  0,       -60,  0,      TRUE,  0.375f, 1 },
    { "clipped far",            1.5f,    0,      0,       0,    0,      TRUE,  0,     1 },
    { "clipped near",           -0.5f,   0,      0,       0,    0,      TRUE,  0,     1 },
    { "unclipped far",          1.5f,    0,      0,       0,    0,      FALSE, 0,     1 },
    { "unclipped near",         -0.5f,   0,      0,       0,    0,      FALSE, 0,     1 },
    { "unclipped far range",    1.5f,    0,      0,       0,    0,      FALSE, 0.25f, 0.75f },
    { "unclipped near range",   -0.5f,   0,      0,       0,    0,      FALSE, 0.25f, 0.75f },
    { "unclipped, biased back", 1.25f,   0,      0,       0,    0,      FALSE, 0.25f, 0.5f },
    { "written",                0.5f,    0,      0,       0,    0,      TRUE,  0,     1,     TRUE, 0.125f },
    { "written above range",    0.5f,    0,      0,       0,    0,      TRUE,  0.25f, 0.75f, TRUE, 0.875f },
    { "written below range",    0.5f,    0,      0,       0,    0,      TRUE,  0.25f, 0.75f, TRUE, 0.125f },
    { "written above one",      0.5f,    0,      0,       0,    0,      FALSE, 0,     1,     TRUE, 2 },
    { "written below zero",     0.5f,    0,      0,       0,    0,      FALSE, 0,     1,     TRUE, -2 },
    { "written, biased",        0.5f,    0,      100000,  0,    0,      TRUE,  0,     1,     TRUE, 0.125f },
};

struct depth_expectation
{
    BOOL drawn;
    float input, stored, input_error, stored_error;
};

static inline float DepthBiasUnit(UINT format, float largest)
{
    int exponent;

    if (format == DEPTH_D16) return 1.0f / 65535;
    if (format == DEPTH_D24) return 1.0f / 16777215;
    frexpf(largest, &exponent);
    return ldexpf(1.0f, exponent - 1 - 23);
}

static inline void ExpectDepth(UINT index, UINT format, UINT shape, float x, struct depth_expectation *expected)
{
    const float range = depth_cases[index].max_depth - depth_cases[index].min_depth;
    const float left = (depth_cases[index].z + depth_cases[index].slope * 2.5f) * range + depth_cases[index].min_depth;
    const float right = (depth_cases[index].z + depth_cases[index].slope * 12.5f) * range + depth_cases[index].min_depth;
    const float largest = fabsf(left) > fabsf(right) ? fabsf(left) : fabsf(right);
    const float z = shape == DEPTH_POINT ? depth_cases[index].z + depth_cases[index].slope * 6.5f
        : depth_cases[index].z + depth_cases[index].slope * x;
    float bias = 0;

    expected->drawn = !depth_cases[index].clip || (z >= 0 && z <= 1);
    expected->input = z * range + depth_cases[index].min_depth;
    if (shape == DEPTH_SOLID || shape == DEPTH_WIRE)
    {
        bias = depth_cases[index].bias * DepthBiasUnit(format, largest);
        bias += depth_cases[index].slope_bias * fabsf(depth_cases[index].slope * range);
        if (depth_cases[index].bias_clamp > 0 && bias > depth_cases[index].bias_clamp) bias = depth_cases[index].bias_clamp;
        if (depth_cases[index].bias_clamp < 0 && bias < depth_cases[index].bias_clamp) bias = depth_cases[index].bias_clamp;
        if (depth_cases[index].bias || depth_cases[index].slope_bias) expected->input += bias;
    }
    expected->stored = depth_cases[index].writes ? depth_cases[index].written : expected->input;
    if (expected->stored < depth_cases[index].min_depth) expected->stored = depth_cases[index].min_depth;
    if (expected->stored > depth_cases[index].max_depth) expected->stored = depth_cases[index].max_depth;
    /* The slope is measured with less precision than the depth. */
    expected->input_error = 4.0f / 16777216 + fabsf(bias) / 1048576;
    /* Both 1/65535 and 2^-16 are in use as the smallest step of a 16-bit depth buffer. */
    if (format == DEPTH_D16) expected->input_error += fabsf(depth_cases[index].bias * (1.0f / 65535 - 1.0f / 65536));
    expected->stored_error = expected->input_error + (format == DEPTH_D16 ? 0.51f / 65535 : format == DEPTH_D24 ? 0.51f / 16777215 : 0);
}

static inline float DepthFromBits(UINT format, const void *data, UINT x)
{
    if (format == DEPTH_D16) return static_cast<const USHORT *>(data)[x] / 65535.0f;
    if (format == DEPTH_D24) return static_cast<float>((static_cast<const UINT *>(data)[x] & 0xffffff) / 16777215.0);
    return static_cast<const float *>(data)[x];
}

static inline void CheckDepth(UINT index, UINT format, UINT shape, const void *depth_row, const float *color_row)
{
    static const UINT pixels[] = { 6, 9 };

    for (UINT i = 0; i < RTL_NUMBER_OF(pixels) && (shape != DEPTH_POINT || !i); ++i)
    {
        const UINT x = pixels[i];
        const float stored = DepthFromBits(format, depth_row, x), input = color_row[x];
        struct depth_expectation expected;

        ExpectDepth(index, format, shape, x + 0.5f, &expected);
        if (!expected.drawn)
        {
            ok(input == -8, "%s, %s, %s, x %u: shader ran with depth %.9g\n", depth_cases[index].name,
                depth_format_names[format], depth_shape_names[shape], x, input);
            ok(stored == 0.0f, "%s, %s, %s, x %u: depth %.9g written\n", depth_cases[index].name,
                depth_format_names[format], depth_shape_names[shape], x, stored);
            continue;
        }
        ok(fabsf(input - expected.input) <= expected.input_error, "%s, %s, %s, x %u: shader read %.9g, expected %.9g\n",
            depth_cases[index].name, depth_format_names[format], depth_shape_names[shape], x, input, expected.input);
        ok(fabsf(stored - expected.stored) <= expected.stored_error, "%s, %s, %s, x %u: stored %.9g, expected %.9g\n",
            depth_cases[index].name, depth_format_names[format], depth_shape_names[shape], x, stored, expected.stored);
    }
}
