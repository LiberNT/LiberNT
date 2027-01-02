/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shader-visible sampler heaps can be as large as the driver reports
 * COPYRIGHT:   Copyright 2026 takamorita <319565648+takamorita@users.noreply.github.com>
 */

#include "../../../dll/directx/wine/d3d12/runtime/runtime_private.h"

#include <limits.h>
#include <stdio.h>
#include <strings.h>

#define _stricmp strcasecmp

#include "../../../dll/directx/wine/d3d12/runtime/format.c"
#include "../../../dll/directx/wine/d3d12/runtime/runtime.c"
#include "../../../dll/directx/wine/d3d12/runtime/resource.c"
#include "../../../dll/directx/wine/d3d12/runtime/view.c"

static int Checks, Failures;

static const struct d3d12_runtime_callbacks Callbacks;

static void
Check(const struct d3d12_runtime *Runtime, UINT Count, UINT Flags, HRESULT Expected)
{
    D3D12_DESCRIPTOR_HEAP_DESC Desc = { D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, Count, Flags };
    void *Out;
    HRESULT hr = d3d12_runtime_check_descriptor_heap(Runtime, &Desc, &Out);

    ++Checks;
    if (hr != Expected)
    {
        printf("FAIL: %u samplers, flags %u, limit %u: got %#x, expected %#x\n", Count, Flags,
                Runtime->max_sampler_heap_size, (unsigned)hr, (unsigned)Expected);
        ++Failures;
    }
}

int
main(void)
{
    static const UINT Limits[] = { D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE, 4000, 4096 };
    struct d3d12_runtime Runtime;
    HRESULT Removed = S_OK;
    UINT i;

    d3d12_runtime_init(&Runtime, &Callbacks, NULL, &Removed, 1);
    Check(&Runtime, 2048, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, S_OK);
    Check(&Runtime, 2049, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, E_INVALIDARG);
    for (i = 0; i < ARRAY_SIZE(Limits); ++i)
    {
        Runtime.max_sampler_heap_size = Limits[i];
        Check(&Runtime, Limits[i], D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, S_OK);
        Check(&Runtime, Limits[i] + 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, E_INVALIDARG);
        Check(&Runtime, Limits[i] + 1, 0, S_OK);
    }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
