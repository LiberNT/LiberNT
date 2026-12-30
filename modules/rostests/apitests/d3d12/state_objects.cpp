/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Descriptions that a state object accepts and refuses, and the exports it gives names to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "raytracing.h"

#define MAX_SUBOBJECTS 24

enum STATE_CASE
{
    CASE_COMPLETE,
    CASE_NO_SHADER_CONFIG,
    CASE_NO_PIPELINE_CONFIG,
    CASE_NO_GLOBAL_SIGNATURE,
    CASE_NO_LOCAL_SIGNATURE,
    CASE_LOCAL_DEFAULT,
    CASE_LOCAL_EMPTY_LIST,
    CASE_SMALL_PAYLOAD,
    CASE_SMALL_ATTRIBUTES,
    CASE_LARGE_ATTRIBUTES,
    CASE_DEEPEST_RECURSION,
    CASE_TOO_DEEP_RECURSION,
    CASE_SAME_CONFIG_TWICE,
    CASE_TWO_CONFIGS,
    CASE_PIPELINE_CONFIG1,
    CASE_SKIP_TRIANGLES,
    CASE_BAD_PIPELINE_FLAG,
    CASE_IMPORT_MISSING,
    CASE_IMPORT_WRONG_KIND,
    CASE_TRIANGLES_INTERSECTION,
    CASE_PROCEDURAL_NO_INTERSECTION,
    CASE_HIT_SHADERS_ALONE,
    CASE_TWO_HIT_GROUPS,
    CASE_SAME_HIT_GROUP_NAME,
    CASE_HIT_GROUP_NAMED_AS_SHADER,
    CASE_SHARED_SHADER_TWO_LOCALS,
    CASE_EXPORT_LIST,
    CASE_EXPORT_RENAME,
    CASE_EXPORT_MISSING,
    CASE_EXPORT_TWICE,
    CASE_LIBRARY_TWICE,
    CASE_LIBRARY_TWICE_RENAMED,
    CASE_ASSOCIATE_MISSING_EXPORT,
    CASE_ASSOCIATE_OUTSIDE,
    CASE_TWO_LOCALS,
    CASE_LOCAL_AS_GLOBAL,
    CASE_GLOBAL_AS_LOCAL,
    CASE_NODE_MASK,
    CASE_BAD_NODE_MASK,
    CASE_OBJECT_CONFIG,
    CASE_BAD_OBJECT_CONFIG,
    CASE_NOTHING,
    CASE_NO_LIBRARY_CODE,
    CASE_COMPUTE_AS_LIBRARY,
    CASE_OPEN_COLLECTION,
    CASE_CLOSED_COLLECTION,
    CASE_DESCRIBED_LIBRARY,
    CASE_DESCRIBED_OVERRIDE,
    CASE_DESCRIBED_CONFLICT_IN_OBJECT,
    CASE_DESCRIBED_SMALL_OVERRIDE,
    CASE_DESCRIBED_LARGE_THEN_SMALL,
    CASE_DESCRIBED_SMALL_THEN_LARGE,
    CASE_DESCRIBED_EXPORT_LIST,
    CASE_DESCRIBED_ASSOCIATION,
    CASE_COUNT
};

struct STATE_RULE
{
    const char *Name;
    HRESULT Expected;
};

