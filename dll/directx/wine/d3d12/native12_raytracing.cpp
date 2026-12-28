/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Raytracing state objects and acceleration structures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "native12.h"
#include "native12_device.h"
#include "native12_objects.h"
#include <assert.h>
#include <vkd3d_shader.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

enum Native12RuntimeDataPart : UINT
{
    RuntimeDataStrings = 1,
    RuntimeDataIndices = 2,
    RuntimeDataResources = 3,
    RuntimeDataFunctions = 4,
    RuntimeDataBytes = 5,
    RuntimeDataSubobjects = 6,
};

enum Native12ShaderKind : UINT
{
    ShaderKindLibrary = 6,
    ShaderKindRayGeneration = 7,
    ShaderKindIntersection = 8,
    ShaderKindAnyHit = 9,
    ShaderKindClosestHit = 10,
    ShaderKindMiss = 11,
    ShaderKindCallable = 12,
};

enum Native12AssociationKind : UINT
{
    AssociationConfig,
    AssociationGlobalSignature,
    AssociationLocalSignature,
    AssociationNodeMask,
    AssociationShaderConfig,
    AssociationPipelineConfig,
    AssociationCount,
    AssociationNone = AssociationCount,
};

enum Native12AssociationLevel : UINT
{
    LevelNone,
    LevelLibraryDefault,
    LevelLibraryExplicit,
    LevelObjectDefault,
    LevelObjectExplicit,
    LevelCollection,
};

static const UINT Native12NoIndex = UINT_MAX;
static const UINT Native12SubobjectInLibraryAssociation = 8;

struct Native12RuntimeFunction
{
    UINT name;
    UINT unmangled_name;
    UINT resources;
    UINT dependencies;
    UINT shader_kind;
    UINT payload_size;
    UINT attribute_size;
    UINT features[2];
    UINT stages;
    UINT minimum_target;
};

struct Native12RuntimeResource
{
    UINT resource_class;
    UINT kind;
    UINT id;
    UINT space;
    UINT lower_bound;
    UINT upper_bound;
    UINT name;
    UINT flags;
};

struct Native12RuntimeSubobject
{
    UINT kind;
    UINT name;
    UINT values[4];
};

class Native12Arena
{
    struct Block
    {
        Block *next;
        UINT64 padding;
    };
    Block *blocks = NULL;

public:
    ~Native12Arena()
    {
        while (blocks)
        {
            Block *next = blocks->next;
            HeapFree(GetProcessHeap(), 0, blocks);
            blocks = next;
        }
    }

    void *Allocate(SIZE_T count, SIZE_T size)
    {
        if (size && count > (MAXSIZE_T - sizeof(Block)) / size) return NULL;
        Block *block = static_cast<Block *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*block) + count * size));
        if (!block) return NULL;
        block->next = blocks;
        blocks = block;
        return block + 1;
    }

    template <typename Type>
    Type *New(SIZE_T count = 1) { return static_cast<Type *>(Allocate(count, sizeof(Type))); }

    WCHAR *Copy(const WCHAR *text)
    {
        SIZE_T length = lstrlenW(text) + 1;
        WCHAR *copy = New<WCHAR>(length);
        if (copy) memcpy(copy, text, length * sizeof(*copy));
        return copy;
    }

    WCHAR *Widen(const char *text)
    {
        int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
        WCHAR *copy = length > 0 ? New<WCHAR>(length) : NULL;
        if (copy) MultiByteToWideChar(CP_UTF8, 0, text, -1, copy, length);
        return copy;
    }
};

struct Native12RuntimeData
{
    struct Table
    {
        const BYTE *rows = NULL;
        UINT count = 0;
        UINT stride = 0;
    };
    const UINT *program = NULL;
    const char *strings = NULL;
    UINT strings_size = 0;
    const UINT *indices = NULL;
    UINT index_count = 0;
    const BYTE *bytes = NULL;
    UINT bytes_size = 0;
    Table resources, functions, subobjects;

    static UINT Read(const BYTE *data)
    {
        UINT value;
        memcpy(&value, data, sizeof(value));
        return value;
    }

    static bool ReadTable(const BYTE *data, UINT size, UINT minimum_stride, Table *table)
    {
        if (size < 2 * sizeof(UINT)) return false;
        table->count = Read(data);
        table->stride = Read(data + sizeof(UINT));
        table->rows = data + 2 * sizeof(UINT);
        if (!table->count) return true;
        return table->stride >= minimum_stride && !(table->stride % sizeof(UINT))
                && table->count <= (size - 2 * sizeof(UINT)) / table->stride;
    }

    bool ReadParts(const BYTE *data, UINT size)
    {
        if (size < 2 * sizeof(UINT) || Read(data) != 0x10) return false;
        UINT parts = Read(data + sizeof(UINT));
        if (parts > (size - 2 * sizeof(UINT)) / sizeof(UINT)) return false;
        for (UINT i = 0; i < parts; ++i)
        {
            UINT offset = Read(data + (2 + i) * sizeof(UINT));
            if (offset % sizeof(UINT) || size < 2 * sizeof(UINT) || offset > size - 2 * sizeof(UINT)) return false;
            UINT type = Read(data + offset), part_size = Read(data + offset + sizeof(UINT));
            const BYTE *part = data + offset + 2 * sizeof(UINT);
            if (part_size > size - offset - 2 * sizeof(UINT)) return false;
            switch (type)
            {
                case RuntimeDataStrings:
                    strings = reinterpret_cast<const char *>(part);
                    strings_size = part_size;
                    if (part_size && strings[part_size - 1]) return false;
                    break;
                case RuntimeDataIndices:
                    indices = reinterpret_cast<const UINT *>(part);
                    index_count = part_size / sizeof(UINT);
                    break;
                case RuntimeDataResources:
                    if (!ReadTable(part, part_size, sizeof(Native12RuntimeResource), &resources)) return false;
                    break;
                case RuntimeDataFunctions:
                    if (!ReadTable(part, part_size, sizeof(Native12RuntimeFunction), &functions)) return false;
                    break;
                case RuntimeDataBytes:
                    bytes = part;
                    bytes_size = part_size;
                    break;
                case RuntimeDataSubobjects:
                    if (!ReadTable(part, part_size, sizeof(Native12RuntimeSubobject), &subobjects)) return false;
                    break;
                default:
                    break;
            }
        }
        return true;
    }

    /* The copy of the library must be aligned to 4 bytes. */
    bool Parse(const BYTE *data, SIZE_T size)
    {
        bool found = false;

        if (size < 32 || size > UINT_MAX || memcmp(data, "DXBC", 4) || Read(data + 24) != size) return false;
        UINT chunks = Read(data + 28);
        if (chunks > (size - 32) / sizeof(UINT)) return false;
        for (UINT i = 0; i < chunks; ++i)
        {
            UINT offset = Read(data + 32 + i * sizeof(UINT));
            if (offset % sizeof(UINT) || offset > size - 8) return false;
            UINT chunk_size = Read(data + offset + 4);
            const BYTE *chunk = data + offset + 8;
            if (chunk_size > size - offset - 8) return false;
            if (!memcmp(data + offset, "DXIL", 4) && chunk_size >= 8)
                program = reinterpret_cast<const UINT *>(chunk);
            else if (!memcmp(data + offset, "RDAT", 4) && !(found = ReadParts(chunk, chunk_size)))
                return false;
        }
        return found && program && program[0] >> 16 == ShaderKindLibrary;
    }

    const char *String(UINT offset) const { return offset < strings_size ? strings + offset : ""; }

