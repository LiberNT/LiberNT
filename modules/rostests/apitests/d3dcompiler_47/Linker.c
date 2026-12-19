/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the shader linker: its calls, its errors and what the linked shaders compute
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include "linker_libraries.h"

#define CALL(object, method, ...) (object)->lpVtbl->method(object, ##__VA_ARGS__)
#define FLG "ID3D11FunctionLinkingGraph::"
#define LINKER "ID3D11Linker::"

static HRESULT (WINAPI *pD3DLoadModule)(const void *, SIZE_T, ID3D11Module **);
static HRESULT (WINAPI *pD3DCreateLinker)(ID3D11Linker **);
static HRESULT (WINAPI *pD3DCreateFunctionLinkingGraph)(UINT, ID3D11FunctionLinkingGraph **);
static HRESULT (WINAPI *pD3DReflect)(const void *, SIZE_T, REFIID, void **);
static HRESULT (WINAPI *pCompileShader)(const void *, SIZE_T, const char *, const D3D_SHADER_MACRO *, ID3DInclude *,
                                     const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);

static ID3D11Module *Module50, *Module40, *Module93;

#define PARAMETER(Name, Semantic, Type, Class, Rows, Columns, Flags) \
    { Name, Semantic, D3D_SVT_##Type, D3D_SVC_##Class, Rows, Columns, D3D_INTERPOLATION_UNDEFINED, Flags, 0, 0, 0, 0 }

enum { IN_POSITION, IN_COLOR, IN_UV, IN_SCALAR, IN_INT, IN_UINT, IN_COUNT };

static const D3D11_PARAMETER_DESC Inputs[IN_COUNT] =
{
    PARAMETER("pos", "SV_POSITION", FLOAT, VECTOR, 1, 4, D3D_PF_IN),
    PARAMETER("col", "COLOR0", FLOAT, VECTOR, 1, 4, D3D_PF_IN),
    PARAMETER("uv", "TEXCOORD0", FLOAT, VECTOR, 1, 4, D3D_PF_IN),
    PARAMETER("s", "FACTOR", FLOAT, SCALAR, 1, 1, D3D_PF_IN),
    PARAMETER("n", "INDEX2", INT, SCALAR, 1, 1, D3D_PF_IN),
    PARAMETER("u", "UIDX", UINT, SCALAR, 1, 1, D3D_PF_IN),
};

static const D3D11_PARAMETER_DESC Outputs[] =
{
    PARAMETER("o0", "SV_TARGET", FLOAT, VECTOR, 1, 4, D3D_PF_OUT),
    PARAMETER("o1", "SV_TARGET1", FLOAT, VECTOR, 1, 4, D3D_PF_OUT),
};

static ID3D11FunctionLinkingGraph *CreateGraph(void)
{
    ID3D11FunctionLinkingGraph *Graph = NULL;
    HRESULT hr = pD3DCreateFunctionLinkingGraph(0, &Graph);

    ok(hr == S_OK, "D3DCreateFunctionLinkingGraph returned 0x%08lx\n", hr);
    return Graph;
}

static ID3D11Linker *CreateLinker(ID3D11ModuleInstance *Library)
{
    ID3D11Linker *Linker = NULL;
    HRESULT hr = pD3DCreateLinker(&Linker);

    ok(hr == S_OK, "D3DCreateLinker returned 0x%08lx\n", hr);
    if (Library)
    {
        hr = CALL(Linker, UseLibrary, Library);
        ok(hr == S_OK, "UseLibrary returned 0x%08lx\n", hr);
    }
    return Linker;
}

static ID3D11ModuleInstance *CreateInstance(ID3D11Module *Module, const char *Namespace)
{
    ID3D11ModuleInstance *Instance = NULL;
    HRESULT hr = CALL(Module, CreateInstance, Namespace, &Instance);

    ok(hr == S_OK, "CreateInstance returned 0x%08lx\n", hr);
    return Instance;
}

static ID3D11ModuleInstance *CreateBoundInstance(ID3D11Module *Module)
{
    ID3D11ModuleInstance *Instance = CreateInstance(Module, "");
    HRESULT hr;

    hr = CALL(Instance, BindResource, 0, 5, 1);
    ok(hr == S_OK, "BindResource returned 0x%08lx\n", hr);
    hr = CALL(Instance, BindResourceByName, "T3", 6, 1);
    ok(hr == S_OK, "BindResourceByName returned 0x%08lx\n", hr);
    hr = CALL(Instance, BindSampler, 0, 1, 1);
    ok(hr == S_OK, "BindSampler returned 0x%08lx\n", hr);
    hr = CALL(Instance, BindSamplerByName, "S2", 0, 1);
    ok(hr == S_OK, "BindSamplerByName returned 0x%08lx\n", hr);
    hr = CALL(Instance, BindConstantBuffer, 1, 3, 32);
    ok(hr == S_OK, "BindConstantBuffer returned 0x%08lx\n", hr);
    if (Module == Module50)
    {
        hr = CALL(Instance, BindResource, 1, 9, 1);
        ok(hr == S_OK, "BindResource returned 0x%08lx\n", hr);
        hr = CALL(Instance, BindUnorderedAccessView, 2, 4, 1);
        ok(hr == S_OK, "BindUnorderedAccessView returned 0x%08lx\n", hr);
    }
    return Instance;
}

static void CheckBlob_(int Line, ID3DBlob *Blob, const char *Expected)
{
    SIZE_T Size = Blob ? ID3D10Blob_GetBufferSize(Blob) : 0;
    const char *Text = Blob ? ID3D10Blob_GetBufferPointer(Blob) : "";

    if (!Expected)
    {
        ok_(__FILE__, Line)(Blob == NULL, "got the message '%s'\n", Text);
    }
    else
    {
        ok_(__FILE__, Line)(Blob != NULL, "no message, expected '%s'\n", Expected);
        if (Blob)
            ok_(__FILE__, Line)(Size == strlen(Expected) + 1 && !memcmp(Text, Expected, Size),
                                "message '%s' of %lu bytes, expected '%s'\n", Text, (ULONG)Size, Expected);
    }
    if (Blob)
        ID3D10Blob_Release(Blob);
}

static void CheckLastError_(int Line, ID3D11FunctionLinkingGraph *Graph, const char *Expected)
{
    ID3DBlob *Blob = (ID3DBlob *)(ULONG_PTR)1;
    HRESULT hr = CALL(Graph, GetLastError, &Blob);

    ok_(__FILE__, Line)(hr == S_OK, "GetLastError returned 0x%08lx\n", hr);
    CheckBlob_(Line, Blob, Expected);
}
#define CheckLastError(Graph, Expected) CheckLastError_(__LINE__, Graph, Expected)

static void Test_LoadModule(void)
{
    static const char Source[] = "float4 main() : SV_Target { return 1; }";
    ID3D11ModuleInstance *Instance;
    ID3D11Module *Module;
    ID3DBlob *Shader = NULL;
    IUnknown *Unknown;
    HRESULT hr;

    Module = (ID3D11Module *)(ULONG_PTR)1;
    hr = pD3DLoadModule(NULL, sizeof(Library50), &Module);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ok(Module == (ID3D11Module *)(ULONG_PTR)1, "got %p\n", Module);
    hr = pD3DLoadModule(Library50, 0, &Module);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ok(Module == (ID3D11Module *)(ULONG_PTR)1, "got %p\n", Module);
    hr = pD3DLoadModule(Library50, sizeof(Library50), NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = pD3DLoadModule(Source, sizeof(Source), &Module);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    ok(Module == NULL, "got %p\n", Module);

    hr = pCompileShader(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "ps_4_0", 0, 0, &Shader, NULL);
    ok(hr == S_OK, "D3DCompile returned 0x%08lx\n", hr);
    if (Shader)
    {
        Module = (ID3D11Module *)(ULONG_PTR)1;
        hr = pD3DLoadModule(ID3D10Blob_GetBufferPointer(Shader), ID3D10Blob_GetBufferSize(Shader), &Module);
        ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
        ok(Module == NULL, "got %p\n", Module);
        ID3D10Blob_Release(Shader);
    }

    hr = CALL(Module50, QueryInterface, &IID_IUnknown, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "got 0x%08lx\n", hr);
    hr = CALL(Module50, QueryInterface, &IID_ID3D11Module, (void **)&Unknown);
    ok(hr == S_OK && Unknown == (IUnknown *)Module50, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);

    hr = CALL(Module50, CreateInstance, "", NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = CALL(Module50, CreateInstance, NULL, &Instance);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Instance, QueryInterface, &IID_IUnknown, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "got 0x%08lx\n", hr);
    hr = CALL(Instance, QueryInterface, &IID_ID3D11ModuleInstance, (void **)&Unknown);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);
    ok(CALL(Instance, Release) == 0, "the instance is still referenced\n");
    hr = CALL(Module50, CreateInstance, "1 x", &Instance);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CALL(Instance, Release);
}

enum { BIND_RESOURCE, BIND_SAMPLER, BIND_BUFFER, BIND_UAV, BIND_RESOURCE_AS_UAV };

static HRESULT Bind(ID3D11ModuleInstance *Instance, UINT Kind, UINT Slot, const char *Name, UINT To, UINT Count)
{
    switch (Kind)
    {
        case BIND_RESOURCE:
            return Name ? CALL(Instance, BindResourceByName, Name, To, Count)
                        : CALL(Instance, BindResource, Slot, To, Count);
        case BIND_SAMPLER:
            return Name ? CALL(Instance, BindSamplerByName, Name, To, Count)
                        : CALL(Instance, BindSampler, Slot, To, Count);
        case BIND_BUFFER:
            return Name ? CALL(Instance, BindConstantBufferByName, Name, To, Count)
                        : CALL(Instance, BindConstantBuffer, Slot, To, Count);
        case BIND_UAV:
            return Name ? CALL(Instance, BindUnorderedAccessViewByName, Name, To, Count)
                        : CALL(Instance, BindUnorderedAccessView, Slot, To, Count);
        default:
            return Name ? CALL(Instance, BindResourceAsUnorderedAccessViewByName, Name, To, Count)
                        : CALL(Instance, BindResourceAsUnorderedAccessView, Slot, To, Count);
    }
}

static void Test_Bindings(void)
{
    /* The last field of a constant buffer is its offset in bytes */
    static const struct
    {
        UINT Kind, Slot;
        const char *Name;
        UINT To, Count;
        HRESULT Result;
    }
    Tests[] =
    {
        { BIND_RESOURCE, 0, NULL, 1, 1, S_OK },
        { BIND_RESOURCE, 0, NULL, 1, 0, E_INVALIDARG },
        { BIND_RESOURCE, 0, NULL, 1, 2, S_OK },
        { BIND_RESOURCE, 0, NULL, 1, 4, S_FALSE },
        { BIND_RESOURCE, 2, NULL, 1, 1, S_FALSE },
        { BIND_RESOURCE, 9, NULL, 1, 1, S_FALSE },
        { BIND_RESOURCE, 0, NULL, 127, 1, S_OK },
        { BIND_RESOURCE, 0, NULL, 128, 1, E_INVALIDARG },
        { BIND_RESOURCE, 0, NULL, 127, 4, E_INVALIDARG },
        { BIND_RESOURCE, 128, NULL, 0, 1, S_FALSE },
        { BIND_RESOURCE, 0, "T0", 3, 1, S_OK },
        { BIND_RESOURCE, 0, "t0", 3, 1, S_FALSE },
        { BIND_RESOURCE, 0, "S0", 3, 1, S_FALSE },
        { BIND_SAMPLER, 0, NULL, 15, 1, S_OK },
        { BIND_SAMPLER, 0, NULL, 16, 1, E_INVALIDARG },
        { BIND_SAMPLER, 1, NULL, 0, 1, S_FALSE },
        { BIND_SAMPLER, 16, NULL, 0, 1, S_FALSE },
        { BIND_SAMPLER, 0, NULL, 0, 0, E_INVALIDARG },
        { BIND_SAMPLER, 0, "S2", 4, 1, S_OK },
        { BIND_SAMPLER, 0, "T0", 4, 1, S_FALSE },
        { BIND_BUFFER, 1, NULL, 13, 0, S_OK },
        { BIND_BUFFER, 1, NULL, 14, 0, S_OK },
        { BIND_BUFFER, 1, NULL, 15, 0, E_INVALIDARG },
        { BIND_BUFFER, 1, NULL, 0, 16, S_OK },
        { BIND_BUFFER, 1, NULL, 0, 8, E_INVALIDARG },
        { BIND_BUFFER, 1, NULL, 0, 1, E_INVALIDARG },
        { BIND_BUFFER, 1, NULL, 0, 65536, S_OK },
        { BIND_BUFFER, 0, NULL, 0, 0, S_FALSE },
        { BIND_BUFFER, 0, "CB", 2, 0, S_OK },
        { BIND_BUFFER, 0, "cb", 2, 0, S_FALSE },
        { BIND_UAV, 2, NULL, 0, 1, S_OK },
        { BIND_UAV, 0, NULL, 0, 1, S_FALSE },
        { BIND_UAV, 2, NULL, 0, 0, E_INVALIDARG },
        { BIND_UAV, 0, "U2", 3, 1, S_OK },
        { BIND_UAV, 0, "B1", 3, 1, S_FALSE },
        { BIND_RESOURCE_AS_UAV, 1, NULL, 0, 1, S_OK },
        { BIND_RESOURCE_AS_UAV, 0, NULL, 0, 1, S_OK },
        { BIND_RESOURCE_AS_UAV, 9, NULL, 0, 1, S_FALSE },
        { BIND_RESOURCE_AS_UAV, 0, "B1", 0, 1, S_OK },
    };
    ID3D11ModuleInstance *Instance;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Instance = CreateInstance(Module50, "");
        hr = Bind(Instance, Tests[i].Kind, Tests[i].Slot, Tests[i].Name, Tests[i].To, Tests[i].Count);
        ok(hr == Tests[i].Result, "%u: got 0x%08lx, expected 0x%08lx\n", i, hr, Tests[i].Result);
        CALL(Instance, Release);
    }

    Instance = CreateInstance(Module50, "");
    for (i = BIND_RESOURCE; i <= BIND_RESOURCE_AS_UAV; i++)
    {
        static const UINT Slots[] = { 0, 0, 1, 2, 1 };

        hr = Bind(Instance, i, Slots[i], NULL, 2, i == BIND_BUFFER ? 0 : 1);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        hr = Bind(Instance, i, Slots[i], NULL, 3, i == BIND_BUFFER ? 0 : 1);
        ok(hr == E_INVALIDARG, "%u: got 0x%08lx for a second binding\n", i, hr);
    }
    hr = CALL(Instance, BindResource, 3, 2, 1);
    ok(hr == S_OK, "got 0x%08lx for a slot that is already taken\n", hr);
    CALL(Instance, Release);

    Instance = CreateInstance(Module50, "");
    hr = CALL(Instance, BindResourceByName, NULL, 0, 1);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = CALL(Instance, BindSamplerByName, NULL, 0, 1);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = CALL(Instance, BindConstantBufferByName, NULL, 0, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = CALL(Instance, BindUnorderedAccessViewByName, NULL, 0, 1);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CALL(Instance, Release);
}

typedef struct
{
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Input, *First, *Second;
} TWO_CALLS;

static void CreateTwoCalls(TWO_CALLS *Calls, const char *First, const char *Second)
{
    HRESULT hr;

    Calls->Graph = CreateGraph();
    hr = CALL(Calls->Graph, SetInputSignature, Inputs, IN_COUNT, &Calls->Input);
    ok(hr == S_OK, "SetInputSignature returned 0x%08lx\n", hr);
    hr = CALL(Calls->Graph, CallFunction, "", Module50, First, &Calls->First);
    ok(hr == S_OK, "CallFunction returned 0x%08lx\n", hr);
    hr = CALL(Calls->Graph, CallFunction, "", Module50, Second, &Calls->Second);
    ok(hr == S_OK, "CallFunction returned 0x%08lx\n", hr);
}

static void ReleaseTwoCalls(TWO_CALLS *Calls)
{
    CALL(Calls->Input, Release);
    CALL(Calls->First, Release);
    CALL(Calls->Second, Release);
    ok(CALL(Calls->Graph, Release) == 0, "the graph is still referenced\n");
}

static void Test_GraphOrder(void)
{
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Node, *Other;
    ID3DBlob *Blob;
    TWO_CALLS Calls;
    IUnknown *Unknown;
    HRESULT hr;

    hr = pD3DCreateFunctionLinkingGraph(1, &Graph);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = pD3DCreateFunctionLinkingGraph(0, NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);

    Graph = CreateGraph();
    hr = CALL(Graph, GetLastError, NULL);
    ok(hr == S_FALSE, "got 0x%08lx\n", hr);
    CheckLastError(Graph, NULL);
    hr = CALL(Graph, QueryInterface, &IID_IUnknown, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "got 0x%08lx\n", hr);
    hr = CALL(Graph, QueryInterface, &IID_ID3D11FunctionLinkingGraph, (void **)&Unknown);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);

    Node = (ID3D11LinkingNode *)(ULONG_PTR)1;
    hr = CALL(Graph, SetInputSignature, NULL, 1, &Node);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    ok(Node == (ID3D11LinkingNode *)(ULONG_PTR)1, "got %p\n", Node);
    CheckLastError(Graph, "error X9000: " FLG "SetInputSignature: NULL parameter\n");
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Node);
    ok(hr == E_FAIL, "got 0x%08lx for a valid call after an error\n", hr);
    hr = CALL(Graph, CallFunction, "", Module50, "Mul", &Node);
    ok(hr == E_FAIL, "got 0x%08lx for a valid call after an error\n", hr);
    CheckLastError(Graph, "error X9000: " FLG "SetInputSignature: NULL parameter\n");
    CALL(Graph, Release);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, NULL);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Graph, "error X9000: " FLG "SetInputSignature: NULL parameter\n");
    CALL(Graph, Release);

    Graph = CreateGraph();
    hr = CALL(Graph, SetOutputSignature, Outputs, 1, &Node);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Graph, "error X9004: " FLG "SetOutputSignature: output signature must be the last FLG node\n");
    CALL(Graph, Release);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Node);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Other);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Graph, "error X9001: " FLG "SetInputSignature: input signature has already been set\n");
    CALL(Node, Release);
    CALL(Graph, Release);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Input, QueryInterface, &IID_IUnknown, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "got 0x%08lx\n", hr);
    hr = CALL(Calls.Input, QueryInterface, &IID_ID3D11LinkingNode, (void **)&Unknown);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);
    hr = CALL(Calls.Graph, SetInputSignature, Inputs, IN_COUNT, &Node);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9003: " FLG "SetInputSignature: input signature must be the first FLG node\n");
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, SetOutputSignature, Outputs, 1, &Node);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Calls.Graph, SetOutputSignature, Outputs, 1, &Other);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9002: " FLG "SetOutputSignature: output signature has already been specified\n");
    CALL(Node, Release);
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, SetOutputSignature, Outputs, 1, &Node);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Calls.Graph, CallFunction, "", Module50, "Mul", &Other);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9004: " FLG "CallFunction: a function cannot be called after the output "
                                "signature has been set\n");
    CALL(Node, Release);
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, CallFunction, "", Module50, NULL, &Node);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9000: " FLG "CallFunction: NULL parameter\n");
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, CallFunction, "", Module50, "Mul", NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    Node = (ID3D11LinkingNode *)(ULONG_PTR)1;
    hr = CALL(Calls.Graph, CallFunction, "", Module50, "mul", &Node);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    ok(Node == NULL, "got %p\n", Node);
    CheckLastError(Calls.Graph, "error X9007: " FLG "CallFunction: function 'mul' prototype is not found in the module\n");
    ReleaseTwoCalls(&Calls);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Node);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    Blob = NULL;
    hr = CALL(Graph, GenerateHlsl, 0, &Blob);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CheckBlob_(__LINE__, Blob, "\nvoid main(in float4 pos : SV_POSITION, in float4 col : COLOR0, in float4 uv : TEXCOORD0, "
                               "in float s : FACTOR, in int n : INDEX2, in uint u : UIDX)\n{\n}\n");
    hr = CALL(Graph, GenerateHlsl, 0, NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CALL(Node, Release);
    CALL(Graph, Release);
}

