/*
 * PROJECT:     LiberNT D3D compiler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shader libraries, function linking graphs and the linker
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef D3DCOMPILER_SHADERLINK_H
#define D3DCOMPILER_SHADERLINK_H

#define COBJMACROS
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "d3dcompiler.h"
#include "d3d11shader.h"
#include <vkd3d_shader.h>

#define LINK_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

#define COM_ADDREF(iface)  ((iface)->lpVtbl->AddRef(iface))
#define COM_RELEASE(iface) ((iface)->lpVtbl->Release(iface))

#define LINK_SRV_SLOTS     128
#define LINK_SAMPLER_SLOTS 16
#define LINK_CB_SLOTS      15
#define LINK_UAV_SLOTS     64
#define LINK_SLOTS         128

#define LINK_ELEMENTS 16
#define LINK_NONE     (~0u)

/* In the order in which a shader declares them */
enum slot_kind { SLOT_CB, SLOT_SAMPLER, SLOT_SRV, SLOT_UAV, SLOT_KINDS };

struct buffer
{
    uint8_t *data;
    size_t size, capacity;
    bool failed;
};

struct message_log
{
    char *text;
    size_t length;
    bool failed, out_of_memory;
};

/* The twelve dwords that a library stores for each parameter */
struct parameter
{
    const char *name, *semantic;
    uint32_t type, class, rows, columns, interpolation, flags;
    uint32_t in_reg, in_comp, out_reg, out_comp;
};

struct library_function
{
    const char *name;
    const uint32_t *code;
    uint32_t code_count;
    const uint8_t *rdef;
    uint32_t rdef_size;
    uint32_t vs_legacy, ps_legacy;
    struct parameter *params;
    uint32_t param_count;
};

struct library_module
{
    ID3D11Module ID3D11Module_iface;
    LONG refcount;
    uint8_t *data;
    size_t size;
    struct library_function *functions;
    uint32_t function_count;
};

struct slot_binding
{
    uint32_t slot, offset;
    bool bound, as_uav;
};

struct linking_graph;

struct module_instance
{
    ID3D11ModuleInstance ID3D11ModuleInstance_iface;
    LONG refcount;
    struct library_module *module;
    struct linking_graph *graph;
    char *name_space;
    struct slot_binding slots[SLOT_KINDS][LINK_SLOTS];
};

struct passed_value
{
    uint32_t node, param, element;
};

enum node_type { NODE_INPUT, NODE_CALL, NODE_OUTPUT };

struct linking_node
{
    ID3D11LinkingNode ID3D11LinkingNode_iface;
    LONG refcount;
    struct linking_graph *graph;
    enum node_type type;
    uint32_t index;
    struct library_module *module;
    const struct library_function *function;
    char *name_space;
    struct parameter *params;
    uint32_t param_count;
    struct passed_value *values;
};

struct linking_graph
{
    ID3D11FunctionLinkingGraph ID3D11FunctionLinkingGraph_iface;
    LONG refcount;
    struct linking_node **nodes;
    uint32_t node_count, node_capacity;
    struct linking_node *input, *output;
    struct message_log log;
    bool instantiated;
};

struct clip_plane
{
    uint32_t slot, entry;
};

struct shader_linker
{
    ID3D11Linker ID3D11Linker_iface;
    LONG refcount;
    struct module_instance **libraries;
    size_t library_count, library_capacity;
    struct clip_plane *planes;
    size_t plane_count, plane_capacity;
    struct message_log log;
    bool has_entry;
};

/* A resource, sampler, view or constant buffer as RDEF lists it */
struct resource_binding
{
    const char *name;
    uint32_t type, return_type, dimension, samples, slot, count, flags;
};

void buffer_put(struct buffer *buffer, const void *data, size_t size);
void buffer_put_u32(struct buffer *buffer, uint32_t value);
uint32_t buffer_put_string(struct buffer *buffer, const char *string);
void buffer_set_u32(struct buffer *buffer, size_t offset, uint32_t value);

void log_message(struct message_log *log, const char *format, ...);
void log_error(struct message_log *log, const char *format, ...);
HRESULT log_to_blob(const struct message_log *log, ID3DBlob **blob);
bool array_grow(void **array, size_t *capacity, size_t count, size_t size);

uint32_t parameter_registers(const struct parameter *param);
uint32_t parameter_width(const struct parameter *param);
void parameter_locate(const struct parameter *param, uint32_t element, uint32_t *row, uint32_t *component);

bool function_get_binding(const struct library_function *function, uint32_t index, struct resource_binding *binding);
enum slot_kind binding_kind(const struct resource_binding *binding);

struct module_instance *instance_from_iface(ID3D11ModuleInstance *iface);
HRESULT instance_create(struct library_module *module, struct linking_graph *graph, const char *name_space,
        ID3D11ModuleInstance **out);
struct library_module *module_from_iface(ID3D11Module *iface);

HRESULT link_shader(struct shader_linker *linker, struct linking_graph *graph, bool pixel, uint32_t version,
        uint32_t legacy, const char *target, ID3DBlob **shader);

#endif