    const UINT *Array(UINT reference, UINT *count) const
    {
        *count = 0;
        if (reference >= index_count || indices[reference] > index_count - reference - 1) return NULL;
        *count = indices[reference];
        return indices + reference + 1;
    }

    template <typename Record>
    static const Record *Row(const Table &table, UINT index)
    {
        return index < table.count ? reinterpret_cast<const Record *>(table.rows + static_cast<SIZE_T>(index) * table.stride) : NULL;
    }
};

struct Native12StateSubobject
{
    Native12StateSubobject *next;
    const D3D12_STATE_SUBOBJECT *source;
    const WCHAR *name;
    UINT scope;
    UINT kind;
    bool associated;
    D3D12DDI_STATE_SUBOBJECT_0054 entry;
    const D3D12DDI_STATE_SUBOBJECT_0054 *driver;
    SIZE_T size;
    Native12RootSignature *signature;
};

struct Native12StateExport
{
    Native12StateExport *next;
    Native12StateExport *next_name;
    const WCHAR *name;
    const WCHAR *mangled;
    UINT scope;
    UINT shader_kind;
    const Native12RuntimeData *metadata;
    const Native12RuntimeFunction *function;
    D3D12DDI_HIT_GROUP_DESC_0054 *group;
    Native12StateExport *imports[3];
    const Native12StateSubobject *associations[AssociationCount];
    UINT levels[AssociationCount];
    UINT flags;
    bool collected;
};

struct Native12CollectionUse
{
    Native12CollectionUse *next;
    Native12StateObject *object;
};

static UINT Native12AssociationOf(UINT type)
{
    switch (type)
    {
        case D3D12_STATE_SUBOBJECT_TYPE_STATE_OBJECT_CONFIG: return AssociationConfig;
        case D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE: return AssociationGlobalSignature;
        case D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE: return AssociationLocalSignature;
        case D3D12_STATE_SUBOBJECT_TYPE_NODE_MASK: return AssociationNodeMask;
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG: return AssociationShaderConfig;
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG:
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1: return AssociationPipelineConfig;
        default: return AssociationNone;
    }
}

static bool Native12SameSubobject(const Native12StateSubobject *a, const Native12StateSubobject *b)
{
    assert(a->kind == b->kind);
    return a == b || (a->signature == b->signature && a->size == b->size
            && !memcmp(a->entry.pDesc, b->entry.pDesc, a->size));
}

static bool Native12RayShader(const Native12StateExport *entry)
{
    return entry->shader_kind >= ShaderKindRayGeneration && entry->shader_kind <= ShaderKindCallable;
}

class Native12StateDescription : public Native12Allocation
{
    enum { NameBuckets = 1024 };
    LONG references = 1;
    Native12Device *device;
    Native12Arena arena;
    Native12StateSubobject *subobjects = NULL, **last_subobject = &subobjects;
    Native12StateExport *exports = NULL, **last_export = &exports;
    Native12CollectionUse *collections = NULL;
    Native12StateExport *names[NameBuckets] = {};
    UINT subobject_count = 0;
    UINT function_count = 0;
    UINT scopes = 0;
    SRWLOCK lock = SRWLOCK_INIT;

    static UINT Bucket(const WCHAR *name)
    {
        UINT hash = 0x811c9dc5;
        while (*name) hash = (hash ^ *name++) * 0x01000193;
        return (hash ^ (hash >> 16)) % NameBuckets;
    }

    Native12StateSubobject *AddEntry(UINT type, const void *desc, SIZE_T size, UINT scope);
    HRESULT AddExport(Native12StateExport *entry);
    HRESULT AddLibrary(const D3D12_DXIL_LIBRARY_DESC *desc);
    HRESULT AddLibraryExport(const Native12RuntimeData *metadata, const Native12RuntimeFunction *function,
            const WCHAR *name, UINT scope);
    HRESULT AddLibrarySubobject(const Native12RuntimeData *metadata, const Native12RuntimeSubobject *record, UINT scope);
    HRESULT AddCollection(const D3D12_EXISTING_COLLECTION_DESC *desc);
    HRESULT AddHitGroup(const D3D12_HIT_GROUP_DESC *desc, UINT scope);
    HRESULT AddAssociable(const D3D12_STATE_SUBOBJECT *source, UINT type, const void *desc, const WCHAR *name, UINT scope);
    HRESULT AssociateExports(Native12StateSubobject *subobject, UINT count, const WCHAR *const *export_names,
            UINT level);
    void AssociateDefault(Native12StateExport *entry, UINT kind, UINT scope, UINT level) const;
    HRESULT AssociateLibraryExports(const Native12RuntimeData *metadata, UINT scope);
    HRESULT ResolveAssociations(const D3D12_STATE_OBJECT_DESC *input);
    HRESULT ResolveHitGroup(Native12StateExport *entry);
    UINT MissingBindings(const Native12StateExport *entry) const;
    UINT MissingFunctions(const Native12StateExport *entry) const;
    HRESULT Validate();
    HRESULT BuildDriverDescription();
    static bool Associate(Native12StateExport *entry, const Native12StateSubobject *subobject, UINT level);

public:
    D3D12_STATE_OBJECT_TYPE type = D3D12_STATE_OBJECT_TYPE_COLLECTION;
    UINT flags = D3D12_STATE_OBJECT_FLAG_NONE;
    Native12StateDescription *parent = NULL;
    D3D12DDIARG_CREATE_STATE_OBJECT_0054 driver = {};

    explicit Native12StateDescription(Native12Device *owner) : device(owner) {}
    ~Native12StateDescription();
    void AddRef() { InterlockedIncrement(&references); }
    void Release() { if (!InterlockedDecrement(&references)) delete this; }
    HRESULT Initialize(const D3D12_STATE_OBJECT_DESC *input, Native12StateDescription *grown_from);
    Native12StateExport *Find(const WCHAR *name) const;
    const Native12StateExport *FindInFamily(const WCHAR *name) const;
    SRWLOCK *FamilyLock();
};

Native12StateDescription::~Native12StateDescription()
{
    for (Native12StateSubobject *entry = subobjects; entry; entry = entry->next)
        if (entry->signature) entry->signature->ReleaseInternal();
    for (Native12CollectionUse *use = collections; use; use = use->next)
        use->object->ReleaseInternal();
    if (parent) parent->Release();
}

SRWLOCK *Native12StateDescription::FamilyLock()
{
    Native12StateDescription *first = this;
    while (first->parent) first = first->parent;
    return &first->lock;
}

Native12StateExport *Native12StateDescription::Find(const WCHAR *name) const
{
    for (Native12StateExport *entry = names[Bucket(name)]; entry; entry = entry->next_name)
        if (!wcscmp(entry->name, name) || (entry->mangled && !wcscmp(entry->mangled, name))) return entry;
    return NULL;
}

const Native12StateExport *Native12StateDescription::FindInFamily(const WCHAR *name) const
{
    for (const Native12StateDescription *description = this; description; description = description->parent)
        if (const Native12StateExport *entry = description->Find(name)) return entry;
    return NULL;
}

Native12StateSubobject *Native12StateDescription::AddEntry(UINT type, const void *desc, SIZE_T size, UINT scope)
{
    Native12StateSubobject *subobject = arena.New<Native12StateSubobject>();
    void *copy = arena.Allocate(1, size);

    if (!subobject || !copy) return NULL;
    memcpy(copy, desc, size);
    subobject->entry.Type = static_cast<D3D12DDI_STATE_SUBOBJECT_TYPE>(type);
    subobject->entry.pDesc = copy;
    subobject->size = size;
    subobject->scope = scope;
    subobject->kind = Native12AssociationOf(type);
    *last_subobject = subobject;
    last_subobject = &subobject->next;
    ++subobject_count;
    return subobject;
}