static void Test_Signatures(void)
{
    static const struct
    {
        D3D11_PARAMETER_DESC Params[2];
        UINT Count;
        const char *Error;
    }
    Tests[] =
    {
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 4, D3D_PF_OUT) }, 1, NULL },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 4, 0) }, 1, NULL },
        { { PARAMETER(NULL, "A", FLOAT, VECTOR, 1, 4, D3D_PF_IN) }, 1, NULL },
        { { PARAMETER("a", "A", BOOL, VECTOR, 1, 4, D3D_PF_IN) }, 1, NULL },
        { { PARAMETER("a", NULL, FLOAT, VECTOR, 1, 4, D3D_PF_IN) }, 1,
          "error X9023: " FLG "SetSignature: illegal semantic name for parameter 0\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 5, D3D_PF_IN) }, 1,
          "error X9011: " FLG "SetSignature: NumColums must be between 1 and 4 for parameter 0\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 0, D3D_PF_IN) }, 1,
          "error X9011: " FLG "SetSignature: NumColums must be between 1 and 4 for parameter 0\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 0, 4, D3D_PF_IN) }, 1,
          "error X9011: " FLG "SetSignature: NumRows must be between 1 and 4 for parameter 0\n" },
        { { PARAMETER("a", "A", FLOAT, STRUCT, 1, 4, D3D_PF_IN) }, 1,
          "error X9011: " FLG "SetSignature: unknown class for parameter 0\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 4, D3D_PF_IN), PARAMETER("b", "B", FLOAT, VECTOR, 1, 5, D3D_PF_IN) }, 2,
          "error X9011: " FLG "SetSignature: NumColums must be between 1 and 4 for parameter 1\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 4, D3D_PF_IN), PARAMETER("a", "B", FLOAT, VECTOR, 1, 4, D3D_PF_IN) }, 2,
          "error X9018: " FLG "SetInputSignature: input signature has duplicate parameter names/semantics\n" },
        { { PARAMETER("a", "A", FLOAT, VECTOR, 1, 4, D3D_PF_IN), PARAMETER("b", "A", FLOAT, VECTOR, 1, 4, D3D_PF_IN) }, 2,
          "error X9018: " FLG "SetInputSignature: input signature has duplicate parameter names/semantics\n" },
    };
    static const D3D11_PARAMETER_DESC Shared[] = { PARAMETER("pos", "SV_TARGET", FLOAT, VECTOR, 1, 4, D3D_PF_OUT) };
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Node, *Output;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%u", i);
        Graph = CreateGraph();
        Node = NULL;
        hr = CALL(Graph, SetInputSignature, Tests[i].Params, Tests[i].Count, &Node);
        ok(hr == (Tests[i].Error ? E_FAIL : S_OK), "got 0x%08lx\n", hr);
        CheckLastError(Graph, Tests[i].Error);
        if (SUCCEEDED(hr))
            CALL(Node, Release);
        CALL(Graph, Release);
        winetest_pop_context();
    }

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, 0, &Node);
    ok(hr == S_OK, "got 0x%08lx for an empty signature\n", hr);
    CALL(Node, Release);
    CALL(Graph, Release);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Node);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, SetOutputSignature, Shared, 1, &Output);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Graph, "error X9018: " FLG "SetOutputSignature: input and output signatures have duplicate parameter "
                          "names\n");
    CALL(Node, Release);
    CALL(Graph, Release);
}

