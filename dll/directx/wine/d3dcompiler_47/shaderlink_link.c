/*
 * PROJECT:     LiberNT D3D compiler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shader linker: joins library functions into one shader
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shaderlink.h"

#define LINKER "ID3D11Linker::"

enum opcode
{
    OP_BREAK                = 0x02,
    OP_BREAKC               = 0x03,
    OP_CALL                 = 0x04,
    OP_CALLC                = 0x05,
    OP_DP4                  = 0x11,
    OP_ENDIF                = 0x15,
    OP_ENDLOOP              = 0x16,
    OP_ENDSWITCH            = 0x17,
    OP_IF                   = 0x1f,
    OP_LABEL                = 0x2c,
    OP_LOOP                 = 0x30,
    OP_CUSTOMDATA           = 0x35,
    OP_MOV                  = 0x36,
    OP_RET                  = 0x3e,
    OP_RETC                 = 0x3f,
    OP_SWITCH               = 0x4c,
    OP_DCL_FIRST            = 0x58,
    OP_DCL_RESOURCE         = 0x58,
    OP_DCL_CONSTANT_BUFFER  = 0x59,
    OP_DCL_SAMPLER          = 0x5a,
    OP_DCL_INPUT            = 0x5f,
    OP_DCL_INPUT_SGV        = 0x60,
    OP_DCL_INPUT_SIV        = 0x61,
    OP_DCL_INPUT_PS         = 0x62,
    OP_DCL_INPUT_PS_SGV     = 0x63,
    OP_DCL_INPUT_PS_SIV     = 0x64,
    OP_DCL_OUTPUT           = 0x65,
    OP_DCL_OUTPUT_SIV       = 0x67,
    OP_DCL_TEMPS            = 0x68,
    OP_DCL_INDEXABLE_TEMP   = 0x69,
    OP_DCL_GLOBAL_FLAGS     = 0x6a,
    OP_DCL_LAST             = 0x6a,
    OP_INTERFACE_CALL       = 0x78,
    OP_DCL5_FIRST           = 0x8f,
    OP_DCL_FUNCTION_BODY    = 0x90,
    OP_DCL_INTERFACE        = 0x92,
    OP_DCL_UAV_TYPED        = 0x9c,
    OP_DCL_UAV_RAW          = 0x9d,
    OP_DCL_UAV_STRUCTURED   = 0x9e,
    OP_DCL_RESOURCE_RAW     = 0xa1,
    OP_DCL_RESOURCE_STRUCTURED = 0xa2,
    OP_DCL5_LAST            = 0xa2,
};

enum register_type
{
    REG_TEMP        = 0x00,
    REG_INPUT       = 0x01,
    REG_OUTPUT      = 0x02,
    REG_INDEXABLE   = 0x03,
    REG_IMMEDIATE32 = 0x04,
    REG_IMMEDIATE64 = 0x05,
    REG_SAMPLER     = 0x06,
    REG_RESOURCE    = 0x07,
    REG_CB          = 0x08,
    REG_ICB         = 0x09,
    REG_LABEL       = 0x0a,
    REG_DEPTH       = 0x0c,
    REG_UAV         = 0x1e,
    REG_DEPTH_GE    = 0x26,
    REG_DEPTH_LE    = 0x27,
};

#define TOKEN_OPCODE(token)       ((token) & 0x7ff)
#define TOKEN_LENGTH(token)       ((token) >> 24 & 0x7f)
#define TOKEN_EXTENDED            0x80000000u
#define OPERAND_COMPONENTS(token) ((token) & 3)
#define OPERAND_MODE(token)       ((token) >> 2 & 3)
#define OPERAND_TYPE(token)       ((token) >> 12 & 0xff)
#define OPERAND_DIMENSION(token)  ((token) >> 20 & 3)
#define OPERAND_INDEX(token, i)   ((token) >> (22 + 3 * (i)) & 7)

#define OPERAND(type, dimension)      (2u | (uint32_t)(type) << 12 | (uint32_t)(dimension) << 20)
#define OPERAND_MASK(mask)            ((uint32_t)(mask) << 4)
#define OPERAND_SWIZZLE(swizzle)      (1u << 2 | (uint32_t)(swizzle) << 4)
#define IDENTITY_SWIZZLE              0xe4u

#define TEST_NONZERO            0x40000u

#define GLOBAL_FLAG_REFACTORING 0x0800u
#define CB_DYNAMIC_INDEXED      0x0800u

#define ICB_CLASS          3
#define SIGNATURE_ELEMENTS 64
#define MAX_REGISTERS      0x1000u
#define MAX_CLIP_PLANES    8

struct component
{
    uint32_t type, reg, comp;
    bool set;
};

struct input_register
{
    struct component comps[4];
    bool used, copied;
    uint32_t copy;
};

struct declaration
{
    enum slot_kind kind;
    uint32_t slot, words[6], count;
};

struct call_state
{
    const struct linking_node *node;
    const struct module_instance *instance;
    const struct library_function *function;
    uint32_t outputs, icb;
    bool returns_early;
};

struct signature_element
{
    char name[64];
    uint32_t index, sysval, type, reg, mask, interpolation, register_type;
    bool generated, is_sysval;
};

struct emitter
{
    struct shader_linker *linker;
    struct linking_graph *graph;
    struct message_log *log;
    const char *target;
    bool pixel;
    uint32_t version;

    struct call_state *calls;
    uint32_t call_count;
    struct buffer body, icb;
    struct declaration *declarations;
    size_t declaration_count, declaration_capacity;

    struct signature_element inputs[SIGNATURE_ELEMENTS], outputs[SIGNATURE_ELEMENTS];
    uint32_t input_count, output_count;
    struct parameter *input_params, *output_params;

    uint32_t flags_or, flags_and;
    uint32_t locals, temps;
    uint32_t indexable_size[64], indexable_comps[64], indexable_count;
    uint32_t statistics[37];
    bool out_of_memory;
};

struct system_value
{
    const char *name;
    uint32_t value, register_type;
    bool ps_input, ps_output, vs_input, vs_output, generated;
};

static const struct system_value system_values[] =
{
    {"SV_Position",               1,  REG_INPUT,    true,  false, false, true,  false},
    {"SV_ClipDistance",           2,  REG_INPUT,    true,  false, false, true,  false},
    {"SV_CullDistance",           3,  REG_INPUT,    true,  false, false, true,  false},
    {"SV_RenderTargetArrayIndex", 4,  REG_INPUT,    true,  false, false, true,  false},
    {"SV_ViewportArrayIndex",     5,  REG_INPUT,    true,  false, false, true,  false},
    {"SV_VertexID",               6,  REG_INPUT,    false, false, true,  false, true},
    {"SV_PrimitiveID",            7,  REG_INPUT,    true,  false, false, false, true},
    {"SV_InstanceID",             8,  REG_INPUT,    false, false, true,  false, true},
    {"SV_IsFrontFace",            9,  REG_INPUT,    true,  false, false, false, true},
    {"SV_SampleIndex",            10, REG_INPUT,    true,  false, false, false, true},
    {"SV_Target",                 64, REG_OUTPUT,   false, true,  false, false, false},
    {"SV_Depth",                  65, REG_DEPTH,    false, true,  false, false, false},
    {"SV_DepthGreaterEqual",      67, REG_DEPTH_GE, false, true,  false, false, false},
    {"SV_DepthLessEqual",         68, REG_DEPTH_LE, false, true,  false, false, false},
    /* TODO: SV_Coverage, SV_InnerCoverage and SV_StencilRef live in registers of their own and are refused */
};

static bool is_declaration(uint32_t opcode)
{
    return (opcode >= OP_DCL_FIRST && opcode <= OP_DCL_LAST) || (opcode >= OP_DCL5_FIRST && opcode <= OP_DCL5_LAST);
}

static void emit_mov(struct emitter *emitter, struct buffer *out, uint32_t type, uint32_t reg, uint32_t mask,
        const struct component source[4])
{
    uint32_t swizzle = 0, first = 0, i;
    bool scalar = type != REG_TEMP && type != REG_OUTPUT && type != REG_INDEXABLE;

    while (!(mask & 1u << first))
        ++first;
    for (i = 0; i < 4; ++i)
        swizzle |= source[mask & 1u << i ? i : first].comp << 2 * i;

    buffer_put_u32(out, OP_MOV | (scalar ? 4u : type == REG_INDEXABLE ? 6u : 5u) << 24);
    if (scalar)
    {
        buffer_put_u32(out, 1u | type << 12);
        buffer_put_u32(out, (OPERAND(source[first].type, 1)) | 2u << 2 | source[first].comp << 4);
    }
    else
    {
        buffer_put_u32(out, OPERAND(type, type == REG_INDEXABLE ? 2 : 1) | OPERAND_MASK(mask));
        if (type == REG_INDEXABLE)
            buffer_put_u32(out, reg >> 16);
        buffer_put_u32(out, reg & 0xffff);
        buffer_put_u32(out, OPERAND(source[first].type, 1) | OPERAND_SWIZZLE(swizzle));
    }
    buffer_put_u32(out, source[first].reg);
    ++emitter->statistics[0];
    ++emitter->statistics[19];
}