HRESULT Native12StateDescription::AddExport(Native12StateExport *entry)
{
    for (Native12StateExport *other = names[Bucket(entry->name)]; other; other = other->next_name)
    {
        if (wcscmp(other->name, entry->name)) continue;
        if (entry->mangled && other->mangled && wcscmp(other->mangled, entry->mangled)
                && entry->shader_kind == ShaderKindLibrary && other->shader_kind == ShaderKindLibrary)
            continue;
        WARN("%s is exported twice.\n", debugstr_w(entry->name));
        return E_INVALIDARG;
    }
    entry->next_name = names[Bucket(entry->name)];
    names[Bucket(entry->name)] = entry;
    *last_export = entry;
    last_export = &entry->next;
    if (entry->function) ++function_count;
    return S_OK;
}

/* A mangled name is ?name@... after its first byte; a renamed function keeps the rest of it. */
static WCHAR *Native12RenameMangled(Native12Arena *arena, const WCHAR *mangled, const WCHAR *old_name, const WCHAR *name)
{
    SIZE_T old_length = lstrlenW(old_name), length = lstrlenW(name), total = lstrlenW(mangled), i;

    for (i = 0; i + old_length <= total; ++i)
        if (!memcmp(mangled + i, old_name, old_length * sizeof(WCHAR))) break;
    if (i + old_length > total) return arena->Copy(name);
    WCHAR *renamed = arena->New<WCHAR>(total - old_length + length + 1);
    if (!renamed) return NULL;
    memcpy(renamed, mangled, i * sizeof(WCHAR));
    memcpy(renamed + i, name, length * sizeof(WCHAR));
    memcpy(renamed + i + length, mangled + i + old_length, (total - i - old_length) * sizeof(WCHAR));
    return renamed;
}

HRESULT Native12StateDescription::AddLibraryExport(const Native12RuntimeData *metadata,
        const Native12RuntimeFunction *function, const WCHAR *name, UINT scope)
{
    Native12StateExport *entry = arena.New<Native12StateExport>();
    WCHAR *unmangled = arena.Widen(metadata->String(function->unmangled_name));
    WCHAR *mangled = arena.Widen(metadata->String(function->name));

    if (!entry || !unmangled || !mangled) return E_OUTOFMEMORY;
    entry->name = unmangled;
    entry->mangled = mangled;
    if (name && wcscmp(name, unmangled) && wcscmp(name, mangled))
    {
        entry->name = arena.Copy(name);
        entry->mangled = Native12RenameMangled(&arena, mangled, unmangled, name);
        if (!entry->name || !entry->mangled) return E_OUTOFMEMORY;
    }
    entry->scope = scope;
    entry->shader_kind = function->shader_kind;
    entry->metadata = metadata;
    entry->function = function;
    return AddExport(entry);
}

HRESULT Native12StateDescription::AddAssociable(const D3D12_STATE_SUBOBJECT *source, UINT type, const void *desc,
        const WCHAR *name, UINT scope)
{
    Native12StateSubobject *subobject = NULL;

    switch (type)
    {
        case D3D12_STATE_SUBOBJECT_TYPE_STATE_OBJECT_CONFIG:
        {
            const UINT known = D3D12_STATE_OBJECT_FLAG_ALLOW_LOCAL_DEPENDENCIES_ON_EXTERNAL_DEFINITIONS
                    | D3D12_STATE_OBJECT_FLAG_ALLOW_EXTERNAL_DEPENDENCIES_ON_LOCAL_DEFINITIONS
                    | D3D12_STATE_OBJECT_FLAG_ALLOW_STATE_OBJECT_ADDITIONS;
            UINT value = static_cast<const D3D12_STATE_OBJECT_CONFIG *>(desc)->Flags;
            if (value & ~known) return E_INVALIDARG;
            flags |= value;
            subobject = AddEntry(type, desc, sizeof(D3D12DDI_STATE_OBJECT_CONFIG_0054), scope);
            break;
        }
        case D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE:
        case D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE:
        {
            bool local = type == D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE;
            Native12RootSignature *signature = static_cast<Native12RootSignature *>(
                    static_cast<const D3D12_GLOBAL_ROOT_SIGNATURE *>(desc)->pGlobalRootSignature);
            if (!signature || local != !!(signature->flags & D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE))
                return E_INVALIDARG;
            subobject = AddEntry(type, &signature->driver, sizeof(signature->driver), scope);
            if (!subobject) return E_OUTOFMEMORY;
            signature->AddInternal();
            subobject->signature = signature;
            break;
        }
        case D3D12_STATE_SUBOBJECT_TYPE_NODE_MASK:
            if (static_cast<const D3D12_NODE_MASK *>(desc)->NodeMask & ~1u) return E_INVALIDARG;
            subobject = AddEntry(type, desc, sizeof(D3D12DDI_NODE_MASK_0054), scope);
            break;
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG:
            if (static_cast<const D3D12_RAYTRACING_SHADER_CONFIG *>(desc)->MaxAttributeSizeInBytes
                    > D3D12_RAYTRACING_MAX_ATTRIBUTE_SIZE_IN_BYTES)
                return E_INVALIDARG;
            subobject = AddEntry(type, desc, sizeof(D3D12DDI_RAYTRACING_SHADER_CONFIG_0054), scope);
            break;
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG:
        case D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1:
        {
            D3D12DDI_RAYTRACING_PIPELINE_CONFIG_0075 config = {};
            UINT known = D3D12DDI_RAYTRACING_PIPELINE_FLAG_SKIP_TRIANGLES
                    | D3D12DDI_RAYTRACING_PIPELINE_FLAG_SKIP_PROCEDURAL_PRIMITIVES;
            if (device->options.RaytracingTier >= D3D12DDI_RAYTRACING_TIER_1_2)
                known |= D3D12DDI_RAYTRACING_PIPELINE_FLAG_ALLOW_OPACITY_MICROMAPS_0110;
            config.MaxTraceRecursionDepth = static_cast<const D3D12_RAYTRACING_PIPELINE_CONFIG *>(desc)->MaxTraceRecursionDepth;
            if (type == D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1)
            {
                if (device->options.RaytracingTier < D3D12DDI_RAYTRACING_TIER_1_1) return E_INVALIDARG;
                config.Flags = static_cast<D3D12DDI_RAYTRACING_PIPELINE_FLAGS>(
                        static_cast<const D3D12_RAYTRACING_PIPELINE_CONFIG1 *>(desc)->Flags);
            }
            if (config.MaxTraceRecursionDepth > D3D12_RAYTRACING_MAX_DECLARABLE_TRACE_RECURSION_DEPTH
                    || (config.Flags & ~known))
                return E_INVALIDARG;
            subobject = AddEntry(D3D12DDI_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &config, sizeof(config), scope);
            break;
        }
        default:
            return E_INVALIDARG;
    }
    if (!subobject) return E_OUTOFMEMORY;
    subobject->source = source;
    subobject->name = name;
    return S_OK;
}