enum { NODE_NONE, NODE_INPUT, NODE_FIRST, NODE_SECOND };

static void Test_PassValue(void)
{
#define PASS FLG "PassValueWithSwizzle: "
    /* The first call is Sc(float, float, float2), or the function named by the test; the second one is Mul */
    static const struct
    {
        const char *First;
        UINT From;
        INT FromIndex;
        const char *FromSwizzle;
        UINT To;
        INT ToIndex;
        const char *ToSwizzle, *Error;
    }
    Tests[] =
    {
        { "Sc", NODE_INPUT, IN_COLOR, NULL, NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_SCALAR, NULL, NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, NULL, NODE_FIRST, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, NULL, NODE_FIRST, 2, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "xyzwx", NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "rgba", NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "xyzw", NODE_SECOND, 0, "xyz", NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "xyzw", NODE_SECOND, 0, "wzyx", NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "xxxx", NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "x", NODE_SECOND, 0, "y", NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "xy", NODE_SECOND, 0, "wz", NULL },
        { "Sc", NODE_INPUT, IN_COLOR, "rg", NODE_SECOND, 0, "xy", NULL },
        { "Sc", NODE_INPUT, IN_COLOR, NULL, NODE_SECOND, 0, "xy", NULL },
        { "Sc", NODE_INPUT, IN_SCALAR, "xxxx", NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_SCALAR, "x", NODE_SECOND, 0, "w", NULL },
        { "Two", NODE_FIRST, 1, NULL, NODE_SECOND, 0, NULL, NULL },
        { "InOut", NODE_FIRST, 0, "xyzz", NODE_SECOND, 0, NULL, NULL },
        { "InOut", NODE_FIRST, -1, NULL, NODE_SECOND, 0, NULL, NULL },
        { "Sc", NODE_INPUT, IN_COUNT, NULL, NODE_SECOND, 0, NULL, "error X9008: " PASS "illegal source parameter index\n" },
        { "Sc", NODE_INPUT, -1, NULL, NODE_SECOND, 0, NULL, "error X9008: " PASS "illegal source parameter index\n" },
        { "Sc", NODE_FIRST, -2, NULL, NODE_SECOND, 0, NULL, "error X9008: " PASS "illegal source parameter index\n" },
        { "Sc", NODE_FIRST, 3, NULL, NODE_SECOND, 0, NULL, "error X9008: " PASS "illegal source parameter index\n" },
        { "Sc", NODE_INPUT, 0, NULL, NODE_SECOND, 2, NULL, "error X9009: " PASS "illegal destination parameter index\n" },
        { "Sc", NODE_INPUT, 0, NULL, NODE_SECOND, -1, NULL, "error X9009: " PASS "illegal destination parameter index\n" },
        { "Sc", NODE_FIRST, -1, NULL, NODE_INPUT, 0, NULL,
          "error X9010: " PASS "source node must preceed destination node in FLG\n" },
        { "Sc", NODE_FIRST, -1, NULL, NODE_FIRST, 0, NULL,
          "error X9010: " PASS "source node must preceed destination node in FLG\n" },
        { "Sc", NODE_SECOND, -1, NULL, NODE_FIRST, 0, NULL,
          "error X9010: " PASS "source node must preceed destination node in FLG\n" },
        { "Sc", NODE_FIRST, 0, NULL, NODE_SECOND, 0, NULL,
          "error X9012: " PASS "source parameter must be an INOUT or OUT parameter\n" },
        { "Two", NODE_FIRST, -1, NULL, NODE_SECOND, 0, NULL,
          "error X9012: " PASS "source parameter must be an INOUT or OUT parameter\n" },
        { "Two", NODE_FIRST, 2, NULL, NODE_SECOND, 0, NULL, "error X9012: " PASS "source value has too few components\n" },
        { "Sc", NODE_INPUT, IN_INT, NULL, NODE_SECOND, 0, NULL, "error X9012: " PASS "incompatible element types\n" },
        { "Cst", NODE_INPUT, IN_UINT, NULL, NODE_FIRST, 1, NULL, "error X9012: " PASS "incompatible element types\n" },
        { "Tbl", NODE_INPUT, IN_INT, NULL, NODE_FIRST, 1, NULL, "error X9012: " PASS "incompatible element types\n" },
        { "Apply", NODE_INPUT, IN_COLOR, NULL, NODE_FIRST, 0, NULL, "error X9012: " PASS "incompatible row dimensions\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "x", NODE_SECOND, 0, NULL, "error X9012: " PASS "source value has too few components\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "xyz", NODE_SECOND, 0, NULL,
          "error X9012: " PASS "source value has too few components\n" },
        { "Sc", NODE_INPUT, IN_SCALAR, "x", NODE_SECOND, 0, NULL,
          "error X9012: " PASS "source value has too few components\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "q", NODE_SECOND, 0, NULL, "error X9028: " PASS "bad source swizzle 'q'\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "X", NODE_SECOND, 0, NULL, "error X9028: " PASS "bad source swizzle 'X'\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "xrzw", NODE_SECOND, 0, NULL, "error X9028: " PASS "bad source swizzle 'xrzw'\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "xy", NODE_FIRST, 2, "qx", "error X9028: " PASS "bad destination swizzle 'qx'\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "", NODE_SECOND, 0, NULL, "error X9000: " PASS "swizzle string cannot be empty\n" },
        { "Sc", NODE_INPUT, IN_COLOR, NULL, NODE_SECOND, 0, "", "error X9000: " PASS "swizzle string cannot be empty\n" },
        { "Sc", NODE_INPUT, IN_SCALAR, "y", NODE_SECOND, 0, "x",
          "error X9000: " PASS "source parameter component 'y' is not defined\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "xy", NODE_FIRST, 2, "zw",
          "error X9000: " PASS "destination parameter component 'z' is not defined\n" },
        { "Sc", NODE_INPUT, IN_COLOR, "xy", NODE_SECOND, 0, "xx",
          "error X9027: " PASS "destination parameter component 'x' has already been initialized\n" },
    };
    ID3D11LinkingNode *Nodes[4];
    TWO_CALLS Calls;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%u", i);
        CreateTwoCalls(&Calls, Tests[i].First, "Mul");
        Nodes[NODE_NONE] = NULL;
        Nodes[NODE_INPUT] = Calls.Input;
        Nodes[NODE_FIRST] = Calls.First;
        Nodes[NODE_SECOND] = Calls.Second;
        if (Tests[i].FromSwizzle || Tests[i].ToSwizzle)
            hr = CALL(Calls.Graph, PassValueWithSwizzle, Nodes[Tests[i].From], Tests[i].FromIndex, Tests[i].FromSwizzle,
                      Nodes[Tests[i].To], Tests[i].ToIndex, Tests[i].ToSwizzle);
        else
            hr = CALL(Calls.Graph, PassValue, Nodes[Tests[i].From], Tests[i].FromIndex, Nodes[Tests[i].To],
                      Tests[i].ToIndex);
        ok(hr == (Tests[i].Error ? E_FAIL : S_OK), "got 0x%08lx\n", hr);
        CheckLastError(Calls.Graph, Tests[i].Error);
        ReleaseTwoCalls(&Calls);
        winetest_pop_context();
    }

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, PassValue, NULL, 0, Calls.First, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9000: " PASS "NULL parameter\n");
    ReleaseTwoCalls(&Calls);
    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, PassValue, Calls.Input, 0, NULL, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ReleaseTwoCalls(&Calls);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, PassValueWithSwizzle, Calls.Input, IN_COLOR, "xy", Calls.First, 0, "xy");
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Calls.Graph, PassValueWithSwizzle, Calls.Input, IN_UV, "xy", Calls.First, 0, "zw");
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Calls.Graph, PassValueWithSwizzle, Calls.Input, IN_UV, "x", Calls.First, 0, "w");
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9027: " PASS "destination parameter component 'w' has already been initialized\n");
    ReleaseTwoCalls(&Calls);