static const STATE_RULE Rules[CASE_COUNT] =
{
    { "complete", S_OK },
    { "no shader config", E_INVALIDARG },
    { "no pipeline config", E_INVALIDARG },
    { "no global signature", E_INVALIDARG },
    { "no local signature", E_INVALIDARG },
    { "local signature for everything", S_OK },
    { "local signature with an empty list", S_OK },
    { "payload above the configuration", E_INVALIDARG },
    { "attributes above the configuration", E_INVALIDARG },
    { "configured attributes above the limit", E_INVALIDARG },
    { "recursion at the limit", S_OK },
    { "recursion above the limit", E_INVALIDARG },
    { "the same configuration twice", S_OK },
    { "two configurations", E_INVALIDARG },
    { "pipeline config 1", S_OK },
    { "skip triangles", S_OK },
    { "unknown pipeline flag", E_INVALIDARG },
    { "missing import", E_INVALIDARG },
    { "miss shader as closest hit", E_INVALIDARG },
    { "triangles with an intersection shader", E_INVALIDARG },
    { "procedural without an intersection shader", E_INVALIDARG },
    { "hit shaders in no group", E_INVALIDARG },
    { "two hit groups", S_OK },
    { "two hit groups of one name", E_INVALIDARG },
    { "hit group named as a shader", E_INVALIDARG },
    { "one shader, two local signatures", E_INVALIDARG },
    { "export list", S_OK },
    { "renamed export", S_OK },
    { "missing export", E_INVALIDARG },
    { "one export twice", E_INVALIDARG },
    { "one library twice", E_INVALIDARG },
    { "one library twice, renamed", S_OK },
    { "association to a missing export", E_INVALIDARG },
    { "association of a foreign subobject", E_INVALIDARG },
    { "two local signatures for one export", E_INVALIDARG },
    { "local signature as global", E_INVALIDARG },
    { "global signature as local", E_INVALIDARG },
    { "node mask", S_OK },
    { "missing node", E_INVALIDARG },
    { "object config", S_OK },
    { "unknown object flag", E_INVALIDARG },
    { "nothing", S_OK },
    { "no library code", E_INVALIDARG },
    { "compute shader as a library", E_INVALIDARG },
    { "open collection", S_OK },
    { "collection with loose ends", E_INVALIDARG },
    { "self described library", S_OK },
    { "described configuration overridden", S_OK },
    { "described and two more configurations", S_OK },
    { "described, overridden by a small payload", E_INVALIDARG },
    { "described, then a large and a small payload", S_OK },
    { "described, then a small and a large payload", S_OK },
    { "described library, functions listed", E_INVALIDARG },
    { "association of a described subobject", S_OK },
};

struct STATE_TEST
{
    ID3D12Device5 *Device;
    ID3D12Device7 *Device7;
    ID3D12RootSignature *Global;
    ID3D12RootSignature *Local;
    ID3D12RootSignature *OtherLocal;
};

struct STATE_PARTS
{
    D3D12_STATE_OBJECT_DESC Desc;
    D3D12_STATE_SUBOBJECT Subobjects[MAX_SUBOBJECTS];
    D3D12_DXIL_LIBRARY_DESC Library, SecondLibrary;
    D3D12_HIT_GROUP_DESC Group, SecondGroup;
    D3D12_RAYTRACING_SHADER_CONFIG Shader, SecondShader, ThirdShader;
    D3D12_RAYTRACING_PIPELINE_CONFIG Pipeline;
    D3D12_RAYTRACING_PIPELINE_CONFIG1 Pipeline1;
    D3D12_GLOBAL_ROOT_SIGNATURE Global;
    D3D12_LOCAL_ROOT_SIGNATURE Local, OtherLocal;
    D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION Association, SecondAssociation;
    D3D12_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION Described;
    D3D12_STATE_OBJECT_CONFIG Config;
    D3D12_NODE_MASK Nodes;
    D3D12_STATE_SUBOBJECT Foreign;
};

static const WCHAR GroupName[] = L"HitGroup", SecondGroupName[] = L"SecondGroup", MissingName[] = L"Nothing";
static const WCHAR *const GroupExport[] = { GroupName };
static const WCHAR *const SecondGroupExport[] = { SecondGroupName };
static const WCHAR *const MissingExport[] = { MissingName };
static D3D12_EXPORT_DESC AllExports[] = { { L"RayGen" }, { L"Miss" }, { L"ClosestHit" }, { L"AnyHit" }, { L"Callable" } };
static D3D12_EXPORT_DESC RenamedExports[] = { { L"Start", L"RayGen" }, { L"Miss" }, { L"ClosestHit" }, { L"AnyHit" }, { L"Callable" } };
static D3D12_EXPORT_DESC OneMissingExport[] = { { L"RayGen" }, { L"ClosestHit" }, { L"AnyHit" }, { L"Nothing" } };
static D3D12_EXPORT_DESC RepeatedExport[] = { { L"RayGen" }, { L"RayGen" }, { L"ClosestHit" }, { L"AnyHit" } };
static D3D12_EXPORT_DESC SecondMiss[] = { { L"Miss2", L"Miss" } };