HRESULT Native12StateDescription::AddLibrarySubobject(const Native12RuntimeData *metadata,
        const Native12RuntimeSubobject *record, UINT scope)
{
    const WCHAR *name = arena.Widen(metadata->String(record->name));

    if (!name) return E_OUTOFMEMORY;
    switch (record->kind)
    {
        case Native12SubobjectInLibraryAssociation:
            return S_OK;
        case D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP:
        {
            D3D12_HIT_GROUP_DESC group = {};
            const WCHAR **imports[] = { &group.AnyHitShaderImport, &group.ClosestHitShaderImport,
                    &group.IntersectionShaderImport };
            group.HitGroupExport = name;
            group.Type = static_cast<D3D12_HIT_GROUP_TYPE>(record->values[0]);
            for (UINT i = 0; i < ARRAYSIZE(imports); ++i)
                if (*metadata->String(record->values[i + 1])
                        && !(*imports[i] = arena.Widen(metadata->String(record->values[i + 1]))))
                    return E_OUTOFMEMORY;
            return AddHitGroup(&group, scope);
        }
        case D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE:
        case D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE:
        {
            vkd3d_shader_dxbc_section_desc section = {};
            vkd3d_shader_code container = {};
            D3D12_GLOBAL_ROOT_SIGNATURE desc = {};
            HRESULT hr;

            if (record->values[0] > metadata->bytes_size || record->values[1] > metadata->bytes_size - record->values[0])
                return E_INVALIDARG;
            memcpy(&section.tag, "RTS0", sizeof(section.tag));
            section.data.code = metadata->bytes + record->values[0];
            section.data.size = record->values[1];
            if (vkd3d_shader_serialize_dxbc(1, &section, &container, NULL) < 0) return E_OUTOFMEMORY;
            hr = device->CreateRootSignature(0, container.code, container.size, IID_ID3D12RootSignature,
                    reinterpret_cast<void **>(&desc.pGlobalRootSignature));
            vkd3d_shader_free_shader_code(&container);
            if (FAILED(hr)) return hr;
            hr = AddAssociable(NULL, record->kind, &desc, name, scope);
            desc.pGlobalRootSignature->Release();
            return hr;
        }
        default:
            return AddAssociable(NULL, record->kind, record->values, name, scope);
    }
}

HRESULT Native12StateDescription::AddLibrary(const D3D12_DXIL_LIBRARY_DESC *desc)
{
    const D3D12_SHADER_BYTECODE &code = desc->DXILLibrary;
    D3D12DDI_DXIL_LIBRARY_DESC_0054 driver_desc = {};
    Native12RuntimeData *metadata = arena.New<Native12RuntimeData>();
    UINT scope = ++scopes;
    HRESULT hr;

    if (!code.pShaderBytecode || !code.BytecodeLength || (desc->NumExports && !desc->pExports)) return E_INVALIDARG;
    BYTE *copy = arena.New<BYTE>(code.BytecodeLength);
    if (!copy || !metadata) return E_OUTOFMEMORY;
    memcpy(copy, code.pShaderBytecode, code.BytecodeLength);
    if (!metadata->Parse(copy, code.BytecodeLength))
    {
        WARN("The library of %Iu bytes has no usable metadata.\n", code.BytecodeLength);
        return E_INVALIDARG;
    }
    driver_desc.pDXILLibrary = metadata->program;
    if (desc->NumExports && !(driver_desc.pExports = arena.New<D3D12DDI_EXPORT_DESC_0054>(desc->NumExports)))
        return E_OUTOFMEMORY;

    if (!desc->NumExports)
    {
        for (UINT i = 0; i < metadata->functions.count; ++i)
            if (FAILED(hr = AddLibraryExport(metadata, metadata->Row<Native12RuntimeFunction>(metadata->functions, i), NULL,
                    scope)))
                return hr;
        for (UINT i = 0; i < metadata->subobjects.count; ++i)
            if (FAILED(hr = AddLibrarySubobject(metadata,
                    metadata->Row<Native12RuntimeSubobject>(metadata->subobjects, i), scope)))
                return hr;
    }
    for (UINT i = 0; i < desc->NumExports; ++i)
    {
        const D3D12_EXPORT_DESC &wanted = desc->pExports[i];
        const WCHAR *internal_name = wanted.ExportToRename ? wanted.ExportToRename : wanted.Name;
        bool found = false;

        if (!wanted.Name || !*wanted.Name || wanted.Flags) return E_INVALIDARG;
        for (UINT j = 0; j < metadata->functions.count; ++j)
        {
            const Native12RuntimeFunction *function = metadata->Row<Native12RuntimeFunction>(metadata->functions, j);
            const WCHAR *unmangled = arena.Widen(metadata->String(function->unmangled_name));
            const WCHAR *mangled = arena.Widen(metadata->String(function->name));

            if (!unmangled || !mangled) return E_OUTOFMEMORY;
            if (wcscmp(unmangled, internal_name) && wcscmp(mangled, internal_name)) continue;
            if (FAILED(hr = AddLibraryExport(metadata, function, wanted.Name, scope))) return hr;
            found = true;
        }
        if (found)
        {
            D3D12DDI_EXPORT_DESC_0054 &driver_export = driver_desc.pExports[driver_desc.NumExports++];
            driver_export.Name = arena.Copy(wanted.Name);
            if (wanted.ExportToRename) driver_export.ExportToRename = arena.Copy(wanted.ExportToRename);
            if (!driver_export.Name || (wanted.ExportToRename && !driver_export.ExportToRename)) return E_OUTOFMEMORY;
            continue;
        }
        for (UINT j = 0; j < metadata->subobjects.count && !found; ++j)
        {
            const Native12RuntimeSubobject *record = metadata->Row<Native12RuntimeSubobject>(metadata->subobjects, j);
            const WCHAR *name = arena.Widen(metadata->String(record->name));

            if (!name) return E_OUTOFMEMORY;
            if (wcscmp(name, internal_name)) continue;
            if (FAILED(hr = AddLibrarySubobject(metadata, record, scope))) return hr;
            found = true;
        }
        if (!found)
        {
            WARN("The library does not define %s.\n", debugstr_w(internal_name));
            return E_INVALIDARG;
        }
    }
    return AddEntry(D3D12DDI_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &driver_desc, sizeof(driver_desc), scope)
            ? AssociateLibraryExports(metadata, scope) : E_OUTOFMEMORY;
}

HRESULT Native12StateDescription::AddHitGroup(const D3D12_HIT_GROUP_DESC *desc, UINT scope)
{
    const WCHAR *const imports[] = { desc->AnyHitShaderImport, desc->ClosestHitShaderImport, desc->IntersectionShaderImport };
    D3D12DDI_HIT_GROUP_DESC_0054 group = {};
    const WCHAR **driver_imports[] = { &group.AnyHitShaderImport, &group.ClosestHitShaderImport,
            &group.IntersectionShaderImport };
    Native12StateSubobject *subobject;
    Native12StateExport *entry;

    if (!desc->HitGroupExport || !*desc->HitGroupExport || desc->Type > D3D12_HIT_GROUP_TYPE_PROCEDURAL_PRIMITIVE
            || (desc->Type == D3D12_HIT_GROUP_TYPE_PROCEDURAL_PRIMITIVE) != (desc->IntersectionShaderImport != NULL))
        return E_INVALIDARG;
    group.Type = static_cast<D3D12DDI_HIT_GROUP_TYPE>(desc->Type);
    if (!(group.HitGroupExport = arena.Copy(desc->HitGroupExport))) return E_OUTOFMEMORY;
    for (UINT i = 0; i < ARRAYSIZE(imports); ++i)
        if (imports[i] && !(*driver_imports[i] = arena.Copy(imports[i]))) return E_OUTOFMEMORY;
    if (!(subobject = AddEntry(D3D12DDI_STATE_SUBOBJECT_TYPE_HIT_GROUP, &group, sizeof(group), scope))
            || !(entry = arena.New<Native12StateExport>()))
        return E_OUTOFMEMORY;
    entry->name = group.HitGroupExport;
    entry->scope = scope;
    entry->shader_kind = Native12NoIndex;
    entry->group = static_cast<D3D12DDI_HIT_GROUP_DESC_0054 *>(const_cast<void *>(subobject->entry.pDesc));
    return AddExport(entry);
}

