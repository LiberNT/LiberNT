/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Expression language of Windows.UI.Composition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

enum value_type
{
    VALUE_SCALAR,
    VALUE_VECTOR2,
    VALUE_VECTOR3,
    VALUE_VECTOR4,
    VALUE_QUATERNION,
    VALUE_COLOR,
    VALUE_BOOLEAN,
    VALUE_MATRIX3X2,
    VALUE_MATRIX4X4,
    VALUE_TYPE_COUNT
};

static const UINT value_components[] = { 1, 2, 3, 4, 4, 4, 1, 6, 16 };

struct value
{
    enum value_type type;
    FLOAT v[16];
};

struct expression;

/* Gives the value behind the start of a dotted name, and how many characters of the name it stands for. */
typedef BOOL (*expression_resolver)(void *context, const WCHAR *name, UINT length, struct value *value, UINT *used);

HRESULT expression_create(const WCHAR *text, UINT length, struct expression **out);
void expression_addref(struct expression *expression);
void expression_release(struct expression *expression);
BOOL expression_evaluate(const struct expression *expression, expression_resolver resolve, void *context, struct value *value);