#undef PASS
}

/* A graph that hands the colour and the position to one function */
static ID3D11ModuleInstance *CreateSimpleGraph(ID3D11Module *Module, const char *Namespace, const char *Name,
                                               const D3D11_PARAMETER_DESC *Output)
{
    ID3D11LinkingNode *Input, *Call, *OutputNode;
    ID3D11ModuleInstance *Instance = NULL;
    ID3D11FunctionLinkingGraph *Graph = CreateGraph();
    HRESULT hr;

    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Input);
    ok(hr == S_OK, "SetInputSignature returned 0x%08lx\n", hr);
    hr = CALL(Graph, CallFunction, Namespace, Module, Name, &Call);
    ok(hr == S_OK, "CallFunction returned 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, IN_COLOR, Call, 0);
    ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
    if (!strcmp(Name, "Mul"))
    {
        hr = CALL(Graph, PassValue, Input, IN_UV, Call, 1);
        ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
    }
    else if (!strcmp(Name, "Store"))
    {
        hr = CALL(Graph, PassValue, Input, IN_UINT, Call, 1);
        ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
    }
    else if (!strcmp(Name, "Cst"))
    {
        hr = CALL(Graph, PassValue, Input, IN_INT, Call, 1);
        ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
    }
    hr = CALL(Graph, SetOutputSignature, Output, 1, &OutputNode);
    ok(hr == S_OK, "SetOutputSignature returned 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Call, D3D_RETURN_PARAMETER_INDEX, OutputNode, 0);
    ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
    hr = CALL(Graph, CreateModuleInstance, &Instance, NULL);
    ok(hr == S_OK, "CreateModuleInstance returned 0x%08lx\n", hr);
    CALL(Input, Release);
    CALL(Call, Release);
    CALL(OutputNode, Release);
    CALL(Graph, Release);
    return Instance;
}

static void Test_ModuleInstance(void)
{
    ID3D11ModuleInstance *Instance;
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Input, *Output, *Other;
    TWO_CALLS Calls;
    ID3DBlob *Blob;
    char Text[4096] = "";
    HRESULT hr;
    UINT i;

    for (i = 0; i < 16; i++)
        sprintf(Text + strlen(Text), "warning X9015: " FLG "CreateModuleInstance: uninitialized parameter #%u component "
                "'%c' passed to function '::Mul' at call site #%u\n", i / 4 % 2 + 1, "xyzw"[i % 4], i / 8 + 1);
    for (i = 0; i < 4; i++)
        sprintf(Text + strlen(Text), "warning X9301: " FLG "CreateModuleInstance: uninitialized shader output signature "
                "parameter #1, component '%c'\n", "xyzw"[i]);

    CreateTwoCalls(&Calls, "Mul", "Mul");
    hr = CALL(Calls.Graph, SetOutputSignature, Outputs, 1, &Output);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    Blob = (ID3DBlob *)(ULONG_PTR)1;
    hr = CALL(Calls.Graph, CreateModuleInstance, &Instance, &Blob);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok(Blob == (ID3DBlob *)(ULONG_PTR)1, "got the blob %p for a success\n", Blob);
    CheckLastError(Calls.Graph, Text);

    strcat(Text, "error X9022: " FLG "CreateModuleInstance: FLG module instance has already been created\n");
    Blob = NULL;
    hr = CALL(Calls.Graph, CreateModuleInstance, NULL, &Blob);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckBlob_(__LINE__, Blob, Text);
    CALL(Instance, Release);
    CALL(Output, Release);
    ReleaseTwoCalls(&Calls);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Input);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, CreateModuleInstance, &Instance, NULL);
    ok(hr == S_OK, "got 0x%08lx for a graph without output\n", hr);
    hr = CALL(Graph, SetOutputSignature, Outputs, 1, &Other);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Graph, "error X9002: " FLG "SetOutputSignature: output signature has already been specified\n");
    CALL(Instance, Release);
    CALL(Input, Release);
    CALL(Graph, Release);
}

static void CheckLink_(int Line, ID3D11Linker *Linker, ID3D11ModuleInstance *Entry, const char *Name, const char *Target,
                  HRESULT Expected, const char *Error)
{
    ID3DBlob *const Untouched = (ID3DBlob *)(ULONG_PTR)1;
    ID3DBlob *Shader = Untouched, *Blob = Untouched;
    HRESULT hr = CALL(Linker, Link, Entry, Name, Target, 0, &Shader, &Blob);

    ok_(__FILE__, Line)((Shader == Untouched) == (!Entry || !Target), "got the shader %p\n", Shader);
    ok_(__FILE__, Line)(Blob != Untouched, "the message was not set\n");
    if (Shader == Untouched)
        Shader = NULL;
    if (Blob == Untouched)
        Blob = NULL;

    ok_(__FILE__, Line)(hr == Expected, "Link returned 0x%08lx, expected 0x%08lx\n", hr, Expected);
    ok_(__FILE__, Line)(!Shader == FAILED(Expected), "got the shader %p\n", Shader);
    CheckBlob_(Line, Blob, Error);
    if (Shader)
        ID3D10Blob_Release(Shader);
}
#define CheckLink(Linker, Entry, Name, Target, Expected, Error) \
    CheckLink_(__LINE__, Linker, Entry, Name, Target, Expected, Error)