HRESULT Native12StateDescription::AddCollection(const D3D12_EXISTING_COLLECTION_DESC *desc)
{
    Native12StateObject *object = static_cast<Native12StateObject *>(desc->pExistingCollection);
    D3D12DDI_EXISTING_COLLECTION_DESC_0054 driver_desc = {};
    UINT scope = ++scopes;
    HRESULT hr;

    if (!object || object->description->type != D3D12_STATE_OBJECT_TYPE_COLLECTION || (desc->NumExports && !desc->pExports))
        return E_INVALIDARG;
    Native12CollectionUse *use = arena.New<Native12CollectionUse>();
    if (!use) return E_OUTOFMEMORY;
    object->AddInternal();
    use->object = object;
    use->next = collections;
    collections = use;

    driver_desc.hExistingCollection = object->driver;
    driver_desc.NumExports = desc->NumExports;
    if (desc->NumExports && !(driver_desc.pExports = arena.New<D3D12DDI_EXPORT_DESC_0054>(desc->NumExports)))
        return E_OUTOFMEMORY;
    for (UINT i = 0; i < desc->NumExports; ++i)
    {
        const D3D12_EXPORT_DESC &wanted = desc->pExports[i];
        if (!wanted.Name || !*wanted.Name || wanted.Flags
                || !object->description->Find(wanted.ExportToRename ? wanted.ExportToRename : wanted.Name))
            return E_INVALIDARG;
        driver_desc.pExports[i].Name = arena.Copy(wanted.Name);
        if (wanted.ExportToRename) driver_desc.pExports[i].ExportToRename = arena.Copy(wanted.ExportToRename);
        if (!driver_desc.pExports[i].Name || (wanted.ExportToRename && !driver_desc.pExports[i].ExportToRename))
            return E_OUTOFMEMORY;
    }
    for (const Native12StateExport *source = object->description->exports; source; source = source->next)
    {
        for (UINT i = 0; i < (desc->NumExports ? desc->NumExports : 1); ++i)
        {
            const D3D12_EXPORT_DESC *wanted = desc->NumExports ? &desc->pExports[i] : NULL;
            if (wanted && object->description->Find(wanted->ExportToRename ? wanted->ExportToRename : wanted->Name) != source)
                continue;
            Native12StateExport *entry = arena.New<Native12StateExport>();
            if (!entry) return E_OUTOFMEMORY;
            *entry = *source;
            entry->next = entry->next_name = NULL;
            entry->scope = scope;
            entry->collected = true;
            if (wanted && wanted->ExportToRename)
            {
                entry->name = arena.Copy(wanted->Name);
                if (source->mangled) entry->mangled = Native12RenameMangled(&arena, source->mangled, source->name, wanted->Name);
                if (!entry->name || (source->mangled && !entry->mangled)) return E_OUTOFMEMORY;
            }
            for (UINT kind = 0; kind < AssociationCount; ++kind)
                if (entry->associations[kind]) entry->levels[kind] = LevelCollection;
            if (FAILED(hr = AddExport(entry))) return hr;
        }
    }
    return AddEntry(D3D12DDI_STATE_SUBOBJECT_TYPE_EXISTING_COLLECTION, &driver_desc, sizeof(driver_desc), scope)
            ? S_OK : E_OUTOFMEMORY;
}

bool Native12StateDescription::Associate(Native12StateExport *entry, const Native12StateSubobject *subobject, UINT level)
{
    UINT kind = subobject->kind;

    assert(kind < AssociationCount && level > LevelNone && level < LevelCollection);
    if (entry->levels[kind] == level || (entry->levels[kind] == LevelCollection && level == LevelObjectExplicit))
        return Native12SameSubobject(entry->associations[kind], subobject);
    if (entry->levels[kind] > level) return true;
    entry->associations[kind] = subobject;
    entry->levels[kind] = level;
    return true;
}

/* Defaults with different contents in one scope cancel each other. */
void Native12StateDescription::AssociateDefault(Native12StateExport *entry, UINT kind, UINT scope, UINT level) const
{
    const Native12StateSubobject *found = NULL;

    if (!scope && level == LevelLibraryDefault) return;
    for (const Native12StateSubobject *subobject = subobjects; subobject; subobject = subobject->next)
    {
        if (subobject->kind != kind || subobject->associated || subobject->scope != scope) continue;
        if (found && !Native12SameSubobject(found, subobject)) return;
        found = subobject;
    }
    if (found && entry->levels[kind] < level) Associate(entry, found, level);
}

HRESULT Native12StateDescription::AssociateExports(Native12StateSubobject *subobject, UINT count,
        const WCHAR *const *export_names, UINT level)
{
    if (!count) return S_OK;
    if (!export_names || subobject->kind == AssociationNone) return E_INVALIDARG;
    for (UINT i = 0; i < count; ++i)
    {
        Native12StateExport *entry = export_names[i] ? Find(export_names[i]) : NULL;
        if (!entry)
        {
            if (type == D3D12_STATE_OBJECT_TYPE_COLLECTION
                    && (flags & D3D12_STATE_OBJECT_FLAG_ALLOW_LOCAL_DEPENDENCIES_ON_EXTERNAL_DEFINITIONS))
                continue;
            WARN("The association names %s, which is not exported.\n", debugstr_w(export_names[i]));
            return E_INVALIDARG;
        }
        if (!Associate(entry, subobject, level))
        {
            WARN("%s has two different subobjects of kind %u.\n", debugstr_w(entry->name), subobject->kind);
            return E_INVALIDARG;
        }
    }
    return S_OK;
}

HRESULT Native12StateDescription::AssociateLibraryExports(const Native12RuntimeData *metadata, UINT scope)
{
    for (UINT i = 0; i < metadata->subobjects.count; ++i)
    {
        const Native12RuntimeSubobject *record = metadata->Row<Native12RuntimeSubobject>(metadata->subobjects, i);
        Native12StateSubobject *subobject;
        const WCHAR *name;
        const UINT *list;
        UINT count;

        if (record->kind != Native12SubobjectInLibraryAssociation) continue;
        if (!(name = arena.Widen(metadata->String(record->values[0])))) return E_OUTOFMEMORY;
        for (subobject = subobjects; subobject; subobject = subobject->next)
            if (subobject->scope == scope && subobject->name && !wcscmp(subobject->name, name)) break;
        if (!subobject || subobject->kind == AssociationNone) continue;
        list = metadata->Array(record->values[1], &count);
        for (UINT j = 0; j < count; ++j)
        {
            const WCHAR *export_name = arena.Widen(metadata->String(list[j]));
            if (!export_name) return E_OUTOFMEMORY;
            subobject->associated = true;
            if (Native12StateExport *entry = Find(export_name))
                if (!Associate(entry, subobject, LevelLibraryExplicit)) return E_INVALIDARG;
        }
    }
    return S_OK;
}

