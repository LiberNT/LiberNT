/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Expression language of Windows.UI.Composition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "windef.h"
#include "winbase.h"

#include "expression.h"

#define MAX_HEIGHT 128
#define MAX_LENGTH 65536
#define PI 3.14159265358979323846f

enum node_kind
{
    NODE_VALUE,
    NODE_NAME,
    NODE_MEMBER,
    NODE_NEGATE,
    NODE_NOT,
    NODE_BINARY,
    NODE_CHOICE,
    NODE_CALL,
};

enum operator
{
    OP_OR,
    OP_AND,
    OP_EQUAL,
    OP_NOT_EQUAL,
    OP_LESS_EQUAL,
    OP_GREATER_EQUAL,
    OP_LESS,
    OP_GREATER,
    OP_ADD,
    OP_SUBTRACT,
    OP_MULTIPLY,
    OP_DIVIDE,
    OP_MODULO,
};

enum function
{
    FUNCTION_ABS,
    FUNCTION_ACOS,
    FUNCTION_ASIN,
    FUNCTION_ATAN,
    FUNCTION_CEIL,
    FUNCTION_CLAMP,
    FUNCTION_COLOR_HSL,
    FUNCTION_COLOR_LERP,
    FUNCTION_COLOR_LERP_HSL,
    FUNCTION_COLOR_RGB,
    FUNCTION_CONCATENATE,
    FUNCTION_COS,
    FUNCTION_CROSS,
    FUNCTION_DISTANCE,
    FUNCTION_DISTANCE_SQUARED,
    FUNCTION_DOT,
    FUNCTION_FLOOR,
    FUNCTION_INVERSE,
    FUNCTION_LENGTH,
    FUNCTION_LENGTH_SQUARED,
    FUNCTION_LERP,
    FUNCTION_LN,
    FUNCTION_LOG10,
    FUNCTION_MATRIX3X2,
    FUNCTION_MATRIX3X2_ROTATION,
    FUNCTION_MATRIX3X2_SCALE,
    FUNCTION_MATRIX3X2_SKEW,
    FUNCTION_MATRIX3X2_TRANSLATION,
    FUNCTION_MATRIX4X4,
    FUNCTION_MATRIX4X4_AXIS_ANGLE,
    FUNCTION_MATRIX4X4_PERSPECTIVE,
    FUNCTION_MATRIX4X4_PERSPECTIVE_FIELD,
    FUNCTION_MATRIX4X4_PERSPECTIVE_OFF_CENTER,
    FUNCTION_MATRIX4X4_QUATERNION,
    FUNCTION_MATRIX4X4_ROTATION_X,
    FUNCTION_MATRIX4X4_ROTATION_Y,
    FUNCTION_MATRIX4X4_ROTATION_Z,
    FUNCTION_MATRIX4X4_SCALE,
    FUNCTION_MATRIX4X4_TRANSLATION,
    FUNCTION_MATRIX4X4_YAW_PITCH_ROLL,
    FUNCTION_MAX,
    FUNCTION_MIN,
    FUNCTION_MOD,
    FUNCTION_NORMALIZE,
    FUNCTION_POW,
    FUNCTION_QUATERNION,
    FUNCTION_QUATERNION_AXIS_ANGLE,
    FUNCTION_QUATERNION_MATRIX,
    FUNCTION_QUATERNION_YAW_PITCH_ROLL,
    FUNCTION_ROUND,
    FUNCTION_SCALE,
    FUNCTION_SIN,
    FUNCTION_SLERP,
    FUNCTION_SQRT,
    FUNCTION_SQUARE,
    FUNCTION_TAN,
    FUNCTION_TO_DEGREES,
    FUNCTION_TO_RADIANS,
    FUNCTION_TRANSFORM,
    FUNCTION_VECTOR2,
    FUNCTION_VECTOR3,
    FUNCTION_VECTOR4,
};

static const struct
{
    const char *name;
    enum function function;
}
functions[] =
{
    { "abs", FUNCTION_ABS },
    { "acos", FUNCTION_ACOS },
    { "asin", FUNCTION_ASIN },
    { "atan", FUNCTION_ATAN },
    { "ceil", FUNCTION_CEIL },
    { "clamp", FUNCTION_CLAMP },
    { "colorhsl", FUNCTION_COLOR_HSL },
    { "colorlerp", FUNCTION_COLOR_LERP },
    { "colorlerphsl", FUNCTION_COLOR_LERP_HSL },
    { "colorlerprgb", FUNCTION_COLOR_LERP },
    { "colorrgb", FUNCTION_COLOR_RGB },
    { "concatenate", FUNCTION_CONCATENATE },
    { "cos", FUNCTION_COS },
    { "distance", FUNCTION_DISTANCE },
    { "distancesquared", FUNCTION_DISTANCE_SQUARED },
    { "floor", FUNCTION_FLOOR },
    { "inverse", FUNCTION_INVERSE },
    { "length", FUNCTION_LENGTH },
    { "lengthsquared", FUNCTION_LENGTH_SQUARED },
    { "lerp", FUNCTION_LERP },
    { "ln", FUNCTION_LN },
    { "log10", FUNCTION_LOG10 },
    { "matrix3x2", FUNCTION_MATRIX3X2 },
    { "matrix3x2.createfromscale", FUNCTION_MATRIX3X2_SCALE },
    { "matrix3x2.createfromtranslation", FUNCTION_MATRIX3X2_TRANSLATION },
    { "matrix3x2.createrotation", FUNCTION_MATRIX3X2_ROTATION },
    { "matrix3x2.createscale", FUNCTION_MATRIX3X2_SCALE },
    { "matrix3x2.createskew", FUNCTION_MATRIX3X2_SKEW },
    { "matrix3x2.createtranslation", FUNCTION_MATRIX3X2_TRANSLATION },
    { "matrix4x4", FUNCTION_MATRIX4X4 },
    { "matrix4x4.createfromaxisangle", FUNCTION_MATRIX4X4_AXIS_ANGLE },
    { "matrix4x4.createfromquaternion", FUNCTION_MATRIX4X4_QUATERNION },
    { "matrix4x4.createfromscale", FUNCTION_MATRIX4X4_SCALE },
    { "matrix4x4.createfromtranslation", FUNCTION_MATRIX4X4_TRANSLATION },
    { "matrix4x4.createfromyawpitchroll", FUNCTION_MATRIX4X4_YAW_PITCH_ROLL },
    { "matrix4x4.createperspective", FUNCTION_MATRIX4X4_PERSPECTIVE },
    { "matrix4x4.createperspectivefieldofview", FUNCTION_MATRIX4X4_PERSPECTIVE_FIELD },
    { "matrix4x4.createperspectiveoffcenter", FUNCTION_MATRIX4X4_PERSPECTIVE_OFF_CENTER },
    { "matrix4x4.createrotationx", FUNCTION_MATRIX4X4_ROTATION_X },
    { "matrix4x4.createrotationy", FUNCTION_MATRIX4X4_ROTATION_Y },
    { "matrix4x4.createrotationz", FUNCTION_MATRIX4X4_ROTATION_Z },
    { "matrix4x4.createscale", FUNCTION_MATRIX4X4_SCALE },
    { "matrix4x4.createtranslation", FUNCTION_MATRIX4X4_TRANSLATION },
    { "max", FUNCTION_MAX },
    { "min", FUNCTION_MIN },
    { "mod", FUNCTION_MOD },
    { "normalize", FUNCTION_NORMALIZE },
    { "pow", FUNCTION_POW },
    { "quaternion", FUNCTION_QUATERNION },
    { "quaternion.createfromaxisangle", FUNCTION_QUATERNION_AXIS_ANGLE },
    { "quaternion.createfromrotationmatrix", FUNCTION_QUATERNION_MATRIX },
    { "quaternion.createfromyawpitchroll", FUNCTION_QUATERNION_YAW_PITCH_ROLL },
    { "round", FUNCTION_ROUND },
    { "scale", FUNCTION_SCALE },
    { "sin", FUNCTION_SIN },
    { "slerp", FUNCTION_SLERP },
    { "sqrt", FUNCTION_SQRT },
    { "square", FUNCTION_SQUARE },
    { "tan", FUNCTION_TAN },
    { "todegrees", FUNCTION_TO_DEGREES },
    { "toradians", FUNCTION_TO_RADIANS },
    { "transform", FUNCTION_TRANSFORM },
    { "vector2", FUNCTION_VECTOR2 },
    { "vector2.dot", FUNCTION_DOT },
    { "vector3", FUNCTION_VECTOR3 },
    { "vector3.cross", FUNCTION_CROSS },
    { "vector4", FUNCTION_VECTOR4 },
};

