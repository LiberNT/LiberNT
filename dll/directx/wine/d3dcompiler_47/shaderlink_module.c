/*
 * PROJECT:     LiberNT D3D compiler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shader library modules and their instances
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define INITGUID
#include "shaderlink.h"

bool array_grow(void **array, size_t *capacity, size_t count, size_t size)
{
    size_t wanted;
    void *data;

    if (count <= *capacity)
        return true;
    wanted = *capacity ? *capacity * 2 : 8;
    if (wanted < count)
        wanted = count;
    if (wanted > SIZE_MAX / size || !(data = realloc(*array, wanted * size)))
        return false;
    *array = data;
    *capacity = wanted;
    return true;
}

void buffer_put(struct buffer *buffer, const void *data, size_t size)
{
    static const uint8_t padding[4] = {0xab, 0xab, 0xab, 0xab};
    size_t aligned = (size + 3) & ~(size_t)3;

    if (buffer->failed || aligned < size || aligned > SIZE_MAX - buffer->size
            || !array_grow((void **)&buffer->data, &buffer->capacity, buffer->size + aligned, 1))
    {
        buffer->failed = true;
        return;
    }
    memcpy(buffer->data + buffer->size, data, size);
    memcpy(buffer->data + buffer->size + size, padding, aligned - size);
    buffer->size += aligned;
}

void buffer_put_u32(struct buffer *buffer, uint32_t value)
{
    buffer_put(buffer, &value, sizeof(value));
}

uint32_t buffer_put_string(struct buffer *buffer, const char *string)
{
    uint32_t offset = buffer->size;

    buffer_put(buffer, string, strlen(string) + 1);
    return offset;
}

void buffer_set_u32(struct buffer *buffer, size_t offset, uint32_t value)
{
    if (!buffer->failed)
        memcpy(buffer->data + offset, &value, sizeof(value));
}

static void log_append(struct message_log *log, const char *format, va_list args)
{
    va_list copy;
    char *text;
    int length;

    va_copy(copy, args);
    length = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (length < 0 || !(text = realloc(log->text, log->length + length + 2)))
    {
        log->out_of_memory = true;
        return;
    }
    vsnprintf(text + log->length, length + 1, format, args);
    log->text = text;
    log->length += length;
    log->text[log->length++] = '\n';
    log->text[log->length] = 0;
}

void log_message(struct message_log *log, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    log_append(log, format, args);
    va_end(args);
}

void log_error(struct message_log *log, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    log_append(log, format, args);
    va_end(args);
    log->failed = true;
}

HRESULT log_to_blob(const struct message_log *log, ID3DBlob **blob)
{
    HRESULT hr;

    *blob = NULL;
    if (!log->length)
        return S_OK;
    if (FAILED(hr = D3DCreateBlob(log->length + 1, blob)))
        return hr;
    memcpy(ID3D10Blob_GetBufferPointer(*blob), log->text, log->length + 1);
    return S_OK;
}

uint32_t parameter_registers(const struct parameter *param)
{
    return param->class == D3D_SVC_MATRIX_COLUMNS ? param->columns : param->rows;
}

uint32_t parameter_width(const struct parameter *param)
{
    return param->class == D3D_SVC_MATRIX_COLUMNS ? param->rows : param->columns;
}

void parameter_locate(const struct parameter *param, uint32_t element, uint32_t *row, uint32_t *component)
{
    bool columns = param->class == D3D_SVC_MATRIX_COLUMNS;

    *row = columns ? element % 4 : element / 4;
    *component = columns ? element / 4 : element % 4;
}

static bool read_u32s(const uint8_t *data, size_t size, size_t offset, uint32_t *values, size_t count)
{
    if (offset > size || count > (size - offset) / sizeof(*values))
        return false;
    memcpy(values, data + offset, count * sizeof(*values));
    return true;
}

static const char *read_string(const uint8_t *data, size_t size, size_t offset)
{
    if (offset >= size || !memchr(data + offset, 0, size - offset))
        return NULL;
    return (const char *)data + offset;
}

bool function_get_binding(const struct library_function *function, uint32_t index, struct resource_binding *binding)
{
    uint32_t header[4], desc[8];

    if (!read_u32s(function->rdef, function->rdef_size, 0, header, 4) || index >= header[2]
            || !read_u32s(function->rdef, function->rdef_size, (size_t)header[3] + (size_t)index * sizeof(desc), desc, 8)
            || !(binding->name = read_string(function->rdef, function->rdef_size, desc[0])))
        return false;
    binding->type = desc[1];
    binding->return_type = desc[2];
    binding->dimension = desc[3];
    binding->samples = desc[4];
    binding->slot = desc[5];
    binding->count = desc[6];
    binding->flags = desc[7];
    return true;
}

enum slot_kind binding_kind(const struct resource_binding *binding)
{
    switch (binding->type)
    {
        case D3D_SIT_CBUFFER:
            return SLOT_CB;
        case D3D_SIT_SAMPLER:
            return SLOT_SAMPLER;
        case D3D_SIT_TBUFFER:
        case D3D_SIT_TEXTURE:
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS:
            return SLOT_SRV;
        default:
            return SLOT_UAV;
    }
}

static const uint32_t slot_counts[SLOT_KINDS] = {LINK_CB_SLOTS, LINK_SAMPLER_SLOTS, LINK_SRV_SLOTS, LINK_UAV_SLOTS};

static bool module_uses_slot(const struct library_module *module, enum slot_kind kind, uint32_t slot)
{
    struct resource_binding binding;
    uint32_t i, j;

    for (i = 0; i < module->function_count; ++i)
    {
        for (j = 0; function_get_binding(&module->functions[i], j, &binding); ++j)
        {
            if (binding_kind(&binding) == kind && slot >= binding.slot && slot - binding.slot < binding.count)
                return true;
        }
    }
    return false;
}

struct module_instance *instance_from_iface(ID3D11ModuleInstance *iface)
{
    return CONTAINING_RECORD(iface, struct module_instance, ID3D11ModuleInstance_iface);
}

static HRESULT instance_bind(struct module_instance *instance, enum slot_kind kind, uint32_t slot, uint32_t dst,
        uint32_t count, uint32_t offset, bool as_uav)
{
    uint32_t limit = slot_counts[as_uav ? SLOT_UAV : kind], i;
    struct slot_binding *slots = instance->slots[kind];
    HRESULT hr = S_OK;

    if (!count || dst >= limit || count > limit - dst || offset % 16)
        return E_INVALIDARG;

    for (i = 0; i < count && slot < LINK_SLOTS && i < LINK_SLOTS - slot; ++i)
    {
        if (slots[slot + i].bound)
            return E_INVALIDARG;
    }

    for (i = 0; i < count; ++i)
    {
        if (slot >= LINK_SLOTS || i >= LINK_SLOTS - slot || !instance->module
                || !module_uses_slot(instance->module, kind, slot + i))
        {
            hr = S_FALSE;
            continue;
        }
        slots[slot + i].bound = true;
        slots[slot + i].as_uav = as_uav;
        slots[slot + i].slot = dst + i;
        slots[slot + i].offset = offset;
    }
    return hr;
}

static HRESULT instance_bind_name(struct module_instance *instance, enum slot_kind kind, const char *name, uint32_t dst,
        uint32_t count, uint32_t offset, bool as_uav)
{
    struct resource_binding binding;
    uint32_t i, j;

    if (!name)
        return E_INVALIDARG;

    for (i = 0; instance->module && i < instance->module->function_count; ++i)
    {
        for (j = 0; function_get_binding(&instance->module->functions[i], j, &binding); ++j)
        {
            if (binding_kind(&binding) == kind && !strcmp(binding.name, name))
                return instance_bind(instance, kind, binding.slot, dst, count, offset, as_uav);
        }
    }
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE instance_QueryInterface(ID3D11ModuleInstance *iface, REFIID iid, void **out)
{
    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_ID3D11ModuleInstance))
        return E_NOINTERFACE;
    COM_ADDREF(iface);
    *out = iface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE instance_AddRef(ID3D11ModuleInstance *iface)
{
    return InterlockedIncrement(&instance_from_iface(iface)->refcount);
}

static ULONG STDMETHODCALLTYPE instance_Release(ID3D11ModuleInstance *iface)
{
    struct module_instance *instance = instance_from_iface(iface);
    ULONG refcount = InterlockedDecrement(&instance->refcount);

    if (!refcount)
    {
        if (instance->module)
            COM_RELEASE(&instance->module->ID3D11Module_iface);
        if (instance->graph)
            COM_RELEASE(&instance->graph->ID3D11FunctionLinkingGraph_iface);
        free(instance->name_space);
        free(instance);
    }
    return refcount;
}

static HRESULT STDMETHODCALLTYPE instance_BindConstantBuffer(ID3D11ModuleInstance *iface, UINT slot, UINT dst,
        UINT offset)
{
    return instance_bind(instance_from_iface(iface), SLOT_CB, slot, dst, 1, offset, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindConstantBufferByName(ID3D11ModuleInstance *iface, const char *name,
        UINT dst, UINT offset)
{
    return instance_bind_name(instance_from_iface(iface), SLOT_CB, name, dst, 1, offset, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindResource(ID3D11ModuleInstance *iface, UINT slot, UINT dst, UINT count)
{
    return instance_bind(instance_from_iface(iface), SLOT_SRV, slot, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindResourceByName(ID3D11ModuleInstance *iface, const char *name, UINT dst,
        UINT count)
{
    return instance_bind_name(instance_from_iface(iface), SLOT_SRV, name, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindSampler(ID3D11ModuleInstance *iface, UINT slot, UINT dst, UINT count)
{
    return instance_bind(instance_from_iface(iface), SLOT_SAMPLER, slot, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindSamplerByName(ID3D11ModuleInstance *iface, const char *name, UINT dst,
        UINT count)
{
    return instance_bind_name(instance_from_iface(iface), SLOT_SAMPLER, name, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindUnorderedAccessView(ID3D11ModuleInstance *iface, UINT slot, UINT dst,
        UINT count)
{
    return instance_bind(instance_from_iface(iface), SLOT_UAV, slot, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindUnorderedAccessViewByName(ID3D11ModuleInstance *iface, const char *name,
        UINT dst, UINT count)
{
    return instance_bind_name(instance_from_iface(iface), SLOT_UAV, name, dst, count, 0, false);
}

static HRESULT STDMETHODCALLTYPE instance_BindResourceAsUnorderedAccessView(ID3D11ModuleInstance *iface, UINT slot,
        UINT dst, UINT count)
{
    return instance_bind(instance_from_iface(iface), SLOT_SRV, slot, dst, count, 0, true);
}

static HRESULT STDMETHODCALLTYPE instance_BindResourceAsUnorderedAccessViewByName(ID3D11ModuleInstance *iface,
        const char *name, UINT dst, UINT count)
{
    return instance_bind_name(instance_from_iface(iface), SLOT_SRV, name, dst, count, 0, true);
}

static const struct ID3D11ModuleInstanceVtbl instance_vtbl =
{
    instance_QueryInterface,
    instance_AddRef,
    instance_Release,
    instance_BindConstantBuffer,
    instance_BindConstantBufferByName,
    instance_BindResource,
    instance_BindResourceByName,
    instance_BindSampler,
    instance_BindSamplerByName,
    instance_BindUnorderedAccessView,
    instance_BindUnorderedAccessViewByName,
    instance_BindResourceAsUnorderedAccessView,
    instance_BindResourceAsUnorderedAccessViewByName,
};

HRESULT instance_create(struct library_module *module, struct linking_graph *graph, const char *name_space,
        ID3D11ModuleInstance **out)
{
    struct module_instance *instance;

    *out = NULL;
    if (!(instance = calloc(1, sizeof(*instance))))
        return E_OUTOFMEMORY;
    if (!(instance->name_space = _strdup(name_space ? name_space : "")))
    {
        free(instance);
        return E_OUTOFMEMORY;
    }
    instance->ID3D11ModuleInstance_iface.lpVtbl = &instance_vtbl;
    instance->refcount = 1;
    if ((instance->module = module))
        COM_ADDREF(&module->ID3D11Module_iface);
    if ((instance->graph = graph))
        COM_ADDREF(&graph->ID3D11FunctionLinkingGraph_iface);
    *out = &instance->ID3D11ModuleInstance_iface;
    return S_OK;
}

struct library_module *module_from_iface(ID3D11Module *iface)
{
    return CONTAINING_RECORD(iface, struct library_module, ID3D11Module_iface);
}

static void module_free(struct library_module *module)
{
    uint32_t i;

    for (i = 0; module->functions && i < module->function_count; ++i)
        free(module->functions[i].params);
    free(module->functions);
    free(module->data);
    free(module);
}

static HRESULT STDMETHODCALLTYPE module_QueryInterface(ID3D11Module *iface, REFIID iid, void **out)
{
    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_ID3D11Module))
        return E_NOINTERFACE;
    COM_ADDREF(iface);
    *out = iface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE module_AddRef(ID3D11Module *iface)
{
    return InterlockedIncrement(&module_from_iface(iface)->refcount);
}

static ULONG STDMETHODCALLTYPE module_Release(ID3D11Module *iface)
{
    struct library_module *module = module_from_iface(iface);
    ULONG refcount = InterlockedDecrement(&module->refcount);

    if (!refcount)
        module_free(module);
    return refcount;
}

static HRESULT STDMETHODCALLTYPE module_CreateInstance(ID3D11Module *iface, const char *name_space,
        ID3D11ModuleInstance **instance)
{
    if (!instance)
        return E_INVALIDARG;
    return instance_create(module_from_iface(iface), NULL, name_space, instance);
}

static const struct ID3D11ModuleVtbl module_vtbl =
{
    module_QueryInterface,
    module_AddRef,
    module_Release,
    module_CreateInstance,
};

static bool function_parse_params(struct library_function *function, const uint8_t *data, size_t size)
{
    uint32_t header[2], raw[12], i;
    struct parameter *param;

    if (!read_u32s(data, size, 0, header, 2) || !header[0] || header[0] > size / sizeof(raw)
            || !(function->params = calloc(header[0], sizeof(*function->params))))
        return false;
    function->param_count = header[0];

    for (i = 0; i < header[0]; ++i)
    {
        param = &function->params[i];
        if (!read_u32s(data, size, (size_t)header[1] + i * sizeof(raw), raw, ARRAY_SIZE(raw)))
            return false;
        if ((raw[0] && !(param->name = read_string(data, size, raw[0])))
                || (raw[1] && !(param->semantic = read_string(data, size, raw[1]))))
            return false;
        param->type = raw[2];
        param->class = raw[3];
        param->rows = raw[4];
        param->columns = raw[5];
        param->interpolation = raw[6];
        param->flags = raw[7];
        param->in_reg = raw[8];
        param->in_comp = raw[9];
        param->out_reg = raw[10];
        param->out_comp = raw[11];
        if (param->class > D3D_SVC_MATRIX_COLUMNS || param->rows > 4 || param->columns > 4)
            return false;
        if ((param->flags & D3D_PF_IN) && (param->in_reg >= 0x1000 || param->in_comp > 3
                || param->in_comp + parameter_width(param) > 4))
            return false;
        if ((param->flags & D3D_PF_OUT) && (param->out_reg >= 0x1000 || param->out_comp > 3
                || param->out_comp + parameter_width(param) > 4))
            return false;
    }
    return true;
}

static void function_parse_legacy(struct library_function *function, const uint8_t *data, size_t size)
{
    uint32_t header[4], version;

    if (!read_u32s(data, size, 0, header, 4) || !read_u32s(data, size, header[3], &version, 1))
        return;
    if (version >> 16 == ('P' | 'L' << 8))
        function->ps_legacy = version & 0xffff;
    else
        function->vs_legacy = version & 0xffff;
}

static HRESULT function_parse(struct library_function *function, const struct vkd3d_shader_code *code)
{
    struct vkd3d_shader_dxbc_desc desc;
    HRESULT hr = S_OK;
    size_t i;

    if (vkd3d_shader_parse_dxbc(code, VKD3D_SHADER_PARSE_DXBC_IGNORE_CHECKSUM, &desc, NULL) < 0)
        return E_FAIL;

    for (i = 0; i < desc.section_count; ++i)
    {
        const struct vkd3d_shader_code *section = &desc.sections[i].data;
        const uint32_t *tokens = section->code;

        switch (desc.sections[i].tag)
        {
            case LINK_TAG('L', 'F', 'S', '0'):
                if (function->params || !function_parse_params(function, section->code, section->size))
                    hr = E_FAIL;
                break;

            case LINK_TAG('S', 'H', 'D', 'R'):
            case LINK_TAG('S', 'H', 'E', 'X'):
                if ((ULONG_PTR)tokens % sizeof(*tokens) || section->size < 2 * sizeof(*tokens)
                        || tokens[1] < 2 || tokens[1] > section->size / sizeof(*tokens))
                {
                    hr = E_FAIL;
                    break;
                }
                function->code = tokens;
                function->code_count = tokens[1];
                break;

            case LINK_TAG('R', 'D', 'E', 'F'):
                function->rdef = section->code;
                function->rdef_size = section->size;
                break;

            case LINK_TAG('A', 'o', 'n', '9'):
                function_parse_legacy(function, section->code, section->size);
                break;
        }
    }
    vkd3d_shader_free_dxbc(&desc);

    return SUCCEEDED(hr) && (!function->params || !function->code) ? E_FAIL : hr;
}

static HRESULT module_parse(struct library_module *module)
{
    struct vkd3d_shader_code code = {module->data, module->size};
    const struct vkd3d_shader_code *header = NULL;
    struct vkd3d_shader_dxbc_desc desc;
    uint32_t info[6], entry[2], count = 0;
    HRESULT hr = S_OK;
    size_t i;

    if (vkd3d_shader_parse_dxbc(&code, 0, &desc, NULL) < 0)
        return E_FAIL;

    for (i = 0; i < desc.section_count; ++i)
    {
        if (desc.sections[i].tag == LINK_TAG('L', 'I', 'B', 'H'))
            header = &desc.sections[i].data;
        else if (desc.sections[i].tag == LINK_TAG('L', 'I', 'B', 'F'))
            ++count;
    }

    if (!header)
        hr = E_INVALIDARG;
    else if (!read_u32s(header->code, header->size, 0, info, 6) || info[3] != count)
        hr = E_FAIL;
    else if (count && !(module->functions = calloc(count, sizeof(*module->functions))))
        hr = E_OUTOFMEMORY;
    else
        module->function_count = count;

    for (i = 0, count = 0; SUCCEEDED(hr) && i < desc.section_count; ++i)
    {
        struct library_function *function;

        if (desc.sections[i].tag != LINK_TAG('L', 'I', 'B', 'F'))
            continue;
        function = &module->functions[count];
        if (!read_u32s(header->code, header->size, (size_t)info[4] + (size_t)count * sizeof(entry), entry, 2)
                || !(function->name = read_string(header->code, header->size, entry[1])))
            hr = E_FAIL;
        else
            hr = function_parse(function, &desc.sections[i].data);
        ++count;
    }

    vkd3d_shader_free_dxbc(&desc);
    return hr;
}

HRESULT WINAPI D3DLoadModule(const void *data, SIZE_T size, ID3D11Module **out)
{
    struct library_module *module;
    HRESULT hr;

    if (!data || !size || !out)
        return E_INVALIDARG;
    *out = NULL;

    if (!(module = calloc(1, sizeof(*module))) || !(module->data = malloc(size)))
    {
        free(module);
        return E_OUTOFMEMORY;
    }
    memcpy(module->data, data, size);
    module->size = size;
    module->refcount = 1;
    module->ID3D11Module_iface.lpVtbl = &module_vtbl;

    if (FAILED(hr = module_parse(module)))
    {
        module_free(module);
        return hr;
    }
    *out = &module->ID3D11Module_iface;
    return S_OK;
}