HRESULT Native12StateDescription::ResolveAssociations(const D3D12_STATE_OBJECT_DESC *input)
{
    HRESULT hr;

    for (UINT i = 0; i < input->NumSubobjects; ++i)
    {
        Native12StateSubobject *subobject = subobjects;
        if (input->pSubobjects[i].Type == D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION)
        {
            const D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION *association
                    = static_cast<const D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION *>(input->pSubobjects[i].pDesc);
            while (subobject && (!subobject->source || subobject->source != association->pSubobjectToAssociate))
                subobject = subobject->next;
            if (!subobject) return E_INVALIDARG;
            if (association->NumExports) subobject->associated = true;
            if (FAILED(hr = AssociateExports(subobject, association->NumExports, association->pExports, LevelObjectExplicit)))
                return hr;
        }
        else if (input->pSubobjects[i].Type == D3D12_STATE_SUBOBJECT_TYPE_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION)
        {
            const D3D12_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION *association
                    = static_cast<const D3D12_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION *>(input->pSubobjects[i].pDesc);
            if (!association->SubobjectToAssociate) return E_INVALIDARG;
            while (subobject && (!subobject->name || wcscmp(subobject->name, association->SubobjectToAssociate)))
                subobject = subobject->next;
            if (!subobject) return E_INVALIDARG;
            if (FAILED(hr = AssociateExports(subobject, association->NumExports, association->pExports, LevelObjectExplicit)))
                return hr;
            if (association->NumExports) continue;
            for (Native12StateExport *entry = exports; entry; entry = entry->next)
                if (!Associate(entry, subobject, LevelObjectDefault)) return E_INVALIDARG;
        }
    }
    for (Native12StateExport *entry = exports; entry; entry = entry->next)
    {
        for (UINT kind = 0; kind < AssociationCount; ++kind)
        {
            AssociateDefault(entry, kind, entry->scope, LevelLibraryDefault);
            AssociateDefault(entry, kind, 0, LevelObjectDefault);
        }
    }
    for (Native12StateExport *entry = exports; entry; entry = entry->next)
        if (entry->group && FAILED(hr = ResolveHitGroup(entry))) return hr;
    return S_OK;
}

HRESULT Native12StateDescription::ResolveHitGroup(Native12StateExport *entry)
{
    static const UINT kinds[] = { ShaderKindAnyHit, ShaderKindClosestHit, ShaderKindIntersection };
    const WCHAR *const imports[] = { entry->group->AnyHitShaderImport, entry->group->ClosestHitShaderImport,
            entry->group->IntersectionShaderImport };

    if (entry->collected) return S_OK;
    for (UINT i = 0; i < ARRAYSIZE(imports); ++i)
    {
        if (!imports[i]) continue;
        if (!(entry->imports[i] = Find(imports[i])))
        {
            if (type == D3D12_STATE_OBJECT_TYPE_COLLECTION
                    && (flags & D3D12_STATE_OBJECT_FLAG_ALLOW_LOCAL_DEPENDENCIES_ON_EXTERNAL_DEFINITIONS))
            {
                entry->flags |= D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_FUNCTIONS;
                continue;
            }
            WARN("Hit group %s imports %s, which is not exported.\n", debugstr_w(entry->name), debugstr_w(imports[i]));
            return E_INVALIDARG;
        }
        if (entry->imports[i]->shader_kind != kinds[i])
        {
            WARN("Hit group %s imports %s of shader kind %u.\n", debugstr_w(entry->name), debugstr_w(imports[i]),
                    entry->imports[i]->shader_kind);
            return E_INVALIDARG;
        }
    }
    for (UINT kind = 0; kind < AssociationCount; ++kind)
    {
        Native12StateExport *best = entry;

        for (UINT i = 0; i < ARRAYSIZE(entry->imports); ++i)
            if (entry->imports[i] && entry->imports[i]->levels[kind] > best->levels[kind]) best = entry->imports[i];
        if (!best->levels[kind]) continue;
        const Native12StateSubobject *subobject = best->associations[kind];
        UINT level = best->levels[kind];
        for (UINT i = 0; i <= ARRAYSIZE(entry->imports); ++i)
        {
            Native12StateExport *part = i < ARRAYSIZE(entry->imports) ? entry->imports[i] : entry;
            if (!part) continue;
            if (part->levels[kind] == level && !Native12SameSubobject(part->associations[kind], subobject))
            {
                WARN("The shaders of hit group %s have different subobjects of kind %u.\n", debugstr_w(entry->name), kind);
                return E_INVALIDARG;
            }
            part->associations[kind] = subobject;
            part->levels[kind] = level;
        }
    }
    return S_OK;
}

UINT Native12StateDescription::MissingBindings(const Native12StateExport *entry) const
{
    const UINT kinds[] = { AssociationGlobalSignature, AssociationLocalSignature };
    const UINT *list;
    UINT count, missing = 0;

    if (!entry->function) return 0;
    list = entry->metadata->Array(entry->function->resources, &count);
    for (UINT i = 0; i < count; ++i)
    {
        const Native12RuntimeResource *resource
                = entry->metadata->Row<Native12RuntimeResource>(entry->metadata->resources, list[i]);
        bool bound = false;

        if (!resource) return count;
        for (UINT j = 0; j < ARRAYSIZE(kinds) && !bound; ++j)
        {
            const Native12StateSubobject *subobject = entry->associations[kinds[j]];
            bound = subobject && subobject->signature->Binds(resource->resource_class, resource->space,
                    resource->lower_bound, resource->upper_bound);
        }
        if (bound) continue;
        WARN("%s: register %u of class %u in space %u is in no root signature.\n", debugstr_w(entry->name),
                resource->lower_bound, resource->resource_class, resource->space);
        ++missing;
    }
    return missing;
}

UINT Native12StateDescription::MissingFunctions(const Native12StateExport *entry) const
{
    const UINT *list;
    UINT count, missing = 0;

    if (!entry->function) return 0;
    list = entry->metadata->Array(entry->function->dependencies, &count);
    for (UINT i = 0; i < count; ++i)
    {
        const char *text = entry->metadata->String(list[i]);
        bool found = false;

        for (const Native12StateExport *other = exports; other && !found; other = other->next)
        {
            const char *name = other->function ? other->metadata->String(other->function->name) : "";
            found = !strcmp(name, text);
        }
        if (found) continue;
        WARN("%s calls %s, which is not exported.\n", debugstr_w(entry->name), debugstr_a(text));
        ++missing;
    }
    return missing;
}

