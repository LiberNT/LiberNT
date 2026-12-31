/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Module scripts: names and sources come from the page through bootstrap.js
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <quickjs.h>

static inline JSValue
LntWebCallPage(JSContext *Context, const char *Function, int Count, JSValueConst *Arguments)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Callee = JS_GetPropertyStr(Context, Global, Function);
    JSValue Result = JS_Call(Context, Callee, Global, Count, Arguments);

    JS_FreeValue(Context, Callee);
    JS_FreeValue(Context, Global);
    return Result;
}

/* False when the page has no function for its errors or that function threw */
static inline bool
LntWebTellError(JSContext *Context, JSValueConst Error)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Callee = JS_GetPropertyStr(Context, Global, "__lntPageError");
    bool Told = false;

    if (JS_IsFunction(Context, Callee))
    {
        JSValue Result = JS_Call(Context, Callee, Global, 1, &Error);

        Told = !JS_IsException(Result);
        if (!Told)
            JS_FreeValue(Context, JS_GetException(Context));
        JS_FreeValue(Context, Result);
    }
    JS_FreeValue(Context, Callee);
    JS_FreeValue(Context, Global);
    return Told;
}

static inline char *
LntWebModuleName(JSContext *Context, const char *Base, const char *Name, void *Opaque)
{
    JSValue Arguments[2] = { JS_NewString(Context, Base), JS_NewString(Context, Name) };
    JSValue Result = LntWebCallPage(Context, "__lntModuleName", 2, Arguments);
    const char *Text = JS_IsException(Result) ? NULL : JS_ToCString(Context, Result);
    char *Copy = Text ? js_strdup(Context, Text) : NULL;

    (void)Opaque;
    if (Text)
        JS_FreeCString(Context, Text);
    JS_FreeValue(Context, Result);
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    return Copy;
}

static inline JSValue
LntWebCompileModule(JSContext *Context, const char *Code, size_t Length, const char *Name)
{
    JSValue Module = JS_Eval(Context, Code, Length, Name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    JSValue Arguments[2], Result;

    if (JS_IsException(Module))
        return Module;
    Arguments[0] = JS_GetImportMeta(Context, (JSModuleDef *)JS_VALUE_GET_PTR(Module));
    if (JS_IsException(Arguments[0]))
    {
        JS_FreeValue(Context, Module);
        return JS_EXCEPTION;
    }
    Arguments[1] = JS_NewString(Context, Name);
    Result = LntWebCallPage(Context, "__lntModuleMeta", 2, Arguments);
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    if (JS_IsException(Result))
    {
        JS_FreeValue(Context, Module);
        return JS_EXCEPTION;
    }
    JS_FreeValue(Context, Result);
    return Module;
}

static inline JSModuleDef *
LntWebModuleLoad(JSContext *Context, const char *Name, void *Opaque)
{
    JSValue Argument = JS_NewString(Context, Name);
    JSValue Source = LntWebCallPage(Context, "__lntModuleSource", 1, &Argument);
    JSModuleDef *Definition = NULL;
    size_t Length = 0;
    const char *Code = JS_IsException(Source) ? NULL : JS_ToCStringLen(Context, &Length, Source);

    (void)Opaque;
    if (Code)
    {
        JSValue Module = LntWebCompileModule(Context, Code, Length, Name);

        if (!JS_IsException(Module))
            Definition = (JSModuleDef *)JS_VALUE_GET_PTR(Module);
        JS_FreeValue(Context, Module);
        JS_FreeCString(Context, Code);
    }
    JS_FreeValue(Context, Source);
    JS_FreeValue(Context, Argument);
    return Definition;
}

static inline JSValue
LntWebEvalModule(JSContext *Context, const char *Code, size_t Length, const char *Name)
{
    JSValue Module = LntWebCompileModule(Context, Code, Length, Name);

    return JS_IsException(Module) ? Module : JS_EvalFunction(Context, Module);
}
