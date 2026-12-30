/*
 * PROJECT:     vkd3d-shader
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Root signatures written in HLSL source
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "hlsl.h"

#include <float.h>

struct root_signature_name
{
    const char *name;
    unsigned int value;
};

enum root_signature_argument
{
    ROOT_ARGUMENT_REGISTER        = 0x0001,
    ROOT_ARGUMENT_SPACE           = 0x0002,
    ROOT_ARGUMENT_VISIBILITY      = 0x0004,
    ROOT_ARGUMENT_FLAGS           = 0x0008,
    ROOT_ARGUMENT_VALUE_COUNT     = 0x0010,
    ROOT_ARGUMENT_COUNT           = 0x0020,
    ROOT_ARGUMENT_OFFSET          = 0x0040,
    ROOT_ARGUMENT_FILTER          = 0x0080,
    ROOT_ARGUMENT_ADDRESS_U       = 0x0100,
    ROOT_ARGUMENT_ADDRESS_V       = 0x0200,
    ROOT_ARGUMENT_ADDRESS_W       = 0x0400,
    ROOT_ARGUMENT_MIP_LOD_BIAS    = 0x0800,
    ROOT_ARGUMENT_MAX_ANISOTROPY  = 0x1000,
    ROOT_ARGUMENT_COMPARISON_FUNC = 0x2000,
    ROOT_ARGUMENT_BORDER_COLOUR   = 0x4000,
    ROOT_ARGUMENT_MIN_LOD         = 0x8000,
    ROOT_ARGUMENT_MAX_LOD         = 0x10000,
};

#define ROOT_ARGUMENTS_DESCRIPTOR (ROOT_ARGUMENT_REGISTER | ROOT_ARGUMENT_SPACE \
        | ROOT_ARGUMENT_VISIBILITY | ROOT_ARGUMENT_FLAGS)
#define ROOT_ARGUMENTS_CONSTANTS (ROOT_ARGUMENT_REGISTER | ROOT_ARGUMENT_SPACE \
        | ROOT_ARGUMENT_VISIBILITY | ROOT_ARGUMENT_VALUE_COUNT)
#define ROOT_ARGUMENTS_RANGE (ROOT_ARGUMENT_REGISTER | ROOT_ARGUMENT_SPACE \
        | ROOT_ARGUMENT_FLAGS | ROOT_ARGUMENT_COUNT | ROOT_ARGUMENT_OFFSET)
#define ROOT_ARGUMENTS_SAMPLER (ROOT_ARGUMENT_REGISTER | ROOT_ARGUMENT_SPACE \
        | ROOT_ARGUMENT_VISIBILITY | ROOT_ARGUMENT_FILTER | ROOT_ARGUMENT_ADDRESS_U \
        | ROOT_ARGUMENT_ADDRESS_V | ROOT_ARGUMENT_ADDRESS_W | ROOT_ARGUMENT_MIP_LOD_BIAS \
        | ROOT_ARGUMENT_MAX_ANISOTROPY | ROOT_ARGUMENT_COMPARISON_FUNC | ROOT_ARGUMENT_BORDER_COLOUR \
        | ROOT_ARGUMENT_MIN_LOD | ROOT_ARGUMENT_MAX_LOD)

struct root_signature_arguments
{
    uint32_t given;
    unsigned int shader_register;
    unsigned int space;
    unsigned int visibility;
    unsigned int flags;
    unsigned int count;
    unsigned int offset;
    unsigned int filter;
    unsigned int address_u;
    unsigned int address_v;
    unsigned int address_w;
    unsigned int max_anisotropy;
    unsigned int comparison_func;
    unsigned int border_colour;
    float mip_lod_bias;
    float min_lod;
    float max_lod;
};

struct root_signature_parser
{
    struct hlsl_ctx *ctx;
    const struct vkd3d_shader_location *loc;
    const char *ptr;

    struct vkd3d_shader_root_parameter1 *parameters;
    size_t parameter_count, parameters_capacity;
    struct vkd3d_shader_static_sampler_desc *samplers;
    size_t sampler_count, samplers_capacity;
    unsigned int flags;
    bool has_flags;
};

static const struct root_signature_name visibilities[] =
{
    {"SHADER_VISIBILITY_ALL",      VKD3D_SHADER_VISIBILITY_ALL},
    {"SHADER_VISIBILITY_VERTEX",   VKD3D_SHADER_VISIBILITY_VERTEX},
    {"SHADER_VISIBILITY_HULL",     VKD3D_SHADER_VISIBILITY_HULL},
    {"SHADER_VISIBILITY_DOMAIN",   VKD3D_SHADER_VISIBILITY_DOMAIN},
    {"SHADER_VISIBILITY_GEOMETRY", VKD3D_SHADER_VISIBILITY_GEOMETRY},
    {"SHADER_VISIBILITY_PIXEL",    VKD3D_SHADER_VISIBILITY_PIXEL},
    {NULL},
};

static const struct root_signature_name signature_flags[] =
{
    {"ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT", VKD3D_SHADER_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
    {"DENY_VERTEX_SHADER_ROOT_ACCESS",     VKD3D_SHADER_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS},
    {"DENY_HULL_SHADER_ROOT_ACCESS",       VKD3D_SHADER_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS},
    {"DENY_DOMAIN_SHADER_ROOT_ACCESS",     VKD3D_SHADER_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS},
    {"DENY_GEOMETRY_SHADER_ROOT_ACCESS",   VKD3D_SHADER_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS},
    {"DENY_PIXEL_SHADER_ROOT_ACCESS",      VKD3D_SHADER_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS},
    {"ALLOW_STREAM_OUTPUT",                VKD3D_SHADER_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT},
    {NULL},
};

static const struct root_signature_name descriptor_flags[] =
{
    {"DATA_VOLATILE",                    VKD3D_SHADER_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE},
    {"DATA_STATIC_WHILE_SET_AT_EXECUTE", VKD3D_SHADER_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE},
    {"DATA_STATIC",                      VKD3D_SHADER_ROOT_DESCRIPTOR_FLAG_DATA_STATIC},
    {NULL},
};

static const struct root_signature_name range_flags[] =
{
    {"DESCRIPTORS_VOLATILE",             VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE},
    {"DATA_VOLATILE",                    VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE},
    {"DATA_STATIC_WHILE_SET_AT_EXECUTE", VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE},
    {"DATA_STATIC",                      VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_STATIC},
    {"DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS",
            VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS},
    {NULL},
};

static const struct root_signature_name filters[] =
{
    {"FILTER_MIN_MAG_MIP_POINT",                          VKD3D_SHADER_FILTER_MIN_MAG_MIP_POINT},
    {"FILTER_MIN_MAG_POINT_MIP_LINEAR",                   VKD3D_SHADER_FILTER_MIN_MAG_POINT_MIP_LINEAR},
    {"FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT",             VKD3D_SHADER_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT},
    {"FILTER_MIN_POINT_MAG_MIP_LINEAR",                   VKD3D_SHADER_FILTER_MIN_POINT_MAG_MIP_LINEAR},
    {"FILTER_MIN_LINEAR_MAG_MIP_POINT",                   VKD3D_SHADER_FILTER_MIN_LINEAR_MAG_MIP_POINT},
    {"FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR",            VKD3D_SHADER_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR},
    {"FILTER_MIN_MAG_LINEAR_MIP_POINT",                   VKD3D_SHADER_FILTER_MIN_MAG_LINEAR_MIP_POINT},
    {"FILTER_MIN_MAG_MIP_LINEAR",                         VKD3D_SHADER_FILTER_MIN_MAG_MIP_LINEAR},
    {"FILTER_ANISOTROPIC",                                VKD3D_SHADER_FILTER_ANISOTROPIC},
    {"FILTER_COMPARISON_MIN_MAG_MIP_POINT",               VKD3D_SHADER_FILTER_COMPARISON_MIN_MAG_MIP_POINT},
    {"FILTER_COMPARISON_MIN_MAG_POINT_MIP_LINEAR",        VKD3D_SHADER_FILTER_COMPARISON_MIN_MAG_POINT_MIP_LINEAR},
    {"FILTER_COMPARISON_MIN_POINT_MAG_LINEAR_MIP_POINT",
            VKD3D_SHADER_FILTER_COMPARISON_MIN_POINT_MAG_LINEAR_MIP_POINT},
    {"FILTER_COMPARISON_MIN_POINT_MAG_MIP_LINEAR",        VKD3D_SHADER_FILTER_COMPARISON_MIN_POINT_MAG_MIP_LINEAR},
    {"FILTER_COMPARISON_MIN_LINEAR_MAG_MIP_POINT",        VKD3D_SHADER_FILTER_COMPARISON_MIN_LINEAR_MAG_MIP_POINT},
    {"FILTER_COMPARISON_MIN_LINEAR_MAG_POINT_MIP_LINEAR",
            VKD3D_SHADER_FILTER_COMPARISON_MIN_LINEAR_MAG_POINT_MIP_LINEAR},
    {"FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT",        VKD3D_SHADER_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT},
    {"FILTER_COMPARISON_MIN_MAG_MIP_LINEAR",              VKD3D_SHADER_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR},
    {"FILTER_COMPARISON_ANISOTROPIC",                     VKD3D_SHADER_FILTER_COMPARISON_ANISOTROPIC},
    {"FILTER_MINIMUM_MIN_MAG_MIP_POINT",                  VKD3D_SHADER_FILTER_MINIMUM_MIN_MAG_MIP_POINT},
    {"FILTER_MINIMUM_MIN_MAG_POINT_MIP_LINEAR",           VKD3D_SHADER_FILTER_MINIMUM_MIN_MAG_POINT_MIP_LINEAR},
    {"FILTER_MINIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT",     VKD3D_SHADER_FILTER_MINIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT},
    {"FILTER_MINIMUM_MIN_POINT_MAG_MIP_LINEAR",           VKD3D_SHADER_FILTER_MINIMUM_MIN_POINT_MAG_MIP_LINEAR},
    {"FILTER_MINIMUM_MIN_LINEAR_MAG_MIP_POINT",           VKD3D_SHADER_FILTER_MINIMUM_MIN_LINEAR_MAG_MIP_POINT},
    {"FILTER_MINIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR",    VKD3D_SHADER_FILTER_MINIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR},
    {"FILTER_MINIMUM_MIN_MAG_LINEAR_MIP_POINT",           VKD3D_SHADER_FILTER_MINIMUM_MIN_MAG_LINEAR_MIP_POINT},
    {"FILTER_MINIMUM_MIN_MAG_MIP_LINEAR",                 VKD3D_SHADER_FILTER_MINIMUM_MIN_MAG_MIP_LINEAR},
    {"FILTER_MINIMUM_ANISOTROPIC",                        VKD3D_SHADER_FILTER_MINIMUM_ANISOTROPIC},
    {"FILTER_MAXIMUM_MIN_MAG_MIP_POINT",                  VKD3D_SHADER_FILTER_MAXIMUM_MIN_MAG_MIP_POINT},
    {"FILTER_MAXIMUM_MIN_MAG_POINT_MIP_LINEAR",           VKD3D_SHADER_FILTER_MAXIMUM_MIN_MAG_POINT_MIP_LINEAR},
    {"FILTER_MAXIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT",     VKD3D_SHADER_FILTER_MAXIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT},
    {"FILTER_MAXIMUM_MIN_POINT_MAG_MIP_LINEAR",           VKD3D_SHADER_FILTER_MAXIMUM_MIN_POINT_MAG_MIP_LINEAR},
    {"FILTER_MAXIMUM_MIN_LINEAR_MAG_MIP_POINT",           VKD3D_SHADER_FILTER_MAXIMUM_MIN_LINEAR_MAG_MIP_POINT},
    {"FILTER_MAXIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR",    VKD3D_SHADER_FILTER_MAXIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR},
    {"FILTER_MAXIMUM_MIN_MAG_LINEAR_MIP_POINT",           VKD3D_SHADER_FILTER_MAXIMUM_MIN_MAG_LINEAR_MIP_POINT},
    {"FILTER_MAXIMUM_MIN_MAG_MIP_LINEAR",                 VKD3D_SHADER_FILTER_MAXIMUM_MIN_MAG_MIP_LINEAR},
    {"FILTER_MAXIMUM_ANISOTROPIC",                        VKD3D_SHADER_FILTER_MAXIMUM_ANISOTROPIC},
    {NULL},
};

static const struct root_signature_name address_modes[] =
{
    {"TEXTURE_ADDRESS_WRAP",        VKD3D_SHADER_TEXTURE_ADDRESS_MODE_WRAP},
    {"TEXTURE_ADDRESS_MIRROR",      VKD3D_SHADER_TEXTURE_ADDRESS_MODE_MIRROR},
    {"TEXTURE_ADDRESS_CLAMP",       VKD3D_SHADER_TEXTURE_ADDRESS_MODE_CLAMP},
    {"TEXTURE_ADDRESS_BORDER",      VKD3D_SHADER_TEXTURE_ADDRESS_MODE_BORDER},
    {"TEXTURE_ADDRESS_MIRROR_ONCE", VKD3D_SHADER_TEXTURE_ADDRESS_MODE_MIRROR_ONCE},
    {NULL},
};

static const struct root_signature_name comparison_funcs[] =
{
    {"COMPARISON_NEVER",         VKD3D_SHADER_COMPARISON_FUNC_NEVER},
    {"COMPARISON_LESS",          VKD3D_SHADER_COMPARISON_FUNC_LESS},
    {"COMPARISON_EQUAL",         VKD3D_SHADER_COMPARISON_FUNC_EQUAL},
    {"COMPARISON_LESS_EQUAL",    VKD3D_SHADER_COMPARISON_FUNC_LESS_EQUAL},
    {"COMPARISON_GREATER",       VKD3D_SHADER_COMPARISON_FUNC_GREATER},
    {"COMPARISON_NOT_EQUAL",     VKD3D_SHADER_COMPARISON_FUNC_NOT_EQUAL},
    {"COMPARISON_GREATER_EQUAL", VKD3D_SHADER_COMPARISON_FUNC_GREATER_EQUAL},
    {"COMPARISON_ALWAYS",        VKD3D_SHADER_COMPARISON_FUNC_ALWAYS},
    {NULL},
};

static const struct root_signature_name border_colours[] =
{
    {"STATIC_BORDER_COLOR_TRANSPARENT_BLACK", VKD3D_SHADER_STATIC_BORDER_COLOUR_TRANSPARENT_BLACK},
    {"STATIC_BORDER_COLOR_OPAQUE_BLACK",      VKD3D_SHADER_STATIC_BORDER_COLOUR_OPAQUE_BLACK},
    {"STATIC_BORDER_COLOR_OPAQUE_WHITE",      VKD3D_SHADER_STATIC_BORDER_COLOUR_OPAQUE_WHITE},
    {NULL},
};

static const struct root_signature_name range_types[] =
{
    {"SRV",     VKD3D_SHADER_DESCRIPTOR_TYPE_SRV},
    {"UAV",     VKD3D_SHADER_DESCRIPTOR_TYPE_UAV},
    {"CBV",     VKD3D_SHADER_DESCRIPTOR_TYPE_CBV},
    {"Sampler", VKD3D_SHADER_DESCRIPTOR_TYPE_SAMPLER},
    {NULL},
};

static const struct
{
    const char *name;
    enum root_signature_argument argument;
    enum
    {
        ROOT_VALUE_UINT,
        ROOT_VALUE_COUNT,
        ROOT_VALUE_OFFSET,
        ROOT_VALUE_FLOAT,
        ROOT_VALUE_NAME,
        ROOT_VALUE_FLAGS,
    } type;
    size_t field;
    const struct root_signature_name *names;
}
argument_descs[] =
{
#define FIELD(x) offsetof(struct root_signature_arguments, x)
    {"space",             ROOT_ARGUMENT_SPACE,           ROOT_VALUE_UINT,   FIELD(space)},
    {"visibility",        ROOT_ARGUMENT_VISIBILITY,      ROOT_VALUE_NAME,   FIELD(visibility), visibilities},
    {"flags",             ROOT_ARGUMENT_FLAGS,           ROOT_VALUE_FLAGS,  FIELD(flags)},
    {"num32BitConstants", ROOT_ARGUMENT_VALUE_COUNT,     ROOT_VALUE_UINT,   FIELD(count)},
    {"numDescriptors",    ROOT_ARGUMENT_COUNT,           ROOT_VALUE_COUNT,  FIELD(count)},
    {"offset",            ROOT_ARGUMENT_OFFSET,          ROOT_VALUE_OFFSET, FIELD(offset)},
    {"filter",            ROOT_ARGUMENT_FILTER,          ROOT_VALUE_NAME,   FIELD(filter), filters},
    {"addressU",          ROOT_ARGUMENT_ADDRESS_U,       ROOT_VALUE_NAME,   FIELD(address_u), address_modes},
    {"addressV",          ROOT_ARGUMENT_ADDRESS_V,       ROOT_VALUE_NAME,   FIELD(address_v), address_modes},
    {"addressW",          ROOT_ARGUMENT_ADDRESS_W,       ROOT_VALUE_NAME,   FIELD(address_w), address_modes},
    {"mipLODBias",        ROOT_ARGUMENT_MIP_LOD_BIAS,    ROOT_VALUE_FLOAT,  FIELD(mip_lod_bias)},
    {"maxAnisotropy",     ROOT_ARGUMENT_MAX_ANISOTROPY,  ROOT_VALUE_UINT,   FIELD(max_anisotropy)},
    {"comparisonFunc",    ROOT_ARGUMENT_COMPARISON_FUNC, ROOT_VALUE_NAME,   FIELD(comparison_func), comparison_funcs},
    {"borderColor",       ROOT_ARGUMENT_BORDER_COLOUR,   ROOT_VALUE_NAME,   FIELD(border_colour), border_colours},
    {"minLOD",            ROOT_ARGUMENT_MIN_LOD,         ROOT_VALUE_FLOAT,  FIELD(min_lod)},
    {"maxLOD",            ROOT_ARGUMENT_MAX_LOD,         ROOT_VALUE_FLOAT,  FIELD(max_lod)},
#undef FIELD
};

static bool root_signature_error(struct root_signature_parser *parser, const char *expected)
{
    hlsl_error(parser->ctx, parser->loc, VKD3D_SHADER_ERROR_HLSL_INVALID_ROOT_SIGNATURE,
            "Invalid root signature: expected %s at \"%s\".", expected, parser->ptr);
    return false;
}

static void skip_spaces(struct root_signature_parser *parser)
{
    while (*parser->ptr == ' ' || *parser->ptr == '\t')
        ++parser->ptr;
}

static bool accept_char(struct root_signature_parser *parser, char c)
{
    skip_spaces(parser);
    if (*parser->ptr != c)
        return false;
    ++parser->ptr;
    return true;
}

static bool is_word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static char to_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static bool accept_word(struct root_signature_parser *parser, const char *word)
{
    size_t i;

    skip_spaces(parser);
    for (i = 0; word[i]; ++i)
    {
        if (to_lower(parser->ptr[i]) != to_lower(word[i]))
            return false;
    }
    if (is_word_char(parser->ptr[i]))
        return false;
    parser->ptr += i;
    return true;
}

static bool accept_name(struct root_signature_parser *parser,
        const struct root_signature_name *names, unsigned int *value)
{
    for (; names->name; ++names)
    {
        if (accept_word(parser, names->name))
        {
            *value = names->value;
            return true;
        }
    }

    return false;
}

static bool accept_uint(struct root_signature_parser *parser, unsigned int *value)
{
    const char *ptr;
    uint64_t v = 0;

    skip_spaces(parser);
    for (ptr = parser->ptr; *ptr >= '0' && *ptr <= '9'; ++ptr)
    {
        if ((v = v * 10 + (*ptr - '0')) > UINT_MAX)
            return false;
    }
    if (ptr == parser->ptr)
        return false;
    parser->ptr = ptr;
    *value = v;
    return true;
}

static bool accept_float(struct root_signature_parser *parser, float *value)
{
    const char *digits;
    char *end;
    float v;

    skip_spaces(parser);
    digits = parser->ptr;
    if (*digits == '+' || *digits == '-')
        ++digits;
    if (*digits == '.')
        ++digits;
    if (*digits < '0' || *digits > '9')
        return false;
    v = vkd3d_parse_float(parser->ptr, &end, parser->ctx->c_locale);
    if (end == parser->ptr)
        return false;
    if (*end == 'f' || *end == 'F')
        ++end;
    parser->ptr = end;
    *value = v;
    return true;
}

static bool accept_register(struct root_signature_parser *parser, char letter, unsigned int *index)
{
    const char *start;

    skip_spaces(parser);
    start = parser->ptr;
    if (*start != letter || start[1] < '0' || start[1] > '9')
        return false;
    ++parser->ptr;
    if (!accept_uint(parser, index))
    {
        parser->ptr = start;
        return false;
    }
    while (is_word_char(*parser->ptr))
        ++parser->ptr;
    return true;
}

static bool parse_flags(struct root_signature_parser *parser,
        const struct root_signature_name *names, unsigned int *flags)
{
    unsigned int flag;

    *flags = 0;
    do
    {
        if (accept_name(parser, names, &flag))
            *flags |= flag;
        else if (!accept_word(parser, "0"))
            return root_signature_error(parser, "a flag or 0");
    } while (accept_char(parser, '|'));

    return true;
}

static bool parse_argument_value(struct root_signature_parser *parser, unsigned int index,
        const struct root_signature_name *flag_names, struct root_signature_arguments *arguments)
{
    void *field = (char *)arguments + argument_descs[index].field;

    switch (argument_descs[index].type)
    {
        case ROOT_VALUE_COUNT:
            if (accept_word(parser, "unbounded"))
            {
                *(unsigned int *)field = UINT_MAX;
                return true;
            }
            break;

        case ROOT_VALUE_OFFSET:
            if (accept_word(parser, "DESCRIPTOR_RANGE_OFFSET_APPEND"))
            {
                *(unsigned int *)field = UINT_MAX;
                return true;
            }
            break;

        case ROOT_VALUE_FLOAT:
            return accept_float(parser, field) || root_signature_error(parser, "a number");

        case ROOT_VALUE_NAME:
            return accept_name(parser, argument_descs[index].names, field)
                    || root_signature_error(parser, "a valid value");

        case ROOT_VALUE_FLAGS:
            return parse_flags(parser, flag_names, field);

        case ROOT_VALUE_UINT:
            break;
    }

    return accept_uint(parser, field) || root_signature_error(parser, "an unsigned integer");
}

static bool parse_argument(struct root_signature_parser *parser, uint32_t allowed, char register_letter,
        const struct root_signature_name *flag_names, struct root_signature_arguments *arguments)
{
    uint32_t argument = 0;
    unsigned int i;

    if ((allowed & ROOT_ARGUMENT_REGISTER)
            && accept_register(parser, register_letter, &arguments->shader_register))
    {
        argument = ROOT_ARGUMENT_REGISTER;
    }
    else
    {
        for (i = 0; i < ARRAY_SIZE(argument_descs); ++i)
        {
            if ((argument_descs[i].argument & allowed) && accept_word(parser, argument_descs[i].name))
                break;
        }
        if (i == ARRAY_SIZE(argument_descs))
            return root_signature_error(parser, "an argument");
        argument = argument_descs[i].argument;
        if (!accept_char(parser, '='))
            return root_signature_error(parser, "'='");
        if (!parse_argument_value(parser, i, flag_names, arguments))
            return false;
    }

    if (arguments->given & argument)
        return root_signature_error(parser, "each argument only once");
    arguments->given |= argument;
    return true;
}

static bool parse_arguments(struct root_signature_parser *parser, uint32_t allowed, uint32_t required,
        char register_letter, const struct root_signature_name *flag_names, struct root_signature_arguments *arguments)
{
    if (!accept_char(parser, '('))
        return root_signature_error(parser, "'('");
    do
    {
        if (!parse_argument(parser, allowed, register_letter, flag_names, arguments))
            return false;
    } while (accept_char(parser, ','));
    if (!accept_char(parser, ')'))
        return root_signature_error(parser, "')'");
    if ((arguments->given & required) != required)
        return root_signature_error(parser, "a register and every required argument before");
    if (arguments->space >= 0xfffffff0)
        return root_signature_error(parser, "a register space that is not reserved before");
    return true;
}

static struct vkd3d_shader_root_parameter1 *add_parameter(struct root_signature_parser *parser,
        enum vkd3d_shader_root_parameter_type type)
{
    struct vkd3d_shader_root_parameter1 *parameter;

    if (!hlsl_array_reserve(parser->ctx, (void **)&parser->parameters, &parser->parameters_capacity,
            parser->parameter_count + 1, sizeof(*parser->parameters)))
        return NULL;
    parameter = &parser->parameters[parser->parameter_count++];
    memset(parameter, 0, sizeof(*parameter));
    parameter->parameter_type = type;
    return parameter;
}

static bool parse_root_descriptor(struct root_signature_parser *parser,
        enum vkd3d_shader_root_parameter_type type, char register_letter)
{
    struct root_signature_arguments arguments = {0};
    struct vkd3d_shader_root_parameter1 *parameter;

    if (!parse_arguments(parser, ROOT_ARGUMENTS_DESCRIPTOR, ROOT_ARGUMENT_REGISTER,
            register_letter, descriptor_flags, &arguments))
        return false;
    if (arguments.flags & (arguments.flags - 1))
        return root_signature_error(parser, "at most one DATA flag before");
    if (!(parameter = add_parameter(parser, type)))
        return false;
    parameter->shader_visibility = arguments.visibility;
    parameter->u.descriptor.shader_register = arguments.shader_register;
    parameter->u.descriptor.register_space = arguments.space;
    parameter->u.descriptor.flags = arguments.flags;
    return true;
}

static bool parse_root_constants(struct root_signature_parser *parser)
{
    struct root_signature_arguments arguments = {0};
    struct vkd3d_shader_root_parameter1 *parameter;

    if (!parse_arguments(parser, ROOT_ARGUMENTS_CONSTANTS,
            ROOT_ARGUMENT_REGISTER | ROOT_ARGUMENT_VALUE_COUNT, 'b', NULL, &arguments))
        return false;
    if (!(parameter = add_parameter(parser, VKD3D_SHADER_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS)))
        return false;
    parameter->shader_visibility = arguments.visibility;
    parameter->u.constants.shader_register = arguments.shader_register;
    parameter->u.constants.register_space = arguments.space;
    parameter->u.constants.value_count = arguments.count;
    return true;
}

static bool parse_descriptor_range(struct root_signature_parser *parser,
        enum vkd3d_shader_descriptor_type type, struct vkd3d_shader_descriptor_range1 *range)
{
    static const char register_letters[] =
    {
        [VKD3D_SHADER_DESCRIPTOR_TYPE_SRV] = 't',
        [VKD3D_SHADER_DESCRIPTOR_TYPE_UAV] = 'u',
        [VKD3D_SHADER_DESCRIPTOR_TYPE_CBV] = 'b',
        [VKD3D_SHADER_DESCRIPTOR_TYPE_SAMPLER] = 's',
    };
    static const unsigned int data_flags = VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE
            | VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE
            | VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_STATIC;
    static const unsigned int volatile_static = VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE
            | VKD3D_SHADER_DESCRIPTOR_RANGE_FLAG_DATA_STATIC;
    struct root_signature_arguments arguments = {.count = 1, .offset = UINT_MAX};
    unsigned int data;

    if (!parse_arguments(parser, ROOT_ARGUMENTS_RANGE, ROOT_ARGUMENT_REGISTER,
            register_letters[type], range_flags, &arguments))
        return false;
    data = arguments.flags & data_flags;
    if ((data & (data - 1)) || (arguments.flags & volatile_static) == volatile_static
            || (data && type == VKD3D_SHADER_DESCRIPTOR_TYPE_SAMPLER))
        return root_signature_error(parser, "flags that go together before");
    range->range_type = type;
    range->descriptor_count = arguments.count;
    range->base_shader_register = arguments.shader_register;
    range->register_space = arguments.space;
    range->flags = arguments.flags;
    range->descriptor_table_offset = arguments.offset;
    return true;
}

static bool parse_descriptor_table(struct root_signature_parser *parser)
{
    struct vkd3d_shader_descriptor_range1 *ranges = NULL;
    struct root_signature_arguments arguments = {0};
    struct vkd3d_shader_root_parameter1 *parameter;
    size_t count = 0, capacity = 0;
    unsigned int type;

    if (!accept_char(parser, '('))
        return root_signature_error(parser, "'('");
    do
    {
        if (accept_name(parser, range_types, &type))
        {
            if (!hlsl_array_reserve(parser->ctx, (void **)&ranges, &capacity, count + 1, sizeof(*ranges))
                    || !parse_descriptor_range(parser, type, &ranges[count]))
                goto fail;
            ++count;
        }
        else if (!parse_argument(parser, ROOT_ARGUMENT_VISIBILITY, 0, NULL, &arguments))
        {
            goto fail;
        }
    } while (accept_char(parser, ','));

    if (!accept_char(parser, ')'))
    {
        root_signature_error(parser, "')'");
        goto fail;
    }
    if (!(parameter = add_parameter(parser, VKD3D_SHADER_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)))
        goto fail;
    parameter->shader_visibility = arguments.visibility;
    parameter->u.descriptor_table.descriptor_range_count = count;
    parameter->u.descriptor_table.descriptor_ranges = ranges;
    return true;

fail:
    vkd3d_free(ranges);
    return false;
}

static bool parse_static_sampler(struct root_signature_parser *parser)
{
    struct root_signature_arguments arguments =
    {
        .filter = VKD3D_SHADER_FILTER_ANISOTROPIC,
        .address_u = VKD3D_SHADER_TEXTURE_ADDRESS_MODE_WRAP,
        .address_v = VKD3D_SHADER_TEXTURE_ADDRESS_MODE_WRAP,
        .address_w = VKD3D_SHADER_TEXTURE_ADDRESS_MODE_WRAP,
        .max_anisotropy = 16,
        .comparison_func = VKD3D_SHADER_COMPARISON_FUNC_LESS_EQUAL,
        .border_colour = VKD3D_SHADER_STATIC_BORDER_COLOUR_OPAQUE_WHITE,
        .max_lod = FLT_MAX,
    };
    struct vkd3d_shader_static_sampler_desc *sampler;

    if (!parse_arguments(parser, ROOT_ARGUMENTS_SAMPLER, ROOT_ARGUMENT_REGISTER, 's', NULL, &arguments))
        return false;
    if (!(arguments.mip_lod_bias >= -16.0f && arguments.mip_lod_bias <= 15.99f))
        return root_signature_error(parser, "a mipLODBias between -16.0 and 15.99 before");
    if (!hlsl_array_reserve(parser->ctx, (void **)&parser->samplers, &parser->samplers_capacity,
            parser->sampler_count + 1, sizeof(*parser->samplers)))
        return false;
    sampler = &parser->samplers[parser->sampler_count++];
    sampler->filter = arguments.filter;
    sampler->address_u = arguments.address_u;
    sampler->address_v = arguments.address_v;
    sampler->address_w = arguments.address_w;
    sampler->mip_lod_bias = arguments.mip_lod_bias;
    sampler->max_anisotropy = arguments.max_anisotropy;
    sampler->comparison_func = arguments.comparison_func;
    sampler->border_colour = arguments.border_colour;
    sampler->min_lod = arguments.min_lod;
    sampler->max_lod = arguments.max_lod;
    sampler->shader_register = arguments.shader_register;
    sampler->register_space = arguments.space;
    sampler->shader_visibility = arguments.visibility;
    return true;
}

static bool parse_root_flags(struct root_signature_parser *parser)
{
    if (parser->has_flags)
        return root_signature_error(parser, "RootFlags only once");
    parser->has_flags = true;
    if (!accept_char(parser, '('))
        return root_signature_error(parser, "'('");
    if (!parse_flags(parser, signature_flags, &parser->flags))
        return false;
    return accept_char(parser, ')') || root_signature_error(parser, "')'");
}

static bool parse_element(struct root_signature_parser *parser)
{
    if (accept_word(parser, "RootFlags"))
        return parse_root_flags(parser);
    if (accept_word(parser, "RootConstants"))
        return parse_root_constants(parser);
    if (accept_word(parser, "CBV"))
        return parse_root_descriptor(parser, VKD3D_SHADER_ROOT_PARAMETER_TYPE_CBV, 'b');
    if (accept_word(parser, "SRV"))
        return parse_root_descriptor(parser, VKD3D_SHADER_ROOT_PARAMETER_TYPE_SRV, 't');
    if (accept_word(parser, "UAV"))
        return parse_root_descriptor(parser, VKD3D_SHADER_ROOT_PARAMETER_TYPE_UAV, 'u');
    if (accept_word(parser, "DescriptorTable"))
        return parse_descriptor_table(parser);
    if (accept_word(parser, "StaticSampler"))
        return parse_static_sampler(parser);
    return root_signature_error(parser, "a root signature element");
}

static bool parse_elements(struct root_signature_parser *parser)
{
    skip_spaces(parser);
    while (*parser->ptr)
    {
        if (!parse_element(parser))
            return false;
        skip_spaces(parser);
        if (*parser->ptr && !accept_char(parser, ','))
            return root_signature_error(parser, "','");
        skip_spaces(parser);
    }
    return true;
}

static void serialize_root_signature(struct root_signature_parser *parser, struct vkd3d_shader_code *rts0)
{
    struct vkd3d_shader_versioned_root_signature_desc desc =
    {
        .version = VKD3D_SHADER_ROOT_SIGNATURE_VERSION_1_1,
        .u.v_1_1 =
        {
            .parameter_count = parser->parameter_count,
            .parameters = parser->parameters,
            .static_sampler_count = parser->sampler_count,
            .static_samplers = parser->samplers,
            .flags = parser->flags,
        },
    };
    struct vkd3d_shader_dxbc_desc dxbc_desc;
    struct vkd3d_shader_code dxbc;
    char *messages = NULL;
    void *code;
    int ret;

    if ((ret = vkd3d_shader_serialize_root_signature(&desc, &dxbc, &messages)) < 0)
    {
        if (ret == VKD3D_ERROR_OUT_OF_MEMORY)
            parser->ctx->result = ret;
        else
            hlsl_error(parser->ctx, parser->loc, VKD3D_SHADER_ERROR_HLSL_INVALID_ROOT_SIGNATURE,
                    "Invalid root signature: %s", messages ? messages : "");
        vkd3d_shader_free_messages(messages);
        return;
    }
    vkd3d_shader_free_messages(messages);

    if ((ret = vkd3d_shader_parse_dxbc(&dxbc, 0, &dxbc_desc, NULL)) < 0)
    {
        parser->ctx->result = ret;
    }
    else
    {
        VKD3D_ASSERT(dxbc_desc.section_count == 1);
        VKD3D_ASSERT(dxbc_desc.sections[0].tag == TAG_RTS0);
        if ((code = hlsl_alloc(parser->ctx, dxbc_desc.sections[0].data.size)))
        {
            memcpy(code, dxbc_desc.sections[0].data.code, dxbc_desc.sections[0].data.size);
            rts0->code = code;
            rts0->size = dxbc_desc.sections[0].data.size;
        }
        vkd3d_shader_free_dxbc(&dxbc_desc);
    }
    vkd3d_shader_free_shader_code(&dxbc);
}

void hlsl_parse_root_signature(struct hlsl_ctx *ctx, const struct vkd3d_shader_location *loc,
        const char *string, struct vkd3d_shader_code *rts0)
{
    struct root_signature_parser parser = {.ctx = ctx, .loc = loc, .ptr = string};
    size_t i;

    if (parse_elements(&parser))
        serialize_root_signature(&parser, rts0);

    for (i = 0; i < parser.parameter_count; ++i)
    {
        if (parser.parameters[i].parameter_type == VKD3D_SHADER_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)
            vkd3d_free((void *)parser.parameters[i].u.descriptor_table.descriptor_ranges);
    }
    vkd3d_free(parser.parameters);
    vkd3d_free(parser.samplers);
}