HRESULT Native12StateDescription::Validate()
{
    static const UINT common[] = { AssociationShaderConfig, AssociationPipelineConfig, AssociationNodeMask };
    const Native12StateSubobject *shared[AssociationCount] = {};
    bool open = type == D3D12_STATE_OBJECT_TYPE_COLLECTION
            && (flags & D3D12_STATE_OBJECT_FLAG_ALLOW_LOCAL_DEPENDENCIES_ON_EXTERNAL_DEFINITIONS);

    for (Native12StateExport *entry = exports; entry; entry = entry->next)
    {
        const Native12StateSubobject *config = entry->associations[AssociationShaderConfig];

        entry->flags &= ~(D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_ASSOCIATIONS
                | D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_RESOURCE_BINDINGS);
        if (!entry->group) entry->flags = D3D12DDI_EXPORT_SUMMARY_FLAG_NONE;
        if (Native12RayShader(entry))
        {
            if (!config || !entry->associations[AssociationPipelineConfig])
                entry->flags |= D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_ASSOCIATIONS;
            if (MissingBindings(entry)) entry->flags |= D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_RESOURCE_BINDINGS;
        }
        if (MissingFunctions(entry)) entry->flags |= D3D12DDI_EXPORT_SUMMARY_FLAG_UNRESOLVED_FUNCTIONS;
        if (config && entry->function)
        {
            const D3D12DDI_RAYTRACING_SHADER_CONFIG_0054 *limits
                    = static_cast<const D3D12DDI_RAYTRACING_SHADER_CONFIG_0054 *>(config->entry.pDesc);
            bool hit = entry->shader_kind == ShaderKindAnyHit || entry->shader_kind == ShaderKindClosestHit;

            if (((hit || entry->shader_kind == ShaderKindMiss)
                    && entry->function->payload_size > limits->MaxPayloadSizeInBytes)
                    || (hit && entry->function->attribute_size > limits->MaxAttributeSizeInBytes))
            {
                WARN("%s needs a payload of %u and attributes of %u bytes.\n", debugstr_w(entry->name),
                        entry->function->payload_size, entry->function->attribute_size);
                return E_INVALIDARG;
            }
        }
        for (UINT i = 0; i < ARRAYSIZE(common); ++i)
        {
            const Native12StateSubobject *subobject = entry->associations[common[i]];

            if (!subobject) continue;
            if (shared[common[i]] && !Native12SameSubobject(shared[common[i]], subobject))
            {
                WARN("%s has a subobject of kind %u that differs from the others.\n", debugstr_w(entry->name), common[i]);
                return E_INVALIDARG;
            }
            shared[common[i]] = subobject;
        }
        if (entry->flags && !open)
        {
            WARN("%s is not complete, flags %#x.\n", debugstr_w(entry->name), entry->flags);
            return E_INVALIDARG;
        }
        if (entry->group && !entry->collected)
            entry->group->SummaryFlags = static_cast<D3D12DDI_EXPORT_SUMMARY_FLAGS>(entry->flags);
        if (parent && (entry->group || entry->shader_kind == ShaderKindRayGeneration || entry->shader_kind == ShaderKindMiss
                || entry->shader_kind == ShaderKindCallable) && parent->FindInFamily(entry->name))
        {
            WARN("%s is already in the state object.\n", debugstr_w(entry->name));
            return E_INVALIDARG;
        }
    }
    return S_OK;
}

HRESULT Native12StateDescription::BuildDriverDescription()
{
    D3D12DDI_STATE_SUBOBJECT_0054 *entries = arena.New<D3D12DDI_STATE_SUBOBJECT_0054>(subobject_count + 1);
    D3D12DDI_FUNCTION_SUMMARY_NODE_0054 *nodes = arena.New<D3D12DDI_FUNCTION_SUMMARY_NODE_0054>(function_count);
    D3D12DDI_FUNCTION_SUMMARY_0054 *summary = arena.New<D3D12DDI_FUNCTION_SUMMARY_0054>();
    UINT count = 0, node_count = 0, overall = 0;

    if (!entries || !nodes || !summary) return E_OUTOFMEMORY;
    for (Native12StateSubobject *subobject = subobjects; subobject; subobject = subobject->next)
    {
        assert(count < subobject_count);
        entries[count] = subobject->entry;
        subobject->driver = &entries[count++];
    }
    for (const Native12StateExport *entry = exports; entry; entry = entry->next)
    {
        if (!entry->function) continue;
        assert(node_count < function_count);
        D3D12DDI_FUNCTION_SUMMARY_NODE_0054 &node = nodes[node_count++];
        const D3D12DDI_STATE_SUBOBJECT_0054 **associated = arena.New<const D3D12DDI_STATE_SUBOBJECT_0054 *>(AssociationCount);

        if (!associated) return E_OUTOFMEMORY;
        node.ExportNameUnmangled = entry->name;
        node.ExportNameMangled = entry->mangled;
        node.ppAssociatedSubobjects = associated;
        node.Flags = static_cast<D3D12DDI_EXPORT_SUMMARY_FLAGS>(entry->flags);
        for (UINT kind = 0; kind < AssociationCount; ++kind)
        {
            if (!entry->associations[kind]) continue;
            assert(entry->associations[kind]->driver);
            associated[node.NumAssociatedSubobjects++] = entry->associations[kind]->driver;
        }
        overall |= entry->flags;
    }
    assert(count == subobject_count && node_count == function_count);
    summary->NumExportedFunctions = node_count;
    summary->pSummaries = nodes;
    summary->OverallFlags = static_cast<D3D12DDI_EXPORT_SUMMARY_FLAGS>(overall);
    entries[count].Type = D3D12DDI_STATE_SUBOBJECT_TYPE_SHADER_EXPORT_SUMMARY;
    entries[count++].pDesc = summary;
    driver.Type = static_cast<D3D12DDI_STATE_OBJECT_TYPE>(type);
    driver.NumSubobjects = count;
    driver.pSubobjects = entries;
    return S_OK;
}

HRESULT Native12StateDescription::Initialize(const D3D12_STATE_OBJECT_DESC *input, Native12StateDescription *grown_from)
{
    HRESULT hr;

    /* TODO: generic programs and work graphs, state objects of type executable */
    if (input->Type != D3D12_STATE_OBJECT_TYPE_COLLECTION && input->Type != D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE)
        return E_INVALIDARG;
    if (input->NumSubobjects && !input->pSubobjects) return E_INVALIDARG;
    type = input->Type;
    if (grown_from)
    {
        grown_from->AddRef();
        parent = grown_from;
    }
    for (UINT i = 0; i < input->NumSubobjects; ++i)
    {
        const D3D12_STATE_SUBOBJECT *source = &input->pSubobjects[i];
        if (!source->pDesc) return E_INVALIDARG;
        switch (source->Type)
        {
            case D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY:
                hr = AddLibrary(static_cast<const D3D12_DXIL_LIBRARY_DESC *>(source->pDesc));
                break;
            case D3D12_STATE_SUBOBJECT_TYPE_EXISTING_COLLECTION:
                hr = AddCollection(static_cast<const D3D12_EXISTING_COLLECTION_DESC *>(source->pDesc));
                break;
            case D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP:
                hr = AddHitGroup(static_cast<const D3D12_HIT_GROUP_DESC *>(source->pDesc), 0);
                break;
            case D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION:
            case D3D12_STATE_SUBOBJECT_TYPE_DXIL_SUBOBJECT_TO_EXPORTS_ASSOCIATION:
                hr = S_OK;
                break;
            default:
                hr = AddAssociable(source, source->Type, source->pDesc, NULL, 0);
                break;
        }
        if (FAILED(hr))
        {
            WARN("Subobject %u of type %u is refused, hr %#lx.\n", i, source->Type, hr);
            return hr;
        }
    }
    if (parent && (parent->type == D3D12_STATE_OBJECT_TYPE_COLLECTION || type == D3D12_STATE_OBJECT_TYPE_COLLECTION
            || !(parent->flags & flags & D3D12_STATE_OBJECT_FLAG_ALLOW_STATE_OBJECT_ADDITIONS)))
        return E_INVALIDARG;
    if (FAILED(hr = ResolveAssociations(input)) || FAILED(hr = Validate())) return hr;
    return BuildDriverDescription();
}

