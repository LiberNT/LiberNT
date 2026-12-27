/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the system's shader compiler makes tessellation shaders a pipeline can use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <stdio.h>

static const char Source[] =
    "struct I { float4 p : POSITION; };\n"
    "struct T { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; };\n"
    "I vs(I i) { return i; }\n"
    "T factors(InputPatch<I, 3> p) { T t; t.e[0] = t.e[1] = t.e[2] = t.i = 1; return t; }\n"
    "[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"factors\")]\n"
    "I hs(InputPatch<I, 3> p, uint n : SV_OutputControlPointID) { return p[n]; }\n"
    "[domain(\"tri\")] float4 ds(T t, float3 l : SV_DomainLocation, const OutputPatch<I, 3> p) : SV_Position\n"
    "{ return p[0].p * l.x + p[1].p * l.y + p[2].p * l.z; }\n"
    "float4 ps(float4 p : SV_Position) : SV_Target0 { return p; }\n";

/* The library next to the test can be another one. */
static pD3DCompile SystemCompiler(void)
{
    WCHAR Path[MAX_PATH + 20];
    HMODULE Module;
    UINT Length = GetSystemDirectoryW(Path, MAX_PATH);

    lstrcpyW(Path + Length, L"\\d3dcompiler_47.dll");
    Module = LoadLibraryW(Path);
    return Module ? reinterpret_cast<pD3DCompile>(GetProcAddress(Module, "D3DCompile")) : D3DCompile;
}

static HRESULT CreateTessellated(struct d3d12_test_context *Context)
{
    static const char *const Entries[][2] = { { "vs", "vs_5_0" }, { "hs", "hs_5_0" }, { "ds", "ds_5_0" }, { "ps", "ps_5_0" } };
    static const D3D12_INPUT_ELEMENT_DESC Element = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,
                                                      D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    D3D12_ROOT_SIGNATURE_DESC RootDesc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    D3D12_SHADER_BYTECODE *const Stages[] = { &Desc.VS, &Desc.HS, &Desc.DS, &Desc.PS };
    ID3DBlob *Codes[ARRAYSIZE(Entries)] = {}, *Blob = NULL;
    const pD3DCompile Compile = SystemCompiler();
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12RootSignature *Root = NULL;
    HRESULT Hr;

    for (UINT Index = 0; Index < ARRAYSIZE(Entries); ++Index)
    {
        Hr = Compile(Source, sizeof(Source) - 1, NULL, NULL, NULL, Entries[Index][0], Entries[Index][1], 0, 0, &Codes[Index], NULL);
        if (FAILED(Hr)) return Hr;
        *Stages[Index] = { Codes[Index]->GetBufferPointer(), Codes[Index]->GetBufferSize() };
    }
    if (FAILED(Hr = D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL))) return Hr;
    if (FAILED(Hr = Context->device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(),
            __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Root)))) return Hr;
    Desc.pRootSignature = Root;
    Desc.InputLayout = { &Element, 1 };
    Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    Desc.NumRenderTargets = 1;
    Desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Desc.SampleMask = ~0u;
    Desc.SampleDesc.Count = 1;
    return Context->device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&Pipeline));
}

/* A shader the translator cannot read ends the process, so a process of its own creates the pipeline. */
START_TEST(hull_index)
{
    struct d3d12_test_context Context = {};
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = {};
    char **Argv, Path[MAX_PATH], Command[MAX_PATH + 40];
    DWORD Code = 0;

    if (winetest_get_mainargs(&Argv) >= 3)
        TerminateProcess(GetCurrentProcess(), d3d12_test_init(&Context) ? CreateTessellated(&Context) : E_FAIL);
    if (!d3d12_test_init(&Context))
    {
        skip("No D3D12 device\n");
        return;
    }
    d3d12_test_destroy(&Context);
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" hull_index child", Path);
    ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info), "CreateProcess: %lu\n", GetLastError());
    if (!Info.hProcess) return;
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    ok(Code == S_OK, "the program that created the pipeline ended with %#lx\n", Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}