static UINT AddPart(STATE_PARTS *Parts, D3D12_STATE_SUBOBJECT_TYPE Type, const void *Desc)
{
    Parts->Subobjects[Parts->Desc.NumSubobjects].Type = Type;
    Parts->Subobjects[Parts->Desc.NumSubobjects].pDesc = Desc;
    return Parts->Desc.NumSubobjects++;
}

static void Associate(STATE_PARTS *Parts, D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION *Association, const D3D12_STATE_SUBOBJECT *Subobject,
                      UINT Count, const WCHAR *const *Exports)
{
    Association->pSubobjectToAssociate = Subobject;
    Association->NumExports = Count;
    Association->pExports = const_cast<const WCHAR **>(Exports);
    AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION, Association);
}

static void DescribeObject(const STATE_TEST *Test, STATE_CASE Case, STATE_PARTS *Parts)
{
    const BOOL Described = Case >= CASE_DESCRIBED_LIBRARY;
    const BOOL OneOverride = Case == CASE_DESCRIBED_OVERRIDE || Case == CASE_DESCRIBED_SMALL_OVERRIDE;
    UINT LocalIndex;

    ZeroMemory(Parts, sizeof(*Parts));
    Parts->Desc.Type = Case == CASE_OPEN_COLLECTION || Case == CASE_CLOSED_COLLECTION ? D3D12_STATE_OBJECT_TYPE_COLLECTION
                       : D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
    Parts->Desc.pSubobjects = Parts->Subobjects;
    if (Case == CASE_NOTHING)
        return;

    Parts->Library.DXILLibrary.pShaderBytecode = Described ? described_library_code : ray_library_code;
    Parts->Library.DXILLibrary.BytecodeLength = Described ? sizeof(described_library_code) : sizeof(ray_library_code);
    if (Case == CASE_NO_LIBRARY_CODE)
    {
        Parts->Library.DXILLibrary.pShaderBytecode = NULL;
        Parts->Library.DXILLibrary.BytecodeLength = 0;
    }
    if (Case == CASE_COMPUTE_AS_LIBRARY)
    {
        Parts->Library.DXILLibrary.pShaderBytecode = inline_rays_code;
        Parts->Library.DXILLibrary.BytecodeLength = sizeof(inline_rays_code);
    }
    if (Case == CASE_EXPORT_LIST || Case == CASE_DESCRIBED_EXPORT_LIST)
    {
        Parts->Library.NumExports = _countof(AllExports);
        Parts->Library.pExports = AllExports;
    }
    if (Case == CASE_EXPORT_RENAME)
    {
        Parts->Library.NumExports = _countof(RenamedExports);
        Parts->Library.pExports = RenamedExports;
    }
    if (Case == CASE_EXPORT_MISSING)
    {
        Parts->Library.NumExports = _countof(OneMissingExport);
        Parts->Library.pExports = OneMissingExport;
    }
    if (Case == CASE_EXPORT_TWICE)
    {
        Parts->Library.NumExports = _countof(RepeatedExport);
        Parts->Library.pExports = RepeatedExport;
    }
    AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &Parts->Library);
    if (Case == CASE_LIBRARY_TWICE || Case == CASE_LIBRARY_TWICE_RENAMED)
    {
        Parts->SecondLibrary = Parts->Library;
        if (Case == CASE_LIBRARY_TWICE_RENAMED)
        {
            Parts->SecondLibrary.NumExports = _countof(SecondMiss);
            Parts->SecondLibrary.pExports = SecondMiss;
        }
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &Parts->SecondLibrary);
    }

    Parts->Shader.MaxPayloadSizeInBytes = Case == CASE_SMALL_PAYLOAD ? 12 : 16;
    Parts->Shader.MaxAttributeSizeInBytes = Case == CASE_SMALL_ATTRIBUTES ? 4
                                            : Case == CASE_LARGE_ATTRIBUTES ? D3D12_RAYTRACING_MAX_ATTRIBUTE_SIZE_IN_BYTES + 4 : 8;
    Parts->SecondShader = Parts->Shader;
    Parts->SecondShader.MaxPayloadSizeInBytes = 32;
    Parts->ThirdShader = Parts->Shader;
    if (Described)
    {
        if (Case == CASE_DESCRIBED_SMALL_OVERRIDE || Case == CASE_DESCRIBED_SMALL_THEN_LARGE)
            Parts->SecondShader.MaxPayloadSizeInBytes = 12;
        if (Case == CASE_DESCRIBED_LARGE_THEN_SMALL)
            Parts->ThirdShader.MaxPayloadSizeInBytes = 12;
        if (Case >= CASE_DESCRIBED_OVERRIDE && Case <= CASE_DESCRIBED_SMALL_THEN_LARGE)
        {
            AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &Parts->SecondShader);
            if (!OneOverride)
                AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &Parts->ThirdShader);
        }
        if (Case == CASE_DESCRIBED_ASSOCIATION)
        {
            Parts->Described.SubobjectToAssociate = L"Local";
            Parts->Described.NumExports = 1;
            Parts->Described.pExports = const_cast<const WCHAR **>(GroupExport);
            AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION, &Parts->Described);
        }
        return;
    }

    Parts->Group.HitGroupExport = Case == CASE_HIT_GROUP_NAMED_AS_SHADER ? L"Miss" : GroupName;
    Parts->Group.Type = Case == CASE_PROCEDURAL_NO_INTERSECTION ? D3D12_HIT_GROUP_TYPE_PROCEDURAL_PRIMITIVE : D3D12_HIT_GROUP_TYPE_TRIANGLES;
    if (Case != CASE_HIT_SHADERS_ALONE)
    {
        Parts->Group.AnyHitShaderImport = L"AnyHit";
        Parts->Group.ClosestHitShaderImport = Case == CASE_IMPORT_MISSING ? MissingName : Case == CASE_IMPORT_WRONG_KIND ? L"Miss" : L"ClosestHit";
    }
    if (Case == CASE_TRIANGLES_INTERSECTION)
        Parts->Group.IntersectionShaderImport = L"ClosestHit";
    AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &Parts->Group);
    if (Case == CASE_TWO_HIT_GROUPS || Case == CASE_SAME_HIT_GROUP_NAME || Case == CASE_SHARED_SHADER_TWO_LOCALS)
    {
        Parts->SecondGroup = Parts->Group;
        if (Case != CASE_SAME_HIT_GROUP_NAME)
            Parts->SecondGroup.HitGroupExport = SecondGroupName;
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &Parts->SecondGroup);
    }

    if (Case != CASE_NO_SHADER_CONFIG)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &Parts->Shader);
    if (Case == CASE_SAME_CONFIG_TWICE)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &Parts->ThirdShader);
    if (Case == CASE_TWO_CONFIGS)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &Parts->SecondShader);

    Parts->Pipeline.MaxTraceRecursionDepth = Case == CASE_DEEPEST_RECURSION ? D3D12_RAYTRACING_MAX_DECLARABLE_TRACE_RECURSION_DEPTH
                                             : Case == CASE_TOO_DEEP_RECURSION ? D3D12_RAYTRACING_MAX_DECLARABLE_TRACE_RECURSION_DEPTH + 1 : 1;
    Parts->Pipeline1.MaxTraceRecursionDepth = 1;
    Parts->Pipeline1.Flags = Case == CASE_SKIP_TRIANGLES ? D3D12_RAYTRACING_PIPELINE_FLAG_SKIP_TRIANGLES
                             : Case == CASE_BAD_PIPELINE_FLAG ? static_cast<D3D12_RAYTRACING_PIPELINE_FLAGS>(1) : D3D12_RAYTRACING_PIPELINE_FLAG_NONE;
    if (Case == CASE_PIPELINE_CONFIG1 || Case == CASE_SKIP_TRIANGLES || Case == CASE_BAD_PIPELINE_FLAG)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1, &Parts->Pipeline1);
    else if (Case != CASE_NO_PIPELINE_CONFIG)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &Parts->Pipeline);

    Parts->Global.pGlobalRootSignature = Case == CASE_LOCAL_AS_GLOBAL ? Test->Local : Test->Global;
    if (Case != CASE_NO_GLOBAL_SIGNATURE && Case != CASE_OPEN_COLLECTION && Case != CASE_CLOSED_COLLECTION)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &Parts->Global);

    Parts->Nodes.NodeMask = Case == CASE_BAD_NODE_MASK ? 0x80000000 : 1;
    if (Case == CASE_NODE_MASK || Case == CASE_BAD_NODE_MASK)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_NODE_MASK, &Parts->Nodes);
    Parts->Config.Flags = Case == CASE_BAD_OBJECT_CONFIG ? static_cast<D3D12_STATE_OBJECT_FLAGS>(0x40000000)
                          : Case == CASE_OPEN_COLLECTION ? D3D12_STATE_OBJECT_FLAG_ALLOW_LOCAL_DEPENDENCIES_ON_EXTERNAL_DEFINITIONS
                          : D3D12_STATE_OBJECT_FLAG_ALLOW_STATE_OBJECT_ADDITIONS;
    if (Case == CASE_OBJECT_CONFIG || Case == CASE_BAD_OBJECT_CONFIG || Case == CASE_OPEN_COLLECTION)
        AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_STATE_OBJECT_CONFIG, &Parts->Config);

    if (Case == CASE_NO_LOCAL_SIGNATURE)
        return;
    Parts->Local.pLocalRootSignature = Case == CASE_GLOBAL_AS_LOCAL ? Test->Global : Test->Local;
    Parts->OtherLocal.pLocalRootSignature = Test->OtherLocal;
    LocalIndex = AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE, &Parts->Local);
    if (Case == CASE_LOCAL_DEFAULT)
        return;
    if (Case == CASE_LOCAL_EMPTY_LIST)
    {
        Associate(Parts, &Parts->Association, &Parts->Subobjects[LocalIndex], 0, NULL);
        return;
    }
    Parts->Foreign = Parts->Subobjects[LocalIndex];
    Associate(Parts, &Parts->Association, Case == CASE_ASSOCIATE_OUTSIDE ? &Parts->Foreign : &Parts->Subobjects[LocalIndex], 1,
              Case == CASE_ASSOCIATE_MISSING_EXPORT ? MissingExport : GroupExport);
    if (Case == CASE_TWO_HIT_GROUPS)
        Associate(Parts, &Parts->SecondAssociation, &Parts->Subobjects[LocalIndex], 1, SecondGroupExport);
    if (Case == CASE_TWO_LOCALS || Case == CASE_SHARED_SHADER_TWO_LOCALS)
    {
        LocalIndex = AddPart(Parts, D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE, &Parts->OtherLocal);
        Associate(Parts, &Parts->SecondAssociation, &Parts->Subobjects[LocalIndex], 1,
                  Case == CASE_TWO_LOCALS ? GroupExport : SecondGroupExport);
    }
}

