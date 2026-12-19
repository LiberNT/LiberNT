/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the JS files of the lntweb gate with the tree's QuickJS and the legacy-mode hooks script.cpp uses
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include "quickjs.h"

static JSValue js_keyword_names(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    bool on = argc && JS_ToBool(ctx, argv[0]) > 0;

    JS_SetKeywordPropertyNamesForbidden(ctx, on);
    JS_SetIndirectEvalScope(ctx, on);
    JS_SetLegacyArguments(ctx, on);
    return JS_UNDEFINED;
}

static JSValue js_delete_hook(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc >= 2)
        JS_SetDeleteHook(ctx, argv[0], argv[1]);
    return JS_UNDEFINED;
}

static JSValue js_host_method(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc)
        JS_SetIsHostObject(ctx, argv[0]);
    return JS_UNDEFINED;
}

static JSValue js_jscript_functions(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JS_SetJScriptFunctions(ctx, argc && JS_ToBool(ctx, argv[0]) > 0);
    return JS_UNDEFINED;
}

static JSValue js_typeof_unknown(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (!argc)
        return JS_UNDEFINED;
    JS_SetTypeofUnknown(ctx, argv[0]);
    return JS_DupValue(ctx, argv[0]);
}

static JSValue js_print(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    for (int i = 0; i < argc; i++)
    {
        const char *s = JS_ToCString(ctx, argv[i]);

        printf("%s%s", i ? " " : "", s ? s : "<?>");
        JS_FreeCString(ctx, s);
    }
    printf("\n");
    return JS_UNDEFINED;
}

static JSValue js_method_read(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewBool(ctx, JS_IsMethodRead(ctx, argc && JS_ToBool(ctx, argv[0]) > 0 ? 1 : 2));
}

int main(int argc, char **argv)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    JSValue global = JS_GetGlobalObject(ctx);

    JS_SetTypedArrayCallable(ctx, true);
    JS_SetDatePrototypeDate(ctx);
    JS_SetFunctionCaller(ctx, true);
    JS_SetPropertyStr(ctx, global, "print", JS_NewCFunction(ctx, js_print, "print", 1));
    JS_SetPropertyStr(ctx, global, "__keywordNames", JS_NewCFunction(ctx, js_keyword_names, "__keywordNames", 1));
    JS_SetPropertyStr(ctx, global, "__hostMethod", JS_NewCFunction(ctx, js_host_method, "__hostMethod", 1));
    JS_SetPropertyStr(ctx, global, "__jscriptFunctions", JS_NewCFunction(ctx, js_jscript_functions, "__jscriptFunctions", 1));
    JS_SetPropertyStr(ctx, global, "__typeofUnknown", JS_NewCFunction(ctx, js_typeof_unknown, "__typeofUnknown", 1));
    JS_SetPropertyStr(ctx, global, "__methodRead", JS_NewCFunction(ctx, js_method_read, "__methodRead", 1));
    JS_SetPropertyStr(ctx, global, "__deleteHook", JS_NewCFunction(ctx, js_delete_hook, "__deleteHook", 2));
    JS_FreeValue(ctx, global);
    for (int i = 1; i < argc; i++)
    {
        FILE *f = fopen(argv[i], "rb");
        long n;
        char *buf;
        JSValue r;

        if (!f)
        {
            perror(argv[i]);
            return 1;
        }
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        buf = malloc(n + 1);
        if (!buf || fread(buf, 1, n, f) != (size_t)n)
            return 1;
        buf[n] = 0;
        fclose(f);
        r = JS_Eval(ctx, buf, n, argv[i], JS_EVAL_TYPE_GLOBAL);
        free(buf);
        if (JS_IsException(r))
        {
            JSValue e = JS_GetException(ctx);
            const char *s = JS_ToCString(ctx, e);
            JSValue st = JS_GetPropertyStr(ctx, e, "stack");
            const char *ss = JS_ToCString(ctx, st);

            printf("EXCEPTION in %s: %s\n%s\n", argv[i], s, ss ? ss : "");
            return 2;
        }
        JS_FreeValue(ctx, r);
    }
    return 0;
}
