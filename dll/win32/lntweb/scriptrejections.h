/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rejected promises, kept until the page can be told about them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "scriptmodule.h"

typedef struct
{
    JSValue List;
    uint32_t Count;
} LNTWEB_REJECTIONS;

static inline void
LntWebNoteRejection(JSContext *Context, JSValueConst Promise, JSValueConst Reason, bool Handled, void *Opaque)
{
    LNTWEB_REJECTIONS *Rejections = (LNTWEB_REJECTIONS *)Opaque;
    JSValue Entry = JS_NewArray(Context);

    if (!Rejections->Count)
        Rejections->List = JS_NewArray(Context);
    JS_DefinePropertyValueUint32(Context, Entry, 0, JS_DupValue(Context, Promise), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(Context, Entry, 1, JS_DupValue(Context, Reason), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(Context, Entry, 2, JS_NewBool(Context, Handled), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(Context, Rejections->List, Rejections->Count++, Entry, JS_PROP_C_W_E);
}

static inline JSValue
LntWebTakeRejections(JSContext *Context, LNTWEB_REJECTIONS *Rejections)
{
    JSValue List = Rejections->Count ? Rejections->List : JS_NewArray(Context);

    Rejections->Count = 0;
    return List;
}

/* False when the page threw */
static inline bool
LntWebTellRejections(JSContext *Context, const LNTWEB_REJECTIONS *Rejections)
{
    JSValue Result;
    bool Told;

    if (!Rejections->Count)
        return true;
    Result = LntWebCallPage(Context, "__lntRejections", 0, NULL);
    Told = !JS_IsException(Result);
    JS_FreeValue(Context, Result);
    return Told;
}