static void emit_zero(struct emitter *emitter, struct buffer *out, uint32_t type, uint32_t reg)
{
    uint32_t i;

    buffer_put_u32(out, OP_MOV | (type == REG_INDEXABLE ? 9u : 8u) << 24);
    buffer_put_u32(out, OPERAND(type, type == REG_INDEXABLE ? 2 : 1) | OPERAND_MASK(0xf));
    if (type == REG_INDEXABLE)
        buffer_put_u32(out, reg >> 16);
    buffer_put_u32(out, reg & 0xffff);
    buffer_put_u32(out, OPERAND(REG_IMMEDIATE32, 0));
    for (i = 0; i < 4; ++i)
        buffer_put_u32(out, 0);
    ++emitter->statistics[0];
    ++emitter->statistics[19];
}

static void emit_register(struct emitter *emitter, struct buffer *out, uint32_t type, uint32_t reg,
        const struct component source[4])
{
    uint32_t mask, done = 0, i, j;

    for (i = 0; i < 4; ++i)
    {
        if ((done & 1u << i) || !source[i].set)
            continue;
        for (mask = 0, j = i; j < 4; ++j)
        {
            if (source[j].set && source[j].type == source[i].type && source[j].reg == source[i].reg)
                mask |= 1u << j;
        }
        emit_mov(emitter, out, type, reg, mask, source);
        done |= mask;
    }
}

static struct component resolve_value(const struct emitter *emitter, const struct passed_value *value)
{
    struct component component = {0};
    const struct linking_node *node;
    const struct parameter *param;
    uint32_t row, comp, i;

    if (value->node == LINK_NONE)
        return component;
    node = emitter->graph->nodes[value->node];
    component.set = true;
    if (node->type == NODE_INPUT)
    {
        param = &emitter->input_params[value->param];
        parameter_locate(param, value->element, &row, &comp);
        component.type = REG_INPUT;
        component.reg = param->in_reg + row;
        component.comp = param->in_comp + comp;
        return component;
    }
    for (i = 0; emitter->calls[i].node != node; ++i)
        ;
    param = &emitter->calls[i].function->params[value->param];
    parameter_locate(param, value->element, &row, &comp);
    component.type = REG_TEMP;
    component.reg = emitter->calls[i].outputs + param->out_reg + row;
    component.comp = param->out_comp + comp;
    return component;
}

/* Walks over the tokens of one library function */
struct function_state
{
    struct emitter *emitter;
    struct call_state *call;
    const uint32_t *code;
    uint32_t count;
    struct input_register *inputs;
    uint32_t input_count, input_array;
    bool input_indexed, valid;
};

static bool skip_operand(struct function_state *state, uint32_t *position, uint32_t end)
{
    uint32_t token, extended, i, words = 0;

    if (*position >= end)
        return false;
    token = extended = state->code[(*position)++];
    while (extended & TOKEN_EXTENDED)
    {
        if (*position >= end)
            return false;
        extended = state->code[(*position)++];
    }
    if (OPERAND_COMPONENTS(token) == 3)
        return false;
    if (OPERAND_TYPE(token) == REG_IMMEDIATE32)
        words = OPERAND_COMPONENTS(token) == 1 ? 1 : 4;
    else if (OPERAND_TYPE(token) == REG_IMMEDIATE64)
        words = OPERAND_COMPONENTS(token) == 1 ? 2 : 4;
    for (i = 0; i < OPERAND_DIMENSION(token); ++i)
    {
        uint32_t representation = OPERAND_INDEX(token, i);

        if (representation == 1 || representation > 3)
            return false;
        if (representation != 2)
        {
            if (*position >= end)
                return false;
            ++*position;
        }
        if (representation >= 2 && !skip_operand(state, position, end))
            return false;
    }
    if (words > end - *position)
        return false;
    *position += words;
    return true;
}

static uint32_t instruction_length(const struct function_state *state, uint32_t position)
{
    uint32_t token = state->code[position], length;

    if (TOKEN_OPCODE(token) == OP_CUSTOMDATA)
        length = position + 1 < state->count ? state->code[position + 1] : 0;
    else
        length = TOKEN_LENGTH(token);
    if (!length || length > state->count - position)
        return 0;
    return length;
}

static uint32_t operands_start(const struct function_state *state, uint32_t position, uint32_t end)
{
    uint32_t token = state->code[position++];

    while ((token & TOKEN_EXTENDED) && position < end)
        token = state->code[position++];
    return position;
}

static void mark_inputs(struct function_state *state, uint32_t position, uint32_t end)
{
    uint32_t start, token, i;

    while (position < end)
    {
        start = position;
        token = state->code[start];
        if (!skip_operand(state, &position, end))
        {
            state->valid = false;
            return;
        }
        while (state->code[start++] & TOKEN_EXTENDED)
            ;
        if (OPERAND_TYPE(token) == REG_INPUT)
        {
            if (OPERAND_DIMENSION(token) != 1)
                state->valid = false;
            else if (OPERAND_INDEX(token, 0) != 0)
                state->input_indexed = true;
            else if (state->code[start] >= state->input_count)
                state->valid = false;
            else
                state->inputs[state->code[start]].used = true;
        }
        for (i = 0; i < OPERAND_DIMENSION(token); ++i)
        {
            if (OPERAND_INDEX(token, i) != 2)
                ++start;
            if (OPERAND_INDEX(token, i) >= 2)
            {
                uint32_t relative = start;

                skip_operand(state, &start, end);
                mark_inputs(state, relative, start);
            }
        }
    }
}

static bool remap_slot(const struct function_state *state, enum slot_kind kind, uint32_t slot,
        struct slot_binding *binding)
{
    if (slot >= LINK_SLOTS || !state->call->instance->slots[kind][slot].bound)
        return false;
    *binding = state->call->instance->slots[kind][slot];
    return true;
}

static void rewrite_operand(struct function_state *state, uint32_t *position, uint32_t end, struct buffer *out)
{
    uint32_t token, type, dimension, index[3] = {0}, relative[3] = {0}, shift[3] = {0}, extended_start, extended_end;
    uint32_t i, words = 0, immediate, scratch;
    struct emitter *emitter = state->emitter;
    struct slot_binding binding;

    extended_start = *position + 1;
    token = state->code[(*position)++];
    for (i = token; i & TOKEN_EXTENDED; )
        i = state->code[(*position)++];
    extended_end = *position;
    type = OPERAND_TYPE(token);
    dimension = OPERAND_DIMENSION(token);

    for (i = 0; i < dimension; ++i)
    {
        uint32_t representation = OPERAND_INDEX(token, i);

        if (representation != 2)
            index[i] = state->code[(*position)++];
        if (representation >= 2)
        {
            relative[i] = *position;
            skip_operand(state, position, end);
        }
    }
    immediate = *position;

    switch (type)
    {
        case REG_TEMP:
            shift[0] = emitter->locals;
            break;

        case REG_OUTPUT:
            token = (token & ~(0xffu << 12)) | REG_TEMP << 12;
            shift[0] = state->call->outputs;
            break;

        case REG_INPUT:
        {
            const struct input_register *input;
            const struct component *comps;
            uint32_t select = 0, source;

            if (state->input_indexed)
            {
                token = (token & ~(0xffu << 12 | 3u << 20 | 0x3fu << 22)) | REG_INDEXABLE << 12 | 2u << 20
                        | OPERAND_INDEX(token, 0) << 25;
                index[1] = index[0];
                relative[1] = relative[0];
                index[0] = state->input_array;
                relative[0] = 0;
                dimension = 2;
                break;
            }
            input = &state->inputs[index[0]];
            token &= ~(0xffu << 12);
            if (input->copied)
            {
                index[0] = input->copy;
                break;
            }
            comps = input->comps;
            for (source = 0; source < 3 && !comps[source].set; ++source)
                ;
            token |= comps[source].type << 12;
            index[0] = comps[source].reg;
            if (OPERAND_MODE(token) == 1)
            {
                for (i = 0; i < 4; ++i)
                {
                    uint32_t wanted = token >> (4 + 2 * i) & 3;

                    select |= comps[comps[wanted].set ? wanted : source].comp << 2 * i;
                }
                token = (token & ~(0xffu << 4)) | select << 4;
            }
            else if (OPERAND_MODE(token) == 2)
            {
                uint32_t wanted = token >> 4 & 3;

                token = (token & ~(3u << 4)) | comps[comps[wanted].set ? wanted : source].comp << 4;
            }
            break;
        }

        case REG_ICB:
            shift[0] = state->call->icb;
            break;

        case REG_SAMPLER:
            if (remap_slot(state, SLOT_SAMPLER, index[0], &binding))
                index[0] = binding.slot;
            break;

        case REG_RESOURCE:
            if (remap_slot(state, SLOT_SRV, index[0], &binding))
            {
                index[0] = binding.slot;
                if (binding.as_uav)
                    token = (token & ~(0xffu << 12)) | REG_UAV << 12;
            }
            break;

        case REG_UAV:
            if (remap_slot(state, SLOT_UAV, index[0], &binding))
                index[0] = binding.slot;
            break;

        case REG_CB:
            if (remap_slot(state, SLOT_CB, index[0], &binding))
            {
                index[0] = binding.slot;
                shift[1] = binding.offset / 16;
            }
            break;

        case REG_IMMEDIATE32:
            words = OPERAND_COMPONENTS(token) == 1 ? 1 : 4;
            break;

        case REG_IMMEDIATE64:
            words = OPERAND_COMPONENTS(token) == 1 ? 2 : 4;
            break;
    }

    for (i = 0; i < dimension; ++i)
    {
        index[i] += shift[i];
        if (relative[i] && shift[i])
            token = (token & ~(7u << (22 + 3 * i))) | 3u << (22 + 3 * i);
    }

    buffer_put_u32(out, token);
    buffer_put(out, &state->code[extended_start], (extended_end - extended_start) * sizeof(token));
    for (i = 0; i < dimension; ++i)
    {
        if (OPERAND_INDEX(token, i) != 2)
            buffer_put_u32(out, index[i]);
        if (relative[i])
        {
            scratch = relative[i];
            rewrite_operand(state, &scratch, end, out);
        }
    }
    buffer_put(out, &state->code[immediate], words * sizeof(token));
    *position += words;
}