HRESULT Native12StateObject::Initialize(const D3D12_STATE_OBJECT_DESC *input, Native12StateObject *grown_from)
{
    D3D12DDI_HRTSTATEOBJECT_0054 runtime = {};
    HRESULT hr;

    if (!(description = new Native12StateDescription(device))) return E_OUTOFMEMORY;
    if (FAILED(hr = description->Initialize(input, grown_from ? grown_from->description : NULL))) return hr;
    runtime.handle = this;
    if (!grown_from)
    {
        SIZE_T size = device->functions.pfnCalcPrivateStateObjectSize(device->driver_device, &description->driver);
        if (!(driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1))) return E_OUTOFMEMORY;
        hr = device->functions.pfnCreateStateObject(device->driver_device, &description->driver, driver, runtime);
    }
    else
    {
        D3D12DDIARG_ADD_TO_STATE_OBJECT_0072 args = {};
        args.Type = description->driver.Type;
        args.NumSubobjects = description->driver.NumSubobjects;
        args.pSubobjects = description->driver.pSubobjects;
        args.StateObjectToGrowFrom = grown_from->driver;
        SIZE_T size = device->functions.pfnCalcPrivateAddToStateObjectSize(device->driver_device, &args);
        if (!(driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1))) return E_OUTOFMEMORY;
        AcquireSRWLockExclusive(description->FamilyLock());
        hr = device->functions.pfnAddToStateObject(device->driver_device, &args, driver, runtime);
        ReleaseSRWLockExclusive(description->FamilyLock());
    }
    if (FAILED(hr))
    {
        WARN("The driver failed to create a state object of %u subobjects, hr %#lx.\n",
                description->driver.NumSubobjects, hr);
        return hr;
    }
    driver_created = true;
    return S_OK;
}

Native12StateObject::~Native12StateObject()
{
    if (driver_created) device->functions.pfnDestroyStateObject(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
    if (description) description->Release();
}

bool Native12StateObject::IsRaytracingPipeline() const
{
    return description->type == D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
}

HRESULT STDMETHODCALLTYPE Native12StateObject::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualGUID(iid, IID_ID3D12StateObject) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
        *out = static_cast<ID3D12StateObject *>(this);
    else if (IsEqualGUID(iid, IID_ID3D12StateObjectProperties))
        *out = static_cast<ID3D12StateObjectProperties *>(this);
    else return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

void *STDMETHODCALLTYPE Native12StateObject::GetShaderIdentifier(const WCHAR *export_name)
{
    const Native12StateExport *entry = export_name ? description->FindInFamily(export_name) : NULL;
    void *identifier;

    if (!entry || (!entry->group && entry->shader_kind != ShaderKindRayGeneration && entry->shader_kind != ShaderKindMiss
            && entry->shader_kind != ShaderKindCallable))
        return NULL;
    AcquireSRWLockShared(description->FamilyLock());
    identifier = device->functions.pfnGetShaderIdentifier(driver, export_name);
    ReleaseSRWLockShared(description->FamilyLock());
    return identifier;
}

UINT64 STDMETHODCALLTYPE Native12StateObject::GetShaderStackSize(const WCHAR *export_name)
{
    static const WCHAR separator[] = {':', ':', 0};
    const WCHAR *part = export_name;
    const Native12StateExport *entry;
    UINT size;

    if (!export_name) return UINT_MAX;
    while (*part && memcmp(part, separator, 2 * sizeof(WCHAR))) ++part;
    if (*part)
    {
        SIZE_T length = part - export_name;
        WCHAR *group = static_cast<WCHAR *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (length + 1) * sizeof(WCHAR)));
        if (!group) return UINT_MAX;
        memcpy(group, export_name, length * sizeof(WCHAR));
        entry = description->FindInFamily(group);
        HeapFree(GetProcessHeap(), 0, group);
        if (!entry || !entry->group) return UINT_MAX;
    }
    else
    {
        entry = description->FindInFamily(export_name);
        if (!entry || (entry->shader_kind != ShaderKindRayGeneration && entry->shader_kind != ShaderKindMiss
                && entry->shader_kind != ShaderKindCallable))
            return UINT_MAX;
    }
    AcquireSRWLockShared(description->FamilyLock());
    size = device->functions.pfnGetShaderStackSize(driver, export_name);
    ReleaseSRWLockShared(description->FamilyLock());
    return size;
}

UINT64 STDMETHODCALLTYPE Native12StateObject::GetPipelineStackSize()
{
    return IsRaytracingPipeline() ? device->functions.pfnGetPipelineStackSize(driver) : 0;
}

void STDMETHODCALLTYPE Native12StateObject::SetPipelineStackSize(UINT64 size)
{
    if (IsRaytracingPipeline() && size <= UINT_MAX)
        device->functions.pfnSetPipelineStackSize(driver, static_cast<UINT>(size));
}

HRESULT Native12Device::CreateStateObjectFrom(const D3D12_STATE_OBJECT_DESC *desc, ID3D12StateObject *grown_from,
        REFIID iid, void **out)
{
    HRESULT hr;

    if (out) *out = NULL;
    if (!desc || !validation.raytracing_tier) return E_INVALIDARG;
    Native12StateObject *object = new Native12StateObject(this);
    if (!object) return E_OUTOFMEMORY;
    hr = object->Initialize(desc, static_cast<Native12StateObject *>(grown_from));
    if (SUCCEEDED(hr)) hr = out ? object->QueryInterface(iid, out) : S_FALSE;
    object->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateStateObject(const D3D12_STATE_OBJECT_DESC *desc, REFIID iid, void **out)
{
    return CreateStateObjectFrom(desc, NULL, iid, out);
}

HRESULT STDMETHODCALLTYPE Native12Device::AddToStateObject(const D3D12_STATE_OBJECT_DESC *addition,
        ID3D12StateObject *grown_from, REFIID iid, void **out)
{
    if (grown_from && validation.raytracing_tier >= D3D12_RAYTRACING_TIER_1_1)
        return CreateStateObjectFrom(addition, grown_from, iid, out);
    if (out) *out = NULL;
    return E_INVALIDARG;
}

static_assert(sizeof(D3D12DDI_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS_0054)
        == sizeof(D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS), "acceleration structure input layout");
static_assert(sizeof(D3D12DDI_RAYTRACING_GEOMETRY_DESC_0054) == sizeof(D3D12_RAYTRACING_GEOMETRY_DESC), "geometry layout");
static_assert(sizeof(D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO_0054)
        == sizeof(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO), "prebuild information layout");
static_assert(sizeof(D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC_0054)
        == sizeof(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC), "postbuild information layout");
static_assert(sizeof(D3D12DDIARG_DISPATCH_RAYS_0054) == sizeof(D3D12_DISPATCH_RAYS_DESC), "ray dispatch layout");
static_assert(sizeof(D3D12DDI_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER_0054)
        == sizeof(D3D12_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER), "driver identifier layout");

void STDMETHODCALLTYPE Native12Device::GetRaytracingAccelerationStructurePrebuildInfo(
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS *inputs,
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO *info)
{
    if (!info) return;
    ZeroMemory(info, sizeof(*info));
    if (!inputs || !validation.raytracing_tier) return;
    functions.pfnGetRaytracingAccelerationStructurePrebuildInfo(driver_device,
            reinterpret_cast<const D3D12DDI_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS_0054 *>(inputs),
            reinterpret_cast<D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO_0054 *>(info));
}

D3D12_DRIVER_MATCHING_IDENTIFIER_STATUS STDMETHODCALLTYPE Native12Device::CheckDriverMatchingIdentifier(
        D3D12_SERIALIZED_DATA_TYPE type, const D3D12_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER *identifier)
{
    if (!validation.raytracing_tier || !identifier) return D3D12_DRIVER_MATCHING_IDENTIFIER_UNSUPPORTED_TYPE;
    return static_cast<D3D12_DRIVER_MATCHING_IDENTIFIER_STATUS>(functions.pfnCheckDriverMatchingIdentifier(driver_device,
            static_cast<D3D12DDI_SERIALIZED_DATA_TYPE>(type),
            reinterpret_cast<const D3D12DDI_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER_0054 *>(identifier)));
}