static void Test_LinkErrors(void)
{
    static const struct
    {
        ID3D11Module **Module;
        const char *Target;
        HRESULT Result;
        const char *Error;
    }
    Targets[] =
    {
        { &Module50, "ps_5_0", S_OK, NULL },
        { &Module40, "ps_5_0", S_OK, NULL },
        { &Module40, "ps_4_1", S_OK, NULL },
        { &Module40, "ps_4_0", S_OK, NULL },
        { &Module93, "ps_4_0", S_OK, NULL },
        { &Module93, "ps_4_0_level_9_3", S_OK, NULL },
        { &Module50, "ps_4_1", E_FAIL, "error X9211: " LINKER "Link: function '::Mul' byte code (version '5.0') cannot be "
                                       "used for the requested shader target 'ps_4_1'\n" },
        { &Module50, "ps_4_0", E_FAIL, "error X9211: " LINKER "Link: function '::Mul' byte code (version '5.0') cannot be "
                                       "used for the requested shader target 'ps_4_0'\n" },
        { &Module40, "ps_4_0_level_9_3", E_FAIL, "error X9216: " LINKER "Link: function '::Mul' is missing a legacy shader "
                                                 "blob necessary to link 'ps_4_0_level_9_3' target\n" },
        { &Module93, "ps_4_0_level_9_1", E_FAIL, "error X9211: " LINKER "Link: function '::Mul' legacy byte code (version "
                                                 "'2.1') cannot be used to link shader target 'ps_4_0_level_9_1'\n" },
        { &Module40, "vs_4_0", E_FAIL, "error X9213: " LINKER "Link: invalid output SV_ semantic 'SV_TARGET' for shader "
                                       "target 'vs_4_0'\n" },
        { &Module40, "gs_4_0", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target 'gs_4_0'\n" },
        { &Module40, "lib_4_0", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target 'lib_4_0'\n" },
        { &Module40, "ps_2_0", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target 'ps_2_0'\n" },
        { &Module40, "ps_5_1", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target 'ps_5_1'\n" },
        { &Module40, "PS_5_0", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target 'PS_5_0'\n" },
        { &Module40, "", E_INVALIDARG, "error X9200: " LINKER "SetEntry: unsupported shader target ''\n" },
        { &Module40, NULL, E_INVALIDARG, "error X9200: " LINKER "SetEntry: shader target name cannot be NULL\n" },
    };
    static const D3D11_PARAMETER_DESC Unknown[] = { PARAMETER("q", "SV_Nope", FLOAT, VECTOR, 1, 4, D3D_PF_OUT) };
    ID3D11ModuleInstance *Entry, *Library, *Other;
    ID3D11Linker *Linker;
    ID3DBlob *Shader;
    IUnknown *Interface;
    HRESULT hr;
    UINT i;

    hr = pD3DCreateLinker(NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);

    for (i = 0; i < ARRAYSIZE(Targets); i++)
    {
        winetest_push_context("%u (%s)", i, Targets[i].Target);
        Entry = CreateSimpleGraph(*Targets[i].Module, "", "Mul", Outputs);
        Library = CreateInstance(*Targets[i].Module, "");
        Linker = CreateLinker(Library);
        CheckLink(Linker, Entry, "main", Targets[i].Target, Targets[i].Result, Targets[i].Error);
        CALL(Linker, Release);
        CALL(Library, Release);
        CALL(Entry, Release);
        winetest_pop_context();
    }

    Entry = CreateSimpleGraph(Module50, "", "Mul", Outputs);
    Library = CreateInstance(Module50, "");

    Linker = CreateLinker(Library);
    hr = CALL(Linker, QueryInterface, &IID_IUnknown, (void **)&Interface);
    ok(hr == E_NOINTERFACE, "got 0x%08lx\n", hr);
    hr = CALL(Linker, QueryInterface, &IID_ID3D11Linker, (void **)&Interface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Interface);
    hr = CALL(Linker, UseLibrary, NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CheckLink(Linker, Entry, NULL, "ps_5_0", S_OK, "error X9200: " LINKER "UseLibraryWithNamespace: NULL parameter\n");
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL, "error X9200: " LINKER "UseLibraryWithNamespace: NULL parameter\n"
                                                       "error X9203: " LINKER "SetEntry: entry has already been set\n");
    CheckLink(Linker, Entry, "main", "bad", E_FAIL, "error X9200: " LINKER "UseLibraryWithNamespace: NULL parameter\n"
                                                    "error X9203: " LINKER "SetEntry: entry has already been set\n"
                                                    "error X9203: " LINKER "SetEntry: entry has already been set\n");
    ok(CALL(Linker, Release) == 0, "the linker is still referenced\n");

    Linker = CreateLinker(Library);
    CheckLink(Linker, NULL, "main", "ps_5_0", E_INVALIDARG, "error X9200: " LINKER "SetEntry: entry cannot be NULL\n");
    CALL(Linker, Release);

    Linker = CreateLinker(Library);
    CheckLink(Linker, Library, "Mul", "ps_5_0", E_INVALIDARG,
         "error X9200: " LINKER "SetEntry: only FLG and cs_5_0 entries are supported currently\n");
    CALL(Linker, Release);

    Linker = CreateLinker(Library);
    hr = CALL(Linker, Link, Entry, "other", "ps_5_0", 1, &Shader, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        ID3D10Blob_Release(Shader);
    hr = CALL(Linker, Link, Entry, "main", "ps_5_0", 0, NULL, NULL);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    CALL(Linker, Release);

    Linker = CreateLinker(NULL);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9201: " LINKER "Link: function '::Mul' is not found in registered module instances\n");
    CALL(Linker, Release);

    Other = CreateInstance(Module50, "one");
    Linker = CreateLinker(Other);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9201: " LINKER "Link: function '::Mul' is not found in registered module instances\n");
    CALL(Linker, Release);
    CALL(Entry, Release);
    Entry = CreateSimpleGraph(Module50, "one", "Mul", Outputs);
    Linker = CreateLinker(Other);
    CheckLink(Linker, Entry, "main", "ps_5_0", S_OK, NULL);
    CALL(Linker, Release);
    CALL(Other, Release);
    CALL(Entry, Release);

    Entry = CreateSimpleGraph(Module50, "", "Mul", Outputs);
    Other = CreateInstance(Module40, "");
    Linker = CreateLinker(Other);
    CheckLink(Linker, Entry, "main", "ps_4_0", S_OK, NULL);
    CALL(Linker, Release);
    CALL(Other, Release);

    Linker = CreateLinker(Library);
    hr = CALL(Linker, AddClipPlaneFromCBuffer, 2, 3);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9224: " LINKER "Link: clipplanes can only specified for Vertex shaders\n");
    CALL(Linker, Release);
    CALL(Entry, Release);

    Entry = CreateSimpleGraph(Module50, "", "Smp", Outputs);
    Linker = CreateLinker(Library);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9207: " LINKER "Link: illegal remapping specified for sampler slot range [0, 0] in function '::Smp'\n");
    CALL(Linker, Release);
    Other = CreateInstance(Module50, "");
    CALL(Other, BindSampler, 0, 0, 1);
    CALL(Other, BindSampler, 2, 2, 1);
    CALL(Other, BindResource, 0, 0, 1);
    Linker = CreateLinker(Other);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9208: " LINKER "Link: illegal remapping specified for resource slot range [3, 3] in function '::Smp'\n");
    CALL(Linker, Release);
    CALL(Other, Release);
    CALL(Entry, Release);

    Entry = CreateSimpleGraph(Module50, "", "Cst", Outputs);
    Linker = CreateLinker(Library);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9210: " LINKER "Link: remapping has not been specified for cbuffer slot 1 in function '::Cst'\n");
    CALL(Linker, Release);
    CALL(Entry, Release);

    Entry = CreateSimpleGraph(Module50, "", "Store", Outputs);
    Linker = CreateLinker(Library);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9208: " LINKER "Link: illegal remapping specified for UAV slot range [2, 2] in function '::Store'\n");
    CALL(Linker, Release);
    CALL(Entry, Release);

    Entry = CreateSimpleGraph(Module50, "", "Mul", Unknown);
    Linker = CreateLinker(Library);
    CheckLink(Linker, Entry, "main", "ps_5_0", E_FAIL,
         "error X9213: " LINKER "Link: invalid output SV_ semantic 'SV_Nope' for shader target 'ps_5_0'\n");
    CALL(Linker, Release);
    CALL(Entry, Release);
    CALL(Library, Release);
}

static void CheckSignature(ID3D11ShaderReflection *Reflection, BOOL Input, UINT Index, const char *Name,
                           UINT SemanticIndex, UINT Register, UINT Mask, D3D_NAME Value, D3D_REGISTER_COMPONENT_TYPE Type)
{
    D3D11_SIGNATURE_PARAMETER_DESC Desc = { 0 };
    HRESULT hr;

    hr = Input ? CALL(Reflection, GetInputParameterDesc, Index, &Desc) : CALL(Reflection, GetOutputParameterDesc, Index, &Desc);
    ok(hr == S_OK, "%u: got 0x%08lx\n", Index, hr);
    if (FAILED(hr))
        return;
    ok(!strcmp(Desc.SemanticName, Name) && Desc.SemanticIndex == SemanticIndex, "%u: %s%u, expected %s%u\n", Index,
       Desc.SemanticName, Desc.SemanticIndex, Name, SemanticIndex);
    ok(Desc.Register == Register, "%u: register %u, expected %u\n", Index, Desc.Register, Register);
    ok(Desc.Mask == Mask, "%u: mask %x, expected %x\n", Index, Desc.Mask, Mask);
    ok(Desc.SystemValueType == Value, "%u: value %u, expected %u\n", Index, Desc.SystemValueType, Value);
    ok(Desc.ComponentType == Type, "%u: type %u, expected %u\n", Index, Desc.ComponentType, Type);
}

static void Test_Reflection(void)
{
    static const D3D11_PARAMETER_DESC PackedInputs[] =
    {
        PARAMETER("a", "TEXCOORD0", FLOAT, VECTOR, 1, 2, D3D_PF_IN),
        PARAMETER("b", "TEXCOORD1", FLOAT, VECTOR, 1, 3, D3D_PF_IN),
        PARAMETER("c", "TEXCOORD2", FLOAT, VECTOR, 1, 2, D3D_PF_IN),
        PARAMETER("d", "FOG", FLOAT, SCALAR, 1, 1, D3D_PF_IN),
        PARAMETER("e", "sv_position", FLOAT, VECTOR, 1, 4, D3D_PF_IN),
        PARAMETER("f", "SV_IsFrontFace", UINT, SCALAR, 1, 1, D3D_PF_IN),
        PARAMETER("g", "SV_SampleIndex", UINT, SCALAR, 1, 1, D3D_PF_IN),
        PARAMETER("h", "SV_PrimitiveID", UINT, SCALAR, 1, 1, D3D_PF_IN),
        PARAMETER("j", "m", FLOAT, MATRIX_COLUMNS, 3, 2, D3D_PF_IN),
    };
    static const D3D11_PARAMETER_DESC DepthOutputs[] =
    {
        PARAMETER("o0", "SV_Target0", FLOAT, VECTOR, 1, 2, D3D_PF_OUT),
        PARAMETER("o1", "SV_Depth", FLOAT, SCALAR, 1, 1, D3D_PF_OUT),
        PARAMETER("o2", "SV_Target2", FLOAT, VECTOR, 1, 2, D3D_PF_OUT),
    };
    ID3D11ShaderReflectionConstantBuffer *Buffer;
    ID3D11ShaderReflectionVariable *Variable;
    D3D11_SHADER_VARIABLE_DESC VariableDesc;
    D3D11_SHADER_INPUT_BIND_DESC Binding;
    ID3D11ModuleInstance *Entry, *Library;
    ID3D11LinkingNode *Input, *Output;
    ID3D11ShaderReflection *Reflection;
    ID3D11FunctionLinkingGraph *Graph;
    D3D11_SHADER_BUFFER_DESC BufferDesc;
    D3D11_SHADER_DESC Desc;
    ID3D11Linker *Linker;
    ID3DBlob *Shader = NULL;
    HRESULT hr;

    Entry = CreateSimpleGraph(Module50, "", "Cst", Outputs);
    Library = CreateBoundInstance(Module50);
    Linker = CreateLinker(Library);
    hr = CALL(Linker, Link, Entry, "main", "ps_5_0", 0, &Shader, NULL);
    ok(hr == S_OK, "Link returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = pD3DReflect(ID3D10Blob_GetBufferPointer(Shader), ID3D10Blob_GetBufferSize(Shader), &IID_ID3D11ShaderReflection,
                         (void **)&Reflection);
        ok(hr == S_OK, "D3DReflect returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CALL(Reflection, GetDesc, &Desc);
            ok(Desc.InputParameters == IN_COUNT, "got %u\n", Desc.InputParameters);
            ok(Desc.OutputParameters == 1, "got %u\n", Desc.OutputParameters);
            ok(Desc.BoundResources == 1, "got %u\n", Desc.BoundResources);
            ok(Desc.ConstantBuffers == 1, "got %u\n", Desc.ConstantBuffers);
            CheckSignature(Reflection, TRUE, 0, "SV_Position", 0, 0, 0xf, D3D_NAME_POSITION, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 1, "COLOR", 0, 1, 0xf, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 2, "TEXCOORD", 0, 2, 0xf, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 3, "FACTOR", 0, 3, 0x1, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 4, "INDEX", 2, 4, 0x1, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_SINT32);
            CheckSignature(Reflection, TRUE, 5, "UIDX", 0, 4, 0x2, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_UINT32);
            CheckSignature(Reflection, FALSE, 0, "SV_Target", 0, 0, 0xf, D3D_NAME_TARGET, D3D_REGISTER_COMPONENT_FLOAT32);

            hr = CALL(Reflection, GetResourceBindingDesc, 0, &Binding);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok(!strcmp(Binding.Name, "CB") && Binding.Type == D3D_SIT_CBUFFER && Binding.BindPoint == 3,
               "%s of type %u at %u\n", Binding.Name, Binding.Type, Binding.BindPoint);
            Buffer = CALL(Reflection, GetConstantBufferByIndex, 0);
            hr = CALL(Buffer, GetDesc, &BufferDesc);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok(BufferDesc.Variables == 3 && BufferDesc.Size == 96, "%u variables, %u bytes\n", BufferDesc.Variables,
               BufferDesc.Size);
            Variable = CALL(Buffer, GetVariableByName, "c1");
            hr = CALL(Variable, GetDesc, &VariableDesc);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok(VariableDesc.StartOffset == 48 && VariableDesc.Size == 64, "offset %u, size %u\n", VariableDesc.StartOffset,
               VariableDesc.Size);
            CALL(Reflection, Release);
        }
        ID3D10Blob_Release(Shader);
    }
    CALL(Linker, Release);
    CALL(Library, Release);
    CALL(Entry, Release);

    Graph = CreateGraph();
    hr = CALL(Graph, SetInputSignature, PackedInputs, ARRAYSIZE(PackedInputs), &Input);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, SetOutputSignature, DepthOutputs, ARRAYSIZE(DepthOutputs), &Output);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, 0, Output, 0);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, 3, Output, 1);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, 2, Output, 2);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, CreateModuleInstance, &Entry, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    Linker = CreateLinker(NULL);
    Shader = NULL;
    hr = CALL(Linker, Link, Entry, "main", "ps_5_0", 0, &Shader, NULL);
    ok(hr == S_OK, "Link returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = pD3DReflect(ID3D10Blob_GetBufferPointer(Shader), ID3D10Blob_GetBufferSize(Shader), &IID_ID3D11ShaderReflection,
                         (void **)&Reflection);
        ok(hr == S_OK, "D3DReflect returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CheckSignature(Reflection, TRUE, 0, "TEXCOORD", 0, 0, 0x3, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 1, "TEXCOORD", 2, 0, 0xc, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 2, "TEXCOORD", 1, 1, 0x7, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 3, "FOG", 0, 1, 0x8, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 4, "SV_Position", 0, 2, 0xf, D3D_NAME_POSITION, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 5, "SV_IsFrontFace", 0, 3, 0x1, D3D_NAME_IS_FRONT_FACE,
                           D3D_REGISTER_COMPONENT_UINT32);
            CheckSignature(Reflection, TRUE, 6, "SV_SampleIndex", 0, 3, 0x2, D3D_NAME_SAMPLE_INDEX,
                           D3D_REGISTER_COMPONENT_UINT32);
            CheckSignature(Reflection, TRUE, 7, "SV_PrimitiveID", 0, 4, 0x1, D3D_NAME_PRIMITIVE_ID,
                           D3D_REGISTER_COMPONENT_UINT32);
            CheckSignature(Reflection, TRUE, 8, "m", 0, 5, 0x7, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, TRUE, 9, "m", 1, 6, 0x7, D3D_NAME_UNDEFINED, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, FALSE, 0, "SV_Target", 0, 0, 0x3, D3D_NAME_TARGET, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, FALSE, 1, "SV_Target", 2, 2, 0x3, D3D_NAME_TARGET, D3D_REGISTER_COMPONENT_FLOAT32);
            CheckSignature(Reflection, FALSE, 2, "SV_Depth", 0, ~0u, 0x1, D3D_NAME_DEPTH, D3D_REGISTER_COMPONENT_FLOAT32);
            CALL(Reflection, Release);
        }
        ID3D10Blob_Release(Shader);
    }
    CALL(Linker, Release);
    CALL(Entry, Release);
    CALL(Input, Release);
    CALL(Output, Release);
    CALL(Graph, Release);
}

