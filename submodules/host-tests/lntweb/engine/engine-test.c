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
TestRegExpReference(JSContext *Context)
{
    JSValue Value = Evaluate(Context, "(() => { let o = {}; return [/ab/g, o, o]; })()", JS_EVAL_TYPE_GLOBAL), Copy;
    size_t Length = 0;
    uint8_t *Data = JS_WriteObject(Context, &Length, Value, JS_WRITE_OBJ_REFERENCE);
    JSValue Global = JS_GetGlobalObject(Context);

    CHECK(Data != NULL);
    JS_FreeValue(Context, Value);
    Copy = JS_ReadObject(Context, Data, Length, JS_READ_OBJ_REFERENCE);
    js_free(Context, Data);
    CHECK(!JS_IsException(Copy));
    if (JS_IsException(Copy))
        JS_FreeValue(Context, JS_GetException(Context));
    JS_SetPropertyStr(Context, Global, "copy", Copy);
    Value = Evaluate(Context, "copy[0].source === 'ab' && copy[1] !== copy && copy[1] === copy[2]", JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_ToBool(Context, Value) == 1);
    JS_FreeValue(Context, Value);
    JS_FreeValue(Context, Global);
}

static int
Interrupt(JSContext *Context, void *Opaque)
{
    (void)Context;
    (void)Opaque;
    return 1;
}

static void
TestInterruptedFind(JSContext *Context)
{
    static const char *const Scripts[] = {"items.find(Array.isArray)", "isNaN(0), items.find(Array.isArray)"};
    JSRuntime *Runtime = JS_GetRuntime(Context);
    JSValue Value;
    size_t i;

    Value = Evaluate(Context, "var items = Array.from({length: 30000}, () => ({}));", JS_EVAL_TYPE_GLOBAL);
    CHECK(!JS_IsException(Value));
    JS_FreeValue(Context, Value);
    /* find and the call of its callback both poll: the extra call moves the interrupt to the other one */
    for (i = 0; i < sizeof(Scripts) / sizeof(Scripts[0]); i++)
    {
        JS_SetInterruptHandler(Runtime, Interrupt, NULL);
        Value = Evaluate(Context, Scripts[i], JS_EVAL_TYPE_GLOBAL);
        JS_SetInterruptHandler(Runtime, NULL, NULL);
        CHECK(JS_IsException(Value));
        JS_FreeValue(Context, JS_GetException(Context));
    }
    Value = Evaluate(Context, "items.every(item => typeof item === 'object')", JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_ToBool(Context, Value) == 1);
    JS_FreeValue(Context, Value);
}

static void
TestTypedArrayLength(JSContext *Context)
{
    JSValue Value, Buffer;
    size_t Offset, Length;

    Value = Evaluate(Context,
                     "var buffer = new ArrayBuffer(64, {maxByteLength: 1024}), bytes = new Uint8Array(buffer);"
                     "buffer.resize(7); bytes",
                     JS_EVAL_TYPE_GLOBAL);
    CHECK(!JS_IsException(Value));
    Buffer = JS_GetTypedArrayBuffer(Context, Value, &Offset, &Length, NULL);
    CHECK(!JS_IsException(Buffer) && Offset == 0 && Length == 7);
    JS_FreeValue(Context, Buffer);
    CHECK(JS_GetUint8Array(Context, &Length, Value) != NULL && Length == 7);
    JS_FreeValue(Context, Value);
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
TestProtoLiteral(JSContext *Context)
{
    static const char Plain[] = "(() => { const o = {__proto__: [], '__proto__': 1}; return o.__proto__ === 1 &&"
                                " Object.getPrototypeOf(o) === Object.prototype && Object.keys(o).length === 1; })()";
    static const char Setter[] = "(() => { const o = {__proto__: []}; return o instanceof Array && !Object.keys(o).length; })()";
    JSValue Value;

    Value = Evaluate(Context, Setter, JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_ToBool(Context, Value) == 1);
    JS_FreeValue(Context, Value);
    Value = Evaluate(Context, Plain, JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_IsException(Value));
    JS_FreeValue(Context, JS_GetException(Context));
    JS_SetPlainProtoLiterals(Context, true);
    Value = Evaluate(Context, Plain, JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_ToBool(Context, Value) == 1);
    JS_FreeValue(Context, Value);
    JS_SetPlainProtoLiterals(Context, false);
    Value = Evaluate(Context, Setter, JS_EVAL_TYPE_GLOBAL);
    CHECK(JS_ToBool(Context, Value) == 1);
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
        {"TestRegExpReference", TestRegExpReference},
        {"TestInterruptedFind", TestInterruptedFind},
        {"TestTypedArrayLength", TestTypedArrayLength},
        {"TestPendingModule", TestPendingModule},
        {"TestProtoLiteral", TestProtoLiteral},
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