struct node
{
    enum node_kind kind;
    UINT detail;
    UINT height;
    UINT start;
    UINT length;
    enum value_type type;
    FLOAT number;
    struct node *child;
    struct node *next;
};

struct expression
{
    LONG ref;
    struct node *root;
    UINT node_count;
    UINT length;
    WCHAR *text;
    struct node nodes[1];
};

struct parser
{
    struct expression *expression;
    UINT position;
    UINT depth;
};

struct evaluation
{
    const struct expression *expression;
    expression_resolver resolve;
    void *context;
    BOOL *endless;
};

static BOOL is_digit(WCHAR c)
{
    return c >= '0' && c <= '9';
}

static BOOL is_letter(WCHAR c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static WCHAR lower(WCHAR c)
{
    return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

static BOOL is_name(const WCHAR *text, UINT length, const char *name)
{
    UINT i;

    for (i = 0; i < length; ++i)
        if (!name[i] || lower(text[i]) != (unsigned char)name[i])
            return FALSE;
    return !name[length];
}

/* ==================== Parser ==================== */

static struct node *parse_choice(struct parser *parser);

static WCHAR peek(struct parser *parser)
{
    const struct expression *expression = parser->expression;
    WCHAR c;

    while (parser->position < expression->length)
    {
        c = expression->text[parser->position];
        if (c != ' ' && (c < '\t' || c > '\r'))
            return c;
        ++parser->position;
    }
    return 0;
}

static BOOL accept(struct parser *parser, const char *token)
{
    const struct expression *expression = parser->expression;
    UINT i;

    peek(parser);
    for (i = 0; token[i]; ++i)
        if (parser->position + i >= expression->length || expression->text[parser->position + i] != (unsigned char)token[i])
            return FALSE;
    parser->position += i;
    return TRUE;
}

/* Every node stands for at least one character of the text, which bounds their number. */
static struct node *new_node(struct parser *parser, enum node_kind kind, UINT detail, struct node *child)
{
    struct expression *expression = parser->expression;
    struct node *node = &expression->nodes[expression->node_count++];

    node->kind = kind;
    node->detail = detail;
    node->child = child;
    for (node->height = 1; child; child = child->next)
        node->height = max(node->height, child->height + 1);
    return node->height > MAX_HEIGHT ? NULL : node;
}

static struct node *new_value(struct parser *parser, enum value_type type, FLOAT number)
{
    struct node *node = new_node(parser, NODE_VALUE, 0, NULL);

    node->type = type;
    node->number = number;
    return node;
}

static struct node *parse_number(struct parser *parser)
{
    const struct expression *expression = parser->expression;
    const WCHAR *text = expression->text;
    UINT position = parser->position, digits = 0;
    int scale = 0;
    double number = 0.0;

    for (; position < expression->length && is_digit(text[position]); ++position, ++digits)
        number = number * 10.0 + (text[position] - '0');
    if (position < expression->length && text[position] == '.')
    {
        for (++position; position < expression->length && is_digit(text[position]); ++position, ++digits, --scale)
            number = number * 10.0 + (text[position] - '0');
    }
    if (!digits)
        return NULL;
    if (position < expression->length && lower(text[position]) == 'f')
        ++position;
    if (position < expression->length && is_letter(text[position]))
        return NULL;
    parser->position = position;
    if (number != 0.0)
        number *= pow(10.0, scale);
    return new_value(parser, VALUE_SCALAR, (FLOAT)number);
}

static UINT read_name(struct parser *parser)
{
    const struct expression *expression = parser->expression;
    UINT position = parser->position;

    if (position >= expression->length || !is_letter(expression->text[position]))
        return 0;
    while (position < expression->length && (is_letter(expression->text[position]) || is_digit(expression->text[position])))
        ++position;
    return position - parser->position;
}

static struct node *parse_call(struct parser *parser, const WCHAR *name, UINT length)
{
    struct node *first = NULL, **last = &first;
    UINT i;

    for (i = 0; i < ARRAYSIZE(functions) && !is_name(name, length, functions[i].name); ++i)
        ;
    if (i == ARRAYSIZE(functions))
        return NULL;
    do
    {
        if (first && accept(parser, ")"))
            return new_node(parser, NODE_CALL, functions[i].function, first);
        if (!(*last = parse_choice(parser)))
            return NULL;
        last = &(*last)->next;
    }
    while (accept(parser, ","));
    if (!accept(parser, ")"))
        return NULL;
    return new_node(parser, NODE_CALL, functions[i].function, first);
}

static struct node *parse_name(struct parser *parser)
{
    const WCHAR *text = parser->expression->text;
    const UINT start = parser->position;
    UINT length, end, parts = 0, first = 0;
    BOOL target = FALSE, spaced = FALSE;
    struct node *node;

    for (;;)
    {
        if (!(length = read_name(parser)))
            return NULL;
        if (!parts++)
            first = length;
        else if (parts == 2)
            target = is_name(text + start, first, "this") && is_name(text + parser->position, length, "target");
        end = parser->position += length;
        if (!accept(parser, "."))
            break;
        spaced |= parser->position != end + 1;
        if (target && parts == 2 && spaced)
            return NULL;
    }
    length = end - start;
    if (accept(parser, "("))
        return spaced ? NULL : parse_call(parser, text + start, length);
    if (is_name(text + start, first, "pi"))
        return new_value(parser, VALUE_SCALAR, PI);
    if (is_name(text + start, first, "true"))
        return new_value(parser, VALUE_BOOLEAN, 1.0f);
    if (is_name(text + start, first, "false"))
        return new_value(parser, VALUE_BOOLEAN, 0.0f);
    if (!(node = new_node(parser, NODE_NAME, 0, NULL)))
        return NULL;
    node->start = start;
    node->length = length;
    return node;
}

static struct node *parse_primary(struct parser *parser)
{
    struct node *node;
    WCHAR c = peek(parser);
    UINT start, length;

    if (accept(parser, "("))
    {
        if (!(node = parse_choice(parser)) || !accept(parser, ")"))
            return NULL;
    }
    else if (is_digit(c) || c == '.')
        return parse_number(parser);
    else if (!(node = parse_name(parser)))
        return NULL;
    while (accept(parser, "."))
    {
        start = parser->position;
        if (!(length = read_name(parser)))
            return NULL;
        parser->position += length;
        if (!(node = new_node(parser, NODE_MEMBER, 0, node)))
            return NULL;
        node->start = start;
        node->length = length;
    }
    return node;
}

static struct node *parse_unary(struct parser *parser)
{
    struct node *node = NULL;
    WCHAR c = peek(parser);

    if (c != '-' && c != '!')
        return parse_primary(parser);
    ++parser->position;
    if (c == '!' && peek(parser) == '!')
        return NULL;
    if (++parser->depth <= MAX_HEIGHT && (node = parse_unary(parser)))
        node = new_node(parser, c == '-' ? NODE_NEGATE : NODE_NOT, 0, node);
    --parser->depth;
    return node;
}

static struct node *parse_binary(struct parser *parser, UINT level)
{
    static const struct
    {
        const char *token;
        UINT level;
    }
    operators[] =
    {
        [OP_OR] = { "||", 0 },
        [OP_AND] = { "&&", 0 },
        [OP_EQUAL] = { "==", 1 },
        [OP_NOT_EQUAL] = { "!=", 1 },
        [OP_LESS_EQUAL] = { "<=", 1 },
        [OP_GREATER_EQUAL] = { ">=", 1 },
        [OP_LESS] = { "<", 1 },
        [OP_GREATER] = { ">", 1 },
        [OP_ADD] = { "+", 2 },
        [OP_SUBTRACT] = { "-", 2 },
        [OP_MULTIPLY] = { "*", 3 },
        [OP_DIVIDE] = { "/", 3 },
        [OP_MODULO] = { "%", 3 },
    };
    struct node *left, *right;
    UINT i;

    if (level > 3)
        return parse_unary(parser);
    left = parse_binary(parser, level + 1);
    while (left)
    {
        for (i = 0; i < ARRAYSIZE(operators); ++i)
            if (operators[i].level == level && accept(parser, operators[i].token))
                break;
        if (i == ARRAYSIZE(operators))
            return left;
        if (!(right = parse_binary(parser, level + 1)))
            return NULL;
        left->next = right;
        left = new_node(parser, NODE_BINARY, i, left);
    }
    return NULL;
}

static struct node *parse_choice(struct parser *parser)
{
    struct node *node = NULL;

    if (++parser->depth <= MAX_HEIGHT && (node = parse_binary(parser, 0)) && accept(parser, "?"))
    {
        if (!(node->next = parse_choice(parser)) || !accept(parser, ":") || !(node->next->next = parse_choice(parser)))
            node = NULL;
        else
            node = new_node(parser, NODE_CHOICE, 0, node);
    }
    --parser->depth;
    return node;
}

HRESULT expression_create(const WCHAR *text, UINT length, struct expression **out)
{
    struct expression *expression;
    struct parser parser = { 0 };

    *out = NULL;
    if (!length || length > MAX_LENGTH)
        return E_INVALIDARG;
    if (!(expression = calloc(1, FIELD_OFFSET(struct expression, nodes[length]) + length * sizeof(*text))))
        return E_OUTOFMEMORY;
    expression->ref = 1;
    expression->length = length;
    expression->text = (WCHAR *)&expression->nodes[length];
    memcpy(expression->text, text, length * sizeof(*text));
    parser.expression = expression;
    if (!(expression->root = parse_choice(&parser)) || peek(&parser) || parser.position != length)
    {
        free(expression);
        return E_INVALIDARG;
    }
    *out = expression;
    return S_OK;
}

void expression_addref(struct expression *expression)
{
    InterlockedIncrement(&expression->ref);
}

void expression_release(struct expression *expression)
{
    if (expression && !InterlockedDecrement(&expression->ref))
        free(expression);
}

/* ==================== Values ==================== */

static BOOL is_vector(enum value_type type)
{
    return type == VALUE_VECTOR2 || type == VALUE_VECTOR3 || type == VALUE_VECTOR4;
}

static BOOL is_matrix(enum value_type type)
{
    return type == VALUE_MATRIX3X2 || type == VALUE_MATRIX4X4;
}

static void multiply_matrix(const struct value *a, const struct value *b, struct value *out)
{
    const BOOL flat = a->type == VALUE_MATRIX3X2;
    const UINT rows = flat ? 3 : 4, columns = flat ? 2 : 4;
    UINT i, j, k;

    for (i = 0; i < rows; ++i)
    {
        for (j = 0; j < columns; ++j)
        {
            FLOAT sum = flat && i == 2 ? b->v[4 + j] : 0.0f;

            for (k = 0; k < columns; ++k)
                sum += a->v[i * columns + k] * b->v[k * columns + j];
            out->v[i * columns + j] = sum;
        }
    }
}

static void multiply_quaternion(const FLOAT *a, const FLOAT *b, FLOAT *out)
{
    out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

static FLOAT dot(const struct value *a, const struct value *b)
{
    FLOAT sum = 0.0f;
    UINT i;

    for (i = 0; i < value_components[a->type]; ++i)
        sum += a->v[i] * b->v[i];
    return sum;
}

static FLOAT clamp_number(FLOAT x, FLOAT low, FLOAT high)
{
    return x < low ? low : x > high ? high : x;
}

static FLOAT round_to_even(FLOAT x)
{
    const FLOAT whole = floorf(x), rest = x - whole;

    return rest > 0.5f || (rest == 0.5f && fmodf(whole, 2.0f) != 0.0f) ? whole + 1.0f : whole;
}

static void normalize(const FLOAT *in, UINT count, FLOAT *out)
{
    FLOAT sum = 0.0f;
    UINT i;

    for (i = 0; i < count; ++i)
        sum += in[i] * in[i];
    for (i = 0; i < count; ++i)
        out[i] = sum > 0.0f ? in[i] / sqrtf(sum) : 0.0f;
}

/* Windows gives no result for a negative divisor. */
static FLOAT modulo(FLOAT x, FLOAT y)
{
    return y < 0.0f ? NAN : fmodf(x, y);
}

static BOOL calculate(enum operator op, const struct value *a, const struct value *b, struct value *out)
{
    const enum value_type type = a->type == VALUE_SCALAR ? b->type : a->type;
    const BOOL same = a->type == b->type, plain = type == VALUE_SCALAR || is_vector(type);
    UINT i;

    if (type == VALUE_BOOLEAN || b->type == VALUE_BOOLEAN || type == VALUE_COLOR || b->type == VALUE_COLOR)
        return FALSE;
    if (!same && op != OP_MULTIPLY)
        return FALSE;
    if (op == OP_MODULO && type != VALUE_SCALAR)
        return FALSE;
    if (!same && a->type != VALUE_SCALAR && b->type != VALUE_SCALAR)
        return FALSE;
    out->type = type;
    if (same && op == OP_MULTIPLY && is_matrix(type))
    {
        multiply_matrix(a, b, out);
        return TRUE;
    }
    if (same && op == OP_MULTIPLY && type == VALUE_QUATERNION)
    {
        multiply_quaternion(a->v, b->v, out->v);
        return TRUE;
    }
    /* Windows takes these and gives no result. */
    if ((same && op == OP_DIVIDE && type == VALUE_QUATERNION) || (!same && type == VALUE_QUATERNION))
    {
        for (i = 0; i < 4; ++i)
            out->v[i] = NAN;
        out->type = VALUE_QUATERNION;
        return TRUE;
    }
    if (same && !plain && (type == VALUE_QUATERNION || (op != OP_ADD && op != OP_SUBTRACT)))
        return FALSE;
    for (i = 0; i < value_components[type]; ++i)
    {
        const FLOAT x = a->v[a->type == VALUE_SCALAR ? 0 : i], y = b->v[b->type == VALUE_SCALAR ? 0 : i];

        out->v[i] = op == OP_ADD ? x + y : op == OP_SUBTRACT ? x - y : op == OP_MULTIPLY ? x * y : op == OP_DIVIDE ? x / y : modulo(x, y);
    }
    return TRUE;
}

static BOOL compare(enum operator op, const struct value *a, const struct value *b, struct value *out)
{
    BOOL equal = TRUE, result;
    UINT i;

    if (a->type != b->type || (op >= OP_LESS_EQUAL && a->type != VALUE_SCALAR))
        return FALSE;
    for (i = 0; i < value_components[a->type]; ++i)
        equal &= a->v[i] == b->v[i];
    switch (op)
    {
        case OP_EQUAL: result = equal; break;
        case OP_NOT_EQUAL: result = !equal; break;
        case OP_LESS_EQUAL: result = a->v[0] <= b->v[0]; break;
        case OP_GREATER_EQUAL: result = a->v[0] >= b->v[0]; break;
        case OP_LESS: result = a->v[0] < b->v[0]; break;
        default: result = a->v[0] > b->v[0]; break;
    }
    out->type = VALUE_BOOLEAN;
    out->v[0] = result ? 1.0f : 0.0f;
    return TRUE;
}

static BOOL take_member(const struct value *value, const WCHAR *name, UINT length, struct value *out)
{
    static const enum value_type types[] = { VALUE_SCALAR, VALUE_VECTOR2, VALUE_VECTOR3, VALUE_VECTOR4 };
    const UINT rows = value->type == VALUE_MATRIX3X2 ? 3 : 4, columns = value->type == VALUE_MATRIX3X2 ? 2 : 4;
    struct value result;
    UINT i, index;

    if (is_matrix(value->type))
    {
        if (length % 3 == 1 && name[length - 1] == '_')
            --length;
        if (!length || length % 3 || length > 12)
            return FALSE;
        for (i = 0; i < length / 3; ++i)
        {
            const WCHAR *cell = &name[i * 3];

            if (cell[0] != '_' || cell[1] < '1' || cell[1] >= '1' + rows || cell[2] < '1' || cell[2] >= '1' + columns)
                return FALSE;
            result.v[i] = value->v[(cell[1] - '1') * columns + cell[2] - '1'];
        }
        memcpy(out->v, result.v, i * sizeof(*result.v));
        out->type = types[i - 1];
        return TRUE;
    }
    if (!length || length > 4 || !is_vector(value->type))
        return FALSE;
    for (i = 0; i < length; ++i)
    {
        const WCHAR letter = lower(name[i]);

        if (letter != 'w' && (letter < 'x' || letter > 'z'))
            return FALSE;
        index = letter == 'w' ? 3 : letter - 'x';
        if (index >= value_components[value->type])
            return FALSE;
        result.v[i] = value->v[index];
    }
    memcpy(out->v, result.v, length * sizeof(*result.v));
    out->type = types[length - 1];
    return TRUE;
}

/* A matrix without an inverse gives infinite cells, which nobody uses. */
static void invert_matrix(const struct value *in, struct value *out)
{
    const UINT size = in->type == VALUE_MATRIX3X2 ? 3 : 4, columns = in->type == VALUE_MATRIX3X2 ? 2 : 4;
    double cells[4][8] = { { 0.0 } };
    UINT i, j, k, best;

    for (i = 0; i < size; ++i)
    {
        for (j = 0; j < columns; ++j)
            cells[i][j] = in->v[i * columns + j];
        if (columns < size)
            cells[i][columns] = i == columns;
        cells[i][size + i] = 1.0;
    }
    for (i = 0; i < size; ++i)
    {
        for (best = i, j = i + 1; j < size; ++j)
            if (fabs(cells[j][i]) > fabs(cells[best][i]))
                best = j;
        for (j = 0; j < 2 * size; ++j)
        {
            const double cell = cells[i][j];

            cells[i][j] = cells[best][j];
            cells[best][j] = cell;
        }
        for (j = 2 * size; j-- > i;)
            cells[i][j] /= cells[i][i];
        for (k = 0; k < size; ++k)
        {
            if (k == i)
                continue;
            for (j = 2 * size; j-- > i;)
                cells[k][j] -= cells[k][i] * cells[i][j];
        }
    }
    out->type = in->type;
    for (i = 0; i < size; ++i)
        for (j = 0; j < columns; ++j)
            out->v[i * columns + j] = (FLOAT)cells[i][size + j];
}

/* ==================== Colors ==================== */

static void color_to_hsl(const FLOAT *color, FLOAT *hsl)
{
    const FLOAT r = color[1] / 255.0f, g = color[2] / 255.0f, b = color[3] / 255.0f;
    const FLOAT high = max(max(r, g), b), low = min(min(r, g), b), range = high - low;

    hsl[0] = hsl[1] = 0.0f;
    hsl[2] = (high + low) / 2.0f;
    if (range <= 0.0f)
        return;
    hsl[1] = hsl[2] > 0.5f ? range / (2.0f - high - low) : range / (high + low);
    if (high == r)
        hsl[0] = (g - b) / range + (g < b ? 6.0f : 0.0f);
    else if (high == g)
        hsl[0] = (b - r) / range + 2.0f;
    else
        hsl[0] = (r - g) / range + 4.0f;
    hsl[0] *= PI / 3.0f;
}

static void color_from_hsl(FLOAT hue, FLOAT saturation, FLOAT lightness, FLOAT *color)
{
    static const UINT shifts[] = { 0, 8, 4 };
    const FLOAT amount = saturation * min(lightness, 1.0f - lightness);
    UINT i;

    for (i = 0; i < 3; ++i)
    {
        FLOAT k = fmodf(shifts[i] + hue * 6.0f / PI, 12.0f);

        if (k < 0.0f)
            k += 12.0f;
        color[1 + i] = 255.0f * (lightness - amount * max(min(min(k - 3.0f, 9.0f - k), 1.0f), -1.0f));
    }
}

static void mix_colors_hsl(const FLOAT *a, const FLOAT *b, FLOAT progress, FLOAT *out)
{
    FLOAT from[3], to[3];
    UINT i;

    color_to_hsl(a, from);
    color_to_hsl(b, to);
    if (from[1] == 0.0f)
        from[0] = to[0];
    if (to[1] == 0.0f)
        to[0] = from[0];
    if (to[0] - from[0] > PI)
        to[0] -= 2.0f * PI;
    else if (to[0] - from[0] < -PI)
        to[0] += 2.0f * PI;
    for (i = 0; i < 3; ++i)
        from[i] += (to[i] - from[i]) * progress;
    color_from_hsl(from[0], from[1], from[2], out);
    out[0] = a[0] + (b[0] - a[0]) * progress;
}

/* ==================== Functions ==================== */

static void mix_quaternions(const struct value *a, const struct value *b, FLOAT progress, struct value *out)
{
    FLOAT cosine = dot(a, b), from = 1.0f - progress, to = progress;
    const FLOAT sign = cosine < 0.0f ? -1.0f : 1.0f;
    UINT i;

    cosine *= sign;
    if (cosine < 0.999999f)
    {
        const FLOAT angle = acosf(cosine), sine = sinf(angle);

        from = sinf(from * angle) / sine;
        to = sinf(to * angle) / sine;
    }
    for (i = 0; i < 4; ++i)
        out->v[i] = from * a->v[i] + sign * to * b->v[i];
}

static void rotate_matrix(const FLOAT *axis, FLOAT angle, FLOAT *m)
{
    const FLOAT s = sinf(angle), c = cosf(angle), t = 1.0f - c;
    FLOAT unit[3], x, y, z;

    normalize(axis, 3, unit);
    x = unit[0];
    y = unit[1];
    z = unit[2];
    m[0] = x * x + c * (1.0f - x * x);
    m[1] = x * y * t + s * z;
    m[2] = x * z * t - s * y;
    m[4] = x * y * t - s * z;
    m[5] = y * y + c * (1.0f - y * y);
    m[6] = y * z * t + s * x;
    m[8] = x * z * t + s * y;
    m[9] = y * z * t - s * x;
    m[10] = z * z + c * (1.0f - z * z);
    m[3] = m[7] = m[11] = m[12] = m[13] = m[14] = 0.0f;
    m[15] = 1.0f;
}

static BOOL all_scalars(const struct value *args, UINT count, UINT expected)
{
    UINT i;

    if (count != expected)
        return FALSE;
    for (i = 0; i < count; ++i)
        if (args[i].type != VALUE_SCALAR)
            return FALSE;
    return TRUE;
}

static BOOL construct(enum value_type type, const struct value *args, UINT count, struct value *out)
{
    UINT i;

    if (!all_scalars(args, count, value_components[type]))
        return FALSE;
    out->type = type;
    for (i = 0; i < count; ++i)
        out->v[i] = args[i].v[0];
    return TRUE;
}

static BOOL call_scalar(enum function function, const struct value *args, UINT count, struct value *out)
{
    const FLOAT x = args[0].v[0];

    if (!all_scalars(args, count, 1))
        return FALSE;
    out->type = VALUE_SCALAR;
    switch (function)
    {
        case FUNCTION_ACOS: out->v[0] = acosf(x); return TRUE;
        case FUNCTION_ASIN: out->v[0] = asinf(x); return TRUE;
        case FUNCTION_ATAN: out->v[0] = atanf(x); return TRUE;
        case FUNCTION_CEIL: out->v[0] = ceilf(x); return TRUE;
        case FUNCTION_COS: out->v[0] = cosf(x); return TRUE;
        case FUNCTION_FLOOR: out->v[0] = floorf(x); return TRUE;
        case FUNCTION_LN: out->v[0] = logf(x); return TRUE;
        case FUNCTION_LOG10: out->v[0] = log10f(x); return TRUE;
        case FUNCTION_ROUND: out->v[0] = round_to_even(x); return TRUE;
        case FUNCTION_SIN: out->v[0] = sinf(x); return TRUE;
        case FUNCTION_SQRT: out->v[0] = sqrtf(x); return TRUE;
        case FUNCTION_SQUARE: out->v[0] = x * x; return TRUE;
        case FUNCTION_TAN: out->v[0] = tanf(x); return TRUE;
        case FUNCTION_TO_DEGREES: out->v[0] = x * 180.0f / PI; return TRUE;
        case FUNCTION_TO_RADIANS: out->v[0] = x * PI / 180.0f; return TRUE;
        default: return FALSE;
    }
}

static void quaternion_from_angles(const struct value *args, FLOAT *out)
{
    const FLOAT sy = sinf(args[0].v[0] / 2.0f), cy = cosf(args[0].v[0] / 2.0f);
    const FLOAT sp = sinf(args[1].v[0] / 2.0f), cp = cosf(args[1].v[0] / 2.0f);
    const FLOAT sr = sinf(args[2].v[0] / 2.0f), cr = cosf(args[2].v[0] / 2.0f);

    out[0] = cy * sp * cr + sy * cp * sr;
    out[1] = sy * cp * cr - cy * sp * sr;
    out[2] = cy * cp * sr - sy * sp * cr;
    out[3] = cy * cp * cr + sy * sp * sr;
}

static void quaternion_from_matrix(const FLOAT *m, FLOAT *out)
{
    const FLOAT trace = m[0] + m[5] + m[10];
    FLOAT root;
    UINT i, j, k;

    if (trace > 0.0f)
    {
        root = sqrtf(trace + 1.0f);
        out[3] = root / 2.0f;
        root = 0.5f / root;
        out[0] = (m[6] - m[9]) * root;
        out[1] = (m[8] - m[2]) * root;
        out[2] = (m[1] - m[4]) * root;
        return;
    }
    i = m[0] >= m[5] && m[0] >= m[10] ? 0 : m[5] > m[10] ? 1 : 2;
    j = (i + 1) % 3;
    k = (i + 2) % 3;
    root = sqrtf(1.0f + m[i * 5] - m[j * 5] - m[k * 5]);
    out[i] = root / 2.0f;
    root = 0.5f / root;
    out[j] = (m[i * 4 + j] + m[j * 4 + i]) * root;
    out[k] = (m[i * 4 + k] + m[k * 4 + i]) * root;
    out[3] = (m[j * 4 + k] - m[k * 4 + j]) * root;
}

static void matrix_from_quaternion(const FLOAT *q, FLOAT *m)
{
    const FLOAT x = q[0], y = q[1], z = q[2], w = q[3];

    m[0] = 1.0f - 2.0f * (y * y + z * z);
    m[1] = 2.0f * (x * y + z * w);
    m[2] = 2.0f * (x * z - y * w);
    m[4] = 2.0f * (x * y - z * w);
    m[5] = 1.0f - 2.0f * (x * x + z * z);
    m[6] = 2.0f * (y * z + x * w);
    m[8] = 2.0f * (x * z + y * w);
    m[9] = 2.0f * (y * z - x * w);
    m[10] = 1.0f - 2.0f * (x * x + y * y);
}

/* Takes one vector or its components from the arguments; one number can stand for all of them. */
static BOOL take_vector(const struct value *args, UINT count, enum value_type type, BOOL uniform, FLOAT *v)
{
    const UINT components = value_components[type];
    UINT i;

    if (count == 1 && args[0].type == type)
    {
        memcpy(v, args[0].v, components * sizeof(*v));
        return TRUE;
    }
    if (!all_scalars(args, count, uniform && count == 1 ? 1 : components))
        return FALSE;
    for (i = 0; i < components; ++i)
        v[i] = args[count == 1 ? 0 : i].v[0];
    return TRUE;
}

static BOOL call_matrix(enum function function, const struct value *args, UINT count, struct value *out)
{
    static const FLOAT identity[] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    static const FLOAT axes[3][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const BOOL flat = function == FUNCTION_MATRIX3X2_ROTATION || function == FUNCTION_MATRIX3X2_SCALE ||
            function == FUNCTION_MATRIX3X2_SKEW || function == FUNCTION_MATRIX3X2_TRANSLATION;
    const enum value_type type = flat ? VALUE_VECTOR2 : VALUE_VECTOR3;
    const UINT columns = flat ? 2 : 4, dimensions = flat ? 2 : 3;
    FLOAT center[3] = { 0.0f }, v[6] = { 0.0f }, *m = out->v;
    BOOL projection = FALSE;
    UINT i, j;

    memcpy(m, identity, sizeof(identity));
    if (flat)
    {
        m[3] = 1.0f;
        m[5] = 0.0f;
    }
    out->type = flat ? VALUE_MATRIX3X2 : VALUE_MATRIX4X4;
    if (count > 1 && args[count - 1].type == type && (flat ? function != FUNCTION_MATRIX3X2_TRANSLATION :
            function == FUNCTION_MATRIX4X4_SCALE || function == FUNCTION_MATRIX4X4_ROTATION_X ||
            function == FUNCTION_MATRIX4X4_ROTATION_Y || function == FUNCTION_MATRIX4X4_ROTATION_Z))
        memcpy(center, args[--count].v, dimensions * sizeof(*center));
    switch (function)
    {
        case FUNCTION_MATRIX3X2:
            return construct(VALUE_MATRIX3X2, args, count, out);
        case FUNCTION_MATRIX4X4:
            if (count != 1)
                return construct(VALUE_MATRIX4X4, args, count, out);
            if (args[0].type != VALUE_MATRIX3X2)
                return FALSE;
            m[0] = args[0].v[0];
            m[1] = args[0].v[1];
            m[4] = args[0].v[2];
            m[5] = args[0].v[3];
            m[12] = args[0].v[4];
            m[13] = args[0].v[5];
            return TRUE;
        case FUNCTION_MATRIX4X4_AXIS_ANGLE:
            if (count != 2 || args[0].type != VALUE_VECTOR3 || args[1].type != VALUE_SCALAR)
                return FALSE;
            rotate_matrix(args[0].v, args[1].v[0], m);
            return TRUE;
        case FUNCTION_MATRIX4X4_QUATERNION:
            if (count != 1 || args[0].type != VALUE_QUATERNION)
                return FALSE;
            matrix_from_quaternion(args[0].v, m);
            return TRUE;
        case FUNCTION_MATRIX4X4_YAW_PITCH_ROLL:
            if (!all_scalars(args, count, 3))
                return FALSE;
            quaternion_from_angles(args, v);
            matrix_from_quaternion(v, m);
            return TRUE;
        case FUNCTION_MATRIX3X2_TRANSLATION:
        case FUNCTION_MATRIX4X4_TRANSLATION:
            return take_vector(args, count, type, FALSE, &m[flat ? 4 : 12]);
        case FUNCTION_MATRIX3X2_SCALE:
        case FUNCTION_MATRIX4X4_SCALE:
            if (!take_vector(args, count, type, TRUE, v))
                return FALSE;
            for (i = 0; i < dimensions; ++i)
                m[i * columns + i] = v[i];
            break;
        case FUNCTION_MATRIX3X2_ROTATION:
            if (!all_scalars(args, count, 1))
                return FALSE;
            m[0] = m[3] = cosf(args[0].v[0]);
            m[1] = sinf(args[0].v[0]);
            m[2] = -m[1];
            break;
        case FUNCTION_MATRIX3X2_SKEW:
            if (!all_scalars(args, count, 2))
                return FALSE;
            m[1] = tanf(args[1].v[0]);
            m[2] = tanf(args[0].v[0]);
            break;
        case FUNCTION_MATRIX4X4_ROTATION_X:
        case FUNCTION_MATRIX4X4_ROTATION_Y:
        case FUNCTION_MATRIX4X4_ROTATION_Z:
            if (!all_scalars(args, count, 1))
                return FALSE;
            rotate_matrix(axes[function - FUNCTION_MATRIX4X4_ROTATION_X], args[0].v[0], m);
            break;
        default:
            projection = TRUE;
            break;
    }
    if (projection)
    {
        const UINT expected = function == FUNCTION_MATRIX4X4_PERSPECTIVE_OFF_CENTER ? 6 : 4;
        FLOAT near_plane, far_plane;

        if (!all_scalars(args, count, expected))
            return FALSE;
        for (i = 0; i < expected; ++i)
            v[i] = args[i].v[0];
        near_plane = v[expected - 2];
        far_plane = v[expected - 1];
        if (function == FUNCTION_MATRIX4X4_PERSPECTIVE_FIELD)
        {
            m[5] = 1.0f / tanf(v[0] / 2.0f);
            m[0] = m[5] / v[1];
        }
        else if (function == FUNCTION_MATRIX4X4_PERSPECTIVE)
        {
            m[0] = 2.0f * near_plane / v[0];
            m[5] = 2.0f * near_plane / v[1];
        }
        else
        {
            m[0] = 2.0f * near_plane / (v[1] - v[0]);
            m[5] = 2.0f * near_plane / (v[3] - v[2]);
            m[8] = (v[0] + v[1]) / (v[1] - v[0]);
            m[9] = (v[2] + v[3]) / (v[3] - v[2]);
        }
        m[10] = far_plane / (near_plane - far_plane);
        m[11] = -1.0f;
        m[14] = near_plane * far_plane / (near_plane - far_plane);
        m[15] = 0.0f;
        return TRUE;
    }
    for (j = 0; j < dimensions; ++j)
        for (m[dimensions * columns + j] = center[j], i = 0; i < dimensions; ++i)
            m[dimensions * columns + j] -= center[i] * m[i * columns + j];
    return TRUE;
}

/* Abs, Clamp, Distance, Length, Lerp, Max, Min and Scale take the same types on every argument but the last of Lerp and Scale. */
static BOOL call_components(enum function function, const struct value *args, UINT count, struct value *out)
{
    const enum value_type type = args[0].type;
    const UINT components = value_components[type];
    FLOAT sum = 0.0f;
    UINT i;

    if (type != VALUE_SCALAR && !is_vector(type) && !((function == FUNCTION_SCALE || function == FUNCTION_LERP) && is_matrix(type)) && !(type == VALUE_QUATERNION &&
            (function == FUNCTION_LENGTH || function == FUNCTION_LENGTH_SQUARED || function == FUNCTION_NORMALIZE)))
        return FALSE;
    if (count != (function == FUNCTION_CLAMP || function == FUNCTION_LERP ? 3 : function == FUNCTION_ABS || function == FUNCTION_LENGTH ||
            function == FUNCTION_LENGTH_SQUARED || function == FUNCTION_NORMALIZE ? 1 : 2))
        return FALSE;
    for (i = 1; i < count; ++i)
        if (args[i].type != ((function == FUNCTION_LERP && i == 2) || function == FUNCTION_SCALE ? VALUE_SCALAR : type))
            return FALSE;
    out->type = type;
    switch (function)
    {
        case FUNCTION_ABS:
            for (i = 0; i < components; ++i)
                out->v[i] = fabsf(args[0].v[i]);
            return TRUE;
        case FUNCTION_CLAMP:
            for (i = 0; i < components; ++i)
                out->v[i] = min(max(args[0].v[i], args[1].v[i]), args[2].v[i]);
            return TRUE;
        case FUNCTION_LERP:
            for (i = 0; i < components; ++i)
                out->v[i] = args[0].v[i] + (args[1].v[i] - args[0].v[i]) * clamp_number(args[2].v[0], 0.0f, 1.0f);
            return TRUE;
        case FUNCTION_MAX:
            for (i = 0; i < components; ++i)
                out->v[i] = max(args[0].v[i], args[1].v[i]);
            return TRUE;
        case FUNCTION_MIN:
            for (i = 0; i < components; ++i)
                out->v[i] = min(args[0].v[i], args[1].v[i]);
            return TRUE;
        case FUNCTION_SCALE:
            for (i = 0; i < components; ++i)
                out->v[i] = args[0].v[i] * args[1].v[0];
            return TRUE;
        default:
            break;
    }
    if (type == VALUE_SCALAR && function == FUNCTION_NORMALIZE)
        return FALSE;
    for (i = 0; i < components; ++i)
    {
        const FLOAT x = args[0].v[i] - (count == 2 ? args[1].v[i] : 0.0f);

        sum += x * x;
    }
    if (function == FUNCTION_NORMALIZE)
    {
        for (i = 0; i < components; ++i)
            out->v[i] = sum > 0.0f ? args[0].v[i] / sqrtf(sum) : 0.0f;
        return TRUE;
    }
    out->type = VALUE_SCALAR;
    out->v[0] = function == FUNCTION_LENGTH || function == FUNCTION_DISTANCE ? sqrtf(sum) : sum;
    return TRUE;
}

static BOOL call_function(enum function function, const struct value *args, UINT count, struct value *out)
{
    UINT i, j;

    switch (function)
    {
        case FUNCTION_VECTOR2:
            return construct(VALUE_VECTOR2, args, count, out);
        case FUNCTION_VECTOR3:
            return construct(VALUE_VECTOR3, args, count, out);
        case FUNCTION_VECTOR4:
            return construct(VALUE_VECTOR4, args, count, out);
        case FUNCTION_QUATERNION:
            return construct(VALUE_QUATERNION, args, count, out);
        case FUNCTION_COLOR_RGB:
            if (!construct(VALUE_COLOR, args, count, out))
                return FALSE;
            for (i = 0; i < 4; ++i)
                out->v[i] = clamp_number(out->v[i], 0.0f, 255.0f);
            return TRUE;
        case FUNCTION_COLOR_HSL:
            if (!all_scalars(args, count, 3))
                return FALSE;
            out->type = VALUE_COLOR;
            out->v[0] = 255.0f;
            color_from_hsl(args[0].v[0], args[1].v[0], args[2].v[0], out->v);
            return TRUE;
        case FUNCTION_COLOR_LERP:
        case FUNCTION_COLOR_LERP_HSL:
            if (count != 3 || args[0].type != VALUE_COLOR || args[1].type != VALUE_COLOR || args[2].type != VALUE_SCALAR)
                return FALSE;
            out->type = VALUE_COLOR;
            if (function == FUNCTION_COLOR_LERP_HSL)
                mix_colors_hsl(args[0].v, args[1].v, args[2].v[0], out->v);
            for (i = 0; function == FUNCTION_COLOR_LERP && i < 4; ++i)
                out->v[i] = args[0].v[i] + (args[1].v[i] - args[0].v[i]) * clamp_number(args[2].v[0], 0.0f, 1.0f);
            return TRUE;
        case FUNCTION_CONCATENATE:
            if (count != 2 || args[0].type != VALUE_QUATERNION || args[1].type != VALUE_QUATERNION)
                return FALSE;
            out->type = VALUE_QUATERNION;
            multiply_quaternion(args[1].v, args[0].v, out->v);
            return TRUE;
        case FUNCTION_QUATERNION_AXIS_ANGLE:
            if (count != 2 || args[0].type != VALUE_VECTOR3 || args[1].type != VALUE_SCALAR)
                return FALSE;
            out->type = VALUE_QUATERNION;
            normalize(args[0].v, 3, out->v);
            for (i = 0; i < 3; ++i)
                out->v[i] *= sinf(args[1].v[0] / 2.0f);
            out->v[3] = cosf(args[1].v[0] / 2.0f);
            return TRUE;
        case FUNCTION_QUATERNION_MATRIX:
            if (count != 1 || args[0].type != VALUE_MATRIX4X4)
                return FALSE;
            out->type = VALUE_QUATERNION;
            quaternion_from_matrix(args[0].v, out->v);
            return TRUE;
        case FUNCTION_QUATERNION_YAW_PITCH_ROLL:
            if (!all_scalars(args, count, 3))
                return FALSE;
            out->type = VALUE_QUATERNION;
            quaternion_from_angles(args, out->v);
            return TRUE;
        case FUNCTION_CROSS:
            if (count != 2 || args[0].type != VALUE_VECTOR3 || args[1].type != VALUE_VECTOR3)
                return FALSE;
            out->type = VALUE_VECTOR3;
            for (i = 0; i < 3; ++i)
                out->v[i] = args[0].v[(i + 1) % 3] * args[1].v[(i + 2) % 3] - args[0].v[(i + 2) % 3] * args[1].v[(i + 1) % 3];
            return TRUE;
        case FUNCTION_DOT:
            if (count != 2 || args[0].type != VALUE_VECTOR2 || args[1].type != VALUE_VECTOR2)
                return FALSE;
            out->type = VALUE_SCALAR;
            out->v[0] = dot(&args[0], &args[1]);
            return TRUE;
        case FUNCTION_SLERP:
            if (count != 3 || args[0].type != VALUE_QUATERNION || args[1].type != VALUE_QUATERNION || args[2].type != VALUE_SCALAR)
                return FALSE;
            out->type = VALUE_QUATERNION;
            mix_quaternions(&args[0], &args[1], args[2].v[0], out);
            return TRUE;
        case FUNCTION_INVERSE:
            if (count != 1 || !is_matrix(args[0].type))
                return FALSE;
            invert_matrix(&args[0], out);
            return TRUE;
        case FUNCTION_MOD:
        case FUNCTION_POW:
            if (!all_scalars(args, count, 2))
                return FALSE;
            out->type = VALUE_SCALAR;
            out->v[0] = function == FUNCTION_MOD ? modulo(args[0].v[0], args[1].v[0]) : powf(args[0].v[0], args[1].v[0]);
            return TRUE;
        case FUNCTION_TRANSFORM:
            if (count != 2)
                return FALSE;
            if (args[0].type == VALUE_VECTOR2 && args[1].type == VALUE_MATRIX3X2)
            {
                for (i = 0; i < 2; ++i)
                    out->v[i] = args[0].v[0] * args[1].v[i] + args[0].v[1] * args[1].v[2 + i] + args[1].v[4 + i];
            }
            else if (args[0].type == VALUE_VECTOR4 && args[1].type == VALUE_MATRIX4X4)
            {
                for (i = 0; i < 4; ++i)
                    for (out->v[i] = 0.0f, j = 0; j < 4; ++j)
                        out->v[i] += args[0].v[j] * args[1].v[j * 4 + i];
            }
            else
                return FALSE;
            out->type = args[0].type;
            return TRUE;
        case FUNCTION_MATRIX3X2:
        case FUNCTION_MATRIX3X2_ROTATION:
        case FUNCTION_MATRIX3X2_SCALE:
        case FUNCTION_MATRIX3X2_SKEW:
        case FUNCTION_MATRIX3X2_TRANSLATION:
        case FUNCTION_MATRIX4X4:
        case FUNCTION_MATRIX4X4_AXIS_ANGLE:
        case FUNCTION_MATRIX4X4_PERSPECTIVE:
        case FUNCTION_MATRIX4X4_PERSPECTIVE_FIELD:
        case FUNCTION_MATRIX4X4_PERSPECTIVE_OFF_CENTER:
        case FUNCTION_MATRIX4X4_QUATERNION:
        case FUNCTION_MATRIX4X4_ROTATION_X:
        case FUNCTION_MATRIX4X4_ROTATION_Y:
        case FUNCTION_MATRIX4X4_ROTATION_Z:
        case FUNCTION_MATRIX4X4_SCALE:
        case FUNCTION_MATRIX4X4_TRANSLATION:
        case FUNCTION_MATRIX4X4_YAW_PITCH_ROLL:
            return call_matrix(function, args, count, out);
        case FUNCTION_ABS:
        case FUNCTION_CLAMP:
        case FUNCTION_DISTANCE:
        case FUNCTION_DISTANCE_SQUARED:
        case FUNCTION_LENGTH:
        case FUNCTION_LENGTH_SQUARED:
        case FUNCTION_LERP:
        case FUNCTION_MAX:
        case FUNCTION_MIN:
        case FUNCTION_NORMALIZE:
        case FUNCTION_SCALE:
            return call_components(function, args, count, out);
        default:
            return call_scalar(function, args, count, out);
    }
}

/* ==================== Evaluation ==================== */

static BOOL evaluate(const struct evaluation *evaluation, const struct node *node, struct value *out);

/* Checks the types of a part whose value does not count. */
static BOOL evaluate_unused(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    const BOOL endless = *evaluation->endless;
    const BOOL done = evaluate(evaluation, node, out);

    *evaluation->endless = endless;
    return done;
}

static DECLSPEC_NOINLINE BOOL evaluate_call(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    const struct node *child;
    struct value args[16];
    UINT count = 0;

    for (child = node->child; child; child = child->next)
        if (count == ARRAYSIZE(args) || !evaluate(evaluation, child, &args[count++]))
            return FALSE;
    return call_function(node->detail, args, count, out);
}

static DECLSPEC_NOINLINE BOOL evaluate_name(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    const WCHAR *name = evaluation->expression->text + node->start, *end = name + node->length;
    UINT used = 0, members = 0, length;

    if (!evaluation->resolve(evaluation->context, name, node->length, out, &used) || !used)
        return FALSE;
    for (name += used; name < end; name += length)
    {
        if (++members > 1)
            return FALSE;
        while (name < end && (*name == '.' || *name == ' ' || (*name >= '\t' && *name <= '\r')))
            ++name;
        for (length = 0; name + length < end && (is_letter(name[length]) || is_digit(name[length])); ++length)
            ;
        if (!take_member(out, name, length, out))
            return FALSE;
    }
    return TRUE;
}

static DECLSPEC_NOINLINE BOOL evaluate_binary(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    const enum operator op = node->detail;
    struct value left, right;

    if (!evaluate(evaluation, node->child, &left))
        return FALSE;
    if (op == OP_OR || op == OP_AND)
    {
        if (left.type != VALUE_BOOLEAN)
            return FALSE;
        *out = left;
        if ((left.v[0] != 0.0f) == (op == OP_OR))
            return evaluate(evaluation, node->child->next, &right) && right.type == VALUE_BOOLEAN;
        return evaluate(evaluation, node->child->next, out) && out->type == VALUE_BOOLEAN;
    }
    if (!evaluate(evaluation, node->child->next, &right))
        return FALSE;
    return op < OP_ADD ? compare(op, &left, &right, out) : calculate(op, &left, &right, out);
}

static DECLSPEC_NOINLINE BOOL evaluate_choice(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    const struct node *first = node->child->next, *second = first->next;
    struct value other;
    BOOL chosen;

    if (!evaluate(evaluation, node->child, out) || out->type != VALUE_BOOLEAN)
        return FALSE;
    chosen = out->v[0] != 0.0f;
    return evaluate(evaluation, chosen ? first : second, out) &&
            evaluate_unused(evaluation, chosen ? second : first, &other) && other.type == out->type;
}

static BOOL evaluate_node(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    UINT i;

    switch (node->kind)
    {
        case NODE_VALUE:
            out->type = node->type;
            out->v[0] = node->number;
            return TRUE;
        case NODE_NAME:
            return evaluate_name(evaluation, node, out);
        case NODE_MEMBER:
            return evaluate(evaluation, node->child, out) &&
                    take_member(out, evaluation->expression->text + node->start, node->length, out);
        case NODE_NEGATE:
            if (!evaluate(evaluation, node->child, out) || out->type == VALUE_BOOLEAN || out->type == VALUE_COLOR ||
                    out->type == VALUE_QUATERNION)
                return FALSE;
            for (i = 0; i < value_components[out->type]; ++i)
                out->v[i] = -out->v[i];
            return TRUE;
        case NODE_NOT:
            if (!evaluate(evaluation, node->child, out) || out->type != VALUE_BOOLEAN)
                return FALSE;
            out->v[0] = out->v[0] != 0.0f ? 0.0f : 1.0f;
            return TRUE;
        case NODE_BINARY:
            return evaluate_binary(evaluation, node, out);
        case NODE_CHOICE:
            return evaluate_choice(evaluation, node, out);
        default:
            return evaluate_call(evaluation, node, out);
    }
}

static BOOL evaluate(const struct evaluation *evaluation, const struct node *node, struct value *out)
{
    UINT i;

    if (!evaluate_node(evaluation, node, out))
        return FALSE;
    for (i = 0; i < value_components[out->type]; ++i)
        if (!isfinite(out->v[i]))
            *evaluation->endless = TRUE;
    return TRUE;
}

/* One infinite or undefined step makes the whole result undefined. */
BOOL expression_evaluate(const struct expression *expression, expression_resolver resolve, void *context, struct value *value)
{
    BOOL endless = FALSE;
    const struct evaluation evaluation = { expression, resolve, context, &endless };
    UINT i;

    if (!evaluate(&evaluation, expression->root, value))
        return FALSE;
    for (i = 0; endless && i < value_components[value->type]; ++i)
        value->v[i] = NAN;
    return TRUE;
}