static ID3D12StateObjectProperties *GetProperties(ID3D12StateObject *Object)
{
    ID3D12StateObjectProperties *Properties = NULL;
    HRESULT Hr = Object->QueryInterface(__uuidof(ID3D12StateObjectProperties), reinterpret_cast<void **>(&Properties));

    ok(Hr == S_OK, "properties: %#lx\n", Hr);
    return Properties;
}

static void TestRules(const STATE_TEST *Test)
{
    for (UINT i = 0; i < CASE_COUNT; ++i)
    {
        ID3D12StateObjectProperties *Properties;
        ID3D12StateObject *Object = NULL;
        STATE_PARTS Parts;
        HRESULT Hr;

        DescribeObject(Test, static_cast<STATE_CASE>(i), &Parts);
        Hr = Test->Device->CreateStateObject(&Parts.Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Object));
        ok(Hr == Rules[i].Expected, "%s: %#lx, expected %#lx\n", Rules[i].Name, Hr, Rules[i].Expected);
        ok((Object == NULL) == !!FAILED(Hr), "%s: object %p with %#lx\n", Rules[i].Name, Object, Hr);
        if (!Object)
            continue;
        if (Parts.Desc.Type == D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE && i != CASE_NOTHING && (Properties = GetProperties(Object)))
        {
            const BOOL Renamed = i == CASE_EXPORT_RENAME;

            ok((Properties->GetShaderIdentifier(L"RayGen") == NULL) == Renamed, "%s: RayGen\n", Rules[i].Name);
            ok((Properties->GetShaderIdentifier(L"Start") != NULL) == Renamed, "%s: Start\n", Rules[i].Name);
            ok(Properties->GetShaderIdentifier(GroupName) != NULL, "%s: HitGroup\n", Rules[i].Name);
            ok(!Properties->GetShaderIdentifier(L"AnyHit"), "%s: AnyHit\n", Rules[i].Name);
            if (i == CASE_LIBRARY_TWICE_RENAMED)
                ok(Properties->GetShaderIdentifier(L"Miss2") != NULL, "%s: Miss2\n", Rules[i].Name);
            Properties->Release();
        }
        Object->Release();
    }
}