/* What the shaders read, here and in the model below */
static const float Color[4] = { 0.75f, -0.5f, 0.25f, 0.875f }, Uv[4] = { 0.625f, 0.375f, 0.125f, -0.25f }, Scalar = 0.375f;
static const INT IntIndex = 2;
static const UINT UintIndex = 3;
static const float C0[4] = { 0.5f, -0.25f, 1.0f, 0.75f }, K = 0.0625f;
static const float C1[4][4] = { { 0.1f, 0.2f, 0.3f, 0.4f }, { -0.5f, 0.5f, 0.25f, 1 }, { 1, 0.75f, -1, 0.5f }, { 0, 1, 0, 1 } };
static const float Table[4][4] = { { 1, -0.5f, 0.25f, 0.75f }, { 0.5f, 0.125f, -1, 0.25f }, { -0.25f, 1, 0.5f, 0.5f },
                                   { 0.75f, 0.5f, 1, -0.125f } };

static struct
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Target[2], *Staging;
    float Textures[2][4][4][4], Structured[4][4];
} Gpu;

static ID3D11Texture2D *CreateTexture(UINT Size, UINT Bind, D3D11_USAGE Usage, UINT Access, const void *Data)
{
    D3D11_TEXTURE2D_DESC Desc = { Size, Size, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, Usage, Bind, Access, 0 };
    D3D11_SUBRESOURCE_DATA Initial = { Data, Size * 16, 0 };
    ID3D11Texture2D *Texture = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(Gpu.Device, &Desc, Data ? &Initial : NULL, &Texture);
    ok(hr == S_OK, "CreateTexture2D returned 0x%08lx\n", hr);
    return Texture;
}

static ID3D11Buffer *CreateBuffer(const void *Data, UINT Size, UINT Bind, UINT Stride)
{
    D3D11_BUFFER_DESC Desc = { Size, D3D11_USAGE_DEFAULT, Bind, 0, Stride ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0, Stride };
    D3D11_SUBRESOURCE_DATA Initial = { Data, 0, 0 };
    ID3D11Buffer *Buffer = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateBuffer(Gpu.Device, &Desc, &Initial, &Buffer);
    ok(hr == S_OK, "CreateBuffer returned 0x%08lx\n", hr);
    return Buffer;
}