static void count_instruction(struct emitter *emitter, uint32_t opcode)
{
    static const uint8_t float_ops[] = {0x00, 0x0e, 0x0f, 0x10, 0x11, 0x18, 0x19, 0x1a, 0x1d, 0x2f, 0x31, 0x32, 0x33,
            0x34, 0x38, 0x39, 0x40, 0x41, 0x42, 0x43, 0x44, 0x4b, 0x4d};
    static const uint8_t int_ops[] = {0x1e, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28};
    static const uint8_t uint_ops[] = {0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54};
    static const uint8_t bit_ops[] = {0x01, 0x29, 0x2a, 0x3b, 0x3c, 0x55, 0x57};
    static const uint8_t branch_ops[] = {0x03, 0x05, 0x08, 0x1f, 0x3f, 0x4c};

    ++emitter->statistics[0];
    if (opcode > 0xff)
        return;
    if (memchr(float_ops, opcode, sizeof(float_ops)))
        ++emitter->statistics[4];
    else if (memchr(int_ops, opcode, sizeof(int_ops)))
        ++emitter->statistics[5];
    else if (memchr(uint_ops, opcode, sizeof(uint_ops)))
        ++emitter->statistics[6];
    else if (memchr(bit_ops, opcode, sizeof(bit_ops)))
        ++emitter->statistics[22];
    else if (memchr(branch_ops, opcode, sizeof(branch_ops)))
        ++emitter->statistics[8];
    else if (opcode == 0x45 || opcode == 0x48)
        ++emitter->statistics[14];
    else if (opcode == 0x2d || opcode == 0x2e)
        ++emitter->statistics[15];
    else if (opcode == 0x46 || opcode == 0x47)
        ++emitter->statistics[16];
    else if (opcode == 0x4a)
        ++emitter->statistics[17];
    else if (opcode == 0x49)
        ++emitter->statistics[18];
    else if (opcode == OP_MOV)
        ++emitter->statistics[19];
    else if (opcode == 0x37)
        ++emitter->statistics[20];
    else if (opcode == 0x1b || opcode == 0x1c || opcode == 0x2b || opcode == 0x56)
        ++emitter->statistics[21];
}

static void add_declaration(struct emitter *emitter, const struct declaration *declaration)
{
    struct declaration *known;
    size_t i;

    for (i = 0; i < emitter->declaration_count; ++i)
    {
        known = &emitter->declarations[i];
        if (known->kind < declaration->kind || (known->kind == declaration->kind && known->slot < declaration->slot))
            continue;
        if (known->kind > declaration->kind || known->slot > declaration->slot)
            break;
        if (known->kind == SLOT_CB)
        {
            if (known->words[3] < declaration->words[3])
                known->words[3] = declaration->words[3];
            known->words[0] |= declaration->words[0] & CB_DYNAMIC_INDEXED;
        }
        return;
    }
    if (!array_grow((void **)&emitter->declarations, &emitter->declaration_capacity, emitter->declaration_count + 1,
            sizeof(*emitter->declarations)))
    {
        emitter->out_of_memory = true;
        return;
    }
    memmove(&emitter->declarations[i + 1], &emitter->declarations[i],
            (emitter->declaration_count - i) * sizeof(*declaration));
    emitter->declarations[i] = *declaration;
    ++emitter->declaration_count;
}

static void bad_slot(struct function_state *state, enum slot_kind kind, uint32_t slot)
{
    static const struct { uint32_t code; const char *name; } names[SLOT_KINDS] =
            {{9210, "cbuffer"}, {9207, "sampler"}, {9208, "resource"}, {9208, "UAV"}};
    const struct linking_node *node = state->call->node;

    if (kind == SLOT_CB)
    {
        log_error(state->emitter->log, "error X9210: " LINKER "Link: remapping has not been specified for cbuffer slot %u "
                "in function '%s::%s'", slot, node->name_space, node->function->name);
        return;
    }
    log_error(state->emitter->log, "error X%u: " LINKER "Link: illegal remapping specified for %s slot range [%u, %u] "
            "in function '%s::%s'", names[kind].code, names[kind].name, slot, slot, node->name_space,
            node->function->name);
}

static void scan_slot(struct function_state *state, uint32_t position, uint32_t length, enum slot_kind kind)
{
    struct declaration declaration = {kind};
    struct slot_binding binding;
    uint32_t i;

    if (length < 3 || length > ARRAY_SIZE(declaration.words) || OPERAND_INDEX(state->code[position + 1], 0) != 0
            || OPERAND_DIMENSION(state->code[position + 1]) != (kind == SLOT_CB ? 2 : 1) || (kind == SLOT_CB && length != 4))
    {
        state->valid = false;
        return;
    }
    for (i = 0; i < length; ++i)
        declaration.words[i] = state->code[position + i];
    declaration.count = length;

    if (!remap_slot(state, kind, declaration.words[2], &binding))
    {
        bad_slot(state, kind, declaration.words[2]);
        return;
    }
    declaration.slot = declaration.words[2] = binding.slot;
    if (kind == SLOT_CB)
        declaration.words[3] += binding.offset / 16;
    if (binding.as_uav)
    {
        uint32_t opcode = TOKEN_OPCODE(declaration.words[0]);

        if (opcode == OP_DCL_RESOURCE)
        {
            bad_slot(state, kind, state->code[position + 2]);
            return;
        }
        declaration.kind = SLOT_UAV;
        declaration.words[0] = (declaration.words[0] & ~0x7ffu)
                | (opcode == OP_DCL_RESOURCE_RAW ? OP_DCL_UAV_RAW : OP_DCL_UAV_STRUCTURED);
        declaration.words[1] = (declaration.words[1] & ~(0xffu << 12)) | REG_UAV << 12;
    }
    add_declaration(state->emitter, &declaration);
}

/* Reads the declarations of a function, finds its size and the inputs that its code reads */
static void scan_function(struct function_state *state)
{
    struct emitter *emitter = state->emitter;
    uint32_t position, length, opcode, token, returns = 0, last = 0, flags = 0;

    state->call->icb = LINK_NONE;
    for (position = 2; position < state->count && state->valid && !emitter->log->failed; position += length)
    {
        token = state->code[position];
        opcode = TOKEN_OPCODE(token);
        if (!(length = instruction_length(state, position)))
        {
            state->valid = false;
            return;
        }
        last = opcode;
        switch (opcode)
        {
            case OP_CUSTOMDATA:
                if (token >> 11 != ICB_CLASS)
                    break;
                if (length < 2 || (length - 2) % 4 || state->call->icb != LINK_NONE)
                {
                    state->valid = false;
                    break;
                }
                state->call->icb = emitter->icb.size / 16;
                buffer_put(&emitter->icb, &state->code[position + 2], (length - 2) * sizeof(token));
                break;

            case OP_DCL_GLOBAL_FLAGS:
                flags = token & 0x00fff800;
                break;

            case OP_DCL_CONSTANT_BUFFER:
                scan_slot(state, position, length, SLOT_CB);
                break;

            case OP_DCL_SAMPLER:
                scan_slot(state, position, length, SLOT_SAMPLER);
                break;

            case OP_DCL_RESOURCE:
            case OP_DCL_RESOURCE_RAW:
            case OP_DCL_RESOURCE_STRUCTURED:
                scan_slot(state, position, length, SLOT_SRV);
                break;

            case OP_DCL_UAV_TYPED:
            case OP_DCL_UAV_RAW:
            case OP_DCL_UAV_STRUCTURED:
                scan_slot(state, position, length, SLOT_UAV);
                break;

            case OP_DCL_TEMPS:
                if (length != 2 || state->code[position + 1] > MAX_REGISTERS)
                    state->valid = false;
                else if (emitter->temps < emitter->locals + state->code[position + 1])
                    emitter->temps = emitter->locals + state->code[position + 1];
                break;

            case OP_DCL_INDEXABLE_TEMP:
                if (length != 4 || state->code[position + 1] >= ARRAY_SIZE(emitter->indexable_size)
                        || state->code[position + 2] > MAX_REGISTERS)
                {
                    state->valid = false;
                    break;
                }
                token = state->code[position + 1];
                if (emitter->indexable_count <= token)
                    emitter->indexable_count = token + 1;
                if (emitter->indexable_size[token] < state->code[position + 2])
                    emitter->indexable_size[token] = state->code[position + 2];
                if (emitter->indexable_comps[token] < state->code[position + 3])
                    emitter->indexable_comps[token] = state->code[position + 3];
                break;

            case OP_CALL:
            case OP_CALLC:
            case OP_LABEL:
            case OP_INTERFACE_CALL:
            case OP_DCL_FUNCTION_BODY:
            case OP_DCL_FUNCTION_BODY + 1:
            case OP_DCL_INTERFACE:
                state->valid = false;
                break;

            default:
                if (is_declaration(opcode))
                    break;
                returns += opcode == OP_RET || opcode == OP_RETC;
                mark_inputs(state, operands_start(state, position, position + length), position + length);
        }
    }
    if (last != OP_RET && !emitter->log->failed)
        state->valid = false;
    state->call->returns_early = returns > 1;
    emitter->flags_or |= flags;
    emitter->flags_and &= flags;
}