static void TestCollections(const STATE_TEST *Test)
{
    D3D12_EXISTING_COLLECTION_DESC Existing = {};
    ID3D12StateObject *Collection = NULL, *Object = NULL;
    ID3D12StateObjectProperties *Properties;
    D3D12_STATE_SUBOBJECT Subobject = { D3D12_STATE_SUBOBJECT_TYPE_EXISTING_COLLECTION, &Existing };
    D3D12_STATE_OBJECT_DESC Desc = { D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE, 1, &Subobject };
    STATE_PARTS Parts;
    HRESULT Hr;

    DescribeObject(Test, CASE_COMPLETE, &Parts);
    Parts.Desc.Type = D3D12_STATE_OBJECT_TYPE_COLLECTION;
    Hr = Test->Device->CreateStateObject(&Parts.Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Collection));
    ok(Hr == S_OK, "complete collection: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Existing.pExistingCollection = Collection;
    Hr = Test->Device->CreateStateObject(&Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Object));
    ok(Hr == S_OK, "pipeline of a collection: %#lx\n", Hr);
    Collection->Release();
    if (FAILED(Hr))
        return;
    if ((Properties = GetProperties(Object)))
    {
        ok(Properties->GetShaderIdentifier(L"RayGen") != NULL, "RayGen of the collection\n");
        ok(Properties->GetShaderIdentifier(GroupName) != NULL, "HitGroup of the collection\n");
        Properties->Release();
    }
    Object->Release();
}

