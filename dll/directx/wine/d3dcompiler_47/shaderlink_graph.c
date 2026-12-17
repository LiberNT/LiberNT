/*
 * PROJECT:     LiberNT D3D compiler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Function linking graphs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shaderlink.h"

#define GRAPH "ID3D11FunctionLinkingGraph::"

#define MAX_PARAMETERS 0x10000u

static struct linking_graph *graph_from_iface(ID3D11FunctionLinkingGraph *iface)
{
    return CONTAINING_RECORD(iface, struct linking_graph, ID3D11FunctionLinkingGraph_iface);
}

static struct linking_node *node_from_iface(ID3D11LinkingNode *iface)
{
    return CONTAINING_RECORD(iface, struct linking_node, ID3D11LinkingNode_iface);
}

static HRESULT STDMETHODCALLTYPE node_QueryInterface(ID3D11LinkingNode *iface, REFIID iid, void **out)
{
    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_ID3D11LinkingNode))
        return E_NOINTERFACE;
    COM_ADDREF(iface);
    *out = iface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE node_AddRef(ID3D11LinkingNode *iface)
{
    return InterlockedIncrement(&node_from_iface(iface)->refcount);
}

static ULONG STDMETHODCALLTYPE node_Release(ID3D11LinkingNode *iface)
{
    struct linking_node *node = node_from_iface(iface);
    ULONG refcount = InterlockedDecrement(&node->refcount);
    uint32_t i;

    if (!refcount)
    {
        for (i = 0; !node->function && i < node->param_count; ++i)
        {
            free((void *)node->params[i].name);
            free((void *)node->params[i].semantic);
        }
        if (node->module)
            COM_RELEASE(&node->module->ID3D11Module_iface);
        free(node->name_space);
        free(node->params);
        free(node->values);
        free(node);
    }
    return refcount;
}

static const struct ID3D11LinkingNodeVtbl node_vtbl =
{
    node_QueryInterface,
    node_AddRef,
    node_Release,
};

static struct linking_node *node_create(enum node_type type, uint32_t param_count)
{
    struct linking_node *node;
    size_t i;

    if (param_count > MAX_PARAMETERS || !(node = calloc(1, sizeof(*node))))
        return NULL;
    node->ID3D11LinkingNode_iface.lpVtbl = &node_vtbl;
    node->refcount = 1;
    node->type = type;
    node->params = calloc(param_count ? param_count : 1, sizeof(*node->params));
    node->values = malloc((param_count ? (size_t)param_count : 1) * LINK_ELEMENTS * sizeof(*node->values));
    if (!node->params || !node->values)
    {
        COM_RELEASE(&node->ID3D11LinkingNode_iface);
        return NULL;
    }
    node->param_count = param_count;
    for (i = 0; i < (size_t)param_count * LINK_ELEMENTS; ++i)
        node->values[i].node = LINK_NONE;
    return node;
}

static HRESULT graph_add_node(struct linking_graph *graph, struct linking_node *node, ID3D11LinkingNode **out)
{
    size_t capacity = graph->node_capacity;

    if (!array_grow((void **)&graph->nodes, &capacity, (size_t)graph->node_count + 1, sizeof(*graph->nodes)))
    {
        COM_RELEASE(&node->ID3D11LinkingNode_iface);
        return E_OUTOFMEMORY;
    }
    graph->node_capacity = capacity;
    node->graph = graph;
    node->index = graph->node_count;
    graph->nodes[graph->node_count++] = node;
    if (node->type == NODE_INPUT)
        graph->input = node;
    else if (node->type == NODE_OUTPUT)
        graph->output = node;
    COM_ADDREF(&node->ID3D11LinkingNode_iface);
    *out = &node->ID3D11LinkingNode_iface;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE graph_QueryInterface(ID3D11FunctionLinkingGraph *iface, REFIID iid, void **out)
{
    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_ID3D11FunctionLinkingGraph))
        return E_NOINTERFACE;
    COM_ADDREF(iface);
    *out = iface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE graph_AddRef(ID3D11FunctionLinkingGraph *iface)
{
    return InterlockedIncrement(&graph_from_iface(iface)->refcount);
}

static ULONG STDMETHODCALLTYPE graph_Release(ID3D11FunctionLinkingGraph *iface)
{
    struct linking_graph *graph = graph_from_iface(iface);
    ULONG refcount = InterlockedDecrement(&graph->refcount);
    uint32_t i;

    if (!refcount)
    {
        for (i = 0; i < graph->node_count; ++i)
        {
            graph->nodes[i]->graph = NULL;
            COM_RELEASE(&graph->nodes[i]->ID3D11LinkingNode_iface);
        }
        free(graph->nodes);
        free(graph->log.text);
        free(graph);
    }
    return refcount;
}

static const char component_names[] = "xyzw";

static void warn_unset_values(struct linking_graph *graph)
{
    const struct parameter *param;
    struct linking_node *node;
    uint32_t i, j, k, calls = 0;

    for (i = 0; i < graph->node_count; ++i)
    {
        node = graph->nodes[i];
        if (node->type == NODE_INPUT)
            continue;
        if (node->type == NODE_CALL)
            ++calls;
        for (j = 0; j < node->param_count; ++j)
        {
            param = &node->params[j];
            if (node->type == NODE_CALL && !(param->flags & D3D_PF_IN))
                continue;
            for (k = 0; k < param->rows * 4; ++k)
            {
                if (k % 4 >= param->columns || node->values[j * LINK_ELEMENTS + k].node != LINK_NONE)
                    continue;
                if (node->type == NODE_CALL)
                    log_message(&graph->log, "warning X9015: " GRAPH "CreateModuleInstance: uninitialized parameter #%u "
                            "component '%c' passed to function '%s::%s' at call site #%u", j, component_names[k % 4],
                            node->name_space, node->function->name, calls);
                else
                    log_message(&graph->log, "warning X9301: " GRAPH "CreateModuleInstance: uninitialized shader output "
                            "signature parameter #%u, component '%c'", j + 1, component_names[k % 4]);
            }
        }
    }
}

static HRESULT STDMETHODCALLTYPE graph_CreateModuleInstance(ID3D11FunctionLinkingGraph *iface,
        ID3D11ModuleInstance **instance, ID3DBlob **error)
{
    struct linking_graph *graph = graph_from_iface(iface);
    HRESULT hr = E_FAIL;

    if (!graph->log.failed && graph->instantiated)
        log_error(&graph->log, "error X9022: " GRAPH "CreateModuleInstance: FLG module instance has already been created");
    else if (!graph->log.failed && !instance)
    {
        log_error(&graph->log, "error X9000: " GRAPH "CreateModuleInstance: NULL parameter");
        hr = E_INVALIDARG;
    }

    if (graph->log.failed)
    {
        if (error)
            log_to_blob(&graph->log, error);
        return hr;
    }

    if (FAILED(hr = instance_create(NULL, graph, NULL, instance)))
        return hr;
    warn_unset_values(graph);
    graph->instantiated = true;
    return S_OK;
}

static bool same_semantic(const char *name1, const char *name2)
{
    size_t length1 = strlen(name1), length2 = strlen(name2), base1 = length1, base2 = length2;

    while (base1 && name1[base1 - 1] >= '0' && name1[base1 - 1] <= '9')
        --base1;
    while (base2 && name2[base2 - 1] >= '0' && name2[base2 - 1] <= '9')
        --base2;
    return base1 == base2 && !_strnicmp(name1, name2, base1) && atoi(name1 + base1) == atoi(name2 + base2);
}

static bool duplicate_names(const D3D11_PARAMETER_DESC *params, UINT count)
{
    UINT i, j;

    for (i = 1; i < count; ++i)
    {
        for (j = 0; j < i; ++j)
        {
            if (params[i].Name && params[j].Name && !strcmp(params[i].Name, params[j].Name))
                return true;
            if (same_semantic(params[i].SemanticName, params[j].SemanticName))
                return true;
        }
    }
    return false;
}

static bool names_used_by_node(const struct linking_node *node, const D3D11_PARAMETER_DESC *params, UINT count)
{
    uint32_t i, j;

    for (i = 0; i < count; ++i)
    {
        for (j = 0; j < node->param_count; ++j)
        {
            if (params[i].Name && node->params[j].name && !strcmp(params[i].Name, node->params[j].name))
                return true;
        }
    }
    return false;
}

static bool check_signature(struct linking_graph *graph, const D3D11_PARAMETER_DESC *params, UINT count)
{
    UINT i;

    for (i = 0; i < count; ++i)
    {
        if (!params[i].SemanticName || !*params[i].SemanticName)
            log_error(&graph->log, "error X9023: " GRAPH "SetSignature: illegal semantic name for parameter %u", i);
        else if (params[i].Class > D3D_SVC_MATRIX_COLUMNS)
            log_error(&graph->log, "error X9011: " GRAPH "SetSignature: unknown class for parameter %u", i);
        else if (params[i].Columns < 1 || params[i].Columns > 4)
            log_error(&graph->log, "error X9011: " GRAPH "SetSignature: NumColums must be between 1 and 4 for parameter %u", i);
        else if (params[i].Rows < 1 || params[i].Rows > 4)
            log_error(&graph->log, "error X9011: " GRAPH "SetSignature: NumRows must be between 1 and 4 for parameter %u", i);
        if (graph->log.failed)
            return false;
    }
    return true;
}

static HRESULT add_signature(struct linking_graph *graph, enum node_type type, const D3D11_PARAMETER_DESC *params,
        UINT count, ID3D11LinkingNode **out)
{
    struct linking_node *node;
    struct parameter *param;
    UINT i;

    if (!(node = node_create(type, count)))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; ++i)
    {
        param = &node->params[i];
        param->type = params[i].Type;
        param->class = params[i].Class;
        param->rows = params[i].Rows;
        param->columns = params[i].Columns;
        param->interpolation = params[i].InterpolationMode;
        param->flags = params[i].Flags;
        if ((params[i].Name && !(param->name = _strdup(params[i].Name)))
                || !(param->semantic = _strdup(params[i].SemanticName)))
        {
            COM_RELEASE(&node->ID3D11LinkingNode_iface);
            return E_OUTOFMEMORY;
        }
    }
    return graph_add_node(graph, node, out);
}

static HRESULT STDMETHODCALLTYPE graph_SetInputSignature(ID3D11FunctionLinkingGraph *iface,
        const D3D11_PARAMETER_DESC *params, UINT count, ID3D11LinkingNode **node)
{
    struct linking_graph *graph = graph_from_iface(iface);

    if (graph->log.failed)
        return E_FAIL;
    if (!params || !node)
        log_error(&graph->log, "error X9000: " GRAPH "SetInputSignature: NULL parameter");
    else if (graph->node_count > (graph->input ? 1 : 0))
        log_error(&graph->log, "error X9003: " GRAPH "SetInputSignature: input signature must be the first FLG node");
    else if (graph->input)
        log_error(&graph->log, "error X9001: " GRAPH "SetInputSignature: input signature has already been set");
    else if (check_signature(graph, params, count) && duplicate_names(params, count))
        log_error(&graph->log, "error X9018: " GRAPH "SetInputSignature: input signature has duplicate parameter "
                "names/semantics");
    if (graph->log.failed)
        return E_FAIL;

    return add_signature(graph, NODE_INPUT, params, count, node);
}

static HRESULT STDMETHODCALLTYPE graph_SetOutputSignature(ID3D11FunctionLinkingGraph *iface,
        const D3D11_PARAMETER_DESC *params, UINT count, ID3D11LinkingNode **node)
{
    struct linking_graph *graph = graph_from_iface(iface);

    if (graph->log.failed)
        return E_FAIL;
    if (!params || !node)
        log_error(&graph->log, "error X9000: " GRAPH "SetOutputSignature: NULL parameter");
    else if (graph->output || graph->instantiated)
        log_error(&graph->log, "error X9002: " GRAPH "SetOutputSignature: output signature has already been specified");
    else if (!graph->node_count)
        log_error(&graph->log, "error X9004: " GRAPH "SetOutputSignature: output signature must be the last FLG node");
    else if (check_signature(graph, params, count))
    {
        if (duplicate_names(params, count))
            log_error(&graph->log, "error X9018: " GRAPH "SetOutputSignature: output signature has duplicate parameter "
                    "names/semantics");
        else if (graph->input && names_used_by_node(graph->input, params, count))
            log_error(&graph->log, "error X9018: " GRAPH "SetOutputSignature: input and output signatures have "
                    "duplicate parameter names");
    }
    if (graph->log.failed)
        return E_FAIL;

    return add_signature(graph, NODE_OUTPUT, params, count, node);
}

static HRESULT STDMETHODCALLTYPE graph_CallFunction(ID3D11FunctionLinkingGraph *iface, const char *name_space,
        ID3D11Module *module_iface, const char *name, ID3D11LinkingNode **out)
{
    struct linking_graph *graph = graph_from_iface(iface);
    const struct library_function *function = NULL;
    struct library_module *module;
    struct linking_node *node;
    uint32_t i;

    if (graph->log.failed)
        return E_FAIL;
    if (!module_iface || !name || !out)
    {
        log_error(&graph->log, "error X9000: " GRAPH "CallFunction: NULL parameter");
        return E_INVALIDARG;
    }
    *out = NULL;
    if (graph->output || graph->instantiated)
    {
        log_error(&graph->log, "error X9004: " GRAPH "CallFunction: a function cannot be called after the output "
                "signature has been set");
        return E_FAIL;
    }

    module = module_from_iface(module_iface);
    for (i = 0; i < module->function_count && !function; ++i)
    {
        if (!strcmp(module->functions[i].name, name))
            function = &module->functions[i];
    }
    if (!function)
    {
        log_error(&graph->log, "error X9007: " GRAPH "CallFunction: function '%s' prototype is not found in the module",
                name);
        return E_FAIL;
    }

    if (!(node = node_create(NODE_CALL, function->param_count)))
        return E_OUTOFMEMORY;
    memcpy(node->params, function->params, function->param_count * sizeof(*node->params));
    node->function = function;
    node->module = module;
    COM_ADDREF(module_iface);
    if (!(node->name_space = _strdup(name_space ? name_space : "")))
    {
        COM_RELEASE(&node->ID3D11LinkingNode_iface);
        return E_OUTOFMEMORY;
    }
    return graph_add_node(graph, node, out);
}

static const struct parameter *node_get_param(const struct linking_node *node, INT index, bool source, uint32_t *param)
{
    if (node->type != NODE_CALL)
    {
        if (index < 0 || (uint32_t)index >= node->param_count)
            return NULL;
        *param = index;
    }
    else
    {
        if (index < (source ? D3D_RETURN_PARAMETER_INDEX : 0) || (uint32_t)(index + 1) >= node->param_count)
            return NULL;
        *param = index + 1;
    }
    return &node->params[*param];
}

static bool is_matrix(const struct parameter *param)
{
    return param->class == D3D_SVC_MATRIX_ROWS || param->class == D3D_SVC_MATRIX_COLUMNS;
}

static bool parse_swizzle(const char *text, uint32_t swizzle[4], uint32_t *count)
{
    static const char sets[2][5] = {"xyzw", "rgba"};
    const char *set = NULL, *found;
    uint32_t i;

    for (i = 0; i < 4 && text[i]; ++i)
    {
        if (!set)
            set = strchr(sets[0], text[i]) ? sets[0] : sets[1];
        if (!(found = strchr(set, text[i])))
            return false;
        swizzle[i] = found - set;
    }
    *count = i;
    return true;
}

static bool resolve_swizzle(struct linking_graph *graph, const struct parameter *param, const char *text, bool source,
        uint32_t swizzle[4], uint32_t *count)
{
    const char *side = source ? "source" : "destination";
    uint32_t i;

    if (!text)
    {
        bool replicate = source && param->class == D3D_SVC_SCALAR;

        *count = replicate ? 4 : param->columns;
        for (i = 0; i < 4; ++i)
            swizzle[i] = replicate ? 0 : i;
        return true;
    }
    if (!*text)
    {
        log_error(&graph->log, "error X9000: " GRAPH "PassValueWithSwizzle: swizzle string cannot be empty");
        return false;
    }
    if (!parse_swizzle(text, swizzle, count))
    {
        log_error(&graph->log, "error X9028: " GRAPH "PassValueWithSwizzle: bad %s swizzle '%s'", side, text);
        return false;
    }
    for (i = 0; i < *count; ++i)
    {
        if (swizzle[i] >= param->columns)
        {
            log_error(&graph->log, "error X9000: " GRAPH "PassValueWithSwizzle: %s parameter component '%c' is not "
                    "defined", side, component_names[swizzle[i]]);
            return false;
        }
    }
    return true;
}

static HRESULT STDMETHODCALLTYPE graph_PassValueWithSwizzle(ID3D11FunctionLinkingGraph *iface,
        ID3D11LinkingNode *src_iface, INT src_index, const char *src_swizzle, ID3D11LinkingNode *dst_iface,
        INT dst_index, const char *dst_swizzle)
{
    struct linking_graph *graph = graph_from_iface(iface);
    uint32_t src_comps[4], dst_comps[4], src_count, dst_count, src_param, dst_param, row, i;
    const struct parameter *src, *dst;
    struct linking_node *from, *to;
    struct passed_value *value;

    if (graph->log.failed)
        return E_FAIL;
    if (!src_iface || !dst_iface)
    {
        log_error(&graph->log, "error X9000: " GRAPH "PassValueWithSwizzle: NULL parameter");
        return E_INVALIDARG;
    }
    from = node_from_iface(src_iface);
    to = node_from_iface(dst_iface);

    if (from->graph != graph || to->graph != graph || from->index >= to->index)
    {
        log_error(&graph->log, "error X9010: " GRAPH "PassValueWithSwizzle: source node must preceed destination node "
                "in FLG");
        return E_FAIL;
    }
    if (!(src = node_get_param(from, src_index, true, &src_param)))
    {
        log_error(&graph->log, "error X9008: " GRAPH "PassValueWithSwizzle: illegal source parameter index");
        return E_FAIL;
    }
    if (!(dst = node_get_param(to, dst_index, false, &dst_param)))
    {
        log_error(&graph->log, "error X9009: " GRAPH "PassValueWithSwizzle: illegal destination parameter index");
        return E_FAIL;
    }
    if (from->type == NODE_CALL && !(src->flags & D3D_PF_OUT))
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: source parameter must be an INOUT or OUT "
                "parameter");
        return E_FAIL;
    }
    if (to->type == NODE_CALL && !(dst->flags & D3D_PF_IN))
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: destination parameter must be an INOUT or "
                "IN parameter");
        return E_FAIL;
    }
    if (src->type != dst->type)
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: incompatible element types");
        return E_FAIL;
    }
    if (src->class != dst->class && (is_matrix(src) || is_matrix(dst)) && src->rows == dst->rows)
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: incompatible type classes");
        return E_FAIL;
    }
    if (src->rows != dst->rows)
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: incompatible row dimensions");
        return E_FAIL;
    }
    if (!resolve_swizzle(graph, src, src_swizzle, true, src_comps, &src_count)
            || !resolve_swizzle(graph, dst, dst_swizzle, false, dst_comps, &dst_count))
        return E_FAIL;
    if (src_count < dst_count)
    {
        log_error(&graph->log, "error X9012: " GRAPH "PassValueWithSwizzle: source value has too few components");
        return E_FAIL;
    }

    for (row = 0; row < dst->rows; ++row)
    {
        for (i = 0; i < dst_count; ++i)
        {
            value = &to->values[dst_param * LINK_ELEMENTS + row * 4 + dst_comps[i]];
            if (value->node != LINK_NONE)
            {
                log_error(&graph->log, "error X9027: " GRAPH "PassValueWithSwizzle: destination parameter component "
                        "'%c' has already been initialized", component_names[dst_comps[i]]);
                return E_FAIL;
            }
            value->node = from->index;
            value->param = src_param;
            value->element = row * 4 + src_comps[i];
        }
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE graph_PassValue(ID3D11FunctionLinkingGraph *iface, ID3D11LinkingNode *src,
        INT src_index, ID3D11LinkingNode *dst, INT dst_index)
{
    return graph_PassValueWithSwizzle(iface, src, src_index, NULL, dst, dst_index, NULL);
}

static HRESULT STDMETHODCALLTYPE graph_GetLastError(ID3D11FunctionLinkingGraph *iface, ID3DBlob **error)
{
    if (!error)
        return S_FALSE;
    return log_to_blob(&graph_from_iface(iface)->log, error);
}

static void hlsl_print(struct message_log *text, const char *format, ...)
{
    va_list args;
    char *grown;
    int length;

    va_start(args, format);
    length = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (length < 0 || !(grown = realloc(text->text, text->length + length + 1)))
    {
        text->out_of_memory = true;
        return;
    }
    text->text = grown;
    va_start(args, format);
    vsnprintf(text->text + text->length, length + 1, format, args);
    va_end(args);
    text->length += length;
}

static void hlsl_type(struct message_log *text, const struct parameter *param)
{
    const char *name;

    switch (param->type)
    {
        case D3D_SVT_VOID:  name = "void"; break;
        case D3D_SVT_BOOL:  name = "bool"; break;
        case D3D_SVT_INT:   name = "int"; break;
        case D3D_SVT_UINT:  name = "uint"; break;
        case D3D_SVT_DOUBLE: name = "double"; break;
        default:            name = "float"; break;
    }
    if (param->class == D3D_SVC_VECTOR)
        hlsl_print(text, "%s%u", name, param->columns);
    else if (param->class == D3D_SVC_SCALAR || param->type == D3D_SVT_VOID)
        hlsl_print(text, "%s", name);
    else
        hlsl_print(text, "%s%s%ux%u", param->class == D3D_SVC_MATRIX_ROWS ? "row_major " : "", name, param->rows,
                param->columns);
}

static const char *hlsl_direction(const struct parameter *param)
{
    if ((param->flags & (D3D_PF_IN | D3D_PF_OUT)) == (D3D_PF_IN | D3D_PF_OUT))
        return "inout";
    return param->flags & D3D_PF_OUT ? "out" : "in";
}

static void hlsl_variable(struct message_log *text, const struct linking_node *node, uint32_t param)
{
    if (node->type == NODE_CALL)
        hlsl_print(text, "%s_n%u_%u", node->function->name, node->index, param);
    else
        hlsl_print(text, "%s", node->params[param].name ? node->params[param].name : "");
}

static void hlsl_assignments(struct message_log *text, const struct linking_graph *graph, const struct linking_node *node,
        uint32_t param)
{
    const struct passed_value *values = &node->values[param * LINK_ELEMENTS], *value;
    const struct parameter *dst = &node->params[param], *src;
    char dst_swizzle[6], src_swizzle[6];
    uint32_t row, i, count;
    bool done[4], identity;

    for (row = 0; row < dst->rows; ++row)
    {
        memset(done, 0, sizeof(done));
        for (;;)
        {
            for (value = NULL, count = 0, identity = true, i = 0; i < dst->columns; ++i)
            {
                const struct passed_value *candidate = &values[row * 4 + i];

                if (done[i] || candidate->node == LINK_NONE
                        || (value && (candidate->node != value->node || candidate->param != value->param)))
                    continue;
                if (!value)
                    value = candidate;
                done[i] = true;
                identity &= candidate->element % 4 == count;
                dst_swizzle[count] = component_names[i];
                src_swizzle[count++] = component_names[candidate->element % 4];
            }
            if (!value)
                break;
            src = &graph->nodes[value->node]->params[value->param];
            dst_swizzle[count] = src_swizzle[count] = 0;

            hlsl_print(text, "    ");
            hlsl_variable(text, node, param);
            if (dst->rows > 1)
                hlsl_print(text, "[%u]", row);
            if (count != dst->columns)
                hlsl_print(text, ".%s", dst_swizzle);
            hlsl_print(text, " = ");
            hlsl_variable(text, graph->nodes[value->node], value->param);
            if (src->rows > 1)
                hlsl_print(text, "[%u]", value->element / 4);
            if (!identity || count != src->columns)
                hlsl_print(text, ".%s", src_swizzle);
            hlsl_print(text, ";\n");
        }
    }
}

static void hlsl_signature(struct message_log *text, const struct linking_node *node, bool *first)
{
    uint32_t i;

    for (i = 0; node && i < node->param_count; ++i)
    {
        hlsl_print(text, "%s%s ", *first ? "" : ", ", node->type == NODE_INPUT ? "in" : "out");
        hlsl_type(text, &node->params[i]);
        hlsl_print(text, " ");
        hlsl_variable(text, node, i);
        hlsl_print(text, " : %s", node->params[i].semantic);
        *first = false;
    }
}

static void hlsl_prototypes(struct message_log *text, const struct linking_graph *graph)
{
    const struct linking_node *node;
    uint32_t i, j;

    for (i = 0; i < graph->node_count; ++i)
    {
        node = graph->nodes[i];
        for (j = 0; node->type == NODE_CALL && j < i; ++j)
        {
            if (graph->nodes[j]->type == NODE_CALL && graph->nodes[j]->function == node->function)
                break;
        }
        if (node->type != NODE_CALL || j < i)
            continue;
        hlsl_type(text, &node->params[0]);
        hlsl_print(text, " %s(", node->function->name);
        for (j = 1; j < node->param_count; ++j)
        {
            hlsl_print(text, "%s%s ", j > 1 ? ", " : "", hlsl_direction(&node->params[j]));
            hlsl_type(text, &node->params[j]);
            hlsl_print(text, " %s", node->params[j].name ? node->params[j].name : "");
        }
        hlsl_print(text, ");\n");
    }
}

static void hlsl_call(struct message_log *text, const struct linking_graph *graph, const struct linking_node *node)
{
    uint32_t i;

    for (i = node->params[0].type == D3D_SVT_VOID; i < node->param_count; ++i)
    {
        hlsl_print(text, "    ");
        hlsl_type(text, &node->params[i]);
        hlsl_print(text, " ");
        hlsl_variable(text, node, i);
        hlsl_print(text, ";\n");
        hlsl_assignments(text, graph, node, i);
    }
    hlsl_print(text, "    ");
    if (node->params[0].type != D3D_SVT_VOID)
    {
        hlsl_variable(text, node, 0);
        hlsl_print(text, " = ");
    }
    hlsl_print(text, "%s::%s(", node->name_space, node->function->name);
    for (i = 1; i < node->param_count; ++i)
    {
        hlsl_print(text, "%s", i > 1 ? ", " : "");
        hlsl_variable(text, node, i);
    }
    hlsl_print(text, ");\n");
}

static HRESULT STDMETHODCALLTYPE graph_GenerateHlsl(ID3D11FunctionLinkingGraph *iface, UINT flags, ID3DBlob **buffer)
{
    struct linking_graph *graph = graph_from_iface(iface);
    struct message_log text = {0};
    bool first = true;
    HRESULT hr;
    uint32_t i;

    if (!buffer)
        return E_INVALIDARG;
    *buffer = NULL;

    hlsl_prototypes(&text, graph);
    hlsl_print(&text, "\nvoid main(");
    hlsl_signature(&text, graph->input, &first);
    hlsl_signature(&text, graph->output, &first);
    hlsl_print(&text, ")\n{\n");
    for (i = 0; i < graph->node_count; ++i)
    {
        if (graph->nodes[i]->type == NODE_CALL)
            hlsl_call(&text, graph, graph->nodes[i]);
    }
    for (i = 0; graph->output && i < graph->output->param_count; ++i)
        hlsl_assignments(&text, graph, graph->output, i);
    hlsl_print(&text, "}\n");

    hr = text.out_of_memory ? E_OUTOFMEMORY : log_to_blob(&text, buffer);
    free(text.text);
    return hr;
}

static const struct ID3D11FunctionLinkingGraphVtbl graph_vtbl =
{
    graph_QueryInterface,
    graph_AddRef,
    graph_Release,
    graph_CreateModuleInstance,
    graph_SetInputSignature,
    graph_SetOutputSignature,
    graph_CallFunction,
    graph_PassValue,
    graph_PassValueWithSwizzle,
    graph_GetLastError,
    graph_GenerateHlsl,
};

HRESULT WINAPI D3DCreateFunctionLinkingGraph(UINT flags, ID3D11FunctionLinkingGraph **out)
{
    struct linking_graph *graph;

    if (flags || !out)
        return E_INVALIDARG;
    if (!(graph = calloc(1, sizeof(*graph))))
        return E_OUTOFMEMORY;
    graph->ID3D11FunctionLinkingGraph_iface.lpVtbl = &graph_vtbl;
    graph->refcount = 1;
    *out = &graph->ID3D11FunctionLinkingGraph_iface;
    return S_OK;
}