static void gather_inputs(struct function_state *state)
{
    const struct linking_node *node = state->call->node;
    uint32_t i, element, row, comp;

    for (i = 0; i < node->param_count; ++i)
    {
        const struct parameter *param = &state->call->function->params[i];

        if (!(param->flags & D3D_PF_IN))
            continue;
        for (element = 0; element < param->rows * 4; ++element)
        {
            if (element % 4 >= param->columns)
                continue;
            parameter_locate(param, element, &row, &comp);
            state->inputs[param->in_reg + row].comps[param->in_comp + comp] =
                    resolve_value(state->emitter, &node->values[i * LINK_ELEMENTS + element]);
        }
    }
}

/* Puts the values of a call where its code can read them with one operand per register */
static void prepare_inputs(struct function_state *state)
{
    struct emitter *emitter = state->emitter;
    uint32_t i, j, first, next = emitter->temps;
    struct input_register *input;
    bool direct;

    if (state->input_indexed)
    {
        if (emitter->indexable_count >= ARRAY_SIZE(emitter->indexable_size))
        {
            state->valid = false;
            return;
        }
        state->input_array = emitter->indexable_count++;
        emitter->indexable_size[state->input_array] = state->input_count;
        emitter->indexable_comps[state->input_array] = 4;
    }

    for (i = 0; i < state->input_count; ++i)
    {
        input = &state->inputs[i];
        if (state->input_indexed)
        {
            emit_zero(emitter, &emitter->body, REG_INDEXABLE, state->input_array << 16 | i);
            emit_register(emitter, &emitter->body, REG_INDEXABLE, state->input_array << 16 | i, input->comps);
            continue;
        }
        if (!input->used)
            continue;
        for (first = LINK_NONE, direct = true, j = 0; j < 4; ++j)
        {
            if (!input->comps[j].set)
                continue;
            if (first == LINK_NONE)
                first = j;
            else if (input->comps[j].type != input->comps[first].type || input->comps[j].reg != input->comps[first].reg)
                direct = false;
        }
        if (first != LINK_NONE && direct)
            continue;
        input->copied = true;
        input->copy = next++;
        if (first == LINK_NONE)
            emit_zero(emitter, &emitter->body, REG_TEMP, input->copy);
        else
            emit_register(emitter, &emitter->body, REG_TEMP, input->copy, input->comps);
    }
    emitter->temps = next;
}

static void emit_flag(struct emitter *emitter, uint32_t flag, uint32_t value)
{
    const uint32_t words[] = {OP_MOV | 5u << 24, OPERAND(REG_TEMP, 1) | OPERAND_MASK(1), flag, 1u | REG_IMMEDIATE32 << 12,
            value};

    buffer_put(&emitter->body, words, sizeof(words));
    count_instruction(emitter, OP_MOV);
}

static void emit_break_on_flag(struct emitter *emitter, uint32_t flag)
{
    const uint32_t words[] = {OP_BREAKC | TEST_NONZERO | 3u << 24, OPERAND(REG_TEMP, 1) | 2u << 2, flag};

    buffer_put(&emitter->body, words, sizeof(words));
    count_instruction(emitter, OP_BREAKC);
}

static void emit_plain(struct emitter *emitter, uint32_t opcode)
{
    buffer_put_u32(&emitter->body, opcode | 1u << 24);
    count_instruction(emitter, opcode);
}

static void emit_instruction(struct function_state *state, uint32_t position, uint32_t length, uint32_t token)
{
    struct buffer *out = &state->emitter->body;
    uint32_t end = position + length, start = operands_start(state, position, end);
    size_t header = out->size;

    count_instruction(state->emitter, TOKEN_OPCODE(token));
    buffer_put_u32(out, token);
    buffer_put(out, &state->code[position + 1], (start - position - 1) * sizeof(token));
    while (start < end)
        rewrite_operand(state, &start, end, out);
    buffer_set_u32(out, header, (token & ~(0x7fu << 24)) | (uint32_t)((out->size - header) / sizeof(token)) << 24);
}

/* A function that returns early becomes a loop that runs once. A return breaks out of it, and out of the loops and switches
 * of the function itself with the help of a flag. */
static void emit_function(struct function_state *state)
{
    uint32_t position, length, opcode, token, flag, depth = 0, returns = 0;
    struct emitter *emitter = state->emitter;
    bool early = state->call->returns_early;

    flag = emitter->temps;
    if (early)
    {
        ++emitter->temps;
        emit_flag(emitter, flag, 0);
        emit_plain(emitter, OP_LOOP);
    }
    for (position = 2; position < state->count; position += length)
    {
        token = state->code[position];
        opcode = TOKEN_OPCODE(token);
        length = instruction_length(state, position);
        if (opcode == OP_CUSTOMDATA || is_declaration(opcode))
            continue;
        if (opcode == OP_RET)
        {
            if (!early)
                break;
            if (depth)
            {
                emit_flag(emitter, flag, ~0u);
                returns = depth;
            }
            emit_plain(emitter, OP_BREAK);
            continue;
        }
        if (opcode == OP_RETC && !depth)
        {
            emit_instruction(state, position, length, (token & ~0x7ffu) | OP_BREAKC);
            continue;
        }
        if (opcode == OP_RETC)
        {
            emit_instruction(state, position, length, (token & ~0x7ffu) | OP_IF);
            emit_flag(emitter, flag, ~0u);
            returns = depth;
            emit_plain(emitter, OP_BREAK);
            emit_plain(emitter, OP_ENDIF);
            continue;
        }

        emit_instruction(state, position, length, token);
        if (opcode == OP_LOOP || opcode == OP_SWITCH)
        {
            ++depth;
        }
        else if ((opcode == OP_ENDLOOP || opcode == OP_ENDSWITCH) && depth--)
        {
            if (returns <= depth)
                continue;
            returns = depth;
            emit_break_on_flag(emitter, flag);
        }
    }
    if (early)
        emit_plain(emitter, OP_ENDLOOP);
}

static HRESULT emit_call(struct emitter *emitter, struct call_state *call)
{
    const struct library_function *function = call->function;
    struct function_state state = {emitter, call};
    uint32_t i, registers, temps;

    state.valid = true;
    state.code = function->code;
    state.count = function->code_count;
    for (i = 0; i < function->param_count; ++i)
    {
        registers = function->params[i].in_reg + parameter_registers(&function->params[i]);
        if ((function->params[i].flags & D3D_PF_IN) && registers > state.input_count)
            state.input_count = registers;
    }
    if (!(state.inputs = calloc(state.input_count ? state.input_count : 1, sizeof(*state.inputs))))
        return E_OUTOFMEMORY;

    temps = emitter->temps;
    emitter->temps = emitter->locals;
    gather_inputs(&state);
    scan_function(&state);
    if (state.valid && !emitter->log->failed)
        prepare_inputs(&state);
    if (state.valid && !emitter->log->failed)
        emit_function(&state);
    if (emitter->temps < temps)
        emitter->temps = temps;
    free(state.inputs);

    if (!state.valid)
        return E_FAIL;
    return S_OK;
}

static const struct system_value *find_system_value(const struct emitter *emitter, const char *name, size_t length,
        bool input)
{
    const struct system_value *value;
    size_t i;

    for (i = 0; i < ARRAY_SIZE(system_values); ++i)
    {
        value = &system_values[i];
        if (strlen(value->name) != length || _strnicmp(value->name, name, length))
            continue;
        if (emitter->pixel ? (input ? value->ps_input : value->ps_output) : (input ? value->vs_input : value->vs_output))
            return value;
    }
    return NULL;
}

static uint32_t signature_group(const struct signature_element *element)
{
    if (!element->is_sysval)
        return 0;
    if (element->sysval == 9 || element->sysval == 10)
        return 9;
    return element->sysval;
}

