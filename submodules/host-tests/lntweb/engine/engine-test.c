/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs one module script in QuickJS, or the checks of its C interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <quickjs.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int Failures;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static char *
ReadScript(const char *Path, size_t *Length)
{
    FILE *File = fopen(Path, "rb");
    char *Data;
    long Size;

    if (!File)
        return NULL;
    fseek(File, 0, SEEK_END);
    Size = ftell(File);
    rewind(File);
    Data = malloc(Size + 1);
    if (Data && fread(Data, 1, Size, File) != (size_t)Size)
    {
        free(Data);
        Data = NULL;
    }
    fclose(File);
    if (Data)
    {
        Data[Size] = 0;
        *Length = Size;
    }
    return Data;
}

static JSModuleDef *
LoadModule(JSContext *Context, const char *Name, void *Opaque)
{
    size_t Length;
    char *Script = ReadScript(Name, &Length);
    JSModuleDef *Module;
    JSValue Value;

    (void)Opaque;
    if (!Script)
    {
        JS_ThrowReferenceError(Context, "no module %s", Name);
        return NULL;
    }
    Value = JS_Eval(Context, Script, Length, Name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(Script);
    if (JS_IsException(Value))
        return NULL;
    Module = JS_VALUE_GET_PTR(Value);
    JS_FreeValue(Context, Value);
    return Module;
}

static JSValue
Collect(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    (void)Count;
    (void)Arguments;
    JS_RunGC(JS_GetRuntime(Context));
    return JS_UNDEFINED;
}

static void
Report(JSContext *Context, JSValue Error)
{
    const char *Text = JS_ToCString(Context, Error);
    JSValue Stack = JS_GetPropertyStr(Context, Error, "stack");
    const char *StackText = JS_ToCString(Context, Stack);

    fprintf(stderr, "%s\n%s", Text ? Text : "?", StackText ? StackText : "");
    JS_FreeCString(Context, Text);
    JS_FreeCString(Context, StackText);
    JS_FreeValue(Context, Stack);
    JS_FreeValue(Context, Error);
    Failures++;
}

static void
RunJobs(JSRuntime *Runtime)
{
    JSContext *Context;
    int Result;

    while ((Result = JS_ExecutePendingJob(Runtime, &Context)))
    {
        if (Result < 0)
            Report(Context, JS_GetException(Context));
    }
}

static JSContext *
NewContext(JSRuntime *Runtime)
{
    JSContext *Context = JS_NewContext(Runtime);
    JSValue Global = JS_GetGlobalObject(Context);

    JS_SetPropertyStr(Context, Global, "gc", JS_NewCFunction(Context, Collect, "gc", 0));
    JS_FreeValue(Context, Global);
    return Context;
}

static void
RunScript(const char *Path)
{
    JSRuntime *Runtime = JS_NewRuntime();
    JSContext *Context;
    JSValue Value;
    size_t Length;
    char *Script = ReadScript(Path, &Length);

    CHECK(Script != NULL);
    if (!Script)
        return;
    JS_SetMaxStackSize(Runtime, 7 * 1024 * 1024);
    JS_SetModuleLoaderFunc(Runtime, NULL, LoadModule, NULL);
    Context = NewContext(Runtime);
    Value = JS_Eval(Context, Script, Length, Path, JS_EVAL_TYPE_MODULE);
    free(Script);
    if (JS_IsException(Value))
    {
        Report(Context, JS_GetException(Context));
    }
    else
    {
        RunJobs(Runtime);
        if (JS_PromiseState(Context, Value) == JS_PROMISE_REJECTED)
            Report(Context, JS_PromiseResult(Context, Value));
        else
            CHECK(JS_PromiseState(Context, Value) == JS_PROMISE_FULFILLED);
        JS_FreeValue(Context, Value);
    }
    JS_FreeContext(Context);
    JS_FreeRuntime(Runtime);
}

static JSValue
Evaluate(JSContext *Context, const char *Script, int Flags)
{
    return JS_Eval(Context, Script, strlen(Script), "test", Flags);
}

static void
TestPendingModule(JSContext *Context)
{
    JSValue Value;

    Value = Evaluate(Context, "globalThis.p = new Promise(() => {});\nawait globalThis.p;\n", JS_EVAL_TYPE_MODULE);
    CHECK(JS_IsPromise(Value) && JS_PromiseState(Context, Value) == JS_PROMISE_PENDING);
    JS_FreeValue(Context, Value);
}

static void
TestApi(const char *Name)
{
    static const struct
    {
        const char *Name;
        void (*Run)(JSContext *);
    } Tests[] = {
        {"TestPendingModule", TestPendingModule},
    };
    size_t i;

    for (i = 0; i < sizeof(Tests) / sizeof(Tests[0]); i++)
    {
        JSRuntime *Runtime;
        JSContext *Context;

        if (strcmp(Name, Tests[i].Name))
            continue;
        Runtime = JS_NewRuntime();
        Context = NewContext(Runtime);
        Tests[i].Run(Context);
        JS_FreeContext(Context);
        JS_FreeRuntime(Runtime);
        return;
    }
    Failures++;
}

int
main(int argc, char **argv)
{
    if (argc == 2)
        RunScript(argv[1]);
    else if (argc == 3 && !strcmp(argv[1], "api"))
        TestApi(argv[2]);
    else
        return 2;
    return Failures != 0;
}