static void TestAdditions(const STATE_TEST *Test)
{
    static D3D12_EXPORT_DESC Additions[] = { { L"Start", L"RayGen" }, { L"Miss2", L"Miss" } };
    ID3D12StateObject *Objects[3] = {};
    STATE_PARTS Parts;
    HRESULT Hr;

    DescribeObject(Test, CASE_OBJECT_CONFIG, &Parts);
    Hr = Test->Device7->CreateStateObject(&Parts.Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Objects[0]));
    ok(Hr == S_OK, "object to grow: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = Test->Device7->AddToStateObject(&Parts.Desc, Objects[0], __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Objects[1]));
    ok(Hr == E_INVALIDARG, "the same exports added: %#lx\n", Hr);

    Parts.Library.NumExports = _countof(Additions);
    Parts.Library.pExports = Additions;
    for (UINT i = 0; i < Parts.Desc.NumSubobjects; ++i)
    {
        if (Parts.Subobjects[i].Type == D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP)
        {
            Parts.Group.AnyHitShaderImport = Parts.Group.ClosestHitShaderImport = NULL;
            Parts.Group.HitGroupExport = SecondGroupName;
        }
    }
    Parts.Association.pExports = const_cast<const WCHAR **>(SecondGroupExport);
    Hr = Test->Device7->AddToStateObject(&Parts.Desc, Objects[0], __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Objects[1]));
    ok(Hr == S_OK, "new exports added: %#lx\n", Hr);
    if (Objects[1])
    {
        ID3D12StateObjectProperties *Old = GetProperties(Objects[0]), *New = GetProperties(Objects[1]);

        if (Old && New)
        {
            const void *First = Old->GetShaderIdentifier(L"RayGen"), *Second = New->GetShaderIdentifier(L"RayGen");

            ok(First && Second && !memcmp(First, Second, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES), "the identifier changed\n");
            ok(New->GetShaderIdentifier(L"Start") && New->GetShaderIdentifier(SecondGroupName), "added exports missing\n");
            ok(!Old->GetShaderIdentifier(L"Start"), "the first object grew\n");
            ok(New->GetPipelineStackSize() == Old->GetPipelineStackSize(), "stack %I64u, %I64u\n", New->GetPipelineStackSize(),
               Old->GetPipelineStackSize());
        }
        if (Old)
            Old->Release();
        if (New)
            New->Release();
    }
    DescribeObject(Test, CASE_COMPLETE, &Parts);
    Hr = Test->Device7->CreateStateObject(&Parts.Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Objects[2]));
    ok(Hr == S_OK, "closed object: %#lx\n", Hr);
    if (Objects[2])
    {
        ID3D12StateObject *Grown = NULL;

        DescribeObject(Test, CASE_OBJECT_CONFIG, &Parts);
        Parts.Library.NumExports = _countof(Additions);
        Parts.Library.pExports = Additions;
        Parts.Group.AnyHitShaderImport = Parts.Group.ClosestHitShaderImport = NULL;
        Parts.Group.HitGroupExport = SecondGroupName;
        Parts.Association.pExports = const_cast<const WCHAR **>(SecondGroupExport);
        Hr = Test->Device7->AddToStateObject(&Parts.Desc, Objects[2], __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Grown));
        ok(Hr == E_INVALIDARG, "growing a closed object: %#lx\n", Hr);
        if (Grown)
            Grown->Release();
    }
    for (UINT i = 0; i < _countof(Objects); ++i)
        if (Objects[i])
            Objects[i]->Release();
}