static uint32_t pack_register(const struct signature_element *elements, uint32_t count, uint32_t interpolation,
        uint32_t group, uint32_t width, uint32_t *comp)
{
    uint32_t reg, i, used, registers = 0;
    bool fits;

    for (i = 0; i < count; ++i)
    {
        if (elements[i].reg != LINK_NONE && elements[i].reg >= registers)
            registers = elements[i].reg + 1;
    }
    for (reg = 0; reg < registers; ++reg)
    {
        for (used = 0, fits = true, i = 0; i < count; ++i)
        {
            if (elements[i].reg != reg)
                continue;
            used |= elements[i].mask;
            fits &= elements[i].interpolation == interpolation && signature_group(&elements[i]) == group;
        }
        for (i = 0; fits && i + width <= 4; ++i)
        {
            if (!(used >> i))
            {
                *comp = i;
                return reg;
            }
        }
    }
    *comp = 0;
    return registers;
}

static HRESULT build_signature(struct emitter *emitter, bool input)
{
    const struct linking_node *node = input ? emitter->graph->input : emitter->graph->output;
    struct signature_element *elements = input ? emitter->inputs : emitter->outputs, *element;
    uint32_t *count = input ? &emitter->input_count : &emitter->output_count;
    uint32_t i, row, rows, width, reg, comp, interpolation, group;
    const struct system_value *value;
    struct parameter *params, *param;
    bool packed = input == emitter->pixel;
    size_t length, base;

    if (!node)
        return S_OK;
    if (!(params = malloc((node->param_count + 1) * sizeof(*params))))
        return E_OUTOFMEMORY;
    memcpy(params, node->params, node->param_count * sizeof(*params));
    if (input)
        emitter->input_params = params;
    else
        emitter->output_params = params;

    for (i = 0; i < node->param_count; ++i)
    {
        param = &params[i];
        base = length = strlen(param->semantic);
        while (base && param->semantic[base - 1] >= '0' && param->semantic[base - 1] <= '9')
            --base;

        value = find_system_value(emitter, param->semantic, base, input);
        if (!value && ((length >= 3 && !_strnicmp(param->semantic, "SV_", 3)) || (emitter->pixel && !input)))
        {
            log_error(emitter->log, "error X9213: " LINKER "Link: invalid %s SV_ semantic '%s' for shader target '%s'",
                    input ? "input" : "output", param->semantic, emitter->target);
            return E_FAIL;
        }

        rows = parameter_registers(param);
        width = parameter_width(param);
        if (rows > SIGNATURE_ELEMENTS - *count || base >= sizeof(element->name))
            return E_FAIL;

        interpolation = param->interpolation;
        if (emitter->pixel && input && !interpolation)
        {
            if (value && value->value == 1)
                interpolation = D3D_INTERPOLATION_LINEAR_NOPERSPECTIVE;
            else
                interpolation = param->type == D3D_SVT_FLOAT ? D3D_INTERPOLATION_LINEAR : D3D_INTERPOLATION_CONSTANT;
        }
        group = !value ? 0 : value->value == 9 || value->value == 10 ? 9 : value->value;

        comp = 0;
        if (emitter->pixel && !input)
            reg = value->register_type == REG_OUTPUT ? (uint32_t)atoi(param->semantic + base) : LINK_NONE;
        else
            reg = pack_register(elements, *count, interpolation, group, packed && rows == 1 ? width : 5, &comp);
        if (reg != LINK_NONE && reg >= 32)
            return E_FAIL;

        param->in_reg = param->out_reg = reg;
        param->in_comp = param->out_comp = comp;
        for (row = 0; row < rows; ++row)
        {
            element = &elements[(*count)++];
            memcpy(element->name, value ? value->name : param->semantic, base);
            element->name[base] = 0;
            element->index = atoi(param->semantic + base) + row;
            element->is_sysval = value != NULL;
            element->generated = value && value->generated;
            element->sysval = value ? value->value : 0;
            element->register_type = value && !input && value->register_type != REG_INPUT ? value->register_type
                    : input ? REG_INPUT : REG_OUTPUT;
            element->type = param->type == D3D_SVT_FLOAT ? 3 : param->type == D3D_SVT_INT ? 2 : 1;
            element->reg = reg == LINK_NONE ? reg : reg + row;
            element->mask = ((1u << width) - 1) << comp;
            element->interpolation = interpolation;
        }
    }
    return S_OK;
}

static void emit_outputs(struct emitter *emitter)
{
    const struct linking_node *node = emitter->graph->output;
    uint32_t i, j, row, comp, element, element_index = 0, plane;
    struct component comps[4], position[4] = {{0}};
    const struct parameter *param;

    for (i = 0; node && i < node->param_count; ++i)
    {
        param = &emitter->output_params[i];
        for (row = 0; row < parameter_registers(param); ++row, ++element_index)
        {
            const struct signature_element *signature = &emitter->outputs[element_index];

            memset(comps, 0, sizeof(comps));
            for (j = 0; j < parameter_width(param); ++j)
            {
                element = param->class == D3D_SVC_MATRIX_COLUMNS ? j * 4 + row : row * 4 + j;
                comp = param->out_comp + j;
                comps[comp] = resolve_value(emitter, &node->values[i * LINK_ELEMENTS + element]);
            }
            emit_register(emitter, &emitter->body, signature->register_type,
                    signature->reg == LINK_NONE ? 0 : signature->reg, comps);
            if (signature->sysval == 1)
                memcpy(position, comps, sizeof(position));
        }
    }

    if (!emitter->linker->plane_count)
        return;

    emit_register(emitter, &emitter->body, REG_TEMP, emitter->temps, position);
    for (plane = 0; plane < emitter->linker->plane_count; ++plane)
    {
        const struct clip_plane *clip = &emitter->linker->planes[plane];
        const struct signature_element *signature = &emitter->outputs[element_index + plane / 4];
        struct declaration declaration = {SLOT_CB, clip->slot,
                {OP_DCL_CONSTANT_BUFFER | 4u << 24, 0x00208e46, clip->slot, clip->entry + 1}, 4};

        add_declaration(emitter, &declaration);
        buffer_put_u32(&emitter->body, OP_DP4 | 8u << 24);
        buffer_put_u32(&emitter->body, OPERAND(REG_OUTPUT, 1) | OPERAND_MASK(1u << plane % 4));
        buffer_put_u32(&emitter->body, signature->reg);
        buffer_put_u32(&emitter->body, OPERAND(REG_TEMP, 1) | OPERAND_SWIZZLE(IDENTITY_SWIZZLE));
        buffer_put_u32(&emitter->body, emitter->temps);
        buffer_put_u32(&emitter->body, OPERAND(REG_CB, 2) | OPERAND_SWIZZLE(IDENTITY_SWIZZLE));
        buffer_put_u32(&emitter->body, clip->slot);
        buffer_put_u32(&emitter->body, clip->entry);
        count_instruction(emitter, OP_DP4);
    }
    ++emitter->temps;
}

static void add_clip_outputs(struct emitter *emitter)
{
    uint32_t planes = emitter->linker->plane_count, i, comp, reg;
    struct signature_element *element;

    for (i = 0; i < planes; i += 4)
    {
        reg = pack_register(emitter->outputs, emitter->output_count, 0, 2, 5, &comp);
        element = &emitter->outputs[emitter->output_count++];
        strcpy(element->name, "SV_ClipDistance");
        element->index = i / 4;
        element->is_sysval = true;
        element->sysval = 2;
        element->type = 3;
        element->reg = reg;
        element->mask = (1u << min(planes - i, 4)) - 1;
        element->register_type = REG_OUTPUT;
    }
}

static int __cdecl compare_elements(const void *left, const void *right)
{
    const struct signature_element *a = *(const struct signature_element *const *)left;
    const struct signature_element *b = *(const struct signature_element *const *)right;

    if (a->reg != b->reg)
        return a->reg < b->reg ? -1 : 1;
    return a->mask < b->mask ? -1 : a->mask > b->mask;
}

static void write_signature(struct buffer *out, const struct signature_element *elements, uint32_t count, bool input)
{
    const struct signature_element *sorted[SIGNATURE_ELEMENTS];
    uint32_t i;

    for (i = 0; i < count; ++i)
        sorted[i] = &elements[i];
    qsort(sorted, count, sizeof(*sorted), compare_elements);

    buffer_put_u32(out, count);
    buffer_put_u32(out, 8);
    for (i = 0; i < count; ++i)
    {
        buffer_put_u32(out, 0);
        buffer_put_u32(out, sorted[i]->index);
        buffer_put_u32(out, sorted[i]->sysval);
        buffer_put_u32(out, sorted[i]->type);
        buffer_put_u32(out, sorted[i]->reg);
        buffer_put_u32(out, sorted[i]->mask | (input ? sorted[i]->mask : ~sorted[i]->mask & 0xff) << 8);
    }
    for (i = 0; i < count; ++i)
        buffer_set_u32(out, 8 + i * 24, buffer_put_string(out, sorted[i]->name));
}