static BOOL CreateGpu(void)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_0 };
    D3D11_SAMPLER_DESC SamplerDesc = { D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                       D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_NEVER, { 0 }, 0, D3D11_FLOAT32_MAX };
    struct { float c[4], t[4], s; INT n; UINT u, Padding; } Vertex;
    struct { float Junk[8], c0[4], c1[4][4], k, Padding[3]; } Constants;
    D3D11_RASTERIZER_DESC RasterizerDesc = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE };
    D3D11_VIEWPORT Viewport = { 0, 0, 1, 1, 0, 1 };
    ID3D11RasterizerState *Rasterizer;
    ID3D11ShaderResourceView *View;
    ID3D11RenderTargetView *Views[2];
    ID3D11VertexShader *Shader;
    ID3D11SamplerState *Sampler;
    ID3D11Texture2D *Texture;
    ID3D11Buffer *Buffer;
    HRESULT hr;
    UINT i, j;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, Levels, 1, D3D11_SDK_VERSION, &Gpu.Device, NULL, &Gpu.Context);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    for (i = 0; i < 2; i++)
    {
        for (j = 0; j < 64; j++)
            (&Gpu.Textures[i][0][0][0])[j] = (float)((INT)((j * 37 + i * 11) % 64) - 32) / 32;
        Texture = CreateTexture(4, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE, 0, Gpu.Textures[i]);
        hr = ID3D11Device_CreateShaderResourceView(Gpu.Device, (ID3D11Resource *)Texture, NULL, &View);
        ok(hr == S_OK, "CreateShaderResourceView returned 0x%08lx\n", hr);
        ID3D11DeviceContext_PSSetShaderResources(Gpu.Context, 5 + i, 1, &View);
        ID3D11ShaderResourceView_Release(View);
        ID3D11Texture2D_Release(Texture);

        hr = ID3D11Device_CreateSamplerState(Gpu.Device, &SamplerDesc, &Sampler);
        ok(hr == S_OK, "CreateSamplerState returned 0x%08lx\n", hr);
        ID3D11DeviceContext_PSSetSamplers(Gpu.Context, i, 1, &Sampler);
        ID3D11SamplerState_Release(Sampler);

        Gpu.Target[i] = CreateTexture(1, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, NULL);
        hr = ID3D11Device_CreateRenderTargetView(Gpu.Device, (ID3D11Resource *)Gpu.Target[i], NULL, &Views[i]);
        ok(hr == S_OK, "CreateRenderTargetView returned 0x%08lx\n", hr);
    }
    ID3D11DeviceContext_OMSetRenderTargets(Gpu.Context, 2, Views, NULL);
    ID3D11RenderTargetView_Release(Views[0]);
    ID3D11RenderTargetView_Release(Views[1]);
    Gpu.Staging = CreateTexture(1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, NULL);

    for (j = 0; j < 16; j++)
        Gpu.Structured[j / 4][j % 4] = (float)j / 16 - 0.5f;
    Buffer = CreateBuffer(Gpu.Structured, sizeof(Gpu.Structured), D3D11_BIND_SHADER_RESOURCE, 16);
    hr = ID3D11Device_CreateShaderResourceView(Gpu.Device, (ID3D11Resource *)Buffer, NULL, &View);
    ok(hr == S_OK, "CreateShaderResourceView returned 0x%08lx\n", hr);
    ID3D11DeviceContext_PSSetShaderResources(Gpu.Context, 9, 1, &View);
    ID3D11ShaderResourceView_Release(View);
    ID3D11Buffer_Release(Buffer);

    memcpy(Vertex.c, Color, sizeof(Color));
    memcpy(Vertex.t, Uv, sizeof(Uv));
    Vertex.s = Scalar;
    Vertex.n = IntIndex;
    Vertex.u = UintIndex;
    Vertex.Padding = 0;
    Buffer = CreateBuffer(&Vertex, sizeof(Vertex), D3D11_BIND_CONSTANT_BUFFER, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(Gpu.Context, 0, 1, &Buffer);
    ID3D11Buffer_Release(Buffer);

    for (i = 0; i < 8; i++)
        Constants.Junk[i] = 1000;
    memcpy(Constants.c0, C0, sizeof(C0));
    memcpy(Constants.c1, C1, sizeof(C1));
    Constants.k = K;
    memset(Constants.Padding, 0, sizeof(Constants.Padding));
    Buffer = CreateBuffer(&Constants, sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(Gpu.Context, 3, 1, &Buffer);
    ID3D11Buffer_Release(Buffer);

    hr = ID3D11Device_CreateVertexShader(Gpu.Device, VertexShader, sizeof(VertexShader), NULL, &Shader);
    ok(hr == S_OK, "CreateVertexShader returned 0x%08lx\n", hr);
    ID3D11DeviceContext_VSSetShader(Gpu.Context, Shader, NULL, 0);
    ID3D11VertexShader_Release(Shader);
    ID3D11DeviceContext_IASetPrimitiveTopology(Gpu.Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_RSSetViewports(Gpu.Context, 1, &Viewport);
    hr = ID3D11Device_CreateRasterizerState(Gpu.Device, &RasterizerDesc, &Rasterizer);
    ok(hr == S_OK, "CreateRasterizerState returned 0x%08lx\n", hr);
    ID3D11DeviceContext_RSSetState(Gpu.Context, Rasterizer);
    ID3D11RasterizerState_Release(Rasterizer);
    return TRUE;
}

static void ReadTarget(UINT Index, float Value[4])
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    HRESULT hr;

    memset(Value, 0, 4 * sizeof(*Value));
    ID3D11DeviceContext_CopyResource(Gpu.Context, (ID3D11Resource *)Gpu.Staging, (ID3D11Resource *)Gpu.Target[Index]);
    hr = ID3D11DeviceContext_Map(Gpu.Context, (ID3D11Resource *)Gpu.Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(hr == S_OK, "Map returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    memcpy(Value, Mapped.pData, 4 * sizeof(*Value));
    ID3D11DeviceContext_Unmap(Gpu.Context, (ID3D11Resource *)Gpu.Staging, 0);
}

static void CheckTarget(UINT Index, const float Expected[4])
{
    float Value[4];
    UINT i;

    ReadTarget(Index, Value);
    for (i = 0; i < 4; i++)
    {
        if (!(fabsf(Value[i] - Expected[i]) <= 0.0005f))
            break;
    }
    ok(i == 4, "target %u is {%f, %f, %f, %f}, expected {%f, %f, %f, %f}\n", Index, Value[0], Value[1], Value[2], Value[3],
       Expected[0], Expected[1], Expected[2], Expected[3]);
}

/* Links a graph, draws one pixel with it and says whether that worked */
static BOOL RunGraph(ID3D11FunctionLinkingGraph *Graph, ID3D11Module *Module, const char *Target)
{
    static const float Clear[4] = { 77, 77, 77, 77 };
    ID3D11ModuleInstance *Entry = NULL, *Library;
    ID3D11RenderTargetView *Views[2];
    ID3D11PixelShader *Shader = NULL;
    ID3DBlob *Code = NULL, *Error = NULL;
    ID3D11Linker *Linker;
    HRESULT hr;

    hr = CALL(Graph, CreateModuleInstance, &Entry, &Error);
    ok(hr == S_OK, "CreateModuleInstance returned 0x%08lx: %s\n", hr, Error ? (char *)ID3D10Blob_GetBufferPointer(Error) : "");
    if (FAILED(hr))
        return FALSE;
    Library = CreateBoundInstance(Module);
    Linker = CreateLinker(Library);
    hr = CALL(Linker, Link, Entry, "main", Target, 0, &Code, &Error);
    ok(hr == S_OK, "Link returned 0x%08lx: %s\n", hr, Error ? (char *)ID3D10Blob_GetBufferPointer(Error) : "");
    if (SUCCEEDED(hr))
    {
        hr = ID3D11Device_CreatePixelShader(Gpu.Device, ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), NULL,
                                            &Shader);
        ok(hr == S_OK, "CreatePixelShader returned 0x%08lx\n", hr);
        ID3D10Blob_Release(Code);
    }
    if (Shader)
    {
        ID3D11DeviceContext_OMGetRenderTargets(Gpu.Context, 2, Views, NULL);
        ID3D11DeviceContext_ClearRenderTargetView(Gpu.Context, Views[0], Clear);
        ID3D11DeviceContext_ClearRenderTargetView(Gpu.Context, Views[1], Clear);
        ID3D11RenderTargetView_Release(Views[0]);
        ID3D11RenderTargetView_Release(Views[1]);
        ID3D11DeviceContext_PSSetShader(Gpu.Context, Shader, NULL, 0);
        ID3D11DeviceContext_Draw(Gpu.Context, 3, 0);
        ID3D11PixelShader_Release(Shader);
    }
    CALL(Linker, Release);
    CALL(Library, Release);
    CALL(Entry, Release);
    return Shader != NULL;
}

/* The functions of the library, as the CPU computes them. Every value stays within [-1, 1] or close to it. */
static void ModelMul(float In[3][4], float Out[4][4])
{
    UINT i;

    for (i = 0; i < 4; i++)
        Out[0][i] = In[0][i] * In[1][i];
}

static void ModelEarly(float In[3][4], float Out[4][4])
{
    float a[4], q = In[1][0];
    UINT i, j;

    memcpy(a, In[0], sizeof(a));
    if (q > 0.5f)
    {
        for (i = 0; i < 4; i++)
            Out[0][i] = a[3 - i];
        return;
    }
    for (j = 0; j < 8; j++)
    {
        for (i = 0; i < 4; i++)
            a[i] = a[i] * a[i] * 0.5f + q * 0.5f;
        if (a[0] > 0.3f)
        {
            memcpy(Out[0], a, sizeof(a));
            return;
        }
    }
    for (i = 0; i < 4; i++)
        Out[0][i] = a[i] * 0.5f;
}

static void ModelTwo(float In[3][4], float Out[4][4])
{
    static const UINT Order[4] = { 1, 0, 3, 2 };
    UINT i;

    for (i = 0; i < 4; i++)
        Out[2][i] = In[0][Order[i]];
    Out[3][0] = In[0][0] * 0.5f;
    Out[3][1] = In[0][1] * 0.5f;
}

static void ModelInOut(float In[3][4], float Out[4][4])
{
    UINT i;

    for (i = 0; i < 3; i++)
        Out[1][i] = In[0][i] * 0.5f + In[1][0] * 0.5f;
    Out[0][0] = Out[1][0] * In[1][0];
}

static void ModelCst(float In[3][4], float Out[4][4])
{
    UINT i;

    for (i = 0; i < 4; i++)
        Out[0][i] = In[0][i] * C0[i] * 0.25f + C1[IntIndex][i] * 0.25f + K;
}

static void ModelTbl(float In[3][4], float Out[4][4])
{
    UINT i;

    for (i = 0; i < 4; i++)
        Out[0][i] = In[0][i] * Table[UintIndex][i];
}

static void ModelIdx(float In[3][4], float Out[4][4])
{
    float v[4][4];
    UINT i;

    for (i = 0; i < 4; i++)
    {
        v[0][i] = In[0][i];
        v[1][i] = In[0][i] * 0.5f;
        v[2][i] = -In[0][i];
        v[3][i] = In[0][i] * In[0][i];
    }
    v[UintIndex][0] = 0.75f;
    memcpy(Out[0], v[UintIndex ^ 1], sizeof(v[0]));
}

static void ModelSc(float In[3][4], float Out[4][4])
{
    Out[0][0] = In[0][0];
    Out[0][1] = In[1][0];
    Out[0][2] = In[2][0];
    Out[0][3] = In[2][1];
}

static void ModelDot(float In[3][4], float Out[4][4])
{
    Out[0][0] = (In[0][0] * In[1][0] + In[0][1] * In[1][1] + In[0][2] * In[1][2]) / 3;
}

static void ModelSlope(float In[3][4], float Out[4][4])
{
    memcpy(Out[0], In[0], sizeof(Out[0]));
}

static void ModelSmp(float In[3][4], float Out[4][4])
{
    UINT x = (UINT)(Uv[0] * 4), y = (UINT)(Uv[1] * 4), i;

    for (i = 0; i < 4; i++)
        Out[0][i] = Gpu.Textures[0][y][x][i] * 0.5f + Gpu.Textures[1][x][y][i] * 0.25f;
}

static void ModelFetch(float In[3][4], float Out[4][4])
{
    memcpy(Out[0], Gpu.Structured[UintIndex], sizeof(Out[0]));
}

#define FIXED(Input) (0x80 | (Input))

/* Widths of the parameters and of the results: the returned value first, then the OUT parameters at their index + 1. A
 * parameter marked with FIXED always gets that input of the shader. */
static const struct
{
    const char *Name;
    UCHAR In[3], Out[4];
    void (*Model)(float In[3][4], float Out[4][4]);
    BOOL Needs50;
}
Functions[] =
{
    { "Mul", { 4, 4 }, { 4 }, ModelMul },
    { "Early", { 4, 1 }, { 4 }, ModelEarly },
    { "Two", { 4 }, { 0, 0, 4, 2 }, ModelTwo },
    { "InOut", { 3, 1 }, { 1, 3 }, ModelInOut },
    { "Cst", { 4, FIXED(IN_INT) }, { 4 }, ModelCst },
    { "Tbl", { 4, FIXED(IN_UINT) }, { 4 }, ModelTbl },
    { "Idx", { 4, FIXED(IN_UINT) }, { 4 }, ModelIdx },
    { "Sc", { 1, 1, 2 }, { 4 }, ModelSc },
    { "Dot", { 3, 3 }, { 1 }, ModelDot },
    { "Slope", { 4 }, { 4 }, ModelSlope },
    { "Smp", { FIXED(IN_UV) }, { 4 }, ModelSmp },
    { "Fetch", { FIXED(IN_UINT) }, { 4 }, ModelFetch, TRUE },
};

static void Test_Functions(void)
{
    static const float ColorByUv[4] = { 0.46875f, -0.1875f, 0.03125f, -0.21875f };
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Input, *Call, *Output;
    float In[3][4], Out[4][4], Expected[4];
    UINT i, j, k, First, Version;
    char Swizzle[5];
    HRESULT hr;

    for (i = 0; i < 2 * ARRAYSIZE(Functions); i++)
    {
        static const float *const Sources[3] = { Color, Uv, &Scalar };
        UINT f = i / 2;

        Version = i % 2;
        if (Functions[f].Needs50 && !Version)
            continue;
        winetest_push_context("%s %s", Functions[f].Name, Version ? "5.0" : "4.0");
        Graph = CreateGraph();
        hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Input);
        ok(hr == S_OK, "SetInputSignature returned 0x%08lx\n", hr);
        hr = CALL(Graph, CallFunction, "", Version ? Module50 : Module40, Functions[f].Name, &Call);
        ok(hr == S_OK, "CallFunction returned 0x%08lx\n", hr);
        memset(In, 0, sizeof(In));
        memset(Out, 0, sizeof(Out));
        for (j = 0; j < 3 && Functions[f].In[j]; j++)
        {
            if (Functions[f].In[j] & 0x80)
            {
                hr = CALL(Graph, PassValue, Input, Functions[f].In[j] & 0x7f, Call, j);
            }
            else
            {
                hr = CALL(Graph, PassValue, Input, j < 2 ? IN_COLOR + j : IN_UV, Call, j);
                for (k = 0; k < Functions[f].In[j]; k++)
                    In[j][k] = Sources[min(j, 1)][k];
            }
            ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
        }
        Functions[f].Model(In, Out);

        hr = CALL(Graph, SetOutputSignature, Outputs, 1, &Output);
        ok(hr == S_OK, "SetOutputSignature returned 0x%08lx\n", hr);
        First = Functions[f].Out[0] ? 0 : 2;
        for (k = 0; k < 4; k++)
        {
            Swizzle[k] = "xyzw"[min(k, Functions[f].Out[First] - 1u)];
            Expected[k] = Out[First][min(k, Functions[f].Out[First] - 1u)];
        }
        Swizzle[4] = 0;
        hr = CALL(Graph, PassValueWithSwizzle, Call, (INT)First - 1, Swizzle, Output, 0, NULL);
        ok(hr == S_OK, "PassValueWithSwizzle returned 0x%08lx\n", hr);
        if (f == 0)
        {
            for (k = 0; k < 4; k++)
                ok(fabsf(Expected[k] - ColorByUv[k]) < 0.00001f, "the model computes %f\n", Expected[k]);
        }
        if (RunGraph(Graph, Version ? Module50 : Module40, Version ? "ps_5_0" : "ps_4_0"))
            CheckTarget(0, Expected);
        CALL(Input, Release);
        CALL(Call, Release);
        CALL(Output, Release);
        CALL(Graph, Release);
        winetest_pop_context();
    }
}

static void Test_Matrices(void)
{
    static const char *const Names[] = { "Apply", "RowMajor", "Row" };
    ID3D11FunctionLinkingGraph *Graph;
    ID3D11LinkingNode *Input, *Build, *Call, *Output;
    TWO_CALLS Calls;
    float m[4][4], Expected[4];
    UINT i, j, k;
    HRESULT hr;

    for (j = 0; j < 4; j++)
    {
        m[0][j] = Color[j];
        m[1][j] = Color[(j + 1) % 4] * 0.5f;
        m[2][j] = Color[(j + 2) % 4] * 0.25f;
        m[3][j] = -Color[j];
    }
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        winetest_push_context("%s", Names[i]);
        Graph = CreateGraph();
        CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Input);
        hr = CALL(Graph, CallFunction, "", Module50, i == 1 ? "BuildRows" : "Build", &Build);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, CallFunction, "", Module50, Names[i], &Call);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, PassValue, Input, IN_COLOR, Build, 0);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, PassValue, Build, D3D_RETURN_PARAMETER_INDEX, Call, 0);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, PassValue, Input, i == 2 ? IN_UINT : IN_UV, Call, 1);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, SetOutputSignature, Outputs, 1, &Output);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        hr = CALL(Graph, PassValue, Call, D3D_RETURN_PARAMETER_INDEX, Output, 0);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        for (j = 0; j < 4; j++)
        {
            Expected[j] = i == 2 ? m[UintIndex][j] : 0;
            for (k = 0; i != 2 && k < 4; k++)
                Expected[j] += m[j][k] * Uv[k] * 0.25f;
        }
        if (RunGraph(Graph, Module50, "ps_5_0"))
            CheckTarget(0, Expected);
        CALL(Input, Release);
        CALL(Build, Release);
        CALL(Call, Release);
        CALL(Output, Release);
        CALL(Graph, Release);
        winetest_pop_context();
    }

    CreateTwoCalls(&Calls, "BuildRows", "Apply");
    hr = CALL(Calls.Graph, PassValue, Calls.First, D3D_RETURN_PARAMETER_INDEX, Calls.Second, 0);
    ok(hr == E_FAIL, "got 0x%08lx\n", hr);
    CheckLastError(Calls.Graph, "error X9012: " FLG "PassValueWithSwizzle: incompatible type classes\n");
    ReleaseTwoCalls(&Calls);
}