static ID3D12RootSignature *CreateLocalSignature(ID3D12Device *Device, UINT Constants, HRESULT Expected)
{
    D3D12_ROOT_SIGNATURE_DESC Desc = {};
    ID3D12RootSignature *Signature = NULL;
    D3D12_ROOT_PARAMETER Parameter = {};
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Parameter.Constants.RegisterSpace = 1;
    Parameter.Constants.Num32BitValues = Constants;
    Desc.NumParameters = 1;
    Desc.pParameters = &Parameter;
    Desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE;
    Hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(Hr == S_OK, "local signature blob: %#lx\n", Hr);
    if (FAILED(Hr))
        return NULL;
    Hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Signature));
    ok(Hr == Expected, "local signature: %#lx, expected %#lx\n", Hr, Expected);
    Blob->Release();
    return Signature;
}

static void RunStateObjects(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 Options = {};
    struct d3d12_test_context Context;
    STATE_TEST Test = {};
    HRESULT Hr;

    if (!d3d12_test_init(&Context))
        return;
    Context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &Options, sizeof(Options));
    const BOOL Raytracing = Options.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
    Test.Local = CreateLocalSignature(Context.device, 1, Raytracing ? S_OK : E_FAIL);
    Test.OtherLocal = CreateLocalSignature(Context.device, 2, Raytracing ? S_OK : E_FAIL);
    Hr = Context.device->CreateRootSignature(0, inline_rays_code, sizeof(inline_rays_code), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Test.Global));
    ok(Hr == S_OK, "global signature: %#lx\n", Hr);
    Context.device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void **>(&Test.Device));
    Context.device->QueryInterface(__uuidof(ID3D12Device7), reinterpret_cast<void **>(&Test.Device7));
    ok(Test.Device && Test.Device7, "state object interfaces missing\n");
    if (Test.Device && Test.Device7 && Test.Global && (!Raytracing || (Test.Local && Test.OtherLocal)))
    {
        if (!Raytracing)
        {
            ID3D12StateObject *Object = NULL;
            STATE_PARTS Parts;

            DescribeObject(&Test, CASE_COMPLETE, &Parts);
            Hr = Test.Device->CreateStateObject(&Parts.Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Object));
            ok(Hr == E_INVALIDARG, "state object without raytracing: %#lx\n", Hr);
            if (Object)
                Object->Release();
            skip("no raytracing\n");
        }
        else
        {
            TestRules(&Test);
            TestCollections(&Test);
            TestAdditions(&Test);
        }
    }
    ok(Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Context.device->GetDeviceRemovedReason());
    IUnknown *const Objects[] = { Test.Global, Test.Local, Test.OtherLocal, Test.Device, Test.Device7 };
    for (UINT i = 0; i < _countof(Objects); ++i)
        if (Objects[i])
            Objects[i]->Release();
    d3d12_test_destroy(&Context);
}

START_TEST(state_objects)
{
    d3d12_test_bounded("state_objects", RunStateObjects, NULL, D3D12_TEST_BUDGET);
}