static void write_code(struct emitter *emitter, struct buffer *out)
{
    const struct signature_element *element;
    uint32_t opcode, flags, i;

    buffer_put_u32(out, (emitter->pixel ? 0 : 1u << 16) | (emitter->version >> 8) << 4 | (emitter->version & 0xff));
    buffer_put_u32(out, 0);

    flags = (emitter->flags_or & ~GLOBAL_FLAG_REFACTORING) | (emitter->flags_and & GLOBAL_FLAG_REFACTORING);
    if (flags && emitter->call_count)
        buffer_put_u32(out, OP_DCL_GLOBAL_FLAGS | 1u << 24 | flags);
    if (emitter->icb.size)
    {
        buffer_put_u32(out, OP_CUSTOMDATA | ICB_CLASS << 11);
        buffer_put_u32(out, 2 + emitter->icb.size / 4);
        buffer_put(out, emitter->icb.data, emitter->icb.size);
    }
    for (i = 0; i < emitter->declaration_count; ++i)
        buffer_put(out, emitter->declarations[i].words, emitter->declarations[i].count * sizeof(uint32_t));

    for (i = 0; i < emitter->input_count; ++i)
    {
        element = &emitter->inputs[i];
        if (emitter->pixel)
            opcode = !element->is_sysval ? OP_DCL_INPUT_PS : element->generated ? OP_DCL_INPUT_PS_SGV : OP_DCL_INPUT_PS_SIV;
        else
            opcode = element->is_sysval ? OP_DCL_INPUT_SGV : OP_DCL_INPUT;
        buffer_put_u32(out, opcode | (emitter->pixel ? element->interpolation << 11 : 0)
                | (element->is_sysval ? 4u : 3u) << 24);
        buffer_put_u32(out, OPERAND(REG_INPUT, 1) | OPERAND_MASK(element->mask));
        buffer_put_u32(out, element->reg);
        if (element->is_sysval)
            buffer_put_u32(out, element->sysval);
    }
    for (i = 0; i < emitter->output_count; ++i)
    {
        element = &emitter->outputs[i];
        if (element->register_type != REG_OUTPUT)
        {
            buffer_put_u32(out, OP_DCL_OUTPUT | 2u << 24);
            buffer_put_u32(out, 1u | element->register_type << 12);
            continue;
        }
        opcode = !emitter->pixel && element->is_sysval ? OP_DCL_OUTPUT_SIV : OP_DCL_OUTPUT;
        buffer_put_u32(out, opcode | (opcode == OP_DCL_OUTPUT_SIV ? 4u : 3u) << 24);
        buffer_put_u32(out, OPERAND(REG_OUTPUT, 1) | OPERAND_MASK(element->mask));
        buffer_put_u32(out, element->reg);
        if (opcode == OP_DCL_OUTPUT_SIV)
            buffer_put_u32(out, element->sysval);
    }
    if (emitter->temps)
    {
        buffer_put_u32(out, OP_DCL_TEMPS | 2u << 24);
        buffer_put_u32(out, emitter->temps);
    }
    for (i = 0; i < emitter->indexable_count; ++i)
    {
        if (!emitter->indexable_size[i])
            continue;
        buffer_put_u32(out, OP_DCL_INDEXABLE_TEMP | 4u << 24);
        buffer_put_u32(out, i);
        buffer_put_u32(out, emitter->indexable_size[i]);
        buffer_put_u32(out, emitter->indexable_comps[i]);
    }

    buffer_put(out, emitter->body.data, emitter->body.size);
    buffer_put_u32(out, OP_RET | 1u << 24);
    buffer_set_u32(out, 4, out->size / sizeof(uint32_t));
    ++emitter->statistics[0];
}

/* Copies the resource part of a library's RDEF chunk into the linked shader's */
struct rdef_source
{
    const uint8_t *data;
    uint32_t size, variable_size, type_size;
};

static const uint32_t *rdef_words(const struct rdef_source *source, uint32_t offset, uint32_t count)
{
    if (offset % 4 || offset > source->size || count > (source->size - offset) / 4)
        return NULL;
    return (const uint32_t *)(source->data + offset);
}

static const char *rdef_string(const struct rdef_source *source, uint32_t offset)
{
    if (offset >= source->size || !memchr(source->data + offset, 0, source->size - offset))
        return "";
    return (const char *)source->data + offset;
}

static uint32_t copy_type(struct buffer *out, const struct rdef_source *source, uint32_t offset, bool extended,
        uint32_t depth)
{
    const uint32_t *type = rdef_words(source, offset, source->type_size / 4), *members, *member;
    uint32_t name, position, table = 0, count, i;

    if (!type || depth > 8)
        return 0;
    count = type[2] >> 16;
    if (count && !(members = rdef_words(source, type[3], count * 3)))
        return 0;
    if (count)
    {
        table = out->size;
        for (i = 0; i < count * 3; ++i)
            buffer_put_u32(out, 0);
        for (i = 0; i < count; ++i)
        {
            member = members + i * 3;
            buffer_set_u32(out, table + i * 12, buffer_put_string(out, rdef_string(source, member[0])));
            buffer_set_u32(out, table + i * 12 + 4, copy_type(out, source, member[1], extended, depth + 1));
            buffer_set_u32(out, table + i * 12 + 8, member[2]);
        }
    }
    name = extended ? buffer_put_string(out, source->type_size >= 36 ? rdef_string(source, type[8]) : "") : 0;
    position = out->size;
    buffer_put(out, type, 3 * sizeof(*type));
    buffer_put_u32(out, table);
    if (extended)
    {
        for (i = 0; i < 4; ++i)
            buffer_put_u32(out, 0);
        buffer_put_u32(out, name);
    }
    return position;
}

static void copy_constant_buffer(struct buffer *out, size_t position, const struct rdef_source *source,
        const uint32_t *desc, const struct slot_binding *binding, bool extended)
{
    const uint32_t *variables = rdef_words(source, desc[2], desc[1] * (source->variable_size / 4)), *variable;
    uint32_t count = variables ? desc[1] : 0, size = extended ? 40 : 24, table, i, j;

    buffer_set_u32(out, position, buffer_put_string(out, rdef_string(source, desc[0])));
    table = out->size;
    for (i = 0; i < count * size / 4; ++i)
        buffer_put_u32(out, 0);
    for (i = 0; i < count; ++i)
    {
        size_t target = table + i * size;

        variable = variables + i * (source->variable_size / 4);
        buffer_set_u32(out, target, buffer_put_string(out, rdef_string(source, variable[0])));
        buffer_set_u32(out, target + 4, variable[1] + binding->offset);
        buffer_set_u32(out, target + 8, variable[2]);
        buffer_set_u32(out, target + 12, variable[3]);
        buffer_set_u32(out, target + 16, copy_type(out, source, variable[4], extended, 0));
        if (variable[5] && variable[2] <= source->size && variable[5] <= source->size - variable[2])
        {
            buffer_set_u32(out, target + 20, out->size);
            buffer_put(out, source->data + variable[5], variable[2]);
        }
        for (j = 0; extended && j < 4; ++j)
            buffer_set_u32(out, target + 24 + j * 4, j % 2 ? 0 : ~0u);
    }
    buffer_set_u32(out, position + 4, count);
    buffer_set_u32(out, position + 8, table);
    buffer_set_u32(out, position + 12, desc[3]);
    buffer_set_u32(out, position + 16, desc[4]);
    buffer_set_u32(out, position + 20, desc[5]);
}

struct linked_binding
{
    struct resource_binding binding;
    const struct library_function *function;
    struct slot_binding slot;
    enum slot_kind kind;
};

static bool collect_bindings(struct emitter *emitter, struct linked_binding **out, uint32_t *out_count)
{
    struct linked_binding *bindings = NULL, entry;
    size_t capacity = 0;
    uint32_t count = 0, i, j, k;

    for (i = 0; i < emitter->call_count; ++i)
    {
        entry.function = emitter->calls[i].function;
        for (j = 0; function_get_binding(entry.function, j, &entry.binding); ++j)
        {
            entry.kind = binding_kind(&entry.binding);
            if (entry.binding.slot >= LINK_SLOTS)
                continue;
            entry.slot = emitter->calls[i].instance->slots[entry.kind][entry.binding.slot];
            for (k = 0; k < count; ++k)
            {
                if (bindings[k].kind == entry.kind && bindings[k].slot.slot == entry.slot.slot
                        && bindings[k].slot.offset == entry.slot.offset && bindings[k].slot.as_uav == entry.slot.as_uav
                        && !strcmp(bindings[k].binding.name, entry.binding.name))
                    break;
            }
            if (k < count)
                continue;
            if (!array_grow((void **)&bindings, &capacity, (size_t)count + 1, sizeof(*bindings)))
            {
                free(bindings);
                return false;
            }
            bindings[count++] = entry;
        }
    }
    *out = bindings;
    *out_count = count;
    return true;
}