static void Test_Integers(void)
{
    ID3D11FunctionLinkingGraph *Graph = CreateGraph();
    ID3D11LinkingNode *Input, *Shift, *Convert, *Texel, *Output;
    float Expected[4];
    HRESULT hr;
    UINT i;

    CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Input);
    hr = CALL(Graph, CallFunction, "", Module50, "Shift", &Shift);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, CallFunction, "", Module50, "ToFloat", &Convert);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, CallFunction, "", Module50, "Texel", &Texel);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, IN_INT, Shift, 0);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Input, IN_INT, Shift, 1);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValueWithSwizzle, Shift, D3D_RETURN_PARAMETER_INDEX, "wzyx", Convert, 0, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValueWithSwizzle, Input, IN_INT, "xx", Texel, 0, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, SetOutputSignature, Outputs, 2, &Output);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Convert, D3D_RETURN_PARAMETER_INDEX, Output, 0);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(Graph, PassValue, Texel, D3D_RETURN_PARAMETER_INDEX, Output, 1);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (RunGraph(Graph, Module50, "ps_5_0"))
    {
        for (i = 0; i < 4; i++)
            Expected[i] = ((IntIndex << IntIndex) + 1) * 0.0625f;
        CheckTarget(0, Expected);
        CheckTarget(1, Gpu.Textures[1][IntIndex][IntIndex]);
    }
    CALL(Input, Release);
    CALL(Shift, Release);
    CALL(Convert, Release);
    CALL(Texel, Release);
    CALL(Output, Release);
    CALL(Graph, Release);
}

static UINT Seed;

static UINT Random(UINT Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

typedef struct
{
    UINT Node;
    INT Index;
    UINT Width;
    float Value[4];
} SOURCE;

#define MAX_CALLS 12

/* Builds graphs out of a fixed sequence of pseudo-random choices and compares each pixel with the model */
static void Test_RandomGraphs(void)
{
    ID3D11LinkingNode *Nodes[MAX_CALLS + 2];
    ID3D11FunctionLinkingGraph *Graph;
    float In[3][4], Out[4][4];
    char From[5], To[5];
    UINT i, j, k, n, c, f, Round, Count, SourceCount, Version, Split;
    SOURCE Sources[2 * MAX_CALLS + 8], *Source;
    BOOL Built;
    HRESULT hr;

    for (Round = 0; Round < 300; Round++)
    {
        Seed = Round * 7919 + 1;
        Version = Random(2);
        Count = 1 + Random(MAX_CALLS - 1);
        winetest_push_context("round %u", Round);
        Graph = CreateGraph();
        hr = CALL(Graph, SetInputSignature, Inputs, IN_COUNT, &Nodes[0]);
        Built = hr == S_OK;
        memset(Sources, 0, sizeof(Sources));
        Sources[0].Index = IN_COLOR;
        Sources[0].Width = 4;
        memcpy(Sources[0].Value, Color, sizeof(Color));
        Sources[1].Index = IN_UV;
        Sources[1].Width = 4;
        memcpy(Sources[1].Value, Uv, sizeof(Uv));
        Sources[2].Index = IN_SCALAR;
        Sources[2].Width = 1;
        Sources[2].Value[0] = Scalar;
        SourceCount = 3;

        for (n = 1; n <= Count + 1 && Built; n++)
        {
            /* Windows drops outputs when the last function returns early, so that the last one is Mul */
            do
                f = n > Count ? 0 : Random(ARRAYSIZE(Functions));
            while (Functions[f].Needs50 && !Version);
            hr = CALL(Graph, CallFunction, "", Version ? Module50 : Module40, Functions[f].Name, &Nodes[n]);
            Built = hr == S_OK;
            memset(In, 0, sizeof(In));
            memset(Out, 0, sizeof(Out));
            for (j = 0; j < 3 && Functions[f].In[j] && Built; j++)
            {
                if (Functions[f].In[j] & 0x80)
                {
                    hr = CALL(Graph, PassValue, Nodes[0], Functions[f].In[j] & 0x7f, Nodes[n], j);
                    Built = hr == S_OK;
                    continue;
                }
                /* Windows mixes components up in a parameter of two or three that comes in two parts */
                Split = Functions[f].In[j] == 4 ? Random(4) : 0;
                for (i = 0; i < 2 && Built; i++)
                {
                    UINT First = i ? Split : 0, Last = i ? Functions[f].In[j] : Split;

                    if (First == Last)
                        continue;
                    Source = &Sources[Random(SourceCount)];
                    for (k = First, c = 0; k < Last; k++, c++)
                    {
                        UINT Component = Random(Source->Width);

                        From[c] = "xyzw"[Component];
                        To[c] = "xyzw"[k];
                        In[j][k] = Source->Value[Component];
                    }
                    From[c] = To[c] = 0;
                    hr = CALL(Graph, PassValueWithSwizzle, Nodes[Source->Node], Source->Index, From, Nodes[n], j, To);
                    Built = hr == S_OK;
                }
            }
            Functions[f].Model(In, Out);
            for (j = 0; j < 4; j++)
            {
                if (!Functions[f].Out[j])
                    continue;
                Source = &Sources[SourceCount++];
                Source->Node = n;
                Source->Index = (INT)j - 1;
                Source->Width = Functions[f].Out[j];
                memcpy(Source->Value, Out[j], sizeof(Out[j]));
            }
        }
        ok(Built, "call %u failed with 0x%08lx\n", n, hr);
        if (Built)
        {
            hr = CALL(Graph, SetOutputSignature, Outputs, 1, &Nodes[n]);
            ok(hr == S_OK, "SetOutputSignature returned 0x%08lx\n", hr);
            hr = CALL(Graph, PassValue, Nodes[n - 1], D3D_RETURN_PARAMETER_INDEX, Nodes[n], 0);
            ok(hr == S_OK, "PassValue returned 0x%08lx\n", hr);
            if (RunGraph(Graph, Version ? Module50 : Module40, Version ? "ps_5_0" : "ps_4_0"))
                CheckTarget(0, Sources[SourceCount - 1].Value);
            CALL(Nodes[n], Release);
        }
        for (i = 0; i < n; i++)
            CALL(Nodes[i], Release);
        CALL(Graph, Release);
        winetest_pop_context();
    }
}

START_TEST(Linker)
{
    HMODULE Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    HRESULT hr;

    ok(Compiler != NULL, "d3dcompiler_47 does not load, error %lu\n", GetLastError());
    pD3DLoadModule = (void *)GetProcAddress(Compiler, "D3DLoadModule");
    pD3DCreateLinker = (void *)GetProcAddress(Compiler, "D3DCreateLinker");
    pD3DCreateFunctionLinkingGraph = (void *)GetProcAddress(Compiler, "D3DCreateFunctionLinkingGraph");
    pD3DReflect = (void *)GetProcAddress(Compiler, "D3DReflect");
    pCompileShader = (void *)GetProcAddress(Compiler, "D3DCompile");

    hr = pD3DLoadModule(Library50, sizeof(Library50), &Module50);
    ok(hr == S_OK, "D3DLoadModule returned 0x%08lx for lib_5_0\n", hr);
    if (SUCCEEDED(hr))
        hr = pD3DLoadModule(Library40, sizeof(Library40), &Module40);
    ok(hr == S_OK, "D3DLoadModule returned 0x%08lx for lib_4_0\n", hr);
    if (SUCCEEDED(hr))
        hr = pD3DLoadModule(Library93, sizeof(Library93), &Module93);
    ok(hr == S_OK, "D3DLoadModule returned 0x%08lx for lib_4_0_level_9_3\n", hr);
    if (FAILED(hr))
        return;

    Test_LoadModule();
    Test_Bindings();
    Test_GraphOrder();
    Test_Signatures();
    Test_PassValue();
    Test_ModuleInstance();
    Test_LinkErrors();
    Test_Reflection();
    if (CreateGpu())
    {
        Test_Functions();
        Test_Matrices();
        Test_Integers();
        Test_RandomGraphs();
    }
    CALL(Module50, Release);
    CALL(Module40, Release);
    CALL(Module93, Release);
}