static void write_resources(struct emitter *emitter, struct buffer *out)
{
    static const uint32_t sizes[] = {60, 24, 32, 40, 36, 12, 0};
    bool extended = emitter->version >= 0x500;
    uint32_t count, buffers = 0, i, j, table;
    struct linked_binding *bindings;

    if (!collect_bindings(emitter, &bindings, &count))
    {
        emitter->out_of_memory = true;
        return;
    }
    for (i = 0; i < count; ++i)
        buffers += bindings[i].kind == SLOT_CB;

    buffer_put_u32(out, buffers);
    buffer_put_u32(out, 0);
    buffer_put_u32(out, count);
    buffer_put_u32(out, 0);
    buffer_put_u32(out, (emitter->pixel ? 0xffffu : 0xfffeu) << 16 | emitter->version);
    buffer_put_u32(out, 0);
    buffer_put_u32(out, 0);
    if (extended)
    {
        buffer_put_u32(out, LINK_TAG('R', 'D', '1', '1'));
        buffer_put(out, sizes, sizeof(sizes) - 4);
        buffer_put_u32(out, 0);
    }
    buffer_set_u32(out, 24, buffer_put_string(out, "LiberNT Shader Linker"));

    table = out->size;
    buffer_set_u32(out, 12, table);
    for (i = 0; i < count; ++i)
    {
        const struct resource_binding *binding = &bindings[i].binding;
        uint32_t desc[8] = {0, bindings[i].slot.as_uav ? binding->type + 1 : binding->type, binding->return_type,
                binding->dimension, binding->samples, bindings[i].slot.slot, binding->count, binding->flags};

        buffer_put(out, desc, sizeof(desc));
    }
    for (i = 0; i < count; ++i)
        buffer_set_u32(out, table + i * 32, buffer_put_string(out, bindings[i].binding.name));

    table = out->size;
    buffer_set_u32(out, 4, table);
    for (i = 0; i < buffers * 6; ++i)
        buffer_put_u32(out, 0);
    for (i = 0; i < count; ++i)
    {
        struct rdef_source source = {bindings[i].function->rdef, bindings[i].function->rdef_size, 24, 16};
        const uint32_t *header = rdef_words(&source, 0, 7), *rd11 = rdef_words(&source, 28, 8), *desc;

        if (bindings[i].kind != SLOT_CB)
            continue;
        if (rd11 && rd11[0] == LINK_TAG('R', 'D', '1', '1') && rd11[4] >= 24 && rd11[4] < 256 && rd11[5] >= 16
                && rd11[5] < 256)
        {
            source.variable_size = rd11[4];
            source.type_size = rd11[5];
        }
        for (j = 0; header && j < header[0]; ++j)
        {
            if ((desc = rdef_words(&source, header[1] + j * 24, 6))
                    && !strcmp(rdef_string(&source, desc[0]), bindings[i].binding.name))
            {
                copy_constant_buffer(out, table, &source, desc, &bindings[i].slot, extended);
                break;
            }
        }
        table += 24;
    }
    free(bindings);
}

static bool same_prototype(const struct library_function *function, const struct linking_node *node)
{
    uint32_t i;

    if (strcmp(function->name, node->function->name) || function->param_count != node->param_count)
        return false;
    for (i = 0; i < function->param_count; ++i)
    {
        if (function->params[i].type != node->params[i].type || function->params[i].class != node->params[i].class
                || function->params[i].rows != node->params[i].rows
                || function->params[i].columns != node->params[i].columns
                || function->params[i].flags != node->params[i].flags)
            return false;
    }
    return true;
}

static HRESULT find_library(struct emitter *emitter, struct call_state *call)
{
    const struct module_instance *instance;
    uint32_t i;
    size_t j;

    for (j = 0; j < emitter->linker->library_count; ++j)
    {
        instance = emitter->linker->libraries[j];
        if (!instance->module || strcmp(instance->name_space, call->node->name_space))
            continue;
        for (i = 0; i < instance->module->function_count; ++i)
        {
            if (!same_prototype(&instance->module->functions[i], call->node))
                continue;
            call->instance = instance;
            call->function = &instance->module->functions[i];
            return S_OK;
        }
    }
    log_error(emitter->log, "error X9201: " LINKER "Link: function '%s::%s' is not found in registered module instances",
            call->node->name_space, call->node->function->name);
    return E_FAIL;
}

static HRESULT find_libraries(struct emitter *emitter)
{
    uint32_t i, call = 0;
    HRESULT hr = S_OK;

    for (i = 0; i < emitter->graph->node_count && SUCCEEDED(hr); ++i)
    {
        if (emitter->graph->nodes[i]->type != NODE_CALL)
            continue;
        emitter->calls[call].node = emitter->graph->nodes[i];
        hr = find_library(emitter, &emitter->calls[call++]);
    }
    return hr;
}

static HRESULT check_version(struct emitter *emitter, const struct call_state *call, uint32_t legacy)
{
    const struct library_function *function = call->function;
    uint32_t major = function->code[0] >> 4 & 0xf, minor = function->code[0] & 0xf;
    const char *name_space = call->node->name_space;
    uint32_t version;

    if (!legacy)
    {
        if ((major << 8 | minor) <= emitter->version)
            return S_OK;
        log_error(emitter->log, "error X9211: " LINKER "Link: function '%s::%s' byte code (version '%u.%u') cannot be "
                "used for the requested shader target '%s'", name_space, function->name, major, minor, emitter->target);
        return E_FAIL;
    }

    version = emitter->pixel ? function->ps_legacy : function->vs_legacy;
    if (version && version <= legacy)
        return S_OK;
    if (!version)
        log_error(emitter->log, "error X9216: " LINKER "Link: function '%s::%s' is missing a legacy shader blob "
                "necessary to link '%s' target", name_space, function->name, emitter->target);
    else
        log_error(emitter->log, "error X9211: " LINKER "Link: function '%s::%s' legacy byte code (version '%u.%u') "
                "cannot be used to link shader target '%s'", name_space, function->name, version >> 8, version & 0xff,
                emitter->target);
    return E_FAIL;
}

static HRESULT check_versions(struct emitter *emitter, uint32_t legacy)
{
    HRESULT hr = S_OK;
    uint32_t i;

    for (i = 0; i < emitter->call_count && SUCCEEDED(hr); ++i)
        hr = check_version(emitter, &emitter->calls[i], legacy);
    return hr;
}

static HRESULT check_legacy_inputs(struct emitter *emitter)
{
    const struct linking_node *input = emitter->graph->input, *node;
    uint32_t i;
    size_t j;

    for (i = 0; input && i < emitter->graph->node_count; ++i)
    {
        node = emitter->graph->nodes[i];
        for (j = 0; j < (size_t)node->param_count * LINK_ELEMENTS; ++j)
        {
            if (node->values[j].node != input->index || _strnicmp(input->params[node->values[j].param].semantic, "SV_", 3))
                continue;
            log_error(emitter->log, "error X9219: " LINKER "Link: input semantic '%s' cannot be read by '%s' shaders",
                    input->params[node->values[j].param].semantic, emitter->target);
            return E_FAIL;
        }
    }
    return S_OK;
}

static HRESULT emit_shader(struct emitter *emitter, uint32_t legacy)
{
    uint32_t i, j, outputs = 0, registers;
    HRESULT hr;

    if (FAILED(hr = find_libraries(emitter)) || FAILED(hr = check_versions(emitter, legacy))
            || FAILED(hr = build_signature(emitter, false)) || FAILED(hr = build_signature(emitter, true))
            || (legacy && emitter->pixel && FAILED(hr = check_legacy_inputs(emitter))))
        return hr;

    if (emitter->linker->plane_count)
    {
        if (emitter->pixel)
        {
            log_error(emitter->log, "error X9224: " LINKER "Link: clipplanes can only specified for Vertex shaders");
            return E_FAIL;
        }
        if (emitter->output_count > SIGNATURE_ELEMENTS - MAX_CLIP_PLANES / 4)
            return E_FAIL;
        add_clip_outputs(emitter);
    }

    for (i = 0; i < emitter->call_count; ++i)
    {
        const struct library_function *function = emitter->calls[i].function;

        emitter->calls[i].outputs = outputs;
        for (registers = 0, j = 0; j < function->param_count; ++j)
        {
            if ((function->params[j].flags & D3D_PF_OUT)
                    && function->params[j].out_reg + parameter_registers(&function->params[j]) > registers)
                registers = function->params[j].out_reg + parameter_registers(&function->params[j]);
        }
        outputs += registers;
    }
    emitter->locals = emitter->temps = outputs;

    for (i = 0; i < emitter->call_count; ++i)
    {
        if (FAILED(hr = emit_call(emitter, &emitter->calls[i])) || emitter->log->failed)
            return FAILED(hr) ? hr : E_FAIL;
    }
    emit_outputs(emitter);
    return emitter->temps > MAX_REGISTERS ? E_FAIL : S_OK;
}

HRESULT link_shader(struct shader_linker *linker, struct linking_graph *graph, bool pixel, uint32_t version,
        uint32_t legacy, const char *target, ID3DBlob **shader)
{
    struct buffer code = {0}, input = {0}, output = {0}, resources = {0};
    struct vkd3d_shader_code linked = {0};
    struct emitter *emitter;
    uint32_t i;
    HRESULT hr;

    if (!(emitter = calloc(1, sizeof(*emitter))))
        return E_OUTOFMEMORY;
    emitter->linker = linker;
    emitter->graph = graph;
    emitter->log = &linker->log;
    emitter->target = target;
    emitter->pixel = pixel;
    emitter->version = version;
    emitter->flags_and = ~0u;
    for (i = 0; i < graph->node_count; ++i)
        emitter->call_count += graph->nodes[i]->type == NODE_CALL;

    hr = E_OUTOFMEMORY;
    if ((emitter->calls = calloc(emitter->call_count + 1, sizeof(*emitter->calls))))
        hr = emit_shader(emitter, legacy);

    if (SUCCEEDED(hr))
    {
        /* TODO: a level 9 target also wants its Aon9 chunk, without which only feature level 10 devices take the shader */
        struct vkd3d_shader_dxbc_section_desc sections[5] =
        {
            {LINK_TAG('R', 'D', 'E', 'F')},
            {LINK_TAG('I', 'S', 'G', 'N')},
            {LINK_TAG('O', 'S', 'G', 'N')},
            {version >= 0x500 ? LINK_TAG('S', 'H', 'E', 'X') : LINK_TAG('S', 'H', 'D', 'R')},
            {LINK_TAG('S', 'T', 'A', 'T')},
        };

        write_code(emitter, &code);
        write_signature(&input, emitter->inputs, emitter->input_count, true);
        write_signature(&output, emitter->outputs, emitter->output_count, false);
        write_resources(emitter, &resources);
        emitter->statistics[1] = emitter->temps;
        emitter->statistics[2] = emitter->icb.size / 16;
        emitter->statistics[3] = emitter->input_count + emitter->output_count;

        sections[0].data.code = resources.data;
        sections[0].data.size = resources.size;
        sections[1].data.code = input.data;
        sections[1].data.size = input.size;
        sections[2].data.code = output.data;
        sections[2].data.size = output.size;
        sections[3].data.code = code.data;
        sections[3].data.size = code.size;
        sections[4].data.code = emitter->statistics;
        sections[4].data.size = version >= 0x500 ? sizeof(emitter->statistics) : 29 * sizeof(uint32_t);

        if (emitter->out_of_memory || code.failed || input.failed || output.failed || resources.failed
                || emitter->body.failed || emitter->icb.failed)
            hr = E_OUTOFMEMORY;
        else if (vkd3d_shader_serialize_dxbc(ARRAY_SIZE(sections), sections, &linked, NULL) < 0)
            hr = E_FAIL;
        else if (SUCCEEDED(hr = D3DCreateBlob(linked.size, shader)))
            memcpy(ID3D10Blob_GetBufferPointer(*shader), linked.code, linked.size);
    }

    vkd3d_shader_free_shader_code(&linked);
    free(code.data);
    free(input.data);
    free(output.data);
    free(resources.data);
    free(emitter->body.data);
    free(emitter->icb.data);
    free(emitter->declarations);
    free(emitter->input_params);
    free(emitter->output_params);
    free(emitter->calls);
    free(emitter);
    return hr;
}

static struct shader_linker *linker_from_iface(ID3D11Linker *iface)
{
    return CONTAINING_RECORD(iface, struct shader_linker, ID3D11Linker_iface);
}

static HRESULT STDMETHODCALLTYPE linker_QueryInterface(ID3D11Linker *iface, REFIID iid, void **out)
{
    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_ID3D11Linker))
        return E_NOINTERFACE;
    COM_ADDREF(iface);
    *out = iface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE linker_AddRef(ID3D11Linker *iface)
{
    return InterlockedIncrement(&linker_from_iface(iface)->refcount);
}

static ULONG STDMETHODCALLTYPE linker_Release(ID3D11Linker *iface)
{
    struct shader_linker *linker = linker_from_iface(iface);
    ULONG refcount = InterlockedDecrement(&linker->refcount);
    size_t i;

    if (!refcount)
    {
        for (i = 0; i < linker->library_count; ++i)
            COM_RELEASE(&linker->libraries[i]->ID3D11ModuleInstance_iface);
        free(linker->libraries);
        free(linker->planes);
        free(linker->log.text);
        free(linker);
    }
    return refcount;
}

static const struct
{
    const char *name;
    bool pixel;
    uint32_t version, legacy;
}
targets[] =
{
    {"ps_5_0", true, 0x500, 0},
    {"ps_4_1", true, 0x401, 0},
    {"ps_4_0", true, 0x400, 0},
    {"ps_4_0_level_9_3", true, 0x400, 0x201},
    {"ps_4_0_level_9_1", true, 0x400, 0x200},
    {"vs_5_0", false, 0x500, 0},
    {"vs_4_1", false, 0x401, 0},
    {"vs_4_0", false, 0x400, 0},
    {"vs_4_0_level_9_3", false, 0x400, 0x201},
    {"vs_4_0_level_9_1", false, 0x400, 0x200},
    /* TODO: cs_5_0, whose entry is a compute shader of a library instead of a graph */
};

static HRESULT linker_link(struct shader_linker *linker, ID3D11ModuleInstance *iface, const char *target,
        ID3DBlob **shader)
{
    struct module_instance *instance;
    size_t i;

    if (!iface)
    {
        log_error(&linker->log, "error X9200: " LINKER "SetEntry: entry cannot be NULL");
        return E_INVALIDARG;
    }
    if (!target)
    {
        log_error(&linker->log, "error X9200: " LINKER "SetEntry: shader target name cannot be NULL");
        return E_INVALIDARG;
    }
    if (linker->has_entry)
    {
        log_error(&linker->log, "error X9203: " LINKER "SetEntry: entry has already been set");
        return E_FAIL;
    }
    for (i = 0; i < ARRAY_SIZE(targets) && strcmp(targets[i].name, target); ++i)
        ;
    if (i == ARRAY_SIZE(targets))
    {
        log_error(&linker->log, "error X9200: " LINKER "SetEntry: unsupported shader target '%s'", target);
        return E_INVALIDARG;
    }
    instance = instance_from_iface(iface);
    if (!instance->graph)
    {
        log_error(&linker->log, "error X9200: " LINKER "SetEntry: only FLG and cs_5_0 entries are supported currently");
        return E_INVALIDARG;
    }
    linker->has_entry = true;
    linker->log.failed = false;
    return link_shader(linker, instance->graph, targets[i].pixel, targets[i].version, targets[i].legacy, target, shader);
}

static HRESULT STDMETHODCALLTYPE linker_Link(ID3D11Linker *iface, ID3D11ModuleInstance *instance, const char *name,
        const char *target, UINT flags, ID3DBlob **shader, ID3DBlob **error)
{
    struct shader_linker *linker = linker_from_iface(iface);
    HRESULT hr;

    if (error)
        *error = NULL;
    if (shader)
    {
        if (instance && target)
            *shader = NULL;
        hr = linker_link(linker, instance, target, shader);
    }
    else
    {
        log_error(&linker->log, "error X9200: " LINKER "Link: NULL parameter");
        hr = E_INVALIDARG;
    }
    if (error)
        log_to_blob(&linker->log, error);
    return hr;
}

static HRESULT STDMETHODCALLTYPE linker_UseLibrary(ID3D11Linker *iface, ID3D11ModuleInstance *instance)
{
    struct shader_linker *linker = linker_from_iface(iface);

    if (!instance)
    {
        log_error(&linker->log, "error X9200: " LINKER "UseLibraryWithNamespace: NULL parameter");
        return E_INVALIDARG;
    }
    if (!array_grow((void **)&linker->libraries, &linker->library_capacity, linker->library_count + 1,
            sizeof(*linker->libraries)))
        return E_OUTOFMEMORY;
    linker->libraries[linker->library_count++] = instance_from_iface(instance);
    COM_ADDREF(instance);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE linker_AddClipPlaneFromCBuffer(ID3D11Linker *iface, UINT slot, UINT entry)
{
    struct shader_linker *linker = linker_from_iface(iface);

    if (linker->plane_count == MAX_CLIP_PLANES)
        return E_INVALIDARG;
    if (!array_grow((void **)&linker->planes, &linker->plane_capacity, linker->plane_count + 1, sizeof(*linker->planes)))
        return E_OUTOFMEMORY;
    linker->planes[linker->plane_count].slot = slot;
    linker->planes[linker->plane_count++].entry = entry;
    return S_OK;
}

static const struct ID3D11LinkerVtbl linker_vtbl =
{
    linker_QueryInterface,
    linker_AddRef,
    linker_Release,
    linker_Link,
    linker_UseLibrary,
    linker_AddClipPlaneFromCBuffer,
};

HRESULT WINAPI D3DCreateLinker(ID3D11Linker **out)
{
    struct shader_linker *linker;

    if (!out)
        return E_INVALIDARG;
    if (!(linker = calloc(1, sizeof(*linker))))
        return E_OUTOFMEMORY;
    linker->ID3D11Linker_iface.lpVtbl = &linker_vtbl;
    linker->refcount = 1;
    *out = &linker->ID3D11Linker_iface;
    return S_OK;
}
