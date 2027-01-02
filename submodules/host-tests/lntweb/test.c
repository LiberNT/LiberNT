/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Web view page scripts: QuickJS with the linkedom DOM and the browser bootstrap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "scriptscope.h"
#include "scriptmodule.h"
#include "scriptrejections.h"

#include <quickjs.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TIMERS 64

typedef struct
{
    int Id;
    int Delay;
    bool Armed;
} TIMER;

static int Failures;
static int Reports;
static TIMER Timers[MAX_TIMERS];
static LNTWEB_REJECTIONS Rejections;
static JSContext *Page;
static char NavigateUrl[1024];
static char NavigateMethod[16];
static char NavigateBody[1024];
static char NavigateType[128];
static int Navigations;
static char RequestLine[2048], RequestRules[64];
static int Requests;
static int PendingRequest, BinaryRequest, StoppedRequest, ScriptRequest;
static bool ScriptRequests;
static char *Layout;
static size_t LayoutLength;

#define CHECK(Condition, ...)                                                                                          \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: ", __FILE__, __LINE__);                                                            \
            fprintf(stderr, __VA_ARGS__);                                                                              \
            fprintf(stderr, "\n");                                                                                     \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static char *
ReadFile(const char *Path, size_t *Length)
{
    FILE *File = fopen(Path, "rb");
    char *Data = NULL;
    long Size;

    if (!File)
        return NULL;
    if (fseek(File, 0, SEEK_END) == 0 && (Size = ftell(File)) >= 0 && fseek(File, 0, SEEK_SET) == 0)
    {
        Data = malloc((size_t)Size + 1);
        if (Data && fread(Data, 1, (size_t)Size, File) != (size_t)Size)
        {
            free(Data);
            Data = NULL;
        }
        if (Data)
        {
            Data[Size] = 0;
            *Length = (size_t)Size;
        }
    }
    fclose(File);
    return Data;
}

static char *
ReadScript(const char *Path, const char *Begin, const char *End, size_t *Length)
{
    char *Text = ReadFile(Path, Length), *Scoped = NULL;
    size_t Size;

    if (Text)
    {
        Size = strlen(Begin) + *Length + strlen(End) + 1;
        Scoped = malloc(Size);
        if (Scoped)
            *Length = (size_t)snprintf(Scoped, Size, "%s%s%s", Begin, Text, End);
        free(Text);
    }
    return Scoped;
}

static void
CopyString(JSContext *Context, JSValueConst Value, char *Buffer, size_t Size)
{
    const char *Text = JS_IsNull(Value) || JS_IsUndefined(Value) ? NULL : JS_ToCString(Context, Value);

    snprintf(Buffer, Size, "%s", Text ? Text : "");
    if (Text)
        JS_FreeCString(Context, Text);
}

static JSValue
NativeReport(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Text[2048];

    (void)This;
    CopyString(Context, Count ? Arguments[0] : JS_UNDEFINED, Text, sizeof(Text));
    fprintf(stderr, "report: %s\n", Text);
    Reports++;
    return JS_UNDEFINED;
}

static JSValue
NativeSetTimer(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    int32_t Id = 0, Delay = 0;

    (void)This;
    if (Count < 2 || JS_ToInt32(Context, &Id, Arguments[0]) || JS_ToInt32(Context, &Delay, Arguments[1]))
        return JS_EXCEPTION;
    for (int Index = 0; Index < MAX_TIMERS; Index++)
    {
        if (!Timers[Index].Armed || Timers[Index].Id == Id)
        {
            Timers[Index].Id = Id;
            Timers[Index].Delay = Delay;
            Timers[Index].Armed = true;
            return JS_UNDEFINED;
        }
    }
    return JS_ThrowInternalError(Context, "too many timers");
}

static JSValue
NativeClearTimer(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    int32_t Id = 0;

    (void)This;
    if (Count < 1 || JS_ToInt32(Context, &Id, Arguments[0]))
        return JS_EXCEPTION;
    for (int Index = 0; Index < MAX_TIMERS; Index++)
    {
        if (Timers[Index].Armed && Timers[Index].Id == Id)
            Timers[Index].Armed = false;
    }
    return JS_UNDEFINED;
}

static char SaveUrl[512], SaveName[128], MenuLink[512], MenuImage[512];
static int Saves, Menus;

static JSValue
NativeNavigate(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 4)
        return JS_UNDEFINED;
    CopyString(Context, Arguments[0], NavigateUrl, sizeof(NavigateUrl));
    CopyString(Context, Arguments[1], NavigateMethod, sizeof(NavigateMethod));
    CopyString(Context, Arguments[2], NavigateBody, sizeof(NavigateBody));
    CopyString(Context, Arguments[3], NavigateType, sizeof(NavigateType));
    Navigations++;
    return JS_UNDEFINED;
}

static JSValue
NativeSave(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 2)
        return JS_UNDEFINED;
    CopyString(Context, Arguments[0], SaveUrl, sizeof(SaveUrl));
    CopyString(Context, Arguments[1], SaveName, sizeof(SaveName));
    Saves++;
    return JS_UNDEFINED;
}

static JSValue
NativeMenu(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 2)
        return JS_UNDEFINED;
    CopyString(Context, Arguments[0], MenuLink, sizeof(MenuLink));
    CopyString(Context, Arguments[1], MenuImage, sizeof(MenuImage));
    Menus++;
    return JS_UNDEFINED;
}

static JSValue
NativeRequest(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Method[16], Url[512], Headers[512], Body[512];
    JSValue Result;
    int32_t Id = 0;

    (void)This;
    if (Count < 4)
        return JS_NULL;
    CopyString(Context, Arguments[0], Method, sizeof(Method));
    CopyString(Context, Arguments[1], Url, sizeof(Url));
    CopyString(Context, Arguments[2], Headers, sizeof(Headers));
    CopyString(Context, Arguments[3], Body, sizeof(Body));
    snprintf(RequestLine, sizeof(RequestLine), "%s %s|%s|%s", Method, Url, Headers, Body);
    Requests++;
    RequestRules[0] = 0;
    if (Count >= 9 && JS_IsString(Arguments[7]))
    {
        CopyString(Context, Arguments[7], RequestRules, sizeof(RequestRules) / 2);
        strcat(RequestRules, " ");
        CopyString(Context, Arguments[8], RequestRules + strlen(RequestRules), sizeof(RequestRules) / 2);
    }
    if (Count >= 5)
        JS_ToInt32(Context, &Id, Arguments[4]);
    if (strcmp(Url, "https://portal.example/slow") == 0)
        return JS_TRUE;
    if (ScriptRequests && Id > 0)
    {
        ScriptRequest = Id;
        return JS_TRUE;
    }
    if (strcmp(Url, "https://portal.example/binary") == 0 && Id > 0)
    {
        size_t Length = 0, Used;
        const uint8_t *Bytes = JS_GetTypedArrayType(Arguments[3]) == JS_TYPED_ARRAY_UINT8 ? JS_GetUint8Array(Context, &Length, Arguments[3]) : NULL;

        BinaryRequest = Id;
        if (Bytes)
        {
            Used = (size_t)snprintf(RequestLine, sizeof(RequestLine), "%s|%s|bytes", Method, Headers);
            for (size_t Index = 0; Index < Length && Used + 4 < sizeof(RequestLine); Index++)
                Used += (size_t)snprintf(RequestLine + Used, sizeof(RequestLine) - Used, " %02x", Bytes[Index]);
        }
        else
            snprintf(RequestLine, sizeof(RequestLine), "%s|%s|text %s", Method, Headers, Body);
        return JS_TRUE;
    }
    if (strcmp(Url, "https://portal.example/api/register") != 0)
        return JS_NULL;
    if (Id > 0)
    {
        PendingRequest = Id;
        return JS_TRUE;
    }
    Result = JS_NewObject(Context);
    JS_SetPropertyStr(Context, Result, "status", JS_NewInt32(Context, 201));
    JS_SetPropertyStr(Context, Result, "headers", JS_NewString(Context, "Content-Type: application/json\r\n"));
    JS_SetPropertyStr(Context, Result, "body",
                      JS_NewString(Context, "{\"redirect\":\"https://portal.example/welcome?id=7\"}"));
    return Result;
}

static JSValue
NativeRandom(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    uint8_t Bytes[64];
    uint32_t Length = 0;

    (void)This;
    if (Count < 1 || JS_ToUint32(Context, &Length, Arguments[0]) || Length > sizeof(Bytes))
        return JS_EXCEPTION;
    memset(Bytes, 0x5a, sizeof(Bytes));
    return JS_NewArrayBufferCopy(Context, Bytes, Length);
}

static JSValue
NativeStopRequest(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 1 || JS_ToInt32(Context, &StoppedRequest, Arguments[0]))
        return JS_EXCEPTION;
    return JS_UNDEFINED;
}

static JSValue
NativeEncodeText(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const char *Text = Count > 0 ? JS_ToCStringLen(Context, &Length, Arguments[0]) : NULL;
    JSValue Result;

    (void)This;
    if (!Text)
        return JS_EXCEPTION;
    Result = JS_NewArrayBufferCopy(Context, (const uint8_t *)Text, Length);
    JS_FreeCString(Context, Text);
    return Result;
}

static JSValue
NativeDecodeText(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const uint8_t *Bytes = Count > 1 ? JS_GetUint8Array(Context, &Length, Arguments[0]) : NULL;

    (void)This;
    if (!Bytes && Length)
        return JS_EXCEPTION;
    if (JS_ToBool(Context, Arguments[1]) > 0 && Length && memchr(Bytes, 0xff, Length))
        return JS_NULL;
    return JS_NewStringLen(Context, (const char *)Bytes, Length);
}

/* What the page loads: "=" at once, "~" a style sheet, "+" ahead */
static char Loads[4096];

static void
NoteLoads(JSContext *Context, char Kind, int Count, JSValueConst *Arguments)
{
    for (int Index = 0; Index < Count; Index++)
    {
        const char *Url = JS_ToCString(Context, Arguments[Index]);
        size_t Length = strlen(Loads);

        snprintf(Loads + Length, sizeof(Loads) - Length, "%c%s ", Kind, Url ? Url : "?");
        JS_FreeCString(Context, Url);
    }
}

static JSValue
NativeFetchAhead(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    NoteLoads(Context, '+', Count, Arguments);
    return JS_UNDEFINED;
}

static JSValue
NativeStylesheet(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    NoteLoads(Context, '~', Count > 0, Arguments);
    return JS_FALSE;
}

static JSValue
NativeFetch(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Url[512];

    (void)This;
    if (Count < 1)
        return JS_NULL;
    NoteLoads(Context, '=', 1, Arguments);
    CopyString(Context, Arguments[0], Url, sizeof(Url));
    if (strcmp(Url, "https://portal.example/js/app.js") == 0)
        return JS_NewString(Context, "window.appLoaded = document.currentScript.getAttribute('data-app');");
    if (strcmp(Url, "https://portal.example/css/slide.css") == 0)
        return JS_NewString(Context, "/* sheet */html[dir=ltr] .animate.out{animation-name:hide;-webkit-animation-name:hide}"
                                     ".animate{color:red;animation-duration:.25s}@keyframes hide{from{left:0}to{left:-200px}}");
    if (strcmp(Url, "https://portal.example/css/print.css") == 0)
        return JS_NewString(Context, ".paper{animation:hide .1s}");
    if (strcmp(Url, "https://portal.example/js/lib.js") == 0)
        return JS_NewString(Context, "import { base } from './base.js'; window.loads = (window.loads || 0) + 1;"
                                     "export const twice = n => n * base, where = import.meta.url; export default window.loads;");
    if (strcmp(Url, "https://portal.example/js/base.js") == 0)
        return JS_NewString(Context, "export const base = 2;");
    if (strcmp(Url, "https://portal.example/js/late.js") == 0)
        return JS_NewString(Context, "document.body.setAttribute('data-late', 'late' + window.loads);"
                                     "document.body.setAttribute('data-await', await Promise.resolve('ok'));");
    if (strncmp(Url, "https://portal.example/js/run.js?", 33) == 0)
        return JS_NewString(Context, strcmp(Url + 33, "throw") == 0 ? "missing_name();" : "ran.push(ran.length + 1);");
    if (strcmp(Url, "https://portal.example/js/broken.js") == 0)
        return JS_NewString(Context, "import 'nowhere';");
    if (strcmp(Url, "https://cdn.example/many.js") == 0)
        return JS_NewString(Context, "import one, { find } from './one.js'; import * as two from 'two'; export * from './one.js'; export { default } from '/three.js';"
                                     "import 'nowhere'; import './four.js';");
    if (strcmp(Url, "https://cdn.example/lazy.js") == 0)
        return JS_NewString(Context, "export default Promise.all([import('./a1.js'), import('two'), import('./a2.js')]).then(all => all.map(m => m.default).join());");
    if (strncmp(Url, "https://cdn.example/scoped/", 27) == 0)
        return JS_NewString(Context, "import a from 'a'; import b from 'b/two.js'; export default a + ' ' + b;");
    if (strncmp(Url, "https://cdn.example/", 20) == 0)
        return JS_NewString(Context, "export default import.meta.url.slice(19); export const find = name => import.meta.resolve(name);");
    return JS_NULL;
}

static JSValue
NativeEvalScript(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const char *Code, *Name;
    JSValue Result;

    (void)This;
    if (Count < 2)
        return JS_UNDEFINED;
    Code = JS_ToCStringLen(Context, &Length, Arguments[0]);
    Name = JS_ToCString(Context, Arguments[1]);
    if (Code && Name)
    {
        Result = JS_Eval(Context, Code, Length, Name, JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(Result))
        {
            JSValue Error = JS_GetException(Context);

            if (!LntWebTellError(Context, Error))
            {
                const char *Text = JS_ToCString(Context, Error);

                fprintf(stderr, "script error in %s: %s\n", Name, Text ? Text : "?");
                Reports++;
                if (Text)
                    JS_FreeCString(Context, Text);
            }
            JS_FreeValue(Context, Error);
        }
        JS_FreeValue(Context, Result);
    }
    if (Code)
        JS_FreeCString(Context, Code);
    if (Name)
        JS_FreeCString(Context, Name);
    return JS_UNDEFINED;
}

static JSValue
NativeEvalModule(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const char *Code = Count < 2 ? NULL : JS_ToCStringLen(Context, &Length, Arguments[0]);
    const char *Name = Count < 2 ? NULL : JS_ToCString(Context, Arguments[1]);
    JSValue Result = Code && Name ? LntWebEvalModule(Context, Code, Length, Name) : JS_UNDEFINED;

    (void)This;
    if (Code)
        JS_FreeCString(Context, Code);
    if (Name)
        JS_FreeCString(Context, Name);
    return Result;
}

static char ConsoleText[2048];

static JSValue
NativeConsole(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = strlen(ConsoleText);
    char Text[512];
    int32_t Level = 0;

    (void)This;
    if (Count < 2 || JS_ToInt32(Context, &Level, Arguments[0]))
        return JS_EXCEPTION;
    CopyString(Context, Arguments[1], Text, sizeof(Text));
    snprintf(ConsoleText + Length, sizeof(ConsoleText) - Length, "%d %s;", Level, Text);
    return JS_UNDEFINED;
}

static JSValue
NativeNothing(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)Context;
    (void)This;
    (void)Count;
    (void)Arguments;
    return JS_UNDEFINED;
}

static JSValue
NativeHostMethod(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count >= 1)
        JS_SetIsHostObject(Context, Arguments[0]);
    return JS_UNDEFINED;
}

static JSValue
NativeDeleteHook(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count >= 2)
        JS_SetDeleteHook(Context, Arguments[0], Arguments[1]);
    return JS_UNDEFINED;
}

static JSValue
NativeTypeofUnknown(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 1)
        return JS_UNDEFINED;
    JS_SetTypeofUnknown(Context, Arguments[0]);
    return JS_DupValue(Context, Arguments[0]);
}

static char BoxId[2][16];

/* A box with a border of 5 and a padding of 10 at 0,1000 and a target at 400,300 in it */
static struct { bool On; int Left, Top, Page; } Box;

static int ImageIds[16];
static int Images;

static JSValue
NativeLoadImage(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    if (Count < 2 || Images == sizeof(ImageIds) / sizeof(ImageIds[0]))
        return JS_FALSE;
    JS_ToInt32(Context, &ImageIds[Images++], Arguments[1]);
    return JS_TRUE;
}

static struct
{
    char Url[128];
    int State;
} Fonts[8];
static int FontCount, OwnFonts;
static bool PageFonts;

static int
FindFont(const char *Url, bool Want)
{
    int Index;

    for (Index = 0; Index < FontCount; Index++)
    {
        if (strcmp(Fonts[Index].Url, Url) == 0)
            return Fonts[Index].State;
    }
    if (!Want || FontCount == (int)(sizeof(Fonts) / sizeof(Fonts[0])))
        return 0;
    snprintf(Fonts[FontCount].Url, sizeof(Fonts[0].Url), "%s", Url);
    return Fonts[FontCount++].State = 1;
}

static JSValue
NativeFont(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Url[128];

    (void)This;
    (void)Count;
    CopyString(Context, Arguments[0], Url, sizeof(Url));
    return JS_NewInt32(Context, FindFont(Url, JS_ToBool(Context, Arguments[2]) > 0));
}

static JSValue
NativeFontsLoading(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    int Index, Loading = 0;

    (void)This;
    (void)Count;
    (void)Arguments;
    for (Index = 0; Index < FontCount; Index++)
        Loading += Fonts[Index].State == 1;
    return JS_NewInt32(Context, Loading);
}

static JSValue
NativeFontBytes(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const uint8_t *Data = JS_GetUint8Array(Context, &Length, Arguments[0]);
    char Url[32];

    (void)This;
    (void)Count;
    if (!Data || Length < 4 || memcmp(Data, "font", 4) != 0)
        return JS_NULL;
    snprintf(Url, sizeof(Url), "lnt-font://%d/", ++OwnFonts);
    return JS_NewString(Context, Url);
}

static JSValue
NativeMeasure(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Text[32];

    (void)This;
    (void)Count;
    (void)Arguments;
    if (PageFonts)
        FindFont("seen.ttf", true);
    snprintf(Text, sizeof(Text), "[0,%d,16]", Box.On ? Box.Page : 25);
    return JS_ParseJSON(Context, Text, strlen(Text), "measure");
}

static char ScrollKeys[64];

static JSValue
NativeScrollKey(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    int Code = 0, Keys = 0;
    size_t Length = strlen(ScrollKeys);

    (void)This;
    if (Count >= 2)
    {
        JS_ToInt32(Context, &Code, Arguments[0]);
        JS_ToInt32(Context, &Keys, Arguments[1]);
    }
    snprintf(ScrollKeys + Length, sizeof(ScrollKeys) - Length, "%d/%d ", Code, Keys);
    return JS_UNDEFINED;
}

static JSValue
NativeLayout(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    JSValue Global = JS_GetGlobalObject(Context), Layout = JS_GetPropertyStr(Context, Global, "testLayout");

    (void)This;
    (void)Count;
    (void)Arguments;
    JS_FreeValue(Context, Global);
    return JS_IsUndefined(Layout) ? JS_NULL : Layout;
}

static JSValue
TestBox(JSContext *Context, const char *Id)
{
    JSValue Global = JS_GetGlobalObject(Context), Boxes = JS_GetPropertyStr(Context, Global, "testBoxes");
    JSValue Found = JS_IsObject(Boxes) ? JS_GetPropertyStr(Context, Boxes, Id) : JS_UNDEFINED;

    JS_FreeValue(Context, Boxes);
    JS_FreeValue(Context, Global);
    return Found;
}

static JSValue
NativeTexts(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    JSValue Global = JS_GetGlobalObject(Context), Texts = JS_GetPropertyStr(Context, Global, "testTexts");
    const char *Id = Count ? JS_ToCString(Context, Arguments[0]) : NULL;
    JSValue Found = Id && JS_IsObject(Texts) ? JS_GetPropertyStr(Context, Texts, Id) : JS_UNDEFINED;

    (void)This;
    JS_FreeCString(Context, Id);
    JS_FreeValue(Context, Texts);
    JS_FreeValue(Context, Global);
    return JS_IsUndefined(Found) ? JS_NewArray(Context) : Found;
}

static JSValue
NativeBox(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    static const char *const Boxes[] =
    {
        "[30,40,116,66,5,5,true,false,\"Arial\",16,\"#000000\",false,[30,40,80,20,30,60,116,46],106,56,106,56,0,0]",
        "[7,9,50,20,0,0,false,false,\"Arial\",16,\"#000000\",true,[7,9,50,20],50,20,50,20,0,0]",
    };
    const char *Id = Count ? JS_ToCString(Context, Arguments[0]) : NULL;
    JSValue Result = Id ? TestBox(Context, Id) : JS_UNDEFINED;

    (void)This;
    if (!JS_IsUndefined(Result))
    {
        JS_FreeCString(Context, Id);
        return Result;
    }
    Result = JS_NULL;
    if (Box.On && Id)
    {
        char Text[160] = "null";

        if (!strcmp(BoxId[0], Id))
            snprintf(Text, sizeof(Text), "[0,1000,230,130,5,5,false,false,\"Arial\",16,\"#000000\",false,[],220,120,620,520,%d,%d,5,5]",
                     Box.Left, Box.Top);
        else if (!strcmp(BoxId[1], Id))
            snprintf(Text, sizeof(Text), "[%d,%d,50,20,2,2,false,false,\"Arial\",16,\"#000000\",false,[],50,20,50,20,0,0,0,0]",
                     415 - Box.Left, 1315 - Box.Top);
        JS_FreeCString(Context, Id);
        return JS_ParseJSON(Context, Text, strlen(Text), "box");
    }
    for (size_t i = 0; Id && i < sizeof(Boxes) / sizeof(Boxes[0]); i++)
    {
        if (BoxId[i][0] && !strcmp(BoxId[i], Id))
            Result = JS_ParseJSON(Context, Boxes[i], strlen(Boxes[i]), "box");
    }
    JS_FreeCString(Context, Id);
    return Result;
}

static JSValue
NativeState(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)Context;
    (void)This;
    (void)Count;
    (void)Arguments;
    return JS_UNDEFINED;
}

static JSValue
NativeExternal(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    (void)Count;
    (void)Arguments;
    return JS_ThrowTypeError(Context, "window.external is not available");
}

static bool
Eval(JSContext *Context, const char *Code, size_t Length, const char *Name)
{
    JSValue Result = JS_Eval(Context, Code, Length, Name, JS_EVAL_TYPE_GLOBAL);
    bool Evaluated = !JS_IsException(Result);

    if (!Evaluated)
    {
        JSValue Error = JS_GetException(Context);
        JSValue Stack = JS_GetPropertyStr(Context, Error, "stack");
        const char *Text = JS_ToCString(Context, Error), *Trace = JS_ToCString(Context, Stack);
        fprintf(stderr, "%s: %s\n%s\n", Name, Text ? Text : "?", Trace ? Trace : "");
        if (Text)
            JS_FreeCString(Context, Text);
        if (Trace)
            JS_FreeCString(Context, Trace);
        JS_FreeValue(Context, Stack);
        JS_FreeValue(Context, Error);
    }
    JS_FreeValue(Context, Result);
    return Evaluated;
}

static void
Drain(JSRuntime *Runtime)
{
    JSContext *Job;
    int Status;

    while ((Status = JS_ExecutePendingJob(Runtime, &Job)) != 0)
    {
        if (Status < 0)
        {
            JSValue Error = JS_GetException(Job);

            LntWebTellError(Job, Error);
            JS_FreeValue(Job, Error);
        }
    }
    CHECK(LntWebTellRejections(Page, &Rejections), "the page did not take its rejected promises");
}

static void
FireTimers(JSRuntime *Runtime, JSContext *Context)
{
    for (int Round = 0; Round < 16; Round++)
    {
        bool Fired = false;

        if (PendingRequest)
        {
            char Code[256];
            int Id = PendingRequest;

            PendingRequest = 0;
            snprintf(Code, sizeof(Code),
                     "__lntRequestDone(%d, { status: 201, headers: 'Content-Type: application/json\\r\\n', "
                     "body: '{\"redirect\":\"https://portal.example/welcome?id=7\"}' })",
                     Id);
            Eval(Context, Code, strlen(Code), "request");
            Drain(Runtime);
            Fired = true;
        }
        for (int Index = 0; Index < MAX_TIMERS; Index++)
        {
            char Code[64];
            if (!Timers[Index].Armed)
                continue;
            Timers[Index].Armed = false;
            snprintf(Code, sizeof(Code), "__lntFire(%d)", Timers[Index].Id);
            Eval(Context, Code, strlen(Code), "timer");
            Drain(Runtime);
            Fired = true;
        }
        if (!Fired)
            break;
    }
}

static char *
Query(JSContext *Context, const char *Expression)
{
    JSValue Result = JS_Eval(Context, Expression, strlen(Expression), "query", JS_EVAL_TYPE_GLOBAL);
    const char *Text;
    char *Copy = NULL;

    if (JS_IsException(Result))
    {
        Eval(Context, Expression, strlen(Expression), "query");
        return strdup("");
    }
    Text = JS_ToCString(Context, Result);
    Copy = strdup(Text ? Text : "");
    if (Text)
        JS_FreeCString(Context, Text);
    JS_FreeValue(Context, Result);
    return Copy;
}

static char *
ViewId(JSContext *Context, const char *Id)
{
    char Expression[256];

    snprintf(Expression, sizeof(Expression),
             "new DOMParser().parseFromString(__lntSerialize(), 'text/html').getElementById('%s').getAttribute('data-lntid')", Id);
    return Query(Context, Expression);
}

static int FrameRequests;

static JSValue
NativeFrame(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)Context;
    (void)This;
    (void)Count;
    (void)Arguments;
    FrameRequests++;
    return JS_NULL;
}

static JSValue
NativeScroll(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    JSValue Pair = JS_NewArray(Context);
    int X = 0, Y = 0;

    (void)This;
    if (Box.On && Count >= 2)
    {
        const char *Id = Count >= 3 ? JS_ToCString(Context, Arguments[2]) : NULL;

        JS_ToInt32(Context, &X, Arguments[0]);
        JS_ToInt32(Context, &Y, Arguments[1]);
        X = X < 0 ? 0 : X > 400 ? 400 : X;
        if (!Id)
            Box.Page = Y < 0 ? 0 : Y;
        else if (!strcmp(Id, BoxId[0]))
            Box.Left = X, Box.Top = Y < 0 ? 0 : Y > 400 ? 400 : Y;
        JS_FreeCString(Context, Id);
    }
    JS_SetPropertyUint32(Context, Pair, 0, JS_NewInt32(Context, 0));
    JS_SetPropertyUint32(Context, Pair, 1, JS_NewInt32(Context, Box.On ? Box.Page : 0));
    return Pair;
}

static JSValue
NativeRejections(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    (void)This;
    (void)Count;
    (void)Arguments;
    return LntWebTakeRejections(Context, &Rejections);
}

static void
Run(JSContext *Context, const char *Code)
{
    Eval(Context, Code, strlen(Code), "test");
}

/* Notes what the page looks like when it is shown */
static JSValue
NativeShow(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    Run(Context, "(globalThis.shows = globalThis.shows || []).push([...document.body.children].map(e => e.id).filter(i => i).join('')"
                 " + ':' + (globalThis.ran || []).join(''))");
    return JS_UNDEFINED;
}

static JSValue
NativeWaiting(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    return JS_NewBool(Context, true);
}

static JSContext *
Open(JSRuntime **Runtime, const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char *const Unused[] = { "discarded", "jscriptFunctions", "legacyScript", "limitScripts", "messageHandled",
                                          "messagePosted", "plainProtoLiterals", "storage", "syncSend" };
    JSContext *Context;
    JSValue Global, Native;

    memset(Timers, 0, sizeof(Timers));
    Images = 0;
    FontCount = OwnFonts = 0;
    PageFonts = false;
    Navigations = Requests = Reports = PendingRequest = Saves = Menus = 0;
    NavigateUrl[0] = NavigateMethod[0] = NavigateBody[0] = NavigateType[0] = RequestLine[0] = Loads[0] = 0;
    *Runtime = JS_NewRuntime();
    JS_SetMaxStackSize(*Runtime, 6 * 1024 * 1024);
    LntWebSetModuleLoader(*Runtime);
    Page = Context = JS_NewContext(*Runtime);
    Global = JS_GetGlobalObject(Context);
    Native = JS_NewObject(Context);
    JS_SetPropertyStr(Context, Native, "rejections", JS_NewCFunction(Context, NativeRejections, "rejections", 0));
    JS_SetPropertyStr(Context, Native, "report", JS_NewCFunction(Context, NativeReport, "report", 1));
    JS_SetPropertyStr(Context, Native, "setTimer", JS_NewCFunction(Context, NativeSetTimer, "setTimer", 2));
    JS_SetPropertyStr(Context, Native, "clearTimer", JS_NewCFunction(Context, NativeClearTimer, "clearTimer", 1));
    JS_SetPropertyStr(Context, Native, "navigate", JS_NewCFunction(Context, NativeNavigate, "navigate", 4));
    JS_SetPropertyStr(Context, Native, "save", JS_NewCFunction(Context, NativeSave, "save", 2));
    JS_SetPropertyStr(Context, Native, "menu", JS_NewCFunction(Context, NativeMenu, "menu", 2));
    JS_SetPropertyStr(Context, Native, "request", JS_NewCFunction(Context, NativeRequest, "request", 4));
    JS_SetPropertyStr(Context, Native, "random", JS_NewCFunction(Context, NativeRandom, "random", 1));
    JS_SetPropertyStr(Context, Native, "stopRequest", JS_NewCFunction(Context, NativeStopRequest, "stopRequest", 1));
    JS_SetPropertyStr(Context, Native, "encodeText", JS_NewCFunction(Context, NativeEncodeText, "encodeText", 1));
    JS_SetPropertyStr(Context, Native, "decodeText", JS_NewCFunction(Context, NativeDecodeText, "decodeText", 2));
    JS_SetPropertyStr(Context, Native, "fetch", JS_NewCFunction(Context, NativeFetch, "fetch", 1));
    JS_SetPropertyStr(Context, Native, "stylesheet", JS_NewCFunction(Context, NativeStylesheet, "stylesheet", 2));
    JS_SetPropertyStr(Context, Native, "fetchAhead", JS_NewCFunction(Context, NativeFetchAhead, "fetchAhead", 0));
    JS_SetPropertyStr(Context, Native, "evalScript", JS_NewCFunction(Context, NativeEvalScript, "evalScript", 2));
    JS_SetPropertyStr(Context, Native, "evalModule", JS_NewCFunction(Context, NativeEvalModule, "evalModule", 2));
    JS_SetPropertyStr(Context, Native, "console", JS_NewCFunction(Context, NativeConsole, "console", 2));
    JS_SetPropertyStr(Context, Native, "external", JS_NewCFunction(Context, NativeExternal, "external", 1));
    JS_SetPropertyStr(Context, Native, "frame", JS_NewCFunction(Context, NativeFrame, "frame", 4));
    for (size_t i = 0; i < sizeof(Unused) / sizeof(Unused[0]); i++)
        JS_SetPropertyStr(Context, Native, Unused[i], JS_NewCFunction(Context, NativeNothing, Unused[i], 0));
    JS_SetPropertyStr(Context, Native, "scroll", JS_NewCFunction(Context, NativeScroll, "scroll", 2));
    JS_SetPropertyStr(Context, Native, "loadImage", JS_NewCFunction(Context, NativeLoadImage, "loadImage", 2));
    JS_SetPropertyStr(Context, Native, "scrollKey", JS_NewCFunction(Context, NativeScrollKey, "scrollKey", 2));
    JS_SetPropertyStr(Context, Native, "font", JS_NewCFunction(Context, NativeFont, "font", 3));
    JS_SetPropertyStr(Context, Native, "fontBytes", JS_NewCFunction(Context, NativeFontBytes, "fontBytes", 1));
    JS_SetPropertyStr(Context, Native, "fontsLoading", JS_NewCFunction(Context, NativeFontsLoading, "fontsLoading", 0));
    JS_SetPropertyStr(Context, Native, "show", JS_NewCFunction(Context, NativeShow, "show", 0));
    JS_SetPropertyStr(Context, Native, "waiting", JS_NewCFunction(Context, NativeWaiting, "waiting", 1));
    JS_SetPropertyStr(Context, Native, "measure", JS_NewCFunction(Context, NativeMeasure, "measure", 0));
    JS_SetPropertyStr(Context, Native, "layout", JS_NewCFunction(Context, NativeLayout, "layout", 0));
    JS_SetPropertyStr(Context, Native, "texts", JS_NewCFunction(Context, NativeTexts, "texts", 1));
    JS_SetPropertyStr(Context, Native, "box", JS_NewCFunction(Context, NativeBox, "box", 1));
    JS_SetPropertyStr(Context, Native, "hostMethod", JS_NewCFunction(Context, NativeHostMethod, "hostMethod", 1));
    JS_SetPropertyStr(Context, Native, "deleteHook", JS_NewCFunction(Context, NativeDeleteHook, "deleteHook", 2));
    JS_SetPropertyStr(Context, Native, "typeofUnknown", JS_NewCFunction(Context, NativeTypeofUnknown, "typeofUnknown", 1));
    JS_SetPropertyStr(Context, Native, "state", JS_NewCFunction(Context, NativeState, "state", 1));
    JS_SetPropertyStr(Context, Native, "userAgent", JS_NewString(Context, "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"));
    JS_SetPropertyStr(Context, Native, "language", JS_NewString(Context, "en-US"));
    JS_SetPropertyStr(Context, Native, "screenWidth", JS_NewInt32(Context, 1280));
    JS_SetPropertyStr(Context, Native, "screenHeight", JS_NewInt32(Context, 800));
    JS_SetPropertyStr(Context, Native, "viewportWidth", JS_NewInt32(Context, 640));
    JS_SetPropertyStr(Context, Native, "viewportHeight", JS_NewInt32(Context, 480));
    JS_SetPropertyStr(Context, Global, "__lnt", Native);
    JS_FreeValue(Context, Global);
    CHECK(Eval(Context, Layout, LayoutLength, "ielayout.json"), "the member layout did not evaluate");
    CHECK(Eval(Context, Bootstrap, BootstrapLength, "bootstrap.js"), "bootstrap did not evaluate");
    CHECK(Eval(Context, Library, LibraryLength, "linkedom.js"), "linkedom bundle did not evaluate");
    return Context;
}

static void
LoadPage(JSRuntime *Runtime, JSContext *Context, const char *Html, const char *Url, bool Browser)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Function = JS_GetPropertyStr(Context, Global, "__lntLoad");
    JSValue Arguments[3] = { JS_NewString(Context, Html), JS_NewString(Context, Url), JS_NewObject(Context) };
    JSValue Result;

    JS_SetPropertyStr(Context, Arguments[2], "browser", JS_NewBool(Context, Browser));
    if (Browser)
        JS_SetHostPromiseRejectionTracker(Runtime, LntWebNoteRejection, &Rejections);
    Result = JS_Call(Context, Function, Global, 3, Arguments);
    CHECK(!JS_IsException(Result) && JS_ToBool(Context, Result) > 0, "__lntLoad failed for %s", Url);
    if (JS_IsException(Result))
        Eval(Context, "throw 0", 7, "load");
    JS_FreeValue(Context, Result);
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    JS_FreeValue(Context, Arguments[2]);
    JS_FreeValue(Context, Function);
    JS_FreeValue(Context, Global);
    Run(Context, "__lntRunScripts()");
    Drain(Runtime);
    Run(Context, "__lntReady()");
    Drain(Runtime);
    FireTimers(Runtime, Context);
}

static void
Load(JSRuntime *Runtime, JSContext *Context, const char *Html, const char *Url)
{
    LoadPage(Runtime, Context, Html, Url, false);
}

static void
Close(JSRuntime *Runtime, JSContext *Context)
{
    JS_SetHostPromiseRejectionTracker(Runtime, NULL, NULL);
    JS_FreeValue(Context, LntWebTakeRejections(Context, &Rejections));
    JS_FreeContext(Context);
    JS_FreeRuntime(Runtime);
}

static const char HotelPage[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><title>Hotel</title>"
    "<script src=\"/js/app.js\" data-app=\"hotel\"></script>"
    "<script>"
    "document.addEventListener('DOMContentLoaded', function () {"
    "  document.getElementById('token').value = 'f00d';"
    "  var accept = document.getElementById('accept'), go = document.getElementById('go');"
    "  accept.addEventListener('change', function () { go.disabled = !accept.checked; });"
    "  setTimeout(function () { document.getElementById('note').textContent = 'Ready'; }, 50);"
    "});"
    "</script></head><body>"
    "<p id=\"note\">Loading</p>"
    "<form action=\"/login\" method=\"post\">"
    "<input type=\"hidden\" id=\"token\" name=\"token\" value=\"\">"
    "<input id=\"room\" name=\"room\" required>"
    "<select id=\"plan\" name=\"plan\"><option value=\"day\">1 day</option><option value=\"week\">1 week</option></select>"
    "<label><input type=\"checkbox\" id=\"accept\" name=\"accept\" value=\"yes\"> I accept</label>"
    "<input type=\"submit\" id=\"go\" name=\"go\" value=\"Connect\" disabled>"
    "</form></body></html>";

static const char ApiPage[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"></head><body>"
    "<form id=\"f\" novalidate><input id=\"email\" name=\"email\" type=\"email\">"
    "<button id=\"send\" type=\"submit\">Send</button></form>"
    "<a id=\"stay\" href=\"/elsewhere\" onclick=\"return false\">Stay</a>"
    "<script>"
    "document.getElementById('f').addEventListener('submit', function (event) {"
    "  event.preventDefault();"
    "  var xhr = new XMLHttpRequest();"
    "  xhr.open('POST', '/api/register');"
    "  xhr.setRequestHeader('Content-Type', 'application/json');"
    "  xhr.onload = function () {"
    "    if (xhr.status === 201) window.location.href = JSON.parse(xhr.responseText).redirect;"
    "  };"
    "  xhr.send(JSON.stringify({ email: document.getElementById('email').value }));"
    "});"
    "</script></body></html>";

static const char HashPage[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"></head><body>"
    "<a id=\"open\" href=\"#terms\">Terms</a>"
    "<div id=\"terms\" class=\"modal\">Terms text</div>"
    "<input type=\"checkbox\" id=\"box\">"
    "<form action=\"/x\" method=\"post\"><button id=\"off\" disabled>Go</button></form>"
    "<script>"
    "window.onload = function () { document.body.setAttribute('data-onload', '1'); };"
    "window.addEventListener('hashchange', function (e) {"
    "  document.body.setAttribute('data-hash', location.hash + '|' + e.newURL);"
    "});"
    "document.getElementById('box').addEventListener('change', function () {"
    "  document.body.setAttribute('data-box', String(this.checked));"
    "});"
    "</script></body></html>";

static void
TestHash(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Html, *Open_, *Value;
    char Code[256];

    Load(Runtime, Context, HashPage, "https://portal.example/p");
    Value = Query(Context, "String(document.body.getAttribute('data-onload'))");
    CHECK(strcmp(Value, "1") == 0, "window.onload ran: %s", Value);
    free(Value);

    Html = Query(Context, "__lntSerialize()");
    CHECK(strstr(Html, "data-lnt-target") == NULL, "no target before a fragment is set");
    free(Html);
    Open_ = ViewId(Context, "open");
    snprintf(Code, sizeof(Code), "__lntClick('%s', [])", Open_);
    Run(Context, Code);
    FireTimers(Runtime, Context);
    CHECK(Navigations == 0, "a fragment link stays on the page");
    Value = Query(Context, "location.hash + ' ' + location.href + ' ' + document.body.getAttribute('data-hash')");
    CHECK(strcmp(Value, "#terms https://portal.example/p#terms #terms|https://portal.example/p#terms") == 0,
          "fragment navigation and hashchange: %s", Value);
    free(Value);
    Html = Query(Context, "__lntSerialize()");
    CHECK(strstr(Html, "id=\"terms\"") && strstr(Html, "data-lnt-target") &&
              strstr(Html, "data-lnt-target") > strstr(Html, "id=\"terms\"") - 200,
          "the target element is marked");
    free(Html);

    Run(Context, "history.back()");
    FireTimers(Runtime, Context);
    Value = Query(Context, "'[' + location.hash + '] ' + history.length + ' ' + document.body.getAttribute('data-hash')");
    CHECK(strcmp(Value, "[] 2 |https://portal.example/p") == 0, "history.back() returns to the page: %s", Value);
    free(Value);
    Html = Query(Context, "__lntSerialize()");
    CHECK(strstr(Html, "data-lnt-target") == NULL, "the target mark is cleared");
    free(Html);

    Run(Context, "document.getElementById('box').click()");
    Value = Query(Context, "document.getElementById('box').checked + ' ' + document.body.getAttribute('data-box')");
    CHECK(strcmp(Value, "true true") == 0, "click() ticks the box and fires change: %s", Value);
    free(Value);

    Value = Query(Context, "String(document.getElementsByTagName('*').length === document.querySelectorAll('*').length && "
                           "document.body.getElementsByTagName('*').length > 3)");
    CHECK(strcmp(Value, "true") == 0, "getElementsByTagName('*') returns every element: %s", Value);
    free(Value);
    Run(Context, "var clicks = 0; document.getElementById('off').addEventListener('click', function () { clicks++; });"
                 "document.getElementById('off').click()");
    Value = Query(Context, "String(clicks)");
    CHECK(strcmp(Value, "0") == 0 && Navigations == 0, "click() on a disabled button does nothing: %s clicks, %d navigations",
          Value, Navigations);
    free(Value);

    Run(Context, "location.href = 'https://portal.example/p#x'");
    FireTimers(Runtime, Context);
    CHECK(Navigations == 0, "a same-page fragment URL does not navigate");
    Run(Context, "location.href = '/other'");
    CHECK(Navigations == 1 && strcmp(NavigateUrl, "https://portal.example/other") == 0 && strcmp(NavigateMethod, "GET") == 0,
          "another page navigates: %s", NavigateUrl);
    CHECK(Reports == 0, "%d script errors on the fragment page", Reports);
    free(Open_);
    Close(Runtime, Context);
}

static void
TestHotel(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Html, *Room, *Accept, *Go, *Plan, *Value;
    char Code[512];

    Load(Runtime, Context, HotelPage, "https://portal.example/login");
    CHECK(Reports == 0, "%d script errors on the hotel page", Reports);
    Value = Query(Context, "String(window.appLoaded)");
    CHECK(strcmp(Value, "hotel") == 0, "external script ran with currentScript: got %s", Value);
    free(Value);

    Html = Query(Context, "__lntSerialize()");
    CHECK(strstr(Html, "<!DOCTYPE html>") == Html, "serialized page starts with a doctype");
    CHECK(strstr(Html, "data-lntid=") != NULL, "elements carry view ids");
    CHECK(strstr(Html, "value=\"f00d\"") != NULL, "the script's value is serialized as an attribute");
    CHECK(strstr(Html, ">Ready<") != NULL, "the timer changed the page");
    free(Html);

    Room = ViewId(Context, "room");
    Accept = ViewId(Context, "accept");
    Go = ViewId(Context, "go");
    Plan = ViewId(Context, "plan");

    snprintf(Code, sizeof(Code), "__lntImplicitSubmit('%s', [{id: '%s', value: ''}])", Room, Room);
    Run(Context, Code);
    FireTimers(Runtime, Context);
    CHECK(Navigations == 0, "a required field left empty blocks the submission");

    snprintf(Code, sizeof(Code), "__lntClick('%s', [{id: '%s', value: '204'}])", Accept, Room);
    Run(Context, Code);
    Value = Query(Context, "String(document.getElementById('go').disabled)");
    CHECK(strcmp(Value, "false") == 0, "the change listener enabled the submit button: got %s", Value);
    free(Value);
    Html = Query(Context, "__lntSerialize()");
    CHECK(strstr(Html, "checked") != NULL, "the ticked box is serialized as checked");
    free(Html);

    snprintf(Code, sizeof(Code), "__lntInput('%s', [{id: '%s', value: '204'}, {id: '%s', index: 1}], true)", Room, Room,
             Plan);
    Run(Context, Code);
    snprintf(Code, sizeof(Code), "__lntImplicitSubmit('%s', [{id: '%s', value: '204'}])", Room, Room);
    Run(Context, Code);
    FireTimers(Runtime, Context);
    CHECK(Navigations == 1, "Enter in the room field submits once: %d", Navigations);
    CHECK(strcmp(NavigateUrl, "https://portal.example/login") == 0, "form action resolved: %s", NavigateUrl);
    CHECK(strcmp(NavigateMethod, "POST") == 0, "form method: %s", NavigateMethod);
    CHECK(strcmp(NavigateBody, "token=f00d&room=204&plan=week&accept=yes&go=Connect") == 0, "form body: %s",
          NavigateBody);
    CHECK(strcmp(NavigateType, "application/x-www-form-urlencoded") == 0, "form type: %s", NavigateType);

    snprintf(Code, sizeof(Code), "__lntClick('%s', [{id: '%s', value: '205'}])", Go, Room);
    Run(Context, Code);
    CHECK(Navigations == 2 && strstr(NavigateBody, "room=205") != NULL, "a click on Connect submits: %s", NavigateBody);
    CHECK(Reports == 0, "%d script errors while signing in", Reports);
    free(Room);
    free(Accept);
    free(Go);
    free(Plan);
    Close(Runtime, Context);
}

static void
TestApi(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Email, *Send, *Stay, *Value;
    char Code[512];

    Load(Runtime, Context, ApiPage, "https://portal.example/start");
    CHECK(Reports == 0, "%d script errors on the API page", Reports);
    Value = Query(Context, "typeof fetch");
    CHECK(strcmp(Value, "undefined") == 0, "a page of the highest document mode has fetch: %s", Value);
    free(Value);

    Email = ViewId(Context, "email");
    Send = ViewId(Context, "send");
    Stay = ViewId(Context, "stay");

    snprintf(Code, sizeof(Code), "__lntClick('%s', [])", Stay);
    Run(Context, Code);
    CHECK(Navigations == 0, "onclick returning false keeps the link from navigating");

    snprintf(Code, sizeof(Code), "__lntClick('%s', [{id: '%s', value: 'guest@example.com'}])", Send, Email);
    Run(Context, Code);
    FireTimers(Runtime, Context);
    CHECK(strcmp(RequestLine,
                 "POST https://portal.example/api/register|Content-Type: application/json|{\"email\":\"guest@example.com\"}") ==
              0,
          "XHR request: %s", RequestLine);
    CHECK(Navigations == 1 && strcmp(NavigateUrl, "https://portal.example/welcome?id=7") == 0 &&
              strcmp(NavigateMethod, "GET") == 0,
          "location.href after the API answered: %d %s %s", Navigations, NavigateMethod, NavigateUrl);
    CHECK(Reports == 0, "%d script errors in the API flow", Reports);
    free(Email);
    free(Send);
    free(Stay);
    Close(Runtime, Context);
}

static const char ModernPage[] =
    "<!DOCTYPE html><html><head><title>Modern</title></head><body><!--[if IE]><p id=\"ie\">IE</p><![endif]-->"
    "<script>"
    "const names = ['Promise', 'Symbol', 'Proxy', 'Reflect', 'WeakSet', 'WeakRef', 'BigInt', 'JSON', 'Intl', 'Uint8Array',"
    "  'fetch', 'URL', 'URLSearchParams', 'TextEncoder', 'TextDecoder', 'queueMicrotask', 'IntersectionObserver',"
    "  'ResizeObserver', 'customElements', 'EventTarget', 'requestIdleCallback', 'scrollY'];"
    "document.body.setAttribute('data-missing', names.filter(name => typeof window[name] === 'undefined').join());"
    "document.body.setAttribute('data-mode', typeof document.documentMode + '|' + document.compatMode + '|' +"
    "  (document.getElementById('ie') === null));"
    "document.body.setAttribute('data-values', [new URLSearchParams('a=1&b=2').get('b'),"
    "  new URL('../x?q=1#h', 'https://portal.example/a/b').href, [...new Set([1, 1, 2])].length,"
    "  Object.entries({ a: 1 }).join()].join('|'));"
    "class Counter { #count = 0; add() { return ++this.#count; } }"
    "(async () => {"
    "  const answer = await (await fetch('/api/register', { method: 'POST', body: 'probe' })).json();"
    "  document.body.setAttribute('data-fetched', answer?.redirect ?? 'none');"
    "  document.body.setAttribute('data-count', new Counter().add());"
    "})();"
    "</script></body></html>";

static const char ObjectsPage[] =
    "<!DOCTYPE html><html><head><title>Objects</title></head><body><div id=\"d\"></div><script>"
    "const put = (name, value) => document.body.setAttribute('data-' + name, String(value)), d = document.getElementById('d');"
    "let once = 0, gone = 0; const off = new AbortController();"
    "d.addEventListener('ping', () => once++, { once: true });"
    "d.addEventListener('ping', () => gone++, { signal: off.signal });"
    "d.dispatchEvent(new Event('ping')); off.abort(); d.dispatchEvent(new Event('ping')); put('listeners', once + '|' + gone);"
    "const source = { when: new Date(5), map: new Map([['k', [1]]]), bytes: new Uint8Array([1, 2]) }; source.self = source;"
    "const copy = structuredClone(source); let refused = '';"
    "try { structuredClone(() => {}); } catch (e) { refused = e.name + (e instanceof DOMException) + e.code; }"
    "put('clone', [copy !== source, copy.self === copy, copy.when.getTime(), copy.map.get('k')[0], copy.bytes.join(), refused].join('|'));"
    "const headers = new Headers({ 'X-A': '1' }); headers.append('x-a', '2'); put('headers', [...headers].join(';'));"
    "put('react', !(d instanceof HTMLIFrameElement) + '|' + new KeyboardEvent('keydown', { key: 'a' }).key);"
    "const piece = document.createDocumentFragment(); piece.append(document.createElement('p'), 'a', document.createComment('c'));"
    "const before = piece.textContent; piece.textContent = ''; const cleared = piece.childNodes.length; piece.textContent = 'xy';"
    "put('fragment', [before, cleared, piece.childNodes.length, piece.textContent].join('|'));"
    "put('media', matchMedia('(min-width: 1px)').matches + '|' + typeof matchMedia('all').addEventListener);"
    "put('ie', typeof ActiveXObject + '|' + ('ActiveXObject' in window) + '|' + typeof attachEvent);"
    "const channel = new MessageChannel(); channel.port1.onmessage = event => put('channel', event.data.n); channel.port2.postMessage({ n: 7 });"
    "(async () => {"
    "  const blob = new Blob(['h\u00e9', new Uint8Array([33])], { type: 'Text/Plain' }); put('blob', blob.size + blob.type + await blob.text());"
    "  const response = new Response('{\"a\":1}', { status: 404 }), twin = response.clone();"
    "  put('response', response.ok + '|' + (await response.json()).a + '|' + response.bodyUsed + '|' + await twin.text());"
    "  const answer = await fetch(new Request('/api/register', { method: 'post', body: new URLSearchParams({ q: 'a b' }) }));"
    "  put('answer', [answer.status, answer.headers.get('Content-Type'), answer.url].join('|'));"
    "  const stop = new AbortController(), pending = fetch('/slow', { signal: stop.signal }); stop.abort();"
    "  try { await pending; } catch (e) { put('aborted', e.name + '|' + stop.signal.aborted); }"
    "})();"
    "</script></body></html>";

static const char ModulePage[] =
    "<!DOCTYPE html><html><head><title>Modules</title>"
    "<script type=\"module\">import { twice, where } from './js/lib.js'; import again from '/js/lib.js';"
    "document.body.setAttribute('data-module', [twice(21), where, again, import.meta.url, document.currentScript, this].join('|'));"
    "</script>"
    "<script nomodule>document.documentElement.setAttribute('data-legacy', '1');</script>"
    "<script type=\"module\" src=\"/js/late.js\"></script></head><body>"
    "<script>document.body.setAttribute('data-first', String(document.body.getAttribute('data-module')));"
    "document.addEventListener('DOMContentLoaded', () => document.body.setAttribute('data-ready', document.body.getAttribute('data-late')));"
    "import('/js/lib.js').then(m => document.body.setAttribute('data-dynamic', m.twice(4)));"
    "import('bare').catch(e => document.body.setAttribute('data-bare', e.name));</script>"
    "</body></html>";

static void
CheckAttribute(JSContext *Context, const char *Name, const char *Expected)
{
    char Code[128], *Value;

    snprintf(Code, sizeof(Code), "String(document.body.getAttribute('%s'))", Name);
    Value = Query(Context, Code);
    CHECK(strcmp(Value, Expected) == 0, "%s is '%s', expected '%s'", Name, Value, Expected);
    free(Value);
}

/* core-js gives the class list of a page the iterator of arrays, which reads the numbered items */
static const char TokensPage[] =
    "<!DOCTYPE html><html><body><p id=p class='a b a'></p><p id=q></p><script>"
    "var p = document.getElementById('p'), q = document.getElementById('q'), l = p.classList, r = [];"
    "r.push(l[0] + l[1] + l[2] + l.length + l.item(1) + l.item(9));"
    "l.constructor.prototype[Symbol.iterator] = Array.prototype[Symbol.iterator];"
    "l.add('c', 'd'); l.remove('a'); l.toggle('e'); l.replace('b', 'f');"
    "r.push(p.className, l[0] + l[3] + l[4], [...l].join());"
    "q.className = 'x y'; r.push(q.className, q.getAttribute('class'), document.querySelectorAll('.x.y').length);"
    "q.className = 'z'; r.push(q.className + q.classList[0] + q.classList[1]);"
    "q.removeAttribute('class'); r.push(q.classList.length + '' + q.classList[0]);"
    "document.body.setAttribute('data-tokens', r.join('|'));"
    "</script></body></html>";

static void
TestTokens(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, TokensPage, "https://portal.example/start", true);
    CHECK(Reports == 0, "%d script errors on the class list page", Reports);
    CheckAttribute(Context, "data-tokens", "abundefined2bnull|f c d e|feundefined|f,c,d,e|x y|x y|1|zzundefined|0undefined");
    Close(Runtime, Context);
}

static const char SvgPage[] =
    "<!DOCTYPE html><html><body><div id=box></div><script>"
    "const box = document.getElementById('box'), set = (name, value) => { document.body.dataset[name] = value; };"
    "box.innerHTML = '<svg><foreignObject><div class=\"in\"></div><svg><g></g></svg><b></b></foreignObject><path d=\"M0 0\"/><title></title></svg><p>after</p>';"
    "const kind = (el) => el.localName + ':' + el.namespaceURI.split('/').pop();"
    "set('kinds', [...box.querySelectorAll('div,g,b,path,p')].map(kind).join(' '));"
    "set('empty', box.querySelector('path').outerHTML + box.querySelector('.in').outerHTML + box.querySelector('g').outerHTML);"
    "set('div', String(box.querySelector('.in') instanceof HTMLElement) + ' ' + box.querySelector('.in').className);"
    "set('owner', String(box.querySelector('path').ownerSVGElement === box.firstChild) + ' ' + String(box.querySelector('g').ownerSVGElement === box.querySelector('foreignObject svg, foreignobject svg')));"
    "set('after', box.lastChild.outerHTML + box.children.length);"
    "const again = document.createElement('div');"
    "again.innerHTML = box.innerHTML;"
    "set('again', String(again.innerHTML === box.innerHTML) + ' ' + again.children.length);"
    "const made = document.createElementNS('http://www.w3.org/2000/svg', 'g');"
    "made.appendChild(document.createElement('div'));"
    "made.appendChild(document.createElementNS('http://www.w3.org/2000/svg', 'path'));"
    "set('made', made.outerHTML);"
    "</script></body></html>";

static void
TestSvgContent(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, SvgPage, "https://portal.example/start", true);
    CHECK(Reports == 0, "%d script errors on the SVG page", Reports);
    CheckAttribute(Context, "data-kinds", "div:xhtml g:svg b:xhtml path:svg p:xhtml");
    CheckAttribute(Context, "data-empty", "<path d=\"M0 0\"></path><div class=\"in\"></div><g></g>");
    CheckAttribute(Context, "data-div", "true in");
    CheckAttribute(Context, "data-owner", "true true");
    CheckAttribute(Context, "data-after", "<p>after</p>2");
    CheckAttribute(Context, "data-again", "true 2");
    CheckAttribute(Context, "data-made", "<g><div></div><path></path></g>");
    Close(Runtime, Context);
}

static void
TestConsole(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><body><p id=p></p><script>"
        "console.log('a', 1, null, undefined, [1, 'b'], { x: { y: 'z' } }); console.warn('%s is %d%%, %o', 'c', '7.5', ['d'], 'e');"
        "console.log('50% off', '%s', '%s'); console.log('%cbold', 'font-weight:bold'); console.log(document.getElementById('p'), new Map([[1, 2]]));"
        "const loop = { n: -0 }; loop.self = loop; console.info(loop); console.assert(1 === 1, 'no'); console.assert(false, 'yes');"
        "console.group('g'); console.debug('in'); console.groupEnd(); console.count(); console.count(); console.log();"
        "console.log({ get bad() { throw new Error('x'); } });"
        "</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    ConsoleText[0] = 0;
    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    CHECK(Reports == 0, "%d script errors on the console page", Reports);
    CHECK(strcmp(ConsoleText, "0 a 1 null undefined [1, \"b\"] {x: {y: \"z\"}};1 c is 7%, [\"d\"] e;0 50% off %s %s;0 bold;"
                              "0 <p#p> Map {[1, 2]};0 {n: -0, self: {...}};2 Assertion failed: yes;0 g;0   in;0 default: 1;"
                              "0 default: 2;0 ;0 [object];") == 0,
          "console: %s", ConsoleText);
    ConsoleText[0] = 0;
    Run(Context, "try { null.x; } catch (e) { console.error('caught', e); }");
    CHECK(strstr(ConsoleText, "2 caught TypeError: ") == ConsoleText && strstr(ConsoleText, "\n    at "), "console error: %s", ConsoleText);
    Close(Runtime, Context);
}

static const char WebApiPage[] =
    "<!DOCTYPE html><html><body><p id=p>x</p><p id=o>y</p><script>"
    "const put = (name, value) => document.body.setAttribute('data-' + name, String(value)), p = document.getElementById('p'), o = document.getElementById('o');"
    "const parse = text => new DOMParser().parseFromString(text, 'text/html');"
    "const shape = d => [d.documentElement.localName, d.head.innerHTML, d.body.innerHTML, d.documentElement.textContent].join('/');"
    "put('parsed', ['a &amp; b', '', '<title>t</title><p>c</p>', '<html><body><i>d</i></body></html>'].map(t => shape(parse(t))).join(';'));"
    "const mark = performance.mark('one', { startTime: 5, detail: { a: 1 } }); performance.mark('one'); performance.mark('two');"
    "const span = performance.measure('span', { start: 5, end: 25 }), named = performance.measure('named', 'one', 'two');"
    "let bad = ''; try { performance.measure('x', 'none'); } catch (e) { bad = e.name; }"
    "const seen = [mark.name + mark.entryType + mark.startTime + mark.duration + mark.detail.a, span.startTime + '+' + span.duration, named.duration >= 0,"
    "              bad, performance.getEntriesByName('one').length, performance.getEntriesByName('one', 'measure').length, performance.getEntriesByType('measure').length];"
    "performance.clearMarks('one'); seen.push(performance.getEntriesByType('mark').length); performance.clearMarks(); performance.clearMeasures();"
    "seen.push(performance.getEntriesByType('mark').length + performance.getEntriesByType('measure').length, performance.timeOrigin > 1e12);"
    "put('performance', seen.join('|'));"
    "const run = p.animate([{ opacity: 0 }, { opacity: 0.5 }], { duration: 20, fill: 'both' }), first = run.playState;"
    "const now = a => [a.playState, a.currentTime, getComputedStyle(p).opacity].join('|');"
    "run.finished.then(a => put('done', (a === run) + '|' + now(a)));"
    "run.onfinish = e => { put('finish', [e.type, e.target === run, now(run)].join('|')); run.cancel(); put('cancel', now(run)); };"
    "const still = o.animate({ opacity: [0, 1] }, { duration: 1000, iterations: Infinity }); still.pause();"
    "let endless = ''; try { still.finish(); } catch (e) { endless = e.name; }"
    "const quick = o.animate(null, 500); quick.finish();"
    "const gone = o.animate([], 500); gone.finished.catch(e => put('gone', e.name + gone.playState)); gone.cancel();"
    "const jump = o.animate([], 90000); jump.currentTime = 45000; const half = jump.currentTime >= 45000 && jump.playState; jump.currentTime = 90000;"
    "put('animate', [half, jump.playState, first, still.playState, endless, quick.playState, quick.currentTime, typeof quick.addEventListener, p.getAttribute('style')].join('|'));"
    "</script></body></html>";

static void
TestWebApi(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, WebApiPage, "https://portal.example/start", true);
    FireTimers(Runtime, Context);
    CHECK(Reports == 0, "%d script errors on the interfaces page", Reports);
    CheckAttribute(Context, "data-parsed", "html//a &amp; b/a & b;html///;html/<title>t</title>/<p>c</p>/tc;html//<i>d</i>/d");
    CheckAttribute(Context, "data-performance", "onemark501|5+20|true|SyntaxError|2|0|2|1|0|true");
    CheckAttribute(Context, "data-animate", "running|finished|running|paused|InvalidStateError|finished|500|function|");
    CheckAttribute(Context, "data-gone", "AbortErroridle");
    CheckAttribute(Context, "data-done", "true|finished|20|0.5");
    CheckAttribute(Context, "data-finish", "finish|true|finished|20|0.5");
    CheckAttribute(Context, "data-cancel", "idle||1");
    Close(Runtime, Context);
}

/* The markup parser of the view moves text out of a noscript in the head, where the style that hides it no longer applies */
static void
TestNoScript(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Html;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><head><noscript><meta name=a><style>b{}</style></noscript></head>"
                               "<body><noscript id=n><p>off</p></noscript><p>on</p></body></html>",
             "https://portal.example/start", true);
    Html = Query(Context, "__lntSerialize()");
    CHECK(!strstr(Html, "b{}") && !strstr(Html, "off") && strstr(Html, "on</p>"), "noscript is not drawn: %s", Html);
    free(Html);
    Html = Query(Context, "document.getElementById('n').textContent");
    CHECK(strcmp(Html, "<p>off</p>") == 0, "the page still reads it: %s", Html);
    free(Html);
    Close(Runtime, Context);
}

static void
TestBrowserPage(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, ModernPage, "https://portal.example/start", true);
    FireTimers(Runtime, Context);
    CHECK(Reports == 0, "%d script errors on the browser page", Reports);
    CheckAttribute(Context, "data-missing", "");
    CheckAttribute(Context, "data-mode", "undefined|CSS1Compat|true");
    CheckAttribute(Context, "data-values", "2|https://portal.example/x?q=1#h|2|a,1");
    CheckAttribute(Context, "data-fetched", "https://portal.example/welcome?id=7");
    CheckAttribute(Context, "data-count", "1");
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    LoadPage(Runtime, Context, ObjectsPage, "https://portal.example/start", true);
    FireTimers(Runtime, Context);
    CHECK(Reports == 0, "%d script errors on the objects page", Reports);
    CheckAttribute(Context, "data-listeners", "1|1");
    CheckAttribute(Context, "data-clone", "true|true|5|1|1,2|DataCloneErrortrue25");
    CheckAttribute(Context, "data-headers", "x-a,1, 2");
    CheckAttribute(Context, "data-react", "true|a");
    CheckAttribute(Context, "data-fragment", "a|0|1|xy");
    CheckAttribute(Context, "data-media", "true|function");
    CheckAttribute(Context, "data-ie", "undefined|false|undefined");
    CheckAttribute(Context, "data-channel", "7");
    CheckAttribute(Context, "data-blob", "4text/plainh\xc3\xa9!");
    CheckAttribute(Context, "data-response", "false|1|true|{\"a\":1}");
    CheckAttribute(Context, "data-answer", "201|application/json|https://portal.example/api/register");
    CheckAttribute(Context, "data-aborted", "AbortError|true");
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    LoadPage(Runtime, Context, ModulePage, "https://portal.example/start", true);
    FireTimers(Runtime, Context);
    CHECK(Reports == 0, "%d script errors on the module page", Reports);
    CheckAttribute(Context, "data-first", "null");
    CheckAttribute(Context, "data-module", "42|https://portal.example/js/lib.js|1|https://portal.example/start||");
    CheckAttribute(Context, "data-late", "late1");
    CheckAttribute(Context, "data-ready", "late1");
    CheckAttribute(Context, "data-await", "ok");
    CheckAttribute(Context, "data-dynamic", "8");
    CheckAttribute(Context, "data-bare", "TypeError");
    Value = Query(Context, "String(document.documentElement.getAttribute('data-legacy'))");
    CHECK(strcmp(Value, "null") == 0, "a nomodule script ran: %s", Value);
    free(Value);
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    Load(Runtime, Context, "<!DOCTYPE html><html><head></head><body></body></html>", "https://portal.example/start");
    Value = Query(Context, "document.documentMode + '|' + typeof Promise + '|' + typeof fetch + '|' + typeof JSON");
    CHECK(strcmp(Value, "7|undefined|undefined|undefined") == 0, "an embedded page keeps its document mode: %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestBrowserEvents(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char *const Checks[][2] = {
        { "", "true" },
        { "e.preventDefault()", "false" },
        { "e.preventDefault(); log.push(e.defaultPrevented)", "true,false" },
        { "log.push(e.target.id, e.currentTarget.id, e.eventPhase)", "in,in,2,true" },
        { "log.push(e.bubbles, e.cancelable, e.isTrusted, e.type)", "true,true,false,click,true" },
        { "log.push(e.clientX, e.button, e instanceof MouseEvent, e instanceof Event)", "7,0,true,true,true" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[1024], *Value;

    LoadPage(Runtime, Context, "<!DOCTYPE html><body><div id=out><p id=in>x</p></div><a id=a href='/x' onclick='return false'>1</a>"
                               "<a id=b href='/y'>2</a></body>", "https://site.example/", true);
    for (size_t Index = 0; Index < sizeof(Checks) / sizeof(Checks[0]); Index++)
    {
        snprintf(Code, sizeof(Code),
                 "(() => { const log = [], p = document.getElementById('in'), f = e => { %s };"
                 "p.addEventListener('click', f);"
                 "log.push(p.dispatchEvent(new MouseEvent('click', { bubbles: true, cancelable: true, clientX: 7 })));"
                 "p.removeEventListener('click', f); return log.join(); })()", Checks[Index][0]);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Checks[Index][1]) == 0, "event '%s': %s, expected %s", Checks[Index][0], Value, Checks[Index][1]);
        free(Value);
    }
    Value = Query(Context, "(() => { const log = [], p = document.getElementById('in'), on = name => () => { log.push(name); };"
                           "p.onclick = on('a'); p.addEventListener('click', on('b')); p.onclick = on('c'); p.click();"
                           "p.onclick = null; p.click(); p.onclick = on('d'); p.click(); p.onclick = null; return log.join(); })()");
    CHECK(strcmp(Value, "c,b,b,b,d") == 0, "handlers set again after they were cleared: %s", Value);
    free(Value);
    Value = Query(Context, "(() => { const log = [], p = document.getElementById('in'), d = document.getElementById('out');"
                           "d.addEventListener('click', e => log.push('out', e.target.id, e.currentTarget.id, e.eventPhase));"
                           "p.click(); p.addEventListener('click', e => { log.push('in'); e.stopPropagation(); }); p.click();"
                           "p.addEventListener('click', e => e.stopImmediatePropagation(), true);"
                           "p.addEventListener('click', () => log.push('late')); p.click(); return log.join(); })()");
    CHECK(strcmp(Value, "out,in,out,3,in,in") == 0, "bubbling and stopping: %s", Value);
    free(Value);
    Value = Query(Context, "(() => { const k = new KeyboardEvent('keydown', { key: 'a', ctrlKey: true }), p = new PointerEvent('pointerdown',"
                           "{ clientX: 3, pointerId: 9 }), m = new MouseEvent('click'); return [k.key, k.ctrlKey, k.shiftKey, p.clientX, p.pointerId,"
                           "p instanceof MouseEvent, m.clientX, m.shiftKey].join(); })()");
    CHECK(strcmp(Value, "a,true,false,3,9,true,0,false") == 0, "keyboard and pointer events: %s", Value);
    free(Value);
    Value = Query(Context, "(() => { const e = new Event('x'), c = new CustomEvent('y', { detail: 5, cancelable: true }); let t;"
                           "window.addEventListener('y', v => { t = v.target === window; v.preventDefault(); });"
                           "const went = window.dispatchEvent(c);"
                           "return [e.type, e.bubbles, e.cancelable, e.target, e.defaultPrevented, c.detail, t, went, c.defaultPrevented].join(); })()");
    CHECK(strcmp(Value, "x,false,false,,false,5,true,false,true") == 0, "plain and custom events: %s", Value);
    free(Value);
    Run(Context, "document.getElementById('a').click();"
                 "document.addEventListener('click', e => { if (e.target.id === 'b') e.preventDefault(); });"
                 "document.getElementById('b').click()");
    CHECK(Navigations == 0, "a page that cancels its clicks stays: %d navigations to %s", Navigations, NavigateUrl);
    CHECK(Reports == 0, "%d script errors on the event page", Reports);
    Close(Runtime, Context);
}

static void
RightClick(JSContext *Context, const char *Id)
{
    char Code[512];

    MenuLink[0] = MenuImage[0] = 0;
    snprintf(Code, sizeof(Code),
             "__lntMouse(new DOMParser().parseFromString(__lntSerialize(), 'text/html').getElementById('%s')"
             ".getAttribute('data-lntid'), [], null, { type: 'contextmenu', button: 2, x: 1, y: 1, top: 0 })", Id);
    Run(Context, Code);
}

static void
TestSave(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Html[] =
        "<body><a id=named href='/f/a.txt' download='My notes.txt'>1</a><a id=bare href='b.png' download>2</a>"
        "<a id=other href='https://cdn.example/c.txt' download='c.txt'>3</a><a id=plain href='/d.html'>4</a>"
        "<a id=held href='/e.txt' download onclick='return false'>5</a><a id=mail href='mailto:a@b.example' download>6</a>"
        "<a href='/big.html'><img id=both src='small.png'></a><img id=picture src='/p.jpg'><img id=inline src='data:image/png;base64,AA=='>"
        "<p id=text>x</p><p id=own oncontextmenu='return false'><a id=stopped href='/g.txt'>7</a></p></body>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, Html, "https://site.example/dir/page.html", true);
    Run(Context, "document.getElementById('named').click()");
    CHECK(Saves == 1 && Navigations == 0 && strcmp(SaveUrl, "https://site.example/f/a.txt") == 0 &&
          strcmp(SaveName, "My notes.txt") == 0, "a download link saves under its name: %d %s '%s'", Saves, SaveUrl, SaveName);
    Run(Context, "document.getElementById('bare').click()");
    CHECK(Saves == 2 && Navigations == 0 && strcmp(SaveUrl, "https://site.example/dir/b.png") == 0 && SaveName[0] == 0,
          "a download link without a name: %d %s '%s'", Saves, SaveUrl, SaveName);
    Run(Context, "document.getElementById('other').click()");
    CHECK(Saves == 2 && Navigations == 1, "a download link to another site opens: %d saves, %d navigations", Saves, Navigations);
    Run(Context, "document.getElementById('plain').click()");
    CHECK(Saves == 2 && Navigations == 2, "a plain link opens: %d saves, %d navigations", Saves, Navigations);
    Run(Context, "document.getElementById('held').click(); document.getElementById('mail').click()");
    CHECK(Saves == 2 && Navigations == 2, "a cancelled click and a mail link save nothing: %d saves, %d navigations", Saves,
          Navigations);

    RightClick(Context, "plain");
    CHECK(Menus == 1 && strcmp(MenuLink, "https://site.example/d.html") == 0 && MenuImage[0] == 0,
          "the menu of a link: %d '%s' '%s'", Menus, MenuLink, MenuImage);
    RightClick(Context, "both");
    CHECK(Menus == 2 && strcmp(MenuLink, "https://site.example/big.html") == 0 &&
          strcmp(MenuImage, "https://site.example/dir/small.png") == 0, "the menu of a linked picture: %d '%s' '%s'", Menus,
          MenuLink, MenuImage);
    RightClick(Context, "picture");
    CHECK(Menus == 3 && MenuLink[0] == 0 && strcmp(MenuImage, "https://site.example/p.jpg") == 0,
          "the menu of a picture: %d '%s' '%s'", Menus, MenuLink, MenuImage);
    RightClick(Context, "text");
    RightClick(Context, "inline");
    RightClick(Context, "mail");
    RightClick(Context, "stopped");
    CHECK(Menus == 3, "text, inline pictures, mail links and a page that cancels the menu get none: %d", Menus);
    CHECK(Reports == 0, "%d script errors on the download page", Reports);
    Close(Runtime, Context);
}

static void
TestImpliedTags(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The documents Edge 159 builds from the same text on Windows 11 */
    static const struct { const char *Html, *Document; } Pages[] =
    {
        { "<title>T</title><div id=o>a</div><script>1</script>",
          "<html><head><title>T</title></head><body><div id=\"o\">a</div><script>1</script></body></html>" },
        { "<!DOCTYPE html><meta charset=utf-8><style>p{}</style><p>a</p><script>1</script>",
          "<html><head><meta charset=\"utf-8\"><style>p{}</style></head><body><p>a</p><script>1</script></body></html>" },
        { "<!DOCTYPE html><html lang=en><title>T</title><p>a</p><script>1</script></html>",
          "<html lang=\"en\"><head><title>T</title></head><body><p>a</p><script>1</script></body></html>" },
        { "<html><head><title>T</title></head><p>a</p>b<script>1</script></html>",
          "<html><head><title>T</title></head><body><p>a</p>b<script>1</script></body></html>" },
        { "<head><script>1</script></head><body class=x><p>a</p></body>",
          "<html><head><script>1</script></head><body class=\"x\"><p>a</p></body></html>" },
        { "<script>1</script><p>a</p>", "<html><head><script>1</script></head><body><p>a</p></body></html>" },
        { "<script>1</script><body class=x><p>a</p>",
          "<html><head><script>1</script></head><body class=\"x\"><p>a</p></body></html>" },
        { "text<script>1</script><p>a</p>",
          "<html><head></head><body>text<script>1</script><p>a</p></body></html>" },
        { "<html><body><p>a</p><script>1</script></body></html>",
          "<html><head></head><body><p>a</p><script>1</script></body></html>" },
    };

    for (size_t Index = 0; Index < sizeof(Pages) / sizeof(Pages[0]); Index++)
    {
        JSRuntime *Runtime;
        JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
        char *Value;

        LoadPage(Runtime, Context, Pages[Index].Html, "http://test/", true);
        Value = Query(Context, "document.documentElement.outerHTML");
        CHECK(strcmp(Value, Pages[Index].Document) == 0, "the page %s became %s", Pages[Index].Html, Value);
        free(Value);
        Close(Runtime, Context);
    }
    CHECK(Reports == 0, "%d script errors in pages with implied tags", Reports);
}

static void
TestEmptyPage(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    Load(Runtime, Context, "", "about:blank");
    Value = Query(Context, "String(document.documentElement) + ' ' + String(document.body) + ' [' + __lntSerialize() + ']'");
    CHECK(strcmp(Value, "null null []") == 0, "an empty page has no document element and serializes to nothing: %s", Value);
    free(Value);
    Run(Context, "document.open(); document.write('<p>fresh</p>'); document.close()");
    FireTimers(Runtime, Context);
    Value = Query(Context, "document.body.localName + ' ' + (__lntSerialize().indexOf('>fresh</p></body></html>') > 0)");
    CHECK(strcmp(Value, "body true") == 0, "a page written into the empty page: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with an empty page", Reports);
    Close(Runtime, Context);
}

static void
TestStyleChange(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<html><body><div id='bar' style='width:0'></div></body></html>";
    static const char Check[] = "__lntSerialize(); __lntRenderCheck(); String(__lntRenderCheck())";
    char *Value;
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    Load(Runtime, Context, Page, "about:blank");
    for (int Width = 80; Width <= 240; Width += 80)
    {
        char Code[128], Wanted[32];

        Value = Query(Context, Check);
        CHECK(strcmp(Value, "false") == 0, "an unchanged page is drawn again: %s", Value);
        free(Value);
        snprintf(Code, sizeof(Code), "document.getElementById('bar').style.width = '%dpx'", Width);
        Run(Context, Code);
        Value = Query(Context, "String(__lntRenderCheck())");
        CHECK(strcmp(Value, "true") == 0, "a style width changed to %d is not drawn: %s", Width, Value);
        free(Value);
        snprintf(Wanted, sizeof(Wanted), "%dpx", Width);
        Value = Query(Context, "document.getElementById('bar').style.width");
        CHECK(strcmp(Value, Wanted) == 0, "the style width is %s instead of %s", Value, Wanted);
        free(Value);
    }
    Run(Context, "var scans = 0, all = document.querySelectorAll; document.querySelectorAll = function (s) { scans++; return all.call(this, s); };"
                 "for (var i = 0; i < 5; i++) { document.getElementById('bar').style.width = i + 'em'; __lntRenderCheck(); }");
    Value = Query(Context, "String(scans <= 2) + __lntRenderCheck()");
    CHECK(strcmp(Value, "truefalse") == 0, "the fields and style sheets of an unchanged tree are looked up again: %s", Value);
    free(Value);
    Run(Context, "var field = document.createElement('input'); document.body.appendChild(field); __lntRenderCheck(); field.value = 'typed'");
    Value = Query(Context, "String(__lntRenderCheck()) + __lntRenderCheck()");
    CHECK(strcmp(Value, "truefalse") == 0, "the text of a new field is not drawn once: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors while the style changed", Reports);
    Close(Runtime, Context);
}

static void
TestRects(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Rects[] =
        "(function (e) { var s = function (r) { return [r.x, r.y, r.left, r.top, r.right, r.bottom, r.width, r.height].join() };"
        " var l = e.getClientRects(), t = s(e.getBoundingClientRect()) + '/' + l.length;"
        " for (var i = 0; i < l.length; i++) t += ' ' + s(l.item(i)); return t + ' ' + l.item(l.length); })";
    /* The page is scrolled down by 25; Edge 159 on Windows 11 gives these values for the same boxes */
    static const struct { const char *Element, *Wanted; } Checks[] =
    {
        { "document.getElementById('a')", "30,15,30,15,146,81,116,66/2 30,15,30,15,110,35,80,20 30,35,30,35,146,81,116,46 null" },
        { "document.getElementById('b')", "7,9,7,9,57,29,50,20/1 7,9,7,9,57,29,50,20 null" },
        { "document.getElementById('c')", "0,0,0,0,0,0,0,0/0 null" },
        { "document.createElement('div')", "0,0,0,0,0,0,0,0/0 null" },
    };
    static const char Changed[] = "String(__lntMeasureCheck())";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[1024], *Value;

    LoadPage(Runtime, Context, "<html><body><a id=a>a</a><p id=b>b</p><p id=c style='display:none'>c</p></body></html>",
             "http://test/", true);
    for (int i = 0; i < 2; i++)
    {
        Value = ViewId(Context, i ? "b" : "a");
        snprintf(BoxId[i], sizeof(BoxId[i]), "%s", Value);
        free(Value);
    }
    for (size_t i = 0; i < sizeof(Checks) / sizeof(Checks[0]); i++)
    {
        snprintf(Code, sizeof(Code), "%s(%s)", Rects, Checks[i].Element);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Checks[i].Wanted) == 0, "the rectangles of %s are %s", Checks[i].Element, Value);
        free(Value);
    }
    for (int i = 0; i < 2; i++)
    {
        Value = Query(Context, Changed);
        CHECK(strcmp(Value, "true") == 0, "a changed page is not measured: %s", Value);
        free(Value);
        Run(Context, "__lntRenderCheck()");
        Value = Query(Context, Changed);
        CHECK(strcmp(Value, "false") == 0, "an unchanged page is measured again: %s", Value);
        free(Value);
        Run(Context, "document.getElementById('a').style.width = '9px'; __lntRenderCheck()");
    }
    CHECK(Reports == 0, "%d script errors while reading rectangles", Reports);
    memset(BoxId, 0, sizeof(BoxId));
    Close(Runtime, Context);
}

static void
TestBoxScroll(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* Edge 159 on Windows 11 gives these values for the same boxes in a window 608 high */
    static const struct { const char *Code, *Wanted; } Checks[] =
    {
        { "", "0,0/0" },
        { "b.scrollTop = 50; b.scrollLeft = 5", "5,50/0" },
        { "b.scrollTop = 9999", "0,400/0" },
        { "b.scrollTop = 50; b.scrollTop = -3", "0,0/0" },
        { "b.scrollTop = 50; b.scrollTop = '70px'", "0,0/0" },
        { "b.scrollTop = '70.6'", "0,71/0" },
        { "b.scrollTop = 50; b.scrollTop = NaN", "0,0/0" },
        { "b.scrollTo(10, 20)", "10,20/0" },
        { "b.scrollTo(10, 20); b.scrollTo({ top: 30 })", "10,30/0" },
        { "b.scrollTo(10, 30); b.scrollBy(5, 5)", "15,35/0" },
        { "b.scrollTo(15, 35); b.scrollBy({ left: -3 })", "12,35/0" },
        { "b.scroll({ left: 1, top: 2, behavior: 'instant' })", "1,2/0" },
        { "t.scrollIntoView()", "240,310/1005" },
        { "t.scrollIntoView(true)", "240,310/1005" },
        { "t.scrollIntoView(false)", "240,210/517" },
        { "t.scrollIntoView({ block: 'start' })", "240,310/1005" },
        { "t.scrollIntoView({ block: 'end' })", "240,210/517" },
        { "t.scrollIntoView({ block: 'center' })", "240,260/761" },
        { "t.scrollIntoView({ block: 'nearest' })", "240,210/517" },
        { "t.scrollIntoView({ inline: 'center' })", "325,310/1005" },
        { "t.scrollIntoView({ inline: 'start' })", "400,310/1005" },
        { "b.scrollTo(600, 500); scrollTo(0, 1000); t.scrollIntoView({ block: 'nearest' })", "400,310/1000" },
        { "t.scrollTop = 5; document.createElement('div').scrollTop = 5", "0,0/0" },
    };
    static const char Sizes[] =
        "[b.clientLeft, b.clientTop, b.clientWidth, b.clientHeight, b.scrollWidth, b.scrollHeight, b.offsetWidth, t.offsetLeft,"
        " t.offsetTop, t.clientLeft, document.createElement('p').clientTop, document.createElement('p').scrollHeight].join()";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], *Value;

    LoadPage(Runtime, Context, "<html><body><div id=b><p id=t>t</p></div></body></html>", "http://test/", true);
    Run(Context, "var b = document.getElementById('b'), t = document.getElementById('t'), log = []; innerHeight = 608;"
                 "b.addEventListener('scroll', e => log.push('b ' + e.eventPhase + ' ' + e.bubbles + ' ' + e.cancelable));"
                 "document.addEventListener('scroll', e => log.push('doc'));"
                 "document.addEventListener('scroll', e => log.push('cap ' + e.target.id), true); b.onscroll = () => log.push('on');");
    for (int i = 0; i < 2; i++)
    {
        Value = ViewId(Context, i ? "t" : "b");
        snprintf(BoxId[i], sizeof(BoxId[i]), "%s", Value);
        free(Value);
    }
    Box.On = true;
    for (size_t i = 0; i < sizeof(Checks) / sizeof(Checks[0]); i++)
    {
        Box.Left = Box.Top = Box.Page = 0;
        Run(Context, Checks[i].Code);
        snprintf(Code, sizeof(Code), "b.scrollLeft + ',' + b.scrollTop + '/' + pageYOffset");
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Checks[i].Wanted) == 0, "%s scrolls to %s", Checks[i].Code, Value);
        free(Value);
    }
    for (int i = 0; i < 2; i++)
    {
        Box.Left = Box.Top = i * 100;
        Value = Query(Context, Sizes);
        CHECK(strcmp(Value, "5,5,220,120,620,520,230,415,1315,0,0,0") == 0, "the sizes are %s", Value);
        free(Value);
    }
    snprintf(Code, sizeof(Code), "__lntWindowEvent('%s', [], false, { type: 'scroll', x: 0, y: 0 })", BoxId[0]);
    Run(Context, Code);
    Run(Context, Code);
    Value = Query(Context, "log.join()");
    CHECK(strcmp(Value, "cap b,b 2 false false,on") == 0, "the scroll events are %s", Value);
    free(Value);
    Box.Top = 7;
    Run(Context, Code);
    Value = Query(Context, "log.length");
    CHECK(strcmp(Value, "6") == 0, "%s calls after another scroll", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors while scrolling a box", Reports);
    memset(&Box, 0, sizeof(Box));
    memset(BoxId, 0, sizeof(BoxId));
    Close(Runtime, Context);
}

static void
TestScrollKeys(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[256], *Id;

    LoadPage(Runtime, Context, "<html><body><input id=f></body></html>", "http://test/", true);
    ScrollKeys[0] = 0;
    Run(Context, "var stop = false; document.addEventListener('keydown', e => { if (stop) e.preventDefault(); });"
                 "function press(id, type, code, keys) { __lntKey(id, [], false, { type, code, keys, x: 0, y: 0, related: '' }); }"
                 "press('', 'keydown', 40, 0); press('', 'keypress', 32, 0); press('', 'keyup', 40, 0);"
                 "press('', 'keydown', 32, 1); stop = true; press('', 'keydown', 34, 0); stop = false;");
    CHECK(strcmp(ScrollKeys, "40/0 32/1 ") == 0, "the page scrolls for %s", ScrollKeys);
    ScrollKeys[0] = 0;
    Id = ViewId(Context, "f");
    snprintf(Code, sizeof(Code), "press('%s', 'keydown', 40, 0)", Id);
    Run(Context, Code);
    free(Id);
    CHECK(ScrollKeys[0] == 0, "a key in a field scrolls the page: %s", ScrollKeys);
    Run(Context, "var heard = []; onkeydown = e => heard.push('own ' + e.keyCode); window.onclick = () => heard.push('click');"
                 "addEventListener('keydown', () => heard.push('listener')); press('', 'keydown', 65, 0); document.body.click();"
                 "onkeydown = null; press('', 'keydown', 66, 0); heard.push('onpageshow' in window, 'onbeforeactivate' in window);");
    Id = Query(Context, "heard.join()");
    CHECK(strcmp(Id, "own 65,listener,click,listener,true,false") == 0, "handlers of the window heard %s", Id);
    free(Id);
    CHECK(Reports == 0, "%d script errors for keys", Reports);
    Close(Runtime, Context);
}

static void
TestInlineHandlers(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><body><p id=p></p><div id=d>d</div><script>window.first = 0; document.write(\"<u id"
        "=w onclick='first++'>w</u>\");</script></body></html>";
    static const char Steps[] =
        "var p = document.getElementById(\"p\"), d = document.getElementById(\"d\"), log = []; "
        "function hit(n) { log.push(n); } "
        "function press(n) { var k = document.getElementById(\"k\"); k.click(); log.push(n + typeof k.onclick); return k; } "
        "var B = function (n) { return \"<b id=k onclick='hit(\" + n + \")'>x</b>\"; }; "
        "document.getElementById(\"w\").click(); "
        "p.innerHTML = B(2); press(\"a\"); "
        "p.innerHTML = \"\"; p.insertAdjacentHTML(\"beforeend\", B(3)); press(\"b\"); "
        "p.innerHTML = \"<i></i>\"; p.firstChild.outerHTML = B(4); press(\"c\"); "
        "var copy = document.getElementById(\"k\").cloneNode(true); p.innerHTML = \"\"; p.appendChild(copy); press(\"d\"); "
        "d.setAttribute(\"onclick\", \"hit(5)\"); d.click(); d.setAttribute(\"onclick\", \"hit(6)\"); d.click(); "
        "d.removeAttribute(\"onclick\"); d.click(); log.push(String(d.onclick)); "
        "p.innerHTML = B(7); document.getElementById(\"k\").onclick = function () { hit(8); }; press(\"e\"); "
        "document.getElementById(\"k\").onclick = null; press(\"f\"); "
        "p.innerHTML = B(9); document.getElementById(\"k\").addEventListener(\"click\", function () { hit(10); }); press(\"g\"); "
        "p.setAttribute(\"onclick\", \"hit(this.id + event.type); return false\"); p.innerHTML = B(11); "
        "document.getElementById(\"k\").addEventListener(\"click\", function (e) { setTimeout(function () {}, 0); window.last = e; }); press(\"h\"); log.push(last.defaultPrevented); "
        "window.result = log.join(\" \"); ";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "https://portal.example/", true);
    Run(Context, Steps);
    Value = Query(Context, "first + '|' + result");
    /* What Edge 159 on Windows 11 answers */
    CHECK(strcmp(Value, "1|2 afunction 3 bfunction 4 cfunction 4 dfunction 5 6 null 8 efunction fobject 9 10 gfunction 11 pclick hfunction true") == 0,
          "the handlers of added elements: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with handlers of added elements", Reports);
    Close(Runtime, Context);
}

static void
TestNamedElements(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char *const Checks[][2] = {
        { "a.onclick(), window.got", "b" },
        { "typeof later", "undefined" },
        { "(() => { const e = document.createElement('i'); e.id = 'later'; document.body.append(e); return later === e; })()", "true" },
        { "(() => { const e = later; e.id = 'moved'; return typeof later + (moved === e); })()", "undefinedtrue" },
        { "(() => { moved.remove(); return typeof moved + ('moved' in window); })()", "undefinedfalse" },
        { "(() => { b = 5; return b + typeof window.b; })()", "5number" },
        { "typeof name + typeof status", "stringstring" },
        { "Object.keys(window).includes('a')", "false" },
        { "(() => { const d = document.createElement('div'); d.innerHTML = '<p><b id=deep></b></p>'; const was = typeof deep;"
          "document.body.append(d); d.firstChild.innerHTML = '<u id=inner></u>'; return was + typeof deep + inner.localName; })()",
          "undefinedundefinedu" },
        { "(() => { name = 5; return name === '5'; })()", "true" },
        { "f.id + g.id + typeof h", "formimageundefined" },
        { "(() => { try { return nothing; } catch (e) { return e.name; } })()", "ReferenceError" },
        { "typeof hasOwnProperty + window.hasOwnProperty('a')", "functionfalse" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, "<!DOCTYPE html><body><p id=a onclick='window.got = b.id'>a</p><p id=b>b</p><p id=name>n</p>"
                               "<p id=status>s</p><form id=form name=f></form><img id=image name=g><p name=h></p></body>", "https://site.example/", true);
    for (size_t Index = 0; Index < sizeof(Checks) / sizeof(Checks[0]); Index++)
    {
        char *Value = Query(Context, Checks[Index][0]);

        CHECK(strcmp(Value, Checks[Index][1]) == 0, "named '%s': %s, expected %s", Checks[Index][0], Value, Checks[Index][1]);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
FocusEvent(JSContext *Context, const char *Type, const char *Field, bool Outside, const char *Expected)
{
    char Code[200], *Id = ViewId(Context, Field), *Value;

    snprintf(Code, sizeof(Code), "__lntWindowEvent('%s', [], false, { type: '%s', x: %d, y: 0 })", Id, Type, Outside);
    Run(Context, Code);
    free(Id);
    Value = Query(Context, "log.splice(0).join(' ')");
    CHECK(strcmp(Value, Expected) == 0, "%s of %s: %s, expected %s", Type, Field, Value, Expected);
    free(Value);
}

static void
TestFocus(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char *const Checks[][2] = {
        { "a.focus()", "focus,a,,false,false,true,true,FocusEvent,a focusin,a,,true,false,true,true,FocusEvent,a body" },
        { "a.focus()", "" },
        { "b.focus()", "blur,a,b,false,false,true,true,FocusEvent,body focusout,a,b,true,false,true,true,FocusEvent,body body "
                       "focus,b,a,false,false,true,true,FocusEvent,b focusin,b,a,true,false,true,true,FocusEvent,b body" },
        { "p.focus()", "" },
        { "c.focus()", "" },
        { "b.blur()", "blur,b,,false,false,true,true,FocusEvent,body focusout,b,,true,false,true,true,FocusEvent,body body" },
        { "b.blur()", "" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[200];

    LoadPage(Runtime, Context, "<!DOCTYPE html><body><input id=a><input id=b><input id=c disabled><p id=p>x</p></body>",
             "https://site.example/", true);
    Run(Context, "var log = []; for (const t of ['focus', 'blur', 'focusin', 'focusout']) {"
                 "for (const i of [a, b, c, p]) i.addEventListener(t, e => log.push([e.type, e.target.id, e.relatedTarget && e.relatedTarget.id,"
                 "e.bubbles, e.cancelable, e.isTrusted, e.composed, e.constructor.name,"
                 "document.activeElement.id || document.activeElement.localName].join()));"
                 "document.body.addEventListener(t, () => log.push('body')); }");
    for (size_t Index = 0; Index < sizeof(Checks) / sizeof(Checks[0]); Index++)
    {
        char *Value;

        snprintf(Code, sizeof(Code), "(() => { %s; return log.splice(0).join(' '); })()", Checks[Index][0]);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Checks[Index][1]) == 0, "%s: %s, expected %s", Checks[Index][0], Value, Checks[Index][1]);
        free(Value);
    }
    Run(Context, "for (const i of [a, b]) { const c = i.cloneNode(); i.replaceWith(c); for (const t of ['focus', 'blur'])"
                 "c.addEventListener(t, () => log.push(t + c.id + document.activeElement.id)); }");
    FocusEvent(Context, "focus", "a", false, "focusaa body");
    FocusEvent(Context, "blur", "a", false, "blura body");
    FocusEvent(Context, "focus", "b", false, "focusbb body");
    FocusEvent(Context, "blur", "b", true, "blurbb body");
    FocusEvent(Context, "blur", "b", true, "");
    FocusEvent(Context, "focus", "b", false, "focusbb body");
    FocusEvent(Context, "blur", "b", true, "blurbb body");
    FocusEvent(Context, "focus", "a", false, "focusaa body");
    CHECK(Reports == 0, "%d script errors on the focus page", Reports);
    Close(Runtime, Context);
}

static void
TestImages(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><body><script>window.seen = ''; window.onload = function () { seen += 'window' };"
        "for (var i = 0; i < 8; i++) document.write('<img id=i' + i + ' src=\"' + i + '.png\" onload=\"seen += ' + i +"
        " '\" onerror=\"seen += \\'e\\'\">')</script></body></html>";
    static const char Steps[] =
        "var log = [], show = function (i) { return [i.complete, i.naturalWidth, i.naturalHeight, i.width, i.height].join('/'); };"
        "var a = new Image(), b = new Image(); log.push(show(a));"
        "a.onload = function () { log.push('load:' + show(a)); a.decode().then(function () { log.push('decoded'); b.src = 'bad.png'; }); };"
        "b.onerror = function () { log.push('error:' + show(b)); b.decode().catch(function (e) { log.push(e.name); }); };"
        "a.src = 'good.png'; log.push(show(a));";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[128], *Value;

    LoadPage(Runtime, Context, Page, "https://portal.example/", true);
    CHECK(Requests == 0, "the page waited for %d pictures", Requests);
    CHECK(Images == 6, "%d pictures load at a time", Images);
    Value = Query(Context, "seen + ' ' + document.getElementById('i0').complete");
    CHECK(strcmp(Value, " false") == 0, "before the pictures arrive: %s", Value);
    free(Value);
    for (int i = 0; i < Images; i++)
    {
        snprintf(Code, sizeof(Code), i == 3 ? "__lntRequestDone(%d, null)" : "__lntRequestDone(%d, { width: 40, height: 30 })", ImageIds[i]);
        Run(Context, Code);
        Drain(Runtime);
        FireTimers(Runtime, Context);
    }
    CHECK(Images == 8, "%d pictures were loaded", Images);
    Value = Query(Context, "seen + ' ' + document.getElementById('i0').complete + ' ' + document.getElementById('i7').naturalWidth");
    CHECK(strcmp(Value, "012e4567window true 40") == 0, "after the pictures arrived: %s", Value);
    free(Value);
    Run(Context, Steps);
    Drain(Runtime);
    FireTimers(Runtime, Context);
    for (int i = 8; i < Images; i++)
    {
        snprintf(Code, sizeof(Code), i == 9 ? "__lntRequestDone(%d, null)" : "__lntRequestDone(%d, { width: 40, height: 30 })", ImageIds[i]);
        Run(Context, Code);
        Drain(Runtime);
        FireTimers(Runtime, Context);
    }
    Value = Query(Context, "log.join(' ')");
    /* What Edge 159 on Windows 11 answers with the same pictures */
    CHECK(strcmp(Value, "true/0/0/0/0 false/0/0/0/0 load:true/40/30/40/30 decoded error:true/0/0/0/0 EncodingError") == 0,
          "the members of a picture: %s", Value);
    free(Value);
    Images = 0;
    Run(Context, "document.body.innerHTML = '<img id=late src=late.png>'; late = document.getElementById('late');"
                 "late.onload = function () { late.alt = 'here'; }; __lntSerialize(); __lntSerialize()");
    FireTimers(Runtime, Context);
    CHECK(Images == 1, "a picture from markup was loaded %d times", Images);
    snprintf(Code, sizeof(Code), "__lntRequestDone(%d, { width: 40, height: 30 })", ImageIds[0]);
    Run(Context, Code);
    Value = Query(Context, "late.alt + ' ' + late.complete");
    CHECK(strcmp(Value, "here true") == 0, "a picture from markup: %s", Value);
    free(Value);
    Run(Context, "var sheet = document.createElement('link'); sheet.rel = 'stylesheet'; sheet.href = '/slow';"
                 "sheet.onload = function () { late.alt = 'styled'; }; document.head.appendChild(sheet)");
    FireTimers(Runtime, Context);
    CHECK(strcmp(RequestLine, "GET https://portal.example/slow||") == 0, "the style sheet of a script: %s", RequestLine);
    Run(Context, "for (var i = 1; i < 99; i++) __lntRequestDone(i, { status: 200, headers: '', body: '' })");
    Value = Query(Context, "late.alt");
    CHECK(strcmp(Value, "styled") == 0, "the load event of a style sheet: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors while pictures load", Reports);
    Close(Runtime, Context);
}

static void
TestStyleRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Steps[] =
        "var log = [], s = document.getElementById('s'), t = document.createElement('style'); document.head.appendChild(t); __lntRenderCheck();"
        "log.push(document.styleSheets.length, document.styleSheets[0] === s.sheet, s.sheet.cssRules.length);"
        "log.push(t.sheet.insertRule('p > a[title=\"</b>$1\"] { color: red }', 0), t.sheet.insertRule('q { color: blue }', 1), t.sheet.insertRule('i { top: 0 }'));"
        "log.push(__lntRenderCheck(), __lntRenderCheck());"
        "t.sheet.deleteRule(1); s.sheet.insertRule('u { top: 1px }', 1);"
        "log.push(t.sheet.cssRules.length, JSON.stringify(t.textContent), s.textContent, __lntRenderCheck(), __lntRenderCheck());"
        "var drawn = __lntSerialize().replace(/ data-lntid=\"\\d+\"/g, '').match(/<style[^]*<\\/style>/)[0];"
        "s.textContent = 'em { top: 2px }'; log.push(__lntRenderCheck(), / id=.s.>em \\{ top: 2px \\}<.style>/.test(__lntSerialize()));";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, "<html><head><style id=s>b { top: 0 }</style></head><body></body></html>", "http://test/", true);
    Run(Context, Steps);
    Value = Query(Context, "log.join(' ')");
    CHECK(strcmp(Value, "2 true 1 0 1 0 true false 2 \"\" b { top: 0 } true false true true") == 0, "style sheets and their rules: %s", Value);
    free(Value);
    Value = Query(Context, "drawn");
    CHECK(strcmp(Value, "<style id=\"s\">b { top: 0; }\nu { top: 1px; }</style><style>i { top: 0; }\nq { color: blue; }</style>") == 0,
          "the rules that are drawn: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with style rules", Reports);
    Close(Runtime, Context);
}

static void
TestComputedRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><head><style id=s>p { top: 1px } .a { top: 2px } #p.b { top: 3px } p { left: 4px !important; left: 5px }"
        " .off p { top: 6px } @media print { p { top: 8px } }</style></head>"
        "<body><div id=d><p id=p style='left: 9px'>x</p></div></body></html>";
    static const char Steps[] =
        "var log = [], id = n => document.getElementById(n), p = id('p'), top_ = e => getComputedStyle(e || p).top;"
        "log.push(top_(), getComputedStyle(p).left);"
        "p.className = 'a'; log.push(top_()); p.className = 'a b'; log.push(top_()); p.classList.remove('b'); log.push(top_());"
        "p.removeAttribute('class'); id('d').className = 'off'; log.push(top_()); id('d').className = ''; log.push(top_());"
        "id('s').firstChild.data += ' p { top: 10px }'; log.push(top_());"
        "var t = document.createElement('style'); t.textContent = 'p { top: 11px }'; document.head.appendChild(t); log.push(top_());"
        "t.disabled = true; log.push(top_()); t.disabled = false; log.push(top_());"
        "t.setAttribute('media', 'print'); log.push(top_()); t.remove(); log.push(top_());"
        "p.style.top = '12px'; log.push(top_()); p.style.top = ''; log.push(top_());"
        "p.remove(); p.className = 'a'; id('d').appendChild(p); log.push(top_());"
        "var inner = document.createElement('p'); id('d').attachShadow({ mode: 'open' }).appendChild(inner);"
        "log.push(top_(inner)); inner.className = 'a'; log.push(top_(inner));";
    static const char Counts[] =
        "var scans = 0, all = document.querySelectorAll, tests = 0, proto = p, matches;"
        "document.querySelectorAll = function (s) { scans++; return all.call(this, s); };"
        "while (!Object.prototype.hasOwnProperty.call(proto, 'matches')) proto = Object.getPrototypeOf(proto);"
        "matches = proto.matches; proto.matches = function (s) { tests++; return matches.call(this, s); };"
        "getComputedStyle(p).width; var none = tests; p.id = 'q'; p.id = 'p'; scans = 0;"
        "for (var i = 0; i < 5; i++) { top_(); getComputedStyle(p).left; }"
        "var first = tests - none;";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, Steps);
    Value = Query(Context, "log.join(' ')");
    CHECK(strcmp(Value, "1px 4px 2px 3px 2px 6px 1px 10px 11px 10px 11px 10px 10px 12px 10px 2px 10px 2px") == 0,
          "the values of the rules after each change: %s", Value);
    free(Value);
    Run(Context, Counts);
    Value = Query(Context, "[scans, none, first].join(' ')");
    CHECK(strcmp(Value, "0 0 4") == 0, "sheet lookups, matches for a value without a rule, matches for ten reads: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with computed rules", Reports);
    Close(Runtime, Context);
}

static void
TestRuleLookup(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><style>#i { top: 1px } .Kk { top: 2px } [data-x] { top: 3px } :is(.m, #n) { top: 4px }"
        " [title=\"a]b\"] { top: 5px } .we\\:ird { top: 6px } :not(.zz) > q { top: 7px } em > :is(.no, div em.c1 > b) { top: 8px }"
        " s:not(#i, .Kk):nth-child(2) { top: 9px } [lang|='de' i] { top: 10px } .p1 .p2 + u { top: 11px } i.a.b { top: 12px }"
        " .s2 { left: 1px } .s1 { left: 2px } [data-s] { left: 3px } span { left: 4px } * { left: 5px }"
        " .t1 { left: 6px !important } .t2 { left: 7px } .q::before { top: 13px } .w { content: '}'; top: 14px }"
        " :is(.z, [data-z]) { top: 17px } [title='a,b)'], .z2 { top: 18px } :not(.z3, [data-z3]) > u.z4 { top: 19px }"
        " @media print { .y { top: 15px } } @media screen { .y { top: 16px } }</style><style id=many></style></head>"
        "<body><p id=i></p><p class='x Kk'></p><p data-x=''></p><p id=n></p><p class=m></p><p title='a]b'></p><p class='we:ird'></p>"
        "<p><q></q><s></s></p><div><em class=c1><b></b></em></div><p lang=DE-at></p><div class=p1><p class=p2></p><u></u></div>"
        "<i class='b a'></i><p class=q></p><p class=w></p><p class=y></p>"
        "<p data-z></p><p title='a,b)'></p><p class=z2></p><p data-z3><u class=z4></u></p><p><u class=z4></u></p>"
        "<span id=o1 class='s1 s2'></span><span id=o2 data-s class=s2></span><span id=o3></span><span id=o4 class='t2 t1'></span></body></html>";
    static const char Values[] =
        "[...document.querySelectorAll('p,q,s,b,u,i')].map(e => parseInt(getComputedStyle(e).top) || 0).join(' ') + ' / ' +"
        "['o1', 'o2', 'o3', 'o4', 'i'].map(n => parseInt(getComputedStyle(document.getElementById(n)).left)).join(' ')";
    static const char Counts[] =
        "var text = '', tests = 0, scans = 0, texts = 0, el = document.getElementById('o1'), proto = el, all = document.querySelectorAll;"
        "for (var i = 0; i < 300; i++) text += '.u' + i + ' { right: 1px } #v' + i + ' i { right: 1px } :is(.w' + i + ', .x' + i + ') { right: 1px } ';"
        "document.getElementById('many').textContent = text + '.s1 { right: 2px } span:first-of-type { right: 3px }'; getComputedStyle(el).right;"
        "while (!Object.prototype.hasOwnProperty.call(proto, 'matches')) proto = Object.getPrototypeOf(proto);"
        "var matches = proto.matches; proto.matches = function (s) { tests++; return matches.call(this, s); };"
        "document.querySelectorAll = function (s) { scans++; return all.call(this, s); };"
        "el.setAttribute('data-n', '1'); var read = [getComputedStyle(el).right, getComputedStyle(el).right].join();";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Value = Query(Context, Values);
    CHECK(strcmp(Value, "1 2 3 4 4 5 6 0 7 9 8 10 0 11 12 0 14 16 17 18 18 0 0 0 19 / 2 3 4 6 5") == 0, "the rules found for each element: %s", Value);
    free(Value);
    Run(Context, Counts);
    Value = Query(Context, "[read, tests, scans].join(' ')");
    CHECK(strcmp(Value, "3px,3px 1 0") == 0, "two reads after a change, their selector tests and sheet lookups: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with the lookup of rules", Reports);
    Close(Runtime, Context);
}

static void
TestAddedRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head><style id=s>p { top: 1px } p { left: 1px }</style></head><body><p id=p></p></body></html>";
    static const char Steps[] =
        "var log = [], p = document.getElementById('p'), s = document.getElementById('s'), read = () => { var c = getComputedStyle(p); log.push(parseInt(c.top) + '-' + parseInt(c.left)); };"
        "read(); s.sheet.insertRule('p { top: 2px }', s.sheet.cssRules.length); read(); s.sheet.insertRule('p { left: 2px }', 0); read();"
        "s.sheet.deleteRule(s.sheet.cssRules.length - 1); read();"
        "s.textContent = 'p { top: 3px; left: 3px }'; read(); s.sheet.insertRule('#p { left: 4px }', 0); read();";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, Steps);
    Value = Query(Context, "log.join(' ')");
    CHECK(strcmp(Value, "1-1 2-1 2-1 1-1 3-3 3-4") == 0, "the values after each added or removed rule: %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d script errors with added rules", Reports);
    Close(Runtime, Context);
}

static void
TestInsertedScripts(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><head><script>var seen = [], add = (code, type) => { var s = document.createElement('script'); if (type) s.type = type;"
        "s.textContent = code; document.head.appendChild(s); return s; };"
        "var first = document.currentScript, own = add(\"seen.push('in', document.currentScript === own || document.currentScript !== first)\");"
        "seen.push('after', document.currentScript === first); add(\"seen.push('text')\", 'text/template');"
        "var box = document.createElement('div'); box.innerHTML = '<script>seen.push(\"markup\")<\\/script>';"
        "var tree = document.createElement('div'); tree.appendChild(document.createElement('script')).textContent = \"seen.push('tree')\";"
        "document.head.appendChild(tree); add('missing_name()'); seen.push('end');</script>"
        "<script>seen.push('second'); document.head.appendChild(own);</script></head>"
        "<body><script>document.write('<script>seen.push(\"written\")<\\/script>'); seen.push('third')</script>"
        "<script>seen.push('last')</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Value = Query(Context, "seen.join(' ')");
    CHECK(strcmp(Value, "in true after true tree end second written third last") == 0,
          "scripts that a script inserts while the page loads ran as: %s", Value);
    free(Value);
    CHECK(Reports == 1, "%d errors were reported for one failing script", Reports);
    Close(Runtime, Context);
}

static void
TestObservers(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "(() => { const root = document.createElement('div'); root.innerHTML = '<p><b>x</b></p>'; document.body.append(root); const b = root.querySelector('b'), out = []; for (con"
          "st how of [{ attributes: true, subtree: true }, { attributes: true }, { childList: true, subtree: true }, { childList: true }, { attributeFilter: ['id'], subtree: true },"
          " { attributes: true, childList: true, subtree: true }]) { const o = new MutationObserver(() => {}); o.observe(root, how); b.setAttribute('id', 'q'); b.setAttribute('foo',"
          " '1'); root.setAttribute('bar', '1'); root.firstChild.append('t'); root.append('u'); out.push(o.takeRecords().map(r => r.attributeName || r.type).join('+')); o.disconnect"
          "(); } return out.join('|'); })()",
          "id+foo+bar|bar|childList+childList|childList|id|id+foo+bar+childList+childList" },
        { "(() => { const root = document.createElement('div'); root.innerHTML = '<p>text</p>'; document.body.append(root); const p = root.firstChild, name = n => n.nodeName.toLower"
          "Case(), out = []; for (const how of [{ childList: true, subtree: true }, { characterData: true, subtree: true }, { characterDataOldValue: true, subtree: true }, { attribu"
          "teOldValue: true, subtree: true }]) { const o = new MutationObserver(() => {}); o.observe(root, how); p.firstChild.data = 'one' + out.length; p.setAttribute('id', 'i' + o"
          "ut.length); const i = p.appendChild(document.createElement('i')); i.remove(); out.push(o.takeRecords().map(r => [r.type, name(r.target), [...r.addedNodes].map(name), [..."
          "r.removedNodes].map(name), r.oldValue].join()).join('+')); o.disconnect(); } return out.join('|'); })()",
          "childList,p,i,,+childList,p,,i,|characterData,#text,,,|characterData,#text,,,one1|attributes,p,,,i2" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><body></body></html>", "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "the records of observers are %s", Value);
        free(Value);
    }
    Run(Context, "var records = 0, self, empty = 0; var first = new MutationObserver(function (r, o) { records += r.length; self = this === o; });"
                 "first.observe(document.body, { attributes: true }); var second = new MutationObserver(() => { empty++; });"
                 "second.observe(document.body, { attributes: true }); document.body.id = 'a'; document.body.id = 'b'; second.takeRecords();");
    Drain(Runtime);
    Value = Query(Context, "[records, self, empty].join()");
    CHECK(strcmp(Value, "2,true,0") == 0, "the calls of observers are %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestScriptLanguage(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "Object.freeze(5) + Object.freeze('a') + Object.freeze(null) + Object.freeze(undefined)",
          "5anullundefined" },
        { "[Object.isFrozen('a'), Object.isSealed(1), Object.isExtensible(1), Object.seal(1), Object.preventExtensions('b')].join()",
          "true,true,false,1,b" },
        { "Object.keys('ab').join() + Object.keys(5).length",
          "0,10" },
        { "Object.getPrototypeOf('a') === String.prototype",
          "true" },
        { "(() => { try { return Object.keys(null); } catch (e) { return e.name + (e.message !== ''); } })()",
          "TypeErrortrue" },
        { "'a,b'.split(undefined, 0).length + 'a,b'.split().length + 'abc'.split('').length + 'a1b'.split(/(\\d)/).join()",
          "4a,1,b" },
        { "'number' in new Error('a')",
          "false" },
        { "[typeof ActiveXObject, typeof Enumerator, typeof VBArray, typeof ScriptEngine, typeof CollectGarbage, typeof execScript, typeof event].join()",
          "undefined,undefined,undefined,undefined,undefined,undefined,undefined" },
        { "[Object.prototype.toString.call(null), Object.prototype.toString.call(undefined), Object.prototype.toString.call([]), Object.prototype.toString.call(window), Object.proto"
          "type.toString.call(document)].join()",
          "[object Null],[object Undefined],[object Array],[object Window],[object HTMLDocument]" },
        { "[typeof window.attachEvent, typeof document.attachEvent, typeof document.detachEvent, typeof document.body.attachEvent].join()",
          "undefined,undefined,undefined,undefined" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><body></body></html>", "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestRejectedPromises(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><body><script>"
        "var log = [], late;"
        "addEventListener('unhandledrejection', e => {"
        "  log.push(['un', e instanceof PromiseRejectionEvent, e.cancelable, e.bubbles, e.promise instanceof Promise, String(e.reason), e.target === window].join());"
        "  if (e.reason === 'in') e.promise.catch(() => {}); if (e.reason === 'stop') e.preventDefault(); });"
        "addEventListener('rejectionhandled', e => log.push(['handled', e.cancelable, String(e.reason), e.promise === late].join()));"
        "onunhandledrejection = e => log.push('on ' + String(e.reason));"
        "addEventListener('error', e => log.push('error ' + e.message));"
        "Promise.reject('one');"
        "(async () => { throw new Error('two'); })();"
        "Promise.reject('caught').catch(() => {});"
        "{ const p = Promise.reject('same'); Promise.resolve().then(() => p.catch(() => {})); }"
        "Promise.reject('in'); Promise.reject('stop');"
        "late = Promise.reject('late');"
        "setTimeout(() => setTimeout(() => { log.push('timer'); late.catch(() => log.push('caught late')); }, 0), 0);"
        "</script></body></html>";
    static const char DocumentPage[] =
        "<!DOCTYPE html><html><body><script>"
        "var log = []; window.onunhandledrejection = function () { log.push('on'); };"
        "(async () => { throw new Error('one'); })();"
        "</script></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "log.join('|')",
          "un,true,true,false,true,one,true|on one|un,true,true,false,true,Error: two,true|on Error: two|un,true,true,false,true,in,true|on in|"
          "un,true,true,false,true,stop,true|on stop|un,true,true,false,true,late,true|on late|timer|caught late|handled,false,late,true" },
        { "[() => new PromiseRejectionEvent('x'), () => new PromiseRejectionEvent('x', { reason: 1 })].map(f => { try { f(); return 'made'; } catch (e) { return e.name; } }).join()",
          "TypeError,TypeError" },
        { "(() => { const e = new PromiseRejectionEvent('x', { promise: late, reason: 5 }); return e.reason + ' ' + (e.promise === late); })()", "5 true" },
        { "typeof onunhandledrejection + ' ' + onrejectionhandled", "function null" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    CHECK(Reports == 3, "%d errors reported", Reports);
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    Load(Runtime, Context, DocumentPage, "http://test/");
    Value = Query(Context, "log.length");
    CHECK(strcmp(Value, "0") == 0, "the MSHTML document saw a rejected promise");
    CHECK(Reports == 0, "%d errors reported in the MSHTML document", Reports);
    free(Value);
    Close(Runtime, Context);
}

static void
TestPageErrors(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><body onerror=\"log.push(['body', typeof event, typeof source, lineno > 0, String(error)].join()); return true\"><p id=p></p><b id=b onclick=\"throw new Error('inline')\"></b><script>\n"
        "var log = [], from = (f, l, c, e) => e instanceof Error ? [f === location.href, l > 0, c > 0].join() : 'value';\n"
        "var text = m => m.replace(/(SyntaxError: ).*/, '$1');\n"
        "</script><script>dispatchEvent(new Event('error')); throw new Error('body');</script><script>\n"
        "onerror = function (m, f, l, c, e) { log.push(['on', arguments.length, this === window, text(m), from(f, l, c, e)].join()); return m.indexOf('quiet') >= 0; };\n"
        "addEventListener('error', e => log.push(['event', e instanceof ErrorEvent, e.bubbles, e.cancelable, e.defaultPrevented, e.target === window, text(String(e.message)), from(e.filename, e.lineno, e.colno, e.error), typeof e.error].join()));\n"
        "</script><script>throw new Error('top');</script><script>var = 1;</script><script type=module>throw new Error('module');</script><script>\n"
        "var steps = [\n"
        "() => { throw new TypeError('timer'); },\n"
        "() => { setTimeout(\"throw new Error('text')\", 0); },\n"
        "() => {},\n"
        "() => { throw 'string'; },\n"
        "() => { throw null; },\n"
        "() => { throw new Error('quiet'); },\n"
        "() => { queueMicrotask(() => { throw new Error('micro'); }); },\n"
        "() => { p.addEventListener('x', () => { throw new Error('listener'); }); p.addEventListener('x', () => log.push('next')); p.dispatchEvent(new Event('x')); log.push('after'); },\n"
        "() => { b.click(); p.onclick = () => { throw new Error('handler'); }; p.click(); log.push('clicked'); },\n"
        "() => { reportError(new Error('told')); reportError('plain'); },\n"
        "() => { const x = new XMLHttpRequest(); x.addEventListener('x', () => { throw new Error('xhr'); }); x.dispatchEvent(new Event('x')); log.push('sent'); },\n"
        "() => { onerror = () => { log.push('bad'); throw new Error('again'); }; reportError(new Error('one')); },\n"
        "() => { onerror = 5; log.push(String(onerror)); reportError(new Error('two')); },\n"
        "() => { onerror = function (a) { log.push(arguments.length + ',' + a.type); return true; }; const e = new Event('error', { cancelable: true }); dispatchEvent(e); log.push(e.defaultPrevented); onerror = null; },\n"
        "() => { onerror = () => { log.push('stop'); event.stopImmediatePropagation(); }; const see = () => log.push('not stopped'); addEventListener('error', see); reportError(new Error('three')); removeEventListener('error', see); onerror = null; },\n"
        "() => { console.log(log.join('|')); console.log('end'); }];\n"
        "var step = () => { const now = steps.shift(); if (steps.length) setTimeout(step, 0); now(); };\n"
        "addEventListener('load', () => setTimeout(step, 0));\n"
        "</script></body></html>";
    static const char Expected[] =
        "body,object,undefined,false,undefined"
        "|body,string,string,true,Error: body"
        "|on,5,true,Uncaught Error: top,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: top,true,true,true,object"
        "|on,5,true,Uncaught SyntaxError: ,true,true,true"
        "|event,true,false,true,false,true,Uncaught SyntaxError: ,true,true,true,object"
        "|on,5,true,Uncaught Error: module,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: module,true,true,true,object"
        "|on,5,true,Uncaught TypeError: timer,true,true,true"
        "|event,true,false,true,false,true,Uncaught TypeError: timer,true,true,true,object"
        "|on,5,true,Uncaught Error: text,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: text,true,true,true,object"
        "|on,5,true,Uncaught string,value"
        "|event,true,false,true,false,true,Uncaught string,value,string"
        "|on,5,true,Uncaught null,value"
        "|event,true,false,true,false,true,Uncaught null,value,object"
        "|on,5,true,Uncaught Error: quiet,true,true,true"
        "|event,true,false,true,true,true,Uncaught Error: quiet,true,true,true,object"
        "|on,5,true,Uncaught Error: micro,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: micro,true,true,true,object"
        "|on,5,true,Uncaught Error: listener,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: listener,true,true,true,object"
        "|next"
        "|after"
        "|on,5,true,Uncaught Error: inline,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: inline,true,true,true,object"
        "|on,5,true,Uncaught Error: handler,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: handler,true,true,true,object"
        "|clicked"
        "|on,5,true,Uncaught Error: told,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: told,true,true,true,object"
        "|on,5,true,Uncaught plain,value"
        "|event,true,false,true,false,true,Uncaught plain,value,string"
        "|on,5,true,Uncaught Error: xhr,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: xhr,true,true,true,object"
        "|sent"
        "|bad"
        "|event,true,false,true,false,true,Uncaught Error: one,true,true,true,object"
        "|null"
        "|event,true,false,true,false,true,Uncaught Error: two,true,true,true,object"
        "|event,false,false,true,false,true,undefined,value,undefined"
        "|1,error"
        "|false"
        "|event,true,false,true,false,true,Uncaught Error: three,true,true,true,object"
        "|stop";
    static const char DocumentPage[] =
        "<!DOCTYPE html><html><body><script>var log = []; addEventListener('error', function () { log.push('event'); });"
        "setTimeout(function () { throw new Error('timer'); }, 0);</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    FireTimers(Runtime, Context);
    Value = Query(Context, "log.join('|')");
    CHECK(strcmp(Value, Expected) == 0, "the page saw %s", Value);
    free(Value);
    CHECK(Reports == 18, "%d errors reported", Reports);
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    Load(Runtime, Context, DocumentPage, "http://test/");
    Value = Query(Context, "log.length");
    CHECK(strcmp(Value, "0") == 0, "the MSHTML document saw an error event");
    CHECK(Reports == 1, "%d errors reported in the MSHTML document", Reports);
    free(Value);
    Close(Runtime, Context);
}

static void
FinishFonts(JSRuntime *Runtime, JSContext *Context)
{
    int Index;

    for (Index = 0; Index < FontCount; Index++)
    {
        if (Fonts[Index].State == 1)
            Fonts[Index].State = strstr(Fonts[Index].Url, "missing") ? 3 : 2;
    }
    Run(Context, "globalThis.__lntFonts && __lntFonts()");
    Drain(Runtime);
    FireTimers(Runtime, Context);
}

static void
TestFonts(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><head><style>"
        "@font-face { font-family: 'Page Font'; src: url(seen.ttf) format('truetype'); font-weight: 700; }"
        "@font-face { font-family: unused; src: url(b.ttf); unicode-range: U+41-5A; font-display: swap }"
        "</style></head><body><p>x</p><script>"
        "var log = [], F = document.fonts, first = F.ready;"
        "const t = f => { try { return String(f()); } catch (e) { return '!' + e.name; } };"
        "F.onloading = e => log.push('loading ' + e.fontfaces.length + ' ' + F.status);"
        "F.onloadingdone = e => log.push('done ' + e.fontfaces.map(x => x.family + ':' + x.status) + ' ' + (e instanceof FontFaceSetLoadEvent));"
        "F.onloadingerror = e => log.push('error ' + e.fontfaces.map(x => x.family + ':' + x.status));"
        "document.addEventListener('DOMContentLoaded', () => log.push('dcl'));"
        "first.then(v => log.push('ready ' + (v === F) + ' ' + F.status + ' ' + (F.ready === first)));"
        "var take = () => log.splice(0).join('|');"
        "</script></body></html>";
    static const struct { const char *Code, *Expected; bool Finish; } Cases[] = {
        { "take()", "dcl|loading 0 loading", true },
        { "take()", "done Page Font:loaded true|ready true loaded true", false },
        { "[F instanceof EventTarget, F.constructor.name, String(F), F === document.fonts, F.ready === F.ready, t(() => new FontFaceSet)].join()",
          "true,FontFaceSet,[object FontFaceSet],true,true,!TypeError", false },
        { "F.size + ',' + [...F].map(x => [x.family, x.weight, x.style, x.stretch, x.unicodeRange, x.display, x.status, x.variant, x.featureSettings].join('/')).join()",
          "2,Page Font/700/normal/normal/U+0-10FFFF/auto/loaded/normal/normal,unused/normal/normal/normal/U+41-5A/swap/unloaded/normal/normal", false },
        { "[[...F.keys()].length, [...F.values()][0] === [...F.entries()][0][0], [...F.entries()][0].length, [...F][0] === [...F][0]].join()", "2,true,2,true", false },
        { "[F.check('12px serif'), F.check(\"bold 12px 'Page Font'\"), F.check('12px nothere'), F.check('12px unused', 'a'), F.check('12px unused', 'A')].join()",
          "true,true,true,true,false", false },
        { "[t(() => F.check('nonsense')), t(() => F.check('12px var(--a)')), t(() => F.check('12px inherit')), t(() => new FontFace('x')), t(() => { new FontFace('x', 'url(a.ttf)').weight = 'rubbish'; })].join()",
          "!SyntaxError,!SyntaxError,!SyntaxError,!TypeError,!SyntaxError", false },
        { "(f => [f.family, f.status, f.style, f.weight, f.stretch, f.unicodeRange, f.variant, f.featureSettings, f.display, String(f), f.loaded instanceof Promise].join())(new FontFace('My Font', 'url(a.ttf)'))",
          "\"My Font\",unloaded,normal,normal,normal,U+0-10FFFF,normal,normal,auto,[object FontFace],true", false },
        { "(f => [f.weight, f.style, f.display, f.unicodeRange].join())(new FontFace('x', 'url(a.ttf)', { weight: 'bold', style: 'italic', display: 'swap', unicodeRange: 'U+0-7F' }))",
          "bold,italic,swap,U+0-7F", false },
        { "[new FontFace('x', 'rubbish()'), new FontFace('x', 'url(a.ttf)', { weight: 'rubbish' })].map(f => { f.loaded.catch(e => log.push(e.name)); return f.status; }).join()",
          "error,error", true },
        { "take()", "SyntaxError|SyntaxError", false },
        { "var mine = new FontFace('Mine', 'url(a.ttf)'); [F.add(mine) === F, F.size, F.has(mine), F.add(mine).size, F.delete(mine), F.delete(mine), F.size, F.delete([...F][0])].join()",
          "true,3,true,3,true,false,2,false", false },
        { "F.add(mine); var p = mine.load(); [mine.status, F.status, F.ready !== first, p === mine.loaded, __lntSerialize().includes('Mine')].join()",
          "loading,loading,true,true,false", true },
        { "p.then(f => log.push('mine ' + (f === mine))); F.ready.then(() => log.push('again ' + F.status)); mine.status", "loaded", true },
        { "take()", "loading 0 loading|done Mine:loaded true|mine true|again loaded", false },
        { "/<style>@font-face\\{font-family:\"Mine\";src:url\\(\"http:\\/\\/test\\/a.ttf\"\\)/.test(__lntSerialize())", "true", false },
        { "var bad = new FontFace('Bad', 'url(missing.ttf)'); F.add(bad); bad.load().catch(e => log.push(e.name)); bad.status", "loading", true },
        { "bad.status + '|' + take()", "error|loading 0 loading|NetworkError|done  true|error Bad:error", false },
        { "var buf = new FontFace('Buf', new Uint8Array([102, 111, 110, 116])), junk = new FontFace('Junk', new ArrayBuffer(8)); F.add(buf);"
          "junk.loaded.catch(e => log.push(e.name)); [buf.status, junk.status, __lntSerialize().includes('lnt-font://1/')].join()", "loaded,error,true", false },
        { "F.load(\"bold 12px 'Page Font'\").then(l => log.push(l.map(x => x.family).join())); F.load('12px serif').then(l => log.push(l.length)); F.load('12px unused', 'a').then(l => log.push(l.length));"
          "F.load('nonsense').catch(e => log.push(e.name)); F.load('12px Bad').catch(e => log.push(e.name)); 1", "1", true },
        { "take().split('|').sort().join('|')", "0|0|NetworkError|Page Font|SyntaxError|SyntaxError", false },
        { "var used = new FontFace('Used', 'url(used.ttf)'); F.add(used); var before = used.status; __lntSerialize(); [before, used.status].join()", "unloaded,loading", true },
        { "used.status + '|' + take()", "loaded|loading 0 loading|done Used:loaded true", false },
        { "var list = [mine], event = new FontFaceSetLoadEvent('x', { fontfaces: list }); [event.fontfaces === list, event.fontfaces[0] === mine, new FontFaceSetLoadEvent('x').fontfaces.length].join()", "false,true,0", false },
        { "F.load('12px unused', 'A').then(l => log.push(l.length + l[0].status)); [...F][1].status", "loading", true },
        { "take()", "loading 0 loading|1loaded|done unused:loaded true", false },
        { "[F.check('12px Mine'), F.check('12px Bad'), F.clear(), F.size, __lntSerialize().includes('Mine')].join()", "true,false,,2,false", false },
        { "document.head.insertAdjacentHTML('beforeend', '<style>@font-face { font-family: third; src: url(c.ttf) }</style>'); [...F].map(x => x.family).join()", "Page Font,unused,third", false },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    PageFonts = true;
    LoadPage(Runtime, Context, Page, "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
        Drain(Runtime);
        FireTimers(Runtime, Context);
        if (Cases[Index].Finish)
            FinishFonts(Runtime, Context);
    }
    CHECK(Reports == 0, "%d errors reported", Reports);
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    Load(Runtime, Context, "<!DOCTYPE html><html><body></body></html>", "http://test/");
    Value = Query(Context, "typeof document.fonts + typeof FontFace");
    CHECK(strcmp(Value, "undefinedundefined") == 0, "the MSHTML document has %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestNumberFormat(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "new Intl.NumberFormat('en-US').formatToParts(12345.6)",
          "[{\"type\":\"integer\",\"value\":\"12\"},{\"type\":\"group\",\"value\":\",\"},{\"type\":\"integer\",\"value\":\"345\"},{\"type\":\"decimal\",\"value\":\".\"},{\"type\":\"fraction\",\"value\":\"6\"}]" },
        { "new Intl.NumberFormat('de').formatToParts(-12345.6)",
          "[{\"type\":\"minusSign\",\"value\":\"-\"},{\"type\":\"integer\",\"value\":\"12\"},{\"type\":\"group\",\"value\":\".\"},{\"type\":\"integer\",\"value\":\"345\"},{\"type\":\"decimal\",\"value\":\",\"},{\"type\":\"fraction\",\"value\":\"6\"}]" },
        { "new Intl.NumberFormat('en').formatToParts(NaN)",
          "[{\"type\":\"nan\",\"value\":\"NaN\"}]" },
        { "new Intl.NumberFormat('en').formatToParts(-Infinity)",
          "[{\"type\":\"minusSign\",\"value\":\"-\"},{\"type\":\"infinity\",\"value\":\"\\u221e\"}]" },
        { "new Intl.NumberFormat('en', { style: 'currency', currency: 'USD' }).formatToParts(-1234.5)",
          "[{\"type\":\"minusSign\",\"value\":\"-\"},{\"type\":\"currency\",\"value\":\"$\"},{\"type\":\"integer\",\"value\":\"1\"},{\"type\":\"group\",\"value\":\",\"},{\"type\":\"integer\",\"value\":\"234\"},{\"type\":\"decimal\",\"value\":\".\"},{\"type\":\"fraction\",\"value\":\"50\"}]" },
        { "new Intl.NumberFormat('en', { style: 'percent' }).formatToParts(0.256)",
          "[{\"type\":\"integer\",\"value\":\"26\"},{\"type\":\"percentSign\",\"value\":\"%\"}]" },
        { "new Intl.NumberFormat('en', { notation: 'compact' }).formatToParts(1234567)",
          "[{\"type\":\"integer\",\"value\":\"1\"},{\"type\":\"decimal\",\"value\":\".\"},{\"type\":\"fraction\",\"value\":\"2\"},{\"type\":\"compact\",\"value\":\"M\"}]" },
        { "new Intl.NumberFormat('de', { style: 'currency', currency: 'EUR' }).formatToParts(1234.5)",
          "[{\"type\":\"integer\",\"value\":\"1\"},{\"type\":\"group\",\"value\":\".\"},{\"type\":\"integer\",\"value\":\"234\"},{\"type\":\"decimal\",\"value\":\",\"},{\"type\":\"fraction\",\"value\":\"50\"},{\"type\":\"literal\",\"value\":\"\\u00a0\"},{\"type\":\"currency\",\"value\":\"\\u20ac\"}]" },
        { "new Intl.NumberFormat('en', { style: 'unit', unit: 'megabyte' }).formatToParts(12)",
          "[{\"type\":\"integer\",\"value\":\"12\"},{\"type\":\"literal\",\"value\":\" \"},{\"type\":\"unit\",\"value\":\"MB\"}]" },
        { "[0, -0, 1, 999, 1000, 1234567.891, 1e21, 1.005, 0.0005, 0.00049, 123456789012345680000].map(n => new Intl.NumberFormat('en').format(n))",
          "[\"0\",\"-0\",\"1\",\"999\",\"1,000\",\"1,234,567.891\",\"1,000,000,000,000,000,000,000\",\"1.005\",\"0.001\",\"0\",\"123,456,789,012,345,680,000\"]" },
        { "['de', 'fr', 'es', 'it', 'pt', 'ru', 'pl', 'sv', 'ja', 'nl', 'de-CH', 'pt-PT', 'tr'].map(l => [1234.5, 12345.678].map(n => new Intl.NumberFormat(l).format(n)))",
          "[[\"1.234,5\",\"12.345,678\"],[\"1\\u202f234,5\",\"12\\u202f345,678\"],[\"1234,5\",\"12.345,678\"],[\"1234,5\",\"12.345,678\"],[\"1.234,5\",\"12.345,678\"],[\"1\\u00a0234,5\",\"12\\u00a0345,678\"],[\"1234,5\",\"12\\u00a0345,678\"],[\"1\\u00a0234,5\",\"12\\u00a0345,678\"],[\"1,234.5\",\"12,345.678\"],[\"1.234,5\",\"12.345,678\"],[\"1'234.5\",\"12'345.678\"],[\"1234,5\",\"12\\u00a0345,678\"],[\"1.234,5\",\"12.345,678\"]]" },
        { "[1.005, 2.5, 1.45, 10, 0].map(n => new Intl.NumberFormat('en', { minimumFractionDigits: 2, maximumFractionDigits: 2 }).format(n))",
          "[\"1.01\",\"2.50\",\"1.45\",\"10.00\",\"0.00\"]" },
        { "[0.5, 1.5, 2.5, -0.5, -0.4].map(n => new Intl.NumberFormat('en', { maximumFractionDigits: 0 }).format(n))",
          "[\"1\",\"2\",\"3\",\"-1\",\"-0\"]" },
        { "[1234.5678, 0.00012345, 99999, 5].map(n => new Intl.NumberFormat('en', { maximumSignificantDigits: 3 }).format(n))",
          "[\"1,230\",\"0.000123\",\"100,000\",\"5\"]" },
        { "[5, 0.1].map(n => new Intl.NumberFormat('en', { minimumSignificantDigits: 3 }).format(n))",
          "[\"5.00\",\"0.100\"]" },
        { "[5, 123].map(n => new Intl.NumberFormat('en', { minimumIntegerDigits: 2 }).format(n))",
          "[\"05\",\"123\"]" },
        { "[1234567].map(n => new Intl.NumberFormat('en', { useGrouping: false }).format(n))",
          "[\"1234567\"]" },
        { "['USD', 'EUR', 'GBP', 'JPY', 'INR', 'CNY', 'KRW', 'BRL', 'CAD', 'AUD', 'CHF'].map(c => new Intl.NumberFormat('en-US', { style: 'currency', currency: c }).format(1234.5))",
          "[\"$1,234.50\",\"\\u20ac1,234.50\",\"\\u00a31,234.50\",\"\\u00a51,235\",\"\\u20b91,234.50\",\"CN\\u00a51,234.50\",\"\\u20a91,235\",\"R$1,234.50\",\"CA$1,234.50\",\"A$1,234.50\",\"CHF\\u00a01,234.50\"]" },
        { "['de', 'fr', 'es', 'ja', 'ru'].map(l => new Intl.NumberFormat(l, { style: 'currency', currency: 'EUR' }).format(-1234.5))",
          "[\"-1.234,50\\u00a0\\u20ac\",\"-1\\u202f234,50\\u00a0\\u20ac\",\"-1234,50\\u00a0\\u20ac\",\"-\\u20ac1,234.50\",\"-1\\u00a0234,50\\u00a0\\u20ac\"]" },
        { "['code', 'narrowSymbol', 'symbol'].map(d => new Intl.NumberFormat('en', { style: 'currency', currency: 'CAD', currencyDisplay: d }).format(5))",
          "[\"CAD\\u00a05.00\",\"$5.00\",\"CA$5.00\"]" },
        { "new Intl.NumberFormat('en', { style: 'currency', currency: 'USD', minimumFractionDigits: 0 }).format(5)",
          "\"$5\"" },
        { "new Intl.NumberFormat('en', { style: 'currency', currency: 'USD', maximumFractionDigits: 0 }).format(1234.5)",
          "\"$1,235\"" },
        { "new Intl.NumberFormat('en', { style: 'currency', currency: 'USD', currencySign: 'accounting' }).format(-5)",
          "\"($5.00)\"" },
        { "[0.256, 12, -0.5].map(n => new Intl.NumberFormat('en', { style: 'percent', maximumFractionDigits: 1 }).format(n))",
          "[\"25.6%\",\"1,200%\",\"-50%\"]" },
        { "['de', 'fr', 'ru', 'ja', 'tr'].map(l => new Intl.NumberFormat(l, { style: 'percent' }).format(0.5))",
          "[\"50\\u00a0%\",\"50\\u00a0%\",\"50\\u00a0%\",\"50%\",\"%50\"]" },
        { "[0, 999, 1000, 1234, 12345, 123456, 999999, 1500000, 2e9, 3.4e12, 1e15, -1234, 0.5, 1.25].map(n => new Intl.NumberFormat('en', { notation: 'compact' }).format(n))",
          "[\"0\",\"999\",\"1K\",\"1.2K\",\"12K\",\"123K\",\"1M\",\"1.5M\",\"2B\",\"3.4T\",\"1000T\",\"-1.2K\",\"0.5\",\"1.3\"]" },
        { "[1234, 1500000, 2e9].map(n => new Intl.NumberFormat('en', { notation: 'compact', compactDisplay: 'long' }).format(n))",
          "[\"1.2 thousand\",\"1.5 million\",\"2 billion\"]" },
        { "[1234, 12345].map(n => new Intl.NumberFormat('en', { notation: 'compact', maximumFractionDigits: 1 }).format(n))",
          "[\"1.2K\",\"12.3K\"]" },
        { "['always', 'never', 'exceptZero', 'auto'].map(s => [5, -5, 0].map(n => new Intl.NumberFormat('en', { signDisplay: s }).format(n)))",
          "[[\"+5\",\"-5\",\"+0\"],[\"5\",\"5\",\"0\"],[\"+5\",\"-5\",\"0\"],[\"5\",\"-5\",\"0\"]]" },
        { "['byte', 'kilobyte', 'gigabyte', 'second', 'minute', 'hour', 'day', 'percent', 'celsius', 'kilometer', 'kilometer-per-hour', 'mile', 'liter', 'kilogram'].map(u => [1, 5].map(n => new Intl.NumberFormat('en', { style: 'unit', unit: u }).format(n)))",
          "[[\"1 byte\",\"5 byte\"],[\"1 kB\",\"5 kB\"],[\"1 GB\",\"5 GB\"],[\"1 sec\",\"5 sec\"],[\"1 min\",\"5 min\"],[\"1 hr\",\"5 hr\"],[\"1 day\",\"5 days\"],[\"1%\",\"5%\"],[\"1\\u00b0C\",\"5\\u00b0C\"],[\"1 km\",\"5 km\"],[\"1 km/h\",\"5 km/h\"],[\"1 mi\",\"5 mi\"],[\"1 L\",\"5 L\"],[\"1 kg\",\"5 kg\"]]" },
        { "['narrow', 'long'].map(d => ['kilobyte', 'second', 'hour', 'mile'].map(u => [1, 5].map(n => new Intl.NumberFormat('en', { style: 'unit', unit: u, unitDisplay: d }).format(n))))",
          "[[[\"1kB\",\"5kB\"],[\"1s\",\"5s\"],[\"1h\",\"5h\"],[\"1mi\",\"5mi\"]],[[\"1 kilobyte\",\"5 kilobytes\"],[\"1 second\",\"5 seconds\"],[\"1 hour\",\"5 hours\"],[\"1 mile\",\"5 miles\"]]]" },
        { "[new Intl.NumberFormat('en').format(12345678901234567890n), new Intl.NumberFormat('en').format('1234.5'), new Intl.NumberFormat('en').format()]",
          "[\"12,345,678,901,234,567,890\",\"1,234.5\",\"NaN\"]" },
        { "new Intl.NumberFormat('en').resolvedOptions()",
          "{\"locale\":\"en\",\"numberingSystem\":\"latn\",\"style\":\"decimal\",\"minimumIntegerDigits\":1,\"minimumFractionDigits\":0,\"maximumFractionDigits\":3,\"useGrouping\":\"auto\",\"notation\":\"standard\",\"signDisplay\":\"auto\",\"roundingIncrement\":1,\"roundingMode\":\"halfExpand\",\"roundingPriority\":\"auto\",\"trailingZeroDisplay\":\"auto\"}" },
        { "new Intl.NumberFormat('de', { style: 'currency', currency: 'eur' }).resolvedOptions()",
          "{\"locale\":\"de\",\"numberingSystem\":\"latn\",\"style\":\"currency\",\"currency\":\"EUR\",\"currencyDisplay\":\"symbol\",\"currencySign\":\"standard\",\"minimumIntegerDigits\":1,\"minimumFractionDigits\":2,\"maximumFractionDigits\":2,\"useGrouping\":\"auto\",\"notation\":\"standard\",\"signDisplay\":\"auto\",\"roundingIncrement\":1,\"roundingMode\":\"halfExpand\",\"roundingPriority\":\"auto\",\"trailingZeroDisplay\":\"auto\"}" },
        { "Object.keys(new Intl.NumberFormat('en', { notation: 'compact', maximumSignificantDigits: 3 }).resolvedOptions()).join()",
          "\"locale,numberingSystem,style,minimumIntegerDigits,minimumSignificantDigits,maximumSignificantDigits,useGrouping,notation,compactDisplay,signDisplay,roundingIncrement,roundingMode,roundingPriority,trailingZeroDisplay\"" },
        { "[Intl.NumberFormat('en').format(1234), String(new Intl.NumberFormat('en')), Intl.NumberFormat.supportedLocalesOf(['en-US', 'de']).join(), typeof Object.getOwnPropertyDescriptor(Intl.NumberFormat.prototype, 'format').get]",
          "[\"1,234\",\"[object Intl.NumberFormat]\",\"en-US,de\",\"function\"]" },
        { "(() => { const { format } = new Intl.NumberFormat('en'); return [1, 1234].map(format); })()",
          "[\"1\",\"1,234\"]" },
        { "[() => new Intl.NumberFormat('en', { style: 'currency' }), () => new Intl.NumberFormat('en', { style: 'x' }), () => new Intl.NumberFormat('en', { maximumFractionDigits: 101 }), () => new Intl.NumberFormat('en', { style: 'currency', currency: 'x' }), () => new Intl.NumberFormat('not a locale'), () => new Intl.NumberFormat('en', { minimumFractionDigits: 5, maximumFractionDigits: 2 }), () => new Intl.NumberFormat('en', { style: 'unit' })].map(f => { try { f(); return 'ok'; } catch (e) { return e.name; } })",
          "[\"TypeError\",\"RangeError\",\"RangeError\",\"RangeError\",\"RangeError\",\"RangeError\",\"TypeError\"]" },
        { "[(1234.5).toLocaleString(), (1234.5).toLocaleString('de'), (0.5).toLocaleString('en', { style: 'percent' }), (12345678901234567890n).toLocaleString('en'), [1234, 5].toLocaleString()]",
          "[\"1,234.5\",\"1.234,5\",\"50%\",\"12,345,678,901,234,567,890\",\"1,234,5\"]" },
        { "[new Intl.NumberFormat('en').formatRange(3, 5), new Intl.NumberFormat('en', { minimumFractionDigits: 3 }).format(1.5), new Intl.NumberFormat('en', { minimumFractionDigits: 4 }).format(1.5)]",
          "[\"3\\u20135\",\"1.500\",\"1.5000\"]" },
    };
    static const char Show[] =
        "JSON.stringify(%s, (k, v) => typeof v === 'bigint' ? String(v) : v).replace(/[^ -~]/g, c => '\\\\u' + c.charCodeAt(0).toString(16).padStart(4, '0'))";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[2048], *Value;
    size_t Index;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><body></body></html>", "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), Show, Cases[Index].Code);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestMediaQueries(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 with a window of 800 by 600 */
    static const struct { const char *Query, *Text; bool Matches; } Cases[] = {
        { "(min-width: 100px)", "(min-width: 100px)", true },
        { "(MIN-WIDTH:100PX)", "(min-width: 100px)", true },
        { "screen and (min-width:100px)", "screen and (min-width: 100px)", true },
        { "not print", "not print", true },
        { "not all and (min-width: 100px)", "not all and (min-width: 100px)", false },
        { "only screen", "only screen", true },
        { "(width >= 400px)", "(width >= 400px)", true },
        { "(400px <= width <= 5000px)", "(400px <= width <= 5000px)", true },
        { "(400px > width)", "(400px > width)", false },
        { "(width = 800px)", "(width = 800px)", true },
        { "not (width < 400px)", "not (width < 400px)", true },
        { "(min-width: 100px) and (max-width: 200px)", "(min-width: 100px) and (max-width: 200px)", false },
        { "(min-width: 100px) or (max-width: 50px)", "(min-width: 100px) or (max-width: 50px)", true },
        { "((min-width: 100px) or (hover)) and (max-width: 9000px)", "((min-width: 100px) or (hover)) and (max-width: 9000px)", true },
        { "(prefers-reduced-motion)", "(prefers-reduced-motion)", false },
        { "(prefers-reduced-motion: no-preference)", "(prefers-reduced-motion: no-preference)", true },
        { "(prefers-reduced-motion: reduce)", "(prefers-reduced-motion: reduce)", false },
        { "(prefers-color-scheme: light)", "(prefers-color-scheme: light)", true },
        { "(prefers-color-scheme: dark)", "(prefers-color-scheme: dark)", false },
        { "(prefers-contrast: no-preference)", "(prefers-contrast: no-preference)", true },
        { "(forced-colors: active)", "(forced-colors: active)", false },
        { "(forced-colors)", "(forced-colors)", false },
        { "(orientation: landscape)", "(orientation: landscape)", true },
        { "(orientation:portrait)", "(orientation: portrait)", false },
        { "(aspect-ratio > 1/1)", "(aspect-ratio > 1 / 1)", true },
        { "(min-aspect-ratio: 1/2)", "(min-aspect-ratio: 1 / 2)", true },
        { "(min-resolution: 1dppx)", "(min-resolution: 1dppx)", true },
        { "(min-resolution: 96dpi)", "(min-resolution: 96dpi)", true },
        { "(resolution: 1x)", "(resolution: 1x)", true },
        { "(-webkit-min-device-pixel-ratio: 1)", "(-webkit-min-device-pixel-ratio: 1)", true },
        { "(min-device-pixel-ratio: 1)", "(min-device-pixel-ratio: 1)", false },
        { "(color)", "(color)", true },
        { "(monochrome)", "(monochrome)", false },
        { "(grid)", "(grid)", false },
        { "(display-mode: browser)", "(display-mode: browser)", true },
        { "(display-mode: standalone)", "(display-mode: standalone)", false },
        { "(scripting: enabled)", "(scripting: enabled)", true },
        { "(update: fast)", "(update: fast)", true },
        { "", "", true },
        { "(color", "(color)", true },
        { "((min-width: 1px) and (color", "((min-width: 1px) and (color))", true },
        { "color ), ( color", "not all, (color)", true },
        { ",", "not all, not all", false },
        { "(nonsense: 3)", "(nonsense: 3)", false },
        { "(min-width)", "(min-width)", false },
        { "(width)", "(width)", true },
        { "print, (min-width: 1px)", "print, (min-width: 1px)", true },
        { "(min-width: 10em)", "(min-width: 10em)", true },
        { "(min-width: 10)", "(min-width: 10)", false },
        { "(min-width: 0)", "(min-width: 0)", true },
        { "all", "all", true },
        { "tv", "tv", false },
        { "(dynamic-range: standard)", "(dynamic-range: standard)", true },
        { "(color-gamut: srgb)", "(color-gamut: srgb)", true },
        { "not (nonsense)", "not (nonsense)", false },
        { "screen and (nonsense: 1)", "screen and (nonsense: 1)", false },
        { "(max-width: 639.98px)", "(max-width: 639.98px)", false },
        { "(min-width:1px) and (min-height:1px)", "(min-width: 1px) and (min-height: 1px)", true },
        { "(width>=1px)and (height>=1px)", "(width >= 1px) and (height >= 1px)", true },
    };
    static const struct { const char *Code, *Expected; } Others[] = {
        { "(l => [String(l), l instanceof EventTarget, l.onchange, typeof l.addListener].join())(matchMedia('(min-width: 1px)'))", "[object MediaQueryList],true,,function" },
        { "[() => matchMedia(), () => new MediaQueryList()].map(f => { try { f(); return 'ok'; } catch (e) { return e.name; } }).join()", "TypeError,TypeError" },
        { "var log = [], list = matchMedia('(width < 700px)'); list.addEventListener('change', e => log.push(e.matches + ' ' + e.media + ' ' + (e.target === list)));"
          "list.onchange = () => log.push('on'); list.addListener(() => log.push('old'));"
          "for (const x of [650, 640, 900]) __lntWindowEvent('', [], false, { type: 'resize', x, y: 500 }); log.join('|')",
          "true (width < 700px) true|on|old|false (width < 700px) true|on|old" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], Expected[256], *Value;
    size_t Index;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><body></body></html>", "http://test/", true);
    Run(Context, "__lntWindowEvent('', [], false, { type: 'resize', x: 800, y: 600 }); devicePixelRatio = 1");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), "(l => l.matches + ' ' + l.media)(matchMedia('%s'))", Cases[Index].Query);
        snprintf(Expected, sizeof(Expected), "%s %s", Cases[Index].Matches ? "true" : "false", Cases[Index].Text);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Expected) == 0, "%s gave %s", Cases[Index].Query, Value);
        free(Value);
    }
    for (Index = 0; Index < sizeof(Others) / sizeof(Others[0]); Index++)
    {
        Value = Query(Context, Others[Index].Code);
        CHECK(strcmp(Value, Others[Index].Expected) == 0, "%s gave %s", Others[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestFrames(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><body><div id=a></div><div id=n></div><script>"
        "var log = [], $ = id => document.getElementById(id), take = () => log.splice(0).join('|') || 'none';"
        "addEventListener('error', e => { log.push('error ' + e.message); e.preventDefault(); });"
        "const t = f => { try { return String(f()); } catch (e) { return '!' + e.name; } };"
        "var place = (id, x, y, w, h) => { const at = __lntSerialize().split('\" id=\"' + id + '\"')[0].split('\"').pop();"
        " testBoxes[at] = [x, y, w, h, 1, 1, false, false, '', 16, '', false, [], w - 2, h - 2, 0, 0, 0, 0, 0, 0]; };"
        "var testBoxes = {}, testLayout = null, laidOut = () => __lntWindowEvent('', [], false, { type: 'laidout' });"
        "</script></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "var c; requestAnimationFrame(x => { log.push(typeof x, Math.abs(x - performance.now()) < 1000); globalThis.first = x; requestAnimationFrame(y => log.push(y >= x)); });"
          "requestAnimationFrame(x => { log.push(x === first); cancelAnimationFrame(c); throw new Error('one'); }); c = requestAnimationFrame(() => log.push('not cancelled')); take()", "none" },
        { "take()", "number|true|true|error Uncaught Error: one|true" },
        { "[t(() => requestAnimationFrame()), t(() => requestAnimationFrame(5)), t(() => cancelAnimationFrame(99999))].join()", "!TypeError,!TypeError,undefined" },
        { "['0', '10', '1em', '1px 2px 3px 4px 5px', '', ' 5px ', '10px 5%'].map(m => t(() => new IntersectionObserver(() => {}, { rootMargin: m }).rootMargin)).join()",
          "!SyntaxError,!SyntaxError,!SyntaxError,!SyntaxError,0px 0px 0px 0px,5px 5px 5px 5px,10px 5% 10px 5%" },
        { "[() => new IntersectionObserver(() => {}, { threshold: [] }).thresholds, () => new IntersectionObserver(() => {}, { threshold: [1, 0, .5] }).thresholds,"
          "() => new IntersectionObserver(() => {}, { threshold: 'x' }), () => new IntersectionObserver(() => {}, { threshold: 2 }), () => new IntersectionObserver(() => {}, { root: 5 }),"
          "() => new IntersectionObserver(() => {}, { root: document }).root === document, () => new IntersectionObserver, () => new IntersectionObserver(() => {}).observe(5),"
          "() => new ResizeObserver, () => new ResizeObserver(() => {}).observe(5), () => new ResizeObserver(() => {}).observe(document.body, { box: 'x' }),"
          "() => new IntersectionObserver(() => {}), () => IntersectionObserver(() => {}), () => new IntersectionObserver(() => {}).takeRecords().length].map(t).join('|')",
          "0|0,0.5,1|!TypeError|!RangeError|!TypeError|true|!TypeError|!TypeError|!TypeError|!TypeError|!TypeError|[object IntersectionObserver]|!TypeError|0" },
        { "place('a', 0, 10, 102, 52); var size = new ResizeObserver(function (l, o) { log.push(['size', this === o, l.length, l[0].constructor.name, l[0].contentRect.constructor.name,"
          "l[0].borderBoxSize[0].constructor.name, Object.isFrozen(l[0].borderBoxSize), l[0].contentRect.width, l[0].borderBoxSize[0].blockSize].join()); throw new Error('two'); });"
          "var meet = new IntersectionObserver(function (l, o) { log.push(['meet', this === o, l.length, l[0].constructor.name, l[0].rootBounds.constructor.name, typeof l[0].time, l[0].isIntersecting].join()); });"
          "meet.observe($('a')); meet.observe($('n')); size.observe($('a')); take()", "none" },
        { "take()", "none" },
        { "testLayout = [0, 0]; laidOut(); take()", "none" },
        { "take()", "size,true,1,ResizeObserverEntry,DOMRectReadOnly,ResizeObserverSize,true,100,52|error Uncaught Error: two|meet,true,2,IntersectionObserverEntry,DOMRectReadOnly,number,true" },
        { "laidOut(); size.observe($('a')); meet.observe($('a')); 1", "1" },
        { "take()", "none" },
        { "place('a', 0, 10, 122, 52); testLayout = [0, 2000]; __lntWindowEvent('', [], false, { type: 'scroll' }); 1", "1" },
        { "take()", "size,true,1,ResizeObserverEntry,DOMRectReadOnly,ResizeObserverSize,true,120,52|error Uncaught Error: two|meet,true,1,IntersectionObserverEntry,DOMRectReadOnly,number,false" },
        { "size.disconnect(); meet.unobserve($('a')); meet.unobserve($('n')); testLayout = [0, 0]; place('a', 0, 10, 52, 52); laidOut(); 1", "1" },
        { "take()", "none" },
        { "var fresh = document.createElement('p'); document.body.append(fresh); meet.observe(fresh); 1", "1" },
        { "take()", "none" },
        { "__lntSerialize(); laidOut(); 1", "1" },
        { "take()", "meet,true,1,IntersectionObserverEntry,DOMRectReadOnly,number,false" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
        FireTimers(Runtime, Context);
    }
    Close(Runtime, Context);
}

static void
TestFramesOfPage(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><body><div id=a></div></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, Page, "http://test/", true);
    FrameRequests = 0;
    Run(Context, "document.getElementById('a').append(document.createElement('iframe'))");
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 1, "a frame added before the first serialize got %d frame windows", FrameRequests);
    Close(Runtime, Context);
}

static void
TestNewFrames(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><body><div id=a></div></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    LoadPage(Runtime, Context, Page, "http://test/", true);
    FrameRequests = 0;
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 0, "a page without frames asked for %d frame windows", FrameRequests);
    Run(Context, "document.getElementById('a').append(document.createElement('iframe'))");
    Drain(Runtime);
    FireTimers(Runtime, Context);
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 1, "a frame added before a serialize got %d frame windows", FrameRequests);
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 1, "a frame that has a window was asked for another one: %d", FrameRequests);
    Run(Context, "document.getElementById('a').innerHTML = '<p><iframe></iframe></p>'");
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 2, "a frame in an added element, not yet delivered, got %d frame windows", FrameRequests);
    Run(Context, "document.getElementById('a').innerHTML = '<p><iframe></iframe></p>'");
    Drain(Runtime);
    FireTimers(Runtime, Context);
    Run(Context, "__lntSerialize()");
    CHECK(FrameRequests == 3, "a frame in an added element, delivered, got %d frame windows", FrameRequests);
    Close(Runtime, Context);
}

static void
TestTagProperties(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head></head><body><ul type=disc><li value=4>a</ul><ol start=3 compact></ol><div align=center>x</div><hr>"
                               "<p align=right></p><br><center></center><pre></pre><b>b</b><label for=x></label><section></section></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "(() => { const s = document.createElement('style'); s.type = 'text/css'; return s.getAttribute('type'); })()", "text/css" },
        { "['type', 'value', 'start', 'compact', 'align', 'noWrap', 'clear', 'cite', 'dateTime', 'size', 'htmlFor'].filter(n => n in document.querySelector('section')).join()", "" },
        { "[document.querySelector('ul').type, document.querySelector('li').value, document.querySelector('ol').start, document.querySelector('ol').compact].join()", "disc,4,3,true" },
        { "[document.querySelector('div').align, document.querySelector('p').align, document.querySelector('label').htmlFor].join()", "center,right,x" },
        { "(() => { const u = document.createElement('ul'); u.type = 'none'; return u.getAttribute('type'); })()", "none" },
        { "(() => { const l = document.createElement('li'); l.value = 7; document.querySelector('ul').appendChild(l); return l.getAttribute('value') + l.cloneNode().value; })()", "77" },
        { "(() => { const s = document.createElement('style'), was = s.type + s.media; s.media = 'print'; return was + s.getAttribute('media'); })()", "print" },
        { "['opacity', 'transform', 'backgroundColor', 'background-color', 'cssFloat', 'float', 'display', 'length', '0', 'nonsense', '--x', 'transition'].filter(n => n in document.querySelector('ol').style).join()",
          "opacity,transform,backgroundColor,background-color,cssFloat,float,display,length" },
        { "['opacity', 'transform', 'font-size', 'nonsense'].filter(n => n in getComputedStyle(document.body)).join()", "opacity,transform,font-size" },
        { "(() => { const p = document.createElement('p'), s = p.style, r = []; p.setAttribute('style', 'opacity:0'); s.color = 'red'; s.opacity = ''; r.push(p.getAttribute('style'), 0 in s, 1 in s);"
          "s.setProperty('color', ''); r.push(p.getAttribute('style'), s.length); s.cssText = 'top: 0'; s.top = null; r.push(p.getAttribute('style'), s.cssFloat); s.cssFloat = 'left'; r.push(s.float, s.cssFloat); s.setProperty('--fooBar', '1'); r.push(s.getPropertyValue('--fooBar'), p.getAttribute('style')); return r.join('|'); })()",
          "color:red|true|false||0|||left|left|1|float:left;--fooBar:1" },
        { "['ul', 'li', 'div', 'hr', 'b'].every(n => document.querySelector(n) instanceof HTMLElement && document.createElement(n) instanceof HTMLElement)", "true" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

/* A page is shown while a script file that holds it up is loading, and before the scripts that run after it */
static void
TestShownEarly(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
#define FILE_SCRIPT(Kind, Query) "<script " Kind " src='https://portal.example/js/run.js?" Query "'></script>"
    static const struct { const char *Page, *Expected; bool Browser; } Pages[] =
    {
        { "<script>var ran = []</script>" FILE_SCRIPT("", "0") "</head><body><p id=a>a</p>" FILE_SCRIPT("", "1") "<p id=b>b</p>"
          FILE_SCRIPT("defer", "2") FILE_SCRIPT("async", "3") FILE_SCRIPT("", "4") "<p id=c>c</p><script>ran.push('i')</script></body>",
          "a:1|abc:123i -> 123i56", true },
        { "<script>var ran = []</script></head><body><script type=module>ran.push('m')</script><p id=a>a</p></body>", "a: -> m", true },
        { "<script>var ran = []</script></head><body><script>document.write('<p id=w>w</p>')</script></body>", "w: -> ", true },
        { "<script>var ran = []</script></head><body><script>ran.push('s')</script></body>", " -> s", true },
        { "<script>var ran = []</script></head><body><p id=a>a</p>" FILE_SCRIPT("", "1") "</body>", " -> 1", false },
    };

    for (size_t Index = 0; Index < sizeof(Pages) / sizeof(Pages[0]); Index++)
    {
        JSRuntime *Runtime;
        JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
        char Html[2048], *Value;

        snprintf(Html, sizeof(Html), "<!DOCTYPE html><html><head>%s</html>", Pages[Index].Page);
        LoadPage(Runtime, Context, Html, "https://portal.example/", Pages[Index].Browser);
        Value = Query(Context, "(globalThis.shows || []).join('|') + ' -> ' + ran.join('')");
        CHECK(strcmp(Value, Pages[Index].Expected) == 0, "page %d was shown at %s", (int)Index, Value);
        free(Value);
        Close(Runtime, Context);
    }
#undef FILE_SCRIPT
}

static void
TestDefineErrors(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
#define DEFINE_ERROR(Name, Isdom, Text) Name " " Isdom " Failed to execute 'define' on 'CustomElementRegistry': " Text
#define NOT_VALID(Name) DEFINE_ERROR("SyntaxError", "true", "\"" Name "\" is not a valid custom element name")
    static const struct { const char *Arguments, *Expected; } Cases[] =
    {
        { "'x-a', A", "undefined" },
        { "'x-a', B", DEFINE_ERROR("NotSupportedError", "true", "the name \"x-a\" has already been used with this registry") },
        { "'x-b', A", DEFINE_ERROR("NotSupportedError", "true", "this constructor has already been used with this registry") },
        { "'xb', B", NOT_VALID("xb") },
        { "'X-b', B", NOT_VALID("X-b") },
        { "'font-face', B", NOT_VALID("font-face") },
        { "'', B", NOT_VALID("") },
        { "'1-a', B", NOT_VALID("1-a") },
        { "'xb', {}", DEFINE_ERROR("TypeError", "false", "parameter 2 is not of type 'Function'.") },
        { "'x-c', () => 1", DEFINE_ERROR("TypeError", "false", "constructor argument is not a constructor") },
        { "'x-d', B, { extends: 'x-a' }", DEFINE_ERROR("NotSupportedError", "true", "\"x-a\" is a valid custom element name") },
        { "'x-b', B", "undefined" },
        { "'x-\\u00e9', class extends HTMLElement {}", "undefined" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], *Value;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><body><x-b></x-b></body></html>", "https://portal.example/", true);
    Run(Context, "var made = 0; class A extends HTMLElement {} class B extends HTMLElement { constructor() { super(); made++; } }");
    for (size_t Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), "(() => { try { return String(customElements.define(%s)); } catch (e) { return e.name + ' ' + (e instanceof DOMException) + ' ' + e.message; } })()",
                 Cases[Index].Arguments);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "define(%s) gave %s", Cases[Index].Arguments, Value);
        free(Value);
    }
    Value = Query(Context, "[made, customElements.get('x-b') === B, document.querySelector('x-b') instanceof B].join()");
    CHECK(strcmp(Value, "1,true,true") == 0, "the element of the page is %s", Value);
    free(Value);
    Close(Runtime, Context);
#undef NOT_VALID
#undef DEFINE_ERROR
}

/* The address that relative ones are resolved against follows the page, but the page is not searched for it each time */
static void
TestBaseAddress(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const struct { const char *Change, *Expected; } Cases[] =
    {
        { "0", "https://portal.example/dir/page" },
        { "document.body.append(make('b', 'one/'))", "https://portal.example/dir/one/" },
        { "document.head.append(make('h', 'two/'))", "https://portal.example/dir/two/" },
        { "h.setAttribute('href', 'three/')", "https://portal.example/dir/three/" },
        { "h.href = '/four/'", "https://portal.example/four/" },
        { "h.removeAttribute('href')", "https://portal.example/dir/one/" },
        { "b.remove()", "https://portal.example/dir/page" },
        { "h.setAttribute('href', 'five/')", "https://portal.example/dir/five/" },
        { "document.head.innerHTML = ''", "https://portal.example/dir/page" },
        { "document.body.innerHTML = '<div id=d><p><base href=six/></p></div>'", "https://portal.example/dir/six/" },
        { "keep = d; d.remove()", "https://portal.example/dir/page" },
        { "document.body.append(keep)", "https://portal.example/dir/six/" },
        { "d.firstChild.replaceChildren('text')", "https://portal.example/dir/page" },
        { "document.body.append('text'); document.body.title = 'x'", "https://portal.example/dir/page" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], *Value;

    LoadPage(Runtime, Context, "<!DOCTYPE html><html><head></head><body><p>text</p></body></html>", "https://portal.example/dir/page", true);
    Run(Context, "var keep, make = (id, href) => { const base = document.createElement('base'); base.id = id; base.setAttribute('href', href); return base; };"
                 "for (const id of ['b', 'h', 'd']) Object.defineProperty(globalThis, id, { configurable: true, get: () => document.getElementById(id) });");
    for (size_t Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), "(() => { %s; return document.baseURI; })()", Cases[Index].Change);
        Value = Query(Context, Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "after %s the base is %s", Cases[Index].Change, Value);
        free(Value);
    }
    Value = Query(Context, "(() => { let searches = 0; const search = document.querySelector; document.querySelector = function (s) { searches++; return search.call(this, s); };"
                           " for (let n = 0; n < 50; n++) { document.body.title = 'title ' + n; document.body.append('text'); document.baseURI; } return searches; })()");
    CHECK(atoi(Value) <= 1, "the page was searched %s times", Value);
    free(Value);
    Close(Runtime, Context);
}

/* An async script of a browser page holds up the load event only */
static void
TestAsyncScripts(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const struct { const char *Kind, *Result, *Before, *After; } Cases[] =
    {
        { "async", "{ status: 200, body: 'log.push(\"async\" + (document.currentScript === late))' }", "inline,defer,dcl", "inline,defer,dcl,asynctrue,loaded,load" },
        { "async defer", "{ status: 200, body: 'log.push(\"async\")' }", "inline,defer,dcl", "inline,defer,dcl,async,loaded,load" },
        { "async type=module", "{ status: 200, body: 'log.push(\"async\" + document.currentScript)' }", "inline,defer,dcl", "inline,defer,dcl,asyncnull,loaded,load" },
        { "async", "{ status: 404, body: 'log.push(\"async\")' }", "inline,defer,dcl", "inline,defer,dcl,error,load" },
        { "async nomodule", NULL, "inline,defer,dcl,load", NULL },
        { "async type=text/plain", NULL, "inline,defer,dcl,load", NULL },
    };

    for (size_t Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        JSRuntime *Runtime;
        JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
        char Code[1024], *Value;

        snprintf(Code, sizeof(Code), "<!DOCTYPE html><html><head><script>var log = []; document.addEventListener('DOMContentLoaded', () => log.push('dcl'));"
                 "addEventListener('load', () => log.push('load'))</script><script id=late %s src=/js/late-async.js onload=\"log.push('loaded')\" onerror=\"log.push('error')\"></script>"
                 "<script defer src=\"data:text/javascript,log.push('defer')\"></script></head><body><p>text</p><script>log.push('inline')</script></body></html>", Cases[Index].Kind);
        ScriptRequests = true;
        ScriptRequest = 0;
        LoadPage(Runtime, Context, Code, "https://portal.example/", true);
        ScriptRequests = false;
        CHECK((ScriptRequest != 0) == (Cases[Index].Result != NULL), "case %d: request %d", (int)Index, ScriptRequest);
        Value = Query(Context, "log.join()");
        CHECK(strcmp(Value, Cases[Index].Before) == 0, "case %d before the file is there: %s", (int)Index, Value);
        free(Value);
        if (Cases[Index].Result)
        {
            snprintf(Code, sizeof(Code), "__lntRequestDone(%d, %s)", ScriptRequest, Cases[Index].Result);
            Run(Context, Code);
            FireTimers(Runtime, Context);
            Value = Query(Context, "log.join()");
            CHECK(strcmp(Value, Cases[Index].After) == 0, "case %d with the file: %s", (int)Index, Value);
            free(Value);
        }
        Close(Runtime, Context);
    }
}

/* A page that is written in parts is the same as one that is written as a whole, whatever has changed. The page
   with the namespace of a picture is written as a whole. */
static void
TestPageParts(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><title>a &amp; b</title><style id=s>p { top: 1px }</style></head><body class='x'>"
        "<div id=a><p class=one title='\"q\"'>text &lt;b&gt;</p><img src=a.png><br><input id=i value=v><input type=checkbox id=c checked></div>"
        "<details id=d><summary>s</summary><p>inside</p><p>more</p></details><dialog id=g>dialog</dialog>"
        "<ul id=u><li>1</li><li>2<ul><li>3</li></ul></li></ul><noscript>plain</noscript><noscript><i>tag</i></noscript>"
        "<svg id=v><path d='M0 0'></path><g><circle r=1></circle></g></svg><textarea id=t>typed</textarea>"
        "<select id=l><option>1<option selected>2</select><!-- note --><a name=here>here</a><a href='/x'><i>link</i></a><script>1 < 2</script><template><p>in <img src=t.png></p></template><b id=b hidden></b></body></html>";
    static const char Code[] =
        "var seed = 7, random = n => (seed = (seed * 1103515245 + 12345) % 2147483648, Math.floor(seed / 65536) % n), away = [], made = 0;"
        "var root = document.documentElement, whole = () => { Object.defineProperty(root, 'namespaceURI', { configurable: true, value: 'svg' });"
        " try { return __lntSerialize(); } finally { delete root.namespaceURI; } };"
        "var all = () => [...document.body.querySelectorAll('*')], any = () => { const list = all(); return list[random(list.length)] || document.body; };"
        "var box = () => { const list = [document.body, ...document.body.querySelectorAll('div,p,li,ul,b,g,i,span,details,dialog')]; return list[random(list.length)]; };"
        "var fresh = () => { const el = document.createElement(['div', 'p', 'span', 'input', 'details', 'img'][random(6)]); el.id = 'n' + made++;"
        " if (!/input|img/.test(el.localName)) el.innerHTML = '<i>' + made + '</i> & <b class=k>x</b>'; return el; };"
        "var changes = ["
        " () => any().setAttribute(['title', 'class', 'id', 'hidden', 'style', 'data-x'][random(6)], ['', 'a', 'b \"c\" <d>', '&'][random(4)]),"
        " () => any().removeAttribute(['title', 'class', 'id', 'hidden', 'style', 'type'][random(6)]),"
        " () => { any().className = 'c' + random(4); }, () => any().classList.toggle('on'), () => { any().style.color = ['red', 'blue', ''][random(3)]; },"
        " () => { any().style.cssText = 'top: ' + random(9) + 'px'; }, () => { any().dataset.k = random(9); }, () => { box().textContent = 'new ' + random(9) + ' <'; },"
        " () => { box().innerHTML = '<p>in <b>' + random(9) + '</b><!--c--></p><input value=' + random(9) + '>'; }, () => box().append(fresh(), 'tail'),"
        " () => box().prepend(fresh()), () => any().before(fresh()), () => any().replaceWith(fresh()), () => { const el = any(); el.remove(); away.push(el); },"
        " () => { const el = away.pop(); if (el) { el.append && !/input|img|br/.test(el.localName) && el.append('while away'); const b = box(); if (!el.contains(b)) b.append(el); } },"
        " () => { const el = away.pop(), outer = document.createElement('div'); if (el) { outer.append(el); const inner = el.querySelector('*') || el; inner.title = 'moved';"
        "   if (random(2)) outer.append(inner); const b = box(); if (!outer.contains(b)) b.append(outer); } },"
        " () => { const el = any(), b = box(); if (!el.contains(b)) b.insertBefore(el, b.firstChild); },"
        " () => { for (const el of document.querySelectorAll('input')) if (random(2)) el.value = 'v\"' + random(9); },"
        " () => { for (const el of document.querySelectorAll('input')) if (random(2)) el.checked = !el.checked; },"
        " () => { const el = document.querySelector('input'); if (el) el.type = ['text', 'checkbox', 'radio', 'hidden'][random(4)]; },"
        " () => { const el = document.querySelector('details'); if (el) el.open = !el.open; },"
        " () => { const el = document.querySelector('dialog'); if (el) { if (el.open) el.close(); else if (random(2)) el.showModal(); else el.show(); } },"
        " () => { const el = document.getElementById('s'); if (el) el.sheet.insertRule('b { left: ' + random(9) + 'px }', 0); },"
        " () => { const el = document.getElementById('s'); if (el) el.textContent = 'i { left: ' + random(9) + 'px }'; },"
        " () => { const walk = document.createTreeWalker(document.body, 4), texts = []; while (walk.nextNode()) texts.push(walk.currentNode);"
        "   const text = texts[random(texts.length)]; if (text) { if (random(2)) text.data = 'data & ' + random(9); else text.appendData('+'); } },"
        " () => { location.hash = ['here', 'a', 'u', 'none', ''][random(5)]; }, () => { document.title = 'title ' + random(9); },"
        " () => { const el = document.querySelector('noscript'); if (el) el.textContent = 'none ' + random(9); }];"
        "var differs = () => { const parts = __lntSerialize(), full = whole(); if (parts === full) return ''; let at = 0; while (parts[at] === full[at]) at++;"
        " return parts.slice(Math.max(0, at - 60), at + 60) + ' <> ' + full.slice(Math.max(0, at - 60), at + 60); };"
        "var result = differs(), errors = 0;"
        "for (let step = 0; step < 600 && !result; step++) { const kinds = []; for (let n = random(3); n >= 0; n--) { const kind = random(changes.length);"
        " kinds.push(kind); try { changes[kind](); } catch (e) { errors++; if (errors === 1) globalThis.firstError = kind + ' ' + e; } } const found = differs();"
        " if (found) result = 'step ' + step + ' changes ' + kinds + ': ' + found; }";
    static const char Reads[] =
        "(() => { const list = document.createElement('div'); list.innerHTML = '<p><b>x</b></p>'.repeat(200); document.body.append(list); __lntSerialize();"
        " const proto = Object.getPrototypeOf(document.createTextNode('')), old = proto.toString; let count = 0;"
        " proto.toString = function () { count++; return old.call(this); };"
        " try { list.firstChild.title = 'one'; __lntSerialize(); return count < 60 ? 'few' : count; } finally { proto.toString = old; } })()";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, Code);
    Value = Query(Context, "result || (errors > 60 ? errors + ' errors, first ' + firstError : 'same')");
    CHECK(strcmp(Value, "same") == 0, "a page written in parts: %s", Value);
    free(Value);
    Value = Query(Context, Reads);
    CHECK(strcmp(Value, "few") == 0, "parts that did not change were written again: %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestPageSelectors(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head></head><body><form id=f><input id=c type=checkbox checked><input id=r1 type=radio name=r value=1 checked><input id=r2 type=radio name=r value=2>"
        "<input id=q required placeholder=p><input id=t value=x placeholder=p><textarea id=a placeholder=p></textarea><select id=s><option id=o1>1<option id=o2>2</select></form>"
        "<fieldset disabled id=d><legend><input id=l></legend><input id=i><legend><input id=m></legend></fieldset><fieldset id=e><input id=n type=radio name=z></fieldset>"
        "<progress id=p1></progress><progress id=p2 value=1></progress><dialog id=g open></dialog><details id=h></details><own-tag id=w></own-tag><p id=x dir=rtl><b id=y></b></p></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "ids('input:checked')", "c r1" },
        { "(__lntSerialize().match(/<input[^>]*>/g) || []).filter(t => / checked/.test(t)).map(t => / id=\"?(\\w+)/.exec(t)[1]).join()", "c,r1" },
        { "$('c').checked = false, $('r2').checked = true, ids('input:checked') + '|' + document.querySelector('[name=r]:checked').value", "r2|2" },
        { "[$('r1').checked, $('r2').checked, $('r1').defaultChecked, $('q').checked, 'checked' in $('t')].join()", "false,true,true,false,true" },
        { "$('f').reset(), ids('input:checked') + [$('c').checked, $('r1').checked, $('r2').checked]", "c r1true,true,false" },
        { "ids('option:checked')", "o1" },
        { "$('o2').selected = true, ids('option:checked')", "o2" },
        { "ids('input:disabled') + '|' + $('i').matches(':enabled') + $('l').matches(':enabled')", "i m|falsetrue" },
        { "$('t').disabled = true, $('t').matches(':disabled') + ids('#t:enabled')", "true" },
        { "ids(':focus') + ids(':focus-visible') + ids(':focus-within')", "" },
        { "$('q').focus(), [ids(':focus'), ids(':focus-visible'), ids('form:focus-within, fieldset:focus-within')].join()", "q,q,f" },
        { "ids(':target')", "x" },
        { "ids(':placeholder-shown')", "q a" },
        { "$('a').value = 'z', ids(':placeholder-shown')", "q" },
        { "ids('input:invalid, form:invalid, fieldset:invalid') + '|' + $('q').matches(':valid') + $('x').matches(':valid') + $('x').matches(':invalid')", "f q|falsefalsefalse" },
        { "$('q').value = 'v', ids('input:invalid, form:invalid')", "" },
        { "ids(':indeterminate')", "n p1" },
        { "$('c').indeterminate = true, ids('input:indeterminate')", "c n" },
        { "ids('dialog:open, details:open')", "g" },
        { "ids(':not(:defined)')", "w" },
        { "customElements.define('own-tag', class extends HTMLElement {}), ids(':not(:defined)')", "" },
        { "ids('b:dir(rtl)') + ids('b:dir(ltr)') + ids('form:dir(ltr)')", "yf" },
        { "ids(':modal') + ids(':popover-open') + ids(':fullscreen') + ids(':autofill') + ids(':-webkit-autofill') + ids(':user-invalid') + ids(':host') + ids(':state(x)')", "" },
        { "$('y').matches(':is(:target > b, :modal)') + '' + ($('y').closest(':target') === $('x'))", "truetrue" },
        { "reads(() => { for (let i = 0; i < 3; i++) { $('q').matches('input:focus'); $('q').closest('input:focus'); ids('input:focus'); } })", "1" },
        { "made(() => { for (let i = 0; i < 3; i++) $('q').matches('p, input'); }) <= 1", "true" },
        { "[1, 2, 3].map(i => { $('x').className = i === 2 ? 'k' : ''; return $('y').matches('.k b') + '' + $('y').matches(':not(.k) > b') + $('y').matches(':has(b.k) b') + "
          "$('y').matches('p:has(b):not(.k) b'); }).join()", "falsetruefalsetrue,truefalsefalsefalse,falsetruefalsetrue" },
        { "[0, 1].map(i => { $('y').className = i ? 'k' : ''; return $('y').matches('p:has(.k) b') + ids('p:has(.k) b'); }).join()", "false,truey" },
        { "[$('y'), $('x')].map(e => e.querySelectorAll(':scope > b').length).join()", "0,1" },
        { "['p, b:nothing', 'p, b:nothing', 'b:nothing', 'b:nothing'].map(s => { try { $('y').matches(s); return 'none'; } catch (e) { return e.name; } }).join()", "SyntaxError,SyntaxError,SyntaxError,SyntaxError" },
        { "['a,,b', ':nothing', ':dir', ':focus(x)'].map(s => { try { ids(s); return 'none'; } catch (e) { return e.name; } }).join()", "SyntaxError,SyntaxError,SyntaxError,SyntaxError" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/#x", true);
    Run(Context, "var $ = id => document.getElementById(id), ids = s => [...document.querySelectorAll(s)].map(e => e.id).join(' ');"
                 "var reads = run => { const real = __lntPseudos; let count = 0;"
                 "__lntPseudos = new Proxy(real, { get(o, k) { if (k === 'focus') count++; return o[k]; } });"
                 "try { run(); } finally { __lntPseudos = real; } return count; };"
                 "var made = run => { const real = document.createElement; let count = 0;"
                 "document.createElement = function (...a) { count++; return real.apply(this, a); };"
                 "try { run(); } finally { document.createElement = real; } return count; };");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestElementProperties(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head></head><body><form id=f name=ff action=/go><input id=t name=q value=v required maxlength=5><input id=c type=checkbox><input id=n type=number va"
        "lue=4 min=1 max=9 step=2><label id=lb for=t>L</label><label id=lc><b>x</b><input id=ic></label><select id=s name=s><option id=o1 value=1>One<optgroup id=og label=G disabl"
        "ed><option id=o2 value=2 label=Two>zwei<option id=o3 selected> three  x </optgroup></select><select id=m multiple><option selected>a<option>b<option selected>c</select><t"
        "extarea id=a name=a>tx</textarea><button id=b name=b value=go>B</button><fieldset id=fs name=fs><input id=fi name=fi></fieldset><output id=ou name=ou>5</output></form><in"
        "put id=out form=f name=out><table id=tb><caption id=cp>c</caption><thead><tr id=r0><th>h</th></tr></thead><tbody><tr id=r1><td>1</td><td id=d2>2</td></tr></tbody><tbody i"
        "d=tb2><tr id=r2><td>3</td></tr></tbody><tfoot><tr id=r3><td>f</td></tr></tfoot></table><a id=l href=\"https://u:p@Ex.com:81/p/q?x=1#h\" rel=\"noopener next\">link <b>t</b></a"
        "><a id=l0>none</a><details id=dt><summary id=sm>s</summary><p>in</p></details><dialog id=dg><p>d</p></dialog><video id=v poster=/p.png controls></video><progress id=p val"
        "ue=3 max=4></progress><meter id=me value=5 max=10></meter><datalist id=dl><option>k</datalist><ol id=ol reversed><li>1</ol><img id=im loading=lazy crossorigin></body></ht"
        "ml>";
    /* The expected values are those of Chromium 159 */
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "['HTMLFormElement','HTMLTableElement','HTMLTableRowElement','HTMLTableCellElement','HTMLTableSectionElement','HTMLFieldSetElement','HTMLDialogElement','HTMLDetailsElement"
          "','HTMLVideoElement','HTMLProgressElement','HTMLDataListElement','HTMLOutputElement','HTMLLegendElement'].filter((n, i) => !window[n].prototype.isPrototypeOf(document.cre"
          "ateElement('form table tr td tbody fieldset dialog details video progress datalist output legend'.split(' ')[i]))).join()",
          "" },
        { "HTMLFormElement.prototype.mine = 5, [$('f').mine, document.createElement('form').mine, $('f').cloneNode().mine, document.body.mine].join()",
          "5,5,5," },
        { "$('v') instanceof HTMLMediaElement && HTMLVideoElement.prototype instanceof HTMLMediaElement && new Audio() instanceof HTMLMediaElement",
          "true" },
        { "['action', 'method', 'target', 'elements', 'rows', 'open', 'value', 'checked'].filter(n => n in document.createElement('section')).join()",
          "" },
        { "Object.prototype.toString.call($('tb')) + $('f').constructor.name",
          "[object HTMLTableElement]HTMLFormElement" },
        { "[$('s').value, $('s').selectedIndex, $('s').length, $('s').type, $('m').type, $('s').options.length, $('s').options.selectedIndex].join()",
          "three x,2,3,select-one,select-multiple,3,2" },
        { "$('s').value = '1', [$('s').selectedIndex, $('o1').selected, $('o3').selected, $('o3').defaultSelected, $('s').selectedOptions[0].id].join()",
          "0,true,false,true,o1" },
        { "$('s').value = 'nothing', [JSON.stringify($('s').value), $('s').selectedIndex, $('o1').selected].join()",
          "\"\",-1,false" },
        { "$('s').selectedIndex = 1, [$('s').value, $('o2').selected, ids('#s :checked')].join()",
          "2,true,o2" },
        { "$('o3').selected = true, [$('s').selectedIndex, $('o2').selected].join()",
          "2,false" },
        { "[$('o1').text, $('o1').label, $('o2').text, $('o2').label, $('o3').text, $('o3').value, $('o3').index, $('o1').form.id, $('o1').disabled].join('|')",
          "One|One|zwei|Two|three x|three x|2|f|false" },
        { "[...$('m').selectedOptions].map(o => o.value).join() + $('m').selectedIndex + $('m').value",
          "a,c0a" },
        { "$('m').options[1].selected = true, [...$('m').options].map(o => o.selected).join()",
          "true,true,true" },
        { "(() => { const s = document.createElement('select'); s.add(new Option('T', 'v')); s.add(new Option('U', 'u', true, true), s.options[0]); s.options.add(new Option('W')); c"
          "onst r = [s.length, s.value, s.options[1].text, s.item(2).value]; s.remove(0); r.push(s.value, s.length); return r.join(); })()",
          "3,u,T,W,v,2" },
        { "[$('og').disabled, $('og').label, $('s').multiple, $('m').multiple, $('s').size, $('s').required].join()",
          "true,G,false,true,0,false" },
        { "$('f').reset(), [$('s').value, $('s').selectedIndex, [...$('m').options].map(o => o.selected)].join()",
          "three x,2,true,false,true" },
        { "[$('t').value, $('t').defaultValue, $('t').required, $('t').maxLength, $('t').minLength, $('t').min, $('t').pattern, $('t').multiple, $('t').accept].join('|')",
          "v|v|true|5|-1|||false|" },
        { "$('t').value = 'new', [$('t').value, $('t').getAttribute('value'), $('t').defaultValue].join()",
          "new,v,v" },
        { "$('t').setAttribute('value', 'attr'), [$('t').value, $('t').defaultValue].join()",
          "new,attr" },
        { "$('f').reset(), $('t').value",
          "attr" },
        { "(() => { const i = document.createElement('input'); i.setAttribute('value', 'x'); const a = i.value; i.value = null; const b = i.value; i.type = 'bogus'; return [a, JSON."
          "stringify(b), i.type].join(); })()",
          "x,\"\",text" },
        { "(() => { const i = document.createElement('input'); i.type = 'hidden'; i.value = 'h'; const c = document.createElement('input'); c.type = 'checkbox'; return [i.getAttribu"
          "te('value'), c.value].join(); })()",
          "h,on" },
        { "[$('n').valueAsNumber, ($('n').stepUp(), $('n').value), ($('n').valueAsNumber = 3, $('n').value), isNaN($('t').valueAsNumber)].join()",
          "4,5,3,true" },
        { "$('t').value = 'hello', $('t').setSelectionRange(1, 3), [$('t').selectionStart, $('t').selectionEnd, $('c').selectionStart].join()",
          "1,3," },
        { "$('t').setRangeText('XY'), [$('t').value, $('t').selectionStart, $('t').selectionEnd].join()",
          "hXYlo,1,3" },
        { "[$('c').indeterminate, $('t').files, $('t').list, $('t').form.id, $('out').form.id, $('fi').form.id].join()",
          "false,,,f,f,f" },
        { "[$('t').labels.length, $('t').labels[0].id, $('lb').control.id, $('lc').control.id, $('lb').form.id, $('lb').htmlFor].join()",
          "1,lb,t,ic,f,t" },
        { "[...$('f').elements].map(e => e.id).join()",
          "t,c,n,ic,s,m,a,b,fs,fi,ou,out" },
        { "[$('f').length, $('f').elements.q.id, $('f').elements.namedItem('a').id, $('f').elements[1].id, $('f').elements.item(99), $('fs').elements.length, $('fs').type, $('fs').d"
          "isabled].join()",
          "12,t,a,c,,1,fieldset,false" },
        { "[$('f').noValidate, $('f').autocomplete, $('f').method, $('f').enctype, document.createElement('form').elements.length].join()",
          "false,on,get,application/x-www-form-urlencoded,0" },
        { "[$('a').value, $('a').defaultValue, $('a').rows, $('a').cols, $('a').textLength, $('a').readOnly, $('a').maxLength, $('a').type].join()",
          "tx,tx,2,20,2,false,-1,textarea" },
        { "[$('b').value, $('b').form.id, $('b').type, $('ou').value, $('ou').type].join()",
          "go,f,submit,5,output" },
        { "[...$('tb').rows].map(r => r.id).join() + '|' + $('tb').tBodies.length + $('tb').tHead.tagName + $('tb').tFoot.tagName + $('tb').caption.id",
          "r0,r1,r2,r3|2THEADTFOOTcp" },
        { "[$('r1').rowIndex, $('r1').sectionRowIndex, $('r2').rowIndex, $('r2').sectionRowIndex, $('r3').rowIndex, $('r1').cells.length, $('d2').cellIndex, $('tb2').rows.length].jo"
          "in()",
          "1,0,2,0,3,2,1,1" },
        { "(() => { const t = document.createElement('table'), r = t.insertRow(); r.insertCell().textContent = 'b'; r.insertCell(0).textContent = 'a'; t.createTHead().insertRow(); t"
          ".createCaption(); t.insertRow(1).id = 'z'; return t.outerHTML; })()",
          "<table><caption></caption><thead><tr></tr></thead><tbody><tr id=\"z\"></tr><tr><td>a</td><td>b</td></tr></tbody></table>" },
        { "(() => { const t = document.createElement('table'); t.insertRow(); t.insertRow(); t.deleteRow(0); t.rows[0].insertCell(); t.rows[0].deleteCell(-1); return t.rows.length +"
          " t.innerHTML; })()",
          "1<tbody><tr></tr></tbody>" },
        { "[$('l').protocol, $('l').host, $('l').hostname, $('l').port, $('l').pathname, $('l').search, $('l').hash, $('l').origin, $('l').username].join(' ')",
          "https: ex.com:81 ex.com 81 /p/q ?x=1 #h https://ex.com:81 u" },
        { "$('l').hash = 'z', $('l').search = '', $('l').pathname = 'n', [$('l').href, $('l').text, String($('l')) === $('l').href].join()",
          "https://u:p@ex.com:81/n#z,link t,true" },
        { "[JSON.stringify($('l0').href), JSON.stringify(String($('l0'))), $('l0').protocol, JSON.stringify($('l0').hostname)].join()",
          "\"\",\"\",:,\"\"" },
        { "[$('l').relList.length, $('l').relList.contains('next'), $('l').relList[0], ($('l').relList.add('me'), $('l').rel)].join()",
          "2,true,noopener,noopener next me" },
        { "[document.createElement('link').relList.supports('stylesheet'), document.createElement('link').as, document.createElement('link').crossOrigin].join()",
          "true,," },
        { "[$('dt').open, ($('dt').open = true, $('dt').hasAttribute('open')), ($('dt').open = false, $('dt').hasAttribute('open'))].join()",
          "false,true,false" },
        { "$('sm').click(), $('dt').open",
          "true" },
        { "$('dg').showModal(), [$('dg').open, ids(':modal'), $('dg').matches(':modal')].join()",
          "true,dg,true" },
        { "(() => { try { $('dg').show(); return 'none'; } catch (e) { return e.name; } })()",
          "InvalidStateError" },
        { "$('dg').close('done'), [$('dg').open, $('dg').returnValue, ids(':modal')].join()",
          "false,done," },
        { "$('dg').show(), [$('dg').open, $('dg').matches(':modal'), ($('dg').close(), $('dg').returnValue)].join()",
          "true,false,done" },
        { "(() => { try { document.createElement('dialog').showModal(); return 'none'; } catch (e) { return e.name; } })()",
          "InvalidStateError" },
        { "(v => [v.paused, v.ended, v.currentTime, isNaN(v.duration), v.volume, v.muted, v.playbackRate, v.readyState, v.videoWidth, v.controls, v.loop, v.buffered.length, v.error,"
          " new URL(v.poster).pathname, v.preload !== undefined].join())($('v'))",
          "true,false,0,true,1,false,1,0,0,true,false,0,,/p.png,true" },
        { "(v => { v.muted = true; v.volume = 0.5; v.loop = true; let r; try { v.volume = 2; } catch (e) { r = e.name; } return [v.muted, v.volume, v.hasAttribute('loop'), v.hasAttr"
          "ibute('muted'), r, v.canPlayType('video/nothing') === '', typeof v.play, v.pause()].join(); })($('v'))",
          "true,0.5,true,false,IndexSizeError,true,function," },
        { "[$('p').value, $('p').max, $('p').position, $('me').value, $('me').max, $('me').min, document.createElement('progress').position].join()",
          "3,4,0.75,5,10,0,-1" },
        { "[$('dl').options.length, $('ol').reversed, $('im').loading, $('im').crossOrigin, document.createElement('img').loading, document.createElement('img').decoding].join()",
          "1,true,lazy,anonymous,auto,auto" },
        { "[document.createElement('script').noModule, 'noModule' in HTMLScriptElement.prototype, document.createElement('script').integrity === ''].join()",
          "false,true,true" },
        { "(d => [d.inputMode, d.ariaLabel, d.role, d.translate, d.enterKeyHint, (d.ariaExpanded = true, d.getAttribute('aria-expanded')), (d.ariaExpanded = null, d.hasAttribute('ar"
          "ia-expanded'))].join())(document.createElement('div'))",
          ",,,true,,true,false" },
        { "[$('tb').checkVisibility(), document.createElement('div').checkVisibility()].join()",
          "true,false" },
        { "(() => { class E extends HTMLElement { constructor() { super(); this.i = this.attachInternals(); } } customElements.define('int-e', E); const e = document.createElement('"
          "int-e'); e.i.states.add('on'); e.i.role = 'button'; let again; try { e.attachInternals(); } catch (x) { again = x.name; } return [e.matches(':state(on)'), e.matches(':sta"
          "te(off)'), e.hasAttribute('role'), e.i instanceof ElementInternals, again].join(); })()",
          "true,false,false,true,NotSupportedError" },
        { "(() => { const d = document.createElement('div'); d.innerHTML = '<p><a href=\"/x\">t</a></p><a href=\"/y\">u</a>'; const a = d.lastChild; return [d.innerHTML, a.outerHTML, ne"
          "w XMLSerializer().serializeToString(a).includes('<a'), a + '' === a.href].join('|'); })()",
          "<p><a href=\"/x\">t</a></p><a href=\"/y\">u</a>|<a href=\"/y\">u</a>|true|true" },
        { "(() => { const t = document.createElement('template'); t.innerHTML = '<a href=\"/x\">t</a>'; const h = document.createElement('div').attachShadow({ mode: 'open' }); h.inner"
          "HTML = '<a href=\"/z\">s</a>'; return t.innerHTML + h.innerHTML; })()",
          "<a href=\"/x\">t</a><a href=\"/z\">s</a>" },
        { "(() => { const d = document.createElement('div'); d.innerHTML = '<svg width=\"1\"><path d=\"M0\"></path></svg><b id=\"q\">x</b>'; const x = new XMLSerializer(); return x.serial"
          "izeToString(d.lastChild) + x.serializeToString(d.firstChild).slice(0, 45); })()",
          "<b xmlns=\"http://www.w3.org/1999/xhtml\" id=\"q\">x</b><svg xmlns=\"http://www.w3.org/2000/svg\" width" },
        { "['dt', 'sm', 'dg'].map(id => getComputedStyle($(id)).display).join()",
          "block,list-item,none" },
        { "$('dt').open = false, [$('dt').lastChild.checkVisibility(), $('sm').checkVisibility(), $('dg').checkVisibility(), ($('dt').open = true, $('dt').lastChild.checkVisibility("
          ")), ($('dg').show(), $('dg').checkVisibility()), getComputedStyle($('dg')).display, $('dg').close()].join()",
          "false,true,false,true,true,block," },
        { "(() => { const d = document.createElement('div'); d.innerHTML = '<form name=pf><input name=user value=1><input type=radio name=r value=a><input type=radio name=r value=b "
          "checked></form>'; document.body.append(d); const p = d.firstChild, out = [p.user.value, p[0].name, p.r.length, 'nothing' in p, p.nothing, p instanceof HTMLElement, p.elem"
          "ents.r.value]; p.elements.r.value = 'a'; out.push(p.elements[1].checked, p.elements[2].checked, p.elements.namedItem('r').value); d.remove(); return out.join(); })()",
          "1,user,2,false,,true,b,true,false,a" },
        { "(() => { const f = document.createElement('form'); f.innerHTML = '<input name=x value=d><input type=checkbox name=c><input type=checkbox name=e checked>'; f.x.value = 'ty"
          "ped'; f.c.checked = true; f.e.checked = false; const c = f.cloneNode(true), one = f.x.cloneNode(), out = [c.x.value, c.c.checked, c.e.checked, one.value]; f.reset(); out."
          "push(f.x.value, f.c.checked, f.e.checked); f.x.setAttribute('value', 'later'); f.c.setAttribute('checked', ''); out.push(f.x.value, f.c.checked); return out.join(); })()",
          "typed,true,false,typed,d,false,true,later,true" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, "var $ = id => document.getElementById(id), ids = s => [...document.querySelectorAll(s)].map(e => e.id).join(' ');");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Run(Context, "$('dt').open = false; $('dg').showModal()");
    Value = Query(Context, "[...new DOMParser().parseFromString(__lntSerialize(), 'text/html').querySelectorAll('[data-lnt-box]')]"
                           ".map(e => e.localName + ':' + e.getAttribute('data-lnt-box')).join() + document.querySelectorAll('[data-lnt-box]').length");
    CHECK(strcmp(Value, "details:block,summary:block,p:shut,dialog:modal0") == 0, "the drawn page marks its dialogs and details: %s", Value);
    free(Value);
    Run(Context, "$('dt').open = true; $('dg').close(); $('dg').show()");
    Value = Query(Context, "__lntSerialize().match(/data-lnt-box=.[a-z]+/g).map(t => t.slice(14)).join()");
    CHECK(strcmp(Value, "block,block,open") == 0, "the marks follow the page: %s", Value);
    free(Value);
    Value = Query(Context, "(() => { const watcher = new MutationObserver(() => {}); watcher.observe(document, { attributes: true, childList: true, subtree: true });"
                           " $('t').value = 'typed'; $('c').checked = true; const drawn = __lntSerialize();"
                           " const names = watcher.takeRecords().map(r => r.attributeName).join(); $('t').title = 'x';"
                           " return [drawn.includes('typed'), names, watcher.takeRecords().map(r => r.attributeName).join()].join('|'); })()");
    CHECK(strcmp(Value, "true||title") == 0, "a page sees how it is drawn: %s", Value);
    free(Value);
    Value = Query(Context, "(() => { const link = document.createElement('link'), style = document.createElement('style'); link.rel = 'stylesheet';"
                           " link.href = '/none.css'; let reads = 0; const get = Object.getOwnPropertyDescriptor(document, 'styleSheets').get;"
                           " Object.defineProperty(document, 'styleSheets', { configurable: true, get() { reads++; return reads < 9 ? get.call(this) : []; } });"
                           " document.head.append(link, style); const count = document.styleSheets.length; return [count, reads].join(); })()");
    CHECK(strcmp(Value, "1,1") == 0, "the style sheets of a page with a link are read again and again: %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestImportMaps(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><base href='https://portal.example/dir/'><script type='importmap'>{ \"imports\": {"
        "\"a\": \"https://cdn.example/a.js\", \"b/\": \"https://cdn.example/b/\", \"b/special\": \"https://cdn.example/s.js\","
        "\"./local.js\": \"//cdn.example/local.js\", \"https://old.example/x.js\": \"https://cdn.example/new.js\","
        "\"none\": null, \"wrong/\": \"https://cdn.example/wrong\", \"plain\": \"plain.js\", \"\": \"/empty.js\" },"
        "\"scopes\": { \"https://cdn.example/scoped/\": { \"a\": \"https://cdn.example/a2.js\" },"
        "\"https://cdn.example/scoped/deep/\": { \"a\": \"https://cdn.example/a3.js\" }, \"https://cdn.example/scoped/one.js\": { \"b/\": \"https://cdn.example/b1/\" } } }"
        "</script><script type='module'>import a from 'a'; window.first = a;</script></head>"
        "<body><script type='importmap'>{ \"imports\": { \"a\": \"https://cdn.example/late.js\", \"c\": \"https://cdn.example/c.js\" } }</script></body></html>";
    static const struct { const char *Name, *Expected; } Cases[] = {
        { "a", "/a.js" },
        { "c", "/c.js" },
        { "b/one.js", "/b/one.js" },
        { "b/special", "/s.js" },
        { "/dir/local.js", "/local.js" },
        { "https://portal.example/dir/x/../local.js", "/local.js" },
        { "https://old.example/x.js", "/new.js" },
        { "https://cdn.example/direct.js", "/direct.js" },
        { "https://cdn.example/scoped/one.js", "/a2.js /b1/two.js" },
        { "https://cdn.example/scoped/two.js", "/a2.js /b/two.js" },
        { "https://cdn.example/scoped/deep/one.js", "/a3.js /b/two.js" },
        { "b/../../up.js", "TypeError" },
        { "none", "TypeError" },
        { "wrong/a", "TypeError" },
        { "plain", "TypeError" },
        { "b", "TypeError" },
        { "", "TypeError" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    CHECK(Reports == 0, "%d script errors on the import map page", Reports);
    Value = Query(Context, "String(window.first)");
    CHECK(strcmp(Value, "/a.js") == 0, "a module of the page imported %s", Value);
    free(Value);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), "var out = ''; import('%s').then(m => out = m.default, e => out = e.name);", Cases[Index].Name);
        Run(Context, Code);
        Drain(Runtime);
        Value = Query(Context, "out");
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "'%s' was imported as %s", Cases[Index].Name, Value);
        free(Value);
    }
    Run(Context, "var out = ''; import('a').then(m => { out = m.find('c') + ' ' + m.find('./n.js'); try { m.find('bare'); } catch (e) { out += ' ' + e.name; } });");
    Drain(Runtime);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "https://cdn.example/c.js https://cdn.example/n.js TypeError") == 0, "import.meta.resolve gave %s", Value);
    free(Value);
    Value = Query(Context, "['classic', 'module', 'importmap', 'other'].map(t => HTMLScriptElement.supports(t)).join()");
    CHECK(strcmp(Value, "true,true,true,false") == 0, "supported script types: %s", Value);
    free(Value);
    Run(Context, "var add = text => { const s = document.createElement('script'); s.type = 'importmap'; s.textContent = text; document.head.appendChild(s); };"
                 "add('{\"imports\":{\"d\":\"https://cdn.example/d.js\"}}'); import('d').then(m => out = m.default, e => out = e.name);");
    Drain(Runtime);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "/d.js") == 0, "an inserted import map gave %s", Value);
    free(Value);
    CHECK(Reports == 0, "%d errors before the broken import map", Reports);
    Run(Context, "add('{ broken');");
    CHECK(Reports == 1, "%d errors were reported for a broken import map", Reports);
    Close(Runtime, Context);
}

static void
TestSheetLinks(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><link rel='stylesheet' data-href='/theme.css'><link rel='stylesheet' href=''>"
        "<link rel='stylesheet' href='/page.css'></head><body><p id='text'>Text</p></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    Value = Query(Context, "getComputedStyle(document.getElementById('text')).display");
    CHECK(strcmp(Value, "block") == 0, "a paragraph is displayed as %s", Value);
    free(Value);
    CHECK(strcmp(Loads, "+https://portal.example/page.css ~/page.css =https://portal.example/page.css ") == 0, "the page loaded %s", Loads);
    Close(Runtime, Context);
}

static void
TestLoadsAhead(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><base href='https://portal.example/js/'><link rel='modulepreload' href='base.js'>"
        "<link rel='modulepreload' href='async.js'><script type='module' async src='async.js'></script>"
        "<link rel='preload' href='/font.woff2'><link rel='stylesheet' href='/a.css'><link rel='stylesheet' data-href='/theme.css'>"
        "<link rel='stylesheet' href=''><link rel='stylesheet' href='data:text/css,p{}'><script>window.ran = [];</script>"
        "<script src='run.js?1'></script><link rel='stylesheet' href='//cdn.example/b.css'><link rel='stylesheet' href='/a.css'>"
        "<script type='module' src='lib.js'></script><script nomodule src='old.js'></script></head><body><p>Text</p></body></html>";
    static const char Expected[] =
        "+https://portal.example/a.css +https://cdn.example/b.css +https://portal.example/js/run.js?1 +https://portal.example/js/lib.js "
        "+https://portal.example/js/base.js =https://portal.example/js/run.js?1 ";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    ScriptRequests = true;
    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    ScriptRequests = false;
    CHECK(strncmp(Loads, Expected, sizeof(Expected) - 1) == 0, "the page loaded %s", Loads);
    Close(Runtime, Context);

    Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    LoadPage(Runtime, Context, "<!DOCTYPE html><html><head><style>p{}</style><script>window.ran = [];</script></head><body></body></html>",
             "https://portal.example/start", true);
    CHECK(!Loads[0], "a page without files loaded %s", Loads);
    Close(Runtime, Context);
}

static void
TestImportsAhead(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><script type='importmap'>{ \"imports\": { \"two\": \"https://cdn.example/two.js\" } }</script></head><body></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    Loads[0] = 0;
    Run(Context, "var out = ''; import('https://cdn.example/many.js').then(m => out = m.default, e => out = e.message);");
    Drain(Runtime);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "Failed to resolve module specifier \"nowhere\"") == 0, "a module with an unknown import gave %s", Value);
    free(Value);
    CHECK(strcmp(Loads, "+https://cdn.example/many.js =https://cdn.example/many.js +https://cdn.example/one.js +https://cdn.example/two.js "
                        "+https://cdn.example/three.js +https://cdn.example/four.js =https://cdn.example/one.js =https://cdn.example/two.js "
                        "=https://cdn.example/three.js ") == 0, "the imports of a module loaded %s", Loads);
    Loads[0] = 0;
    Run(Context, "import('https://cdn.example/lazy.js').then(m => m.default).then(text => out = text, e => out = e.message);");
    Drain(Runtime);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "/a1.js,/two.js,/a2.js") == 0, "three calls of import() gave %s", Value);
    free(Value);
    CHECK(strcmp(Loads, "+https://cdn.example/lazy.js =https://cdn.example/lazy.js +https://cdn.example/a1.js +https://cdn.example/two.js "
                        "+https://cdn.example/a2.js =https://cdn.example/a1.js =https://cdn.example/a2.js ") == 0, "three calls of import() loaded %s", Loads);
    Run(Context, "out = ''; import('nowhere').catch(e => { out = e.name; }); import('two').then(m => out += m.default);");
    Drain(Runtime);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "TypeError/two.js") == 0, "an unknown and a known import() gave %s", Value);
    free(Value);
    Run(Context, "out = ''; addEventListener('unhandledrejection', e => { out += e.reason.name + '|'; });"
                 "import('nowhere').catch(() => {}); import('nowhere');");
    Drain(Runtime);
    FireTimers(Runtime, Context);
    Value = Query(Context, "out");
    CHECK(strcmp(Value, "TypeError|") == 0, "two failed calls of import(), one of them with a handler, told the page %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestDataScripts(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><head><script>var seen = [], add = src => { const s = document.createElement('script'); s.onload = () => seen.push('load');"
        "s.onerror = () => seen.push('error'); s.src = src; document.head.appendChild(s); };</script>"
        "<script src=\"data:text/javascript,seen.push('plain%20%C3%A9')\"></script>"
        "<script src='data:application/x-javascript; charset=utf-8;base64,c2Vlbi5wdXNoKCJiNjQgw6kiKQ=='></script>"
        "<script src='data:text/javascript;base64,c2Vlbi5wdXNoKCJjdXQiKQ'></script>"
        "<script src='data:text/javascript;charset=iso-8859-1,seen.push(\"%E9\")'></script>"
        "<script src='data:,seen.push(\"bare%23\")%3B#seen.push(1)'></script>"
        "<script src='data:text/javascript;base64,!'></script>"
        "<script type=module>import v from \"data:text/javascript,export default 'module'\"; seen.push(v);</script>"
        "<script defer src='data:text/javascript,seen.push(\"defer\")'></script></head><body><script>seen.push('body')</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Value = Query(Context, "seen.join('|')");
    CHECK(strcmp(Value, "plain \xc3\xa9|b64 \xc3\xa9|cut|\xc3\xa9|bare#|body|module|defer") == 0, "scripts with data addresses ran as: %s", Value);
    free(Value);
    CHECK(Reports == 1, "%d errors were reported for one broken address", Reports);
    Run(Context, "seen = []; add(\"data:text/javascript,seen.push('late')\"); seen.push('after');");
    FireTimers(Runtime, Context);
    FireTimers(Runtime, Context);
    Value = Query(Context, "seen.join('|')");
    CHECK(strcmp(Value, "after|late|load") == 0, "an inserted script with a data address ran as: %s", Value);
    free(Value);
    Run(Context, "seen = []; add('data:text/javascript;base64,!');");
    FireTimers(Runtime, Context);
    FireTimers(Runtime, Context);
    Value = Query(Context, "seen.join('|')");
    CHECK(strcmp(Value, "error") == 0, "a broken data address gave: %s", Value);
    free(Value);
    Run(Context, "seen = []; (async () => { const r = await fetch('data:image/x;base64,AP8='); seen.push(r.status, r.headers.get('content-type'), new Uint8Array(await r.arrayBuffer()));"
                 "seen.push(await (await fetch('data:,a%20%C3%A9')).text()); seen.push((await fetch('data:x').catch(e => e)).name); })();");
    Drain(Runtime);
    Value = Query(Context, "seen.join('|')");
    CHECK(strcmp(Value, "200|image/x|0,255|a \xc3\xa9|TypeError") == 0, "fetch of data addresses gave: %s", Value);
    free(Value);
    Close(Runtime, Context);
}

static void
TestScriptEvents(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<html><head><script>var seen = [], ran = []; window.addEventListener('load', () => seen.push('window'));</script>"
        "<script src='https://portal.example/js/run.js?1' onload=\"seen.push('load' + ran)\"></script>"
        "<script src='https://portal.example/none.js' onload=\"seen.push('wrong')\" onerror=\"seen.push('error')\"></script>"
        "<script src='https://portal.example/js/run.js?throw' onload=\"seen.push('thrown')\"></script>"
        "<script onload=\"seen.push('inline')\">seen.push('text')</script>"
        "<script defer src='https://portal.example/js/run.js?2' onload=\"seen.push('defer' + ran)\"></script>"
        "<script type=module src='https://portal.example/js/run.js?3' onload=\"seen.push('module' + ran)\"></script>"
        "<script type=module src='https://portal.example/js/broken.js' onload=\"seen.push('wrong')\" onerror=\"seen.push('unresolved')\"></script>"
        "</head><body><script>seen.push('body')</script></body></html>";
    static const struct { const char *Type, *Result, *Expected; } Cases[] = {
        { "", "{ status: 200, body: 'ran.push(5)' }", "after|load5" },
        { "module", "{ status: 200, body: 'ran.push(6)' }", "after|load6" },
        { "", "{ status: 404, body: 'ran.push(7)' }", "after|error" },
        { "module", "null", "after|error" },
        { "module", "{ status: 200, body: 'import \"nowhere\"' }", "after|error" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[512], *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "https://portal.example/start", true);
    Value = Query(Context, "seen.join('|')");
    CHECK(strcmp(Value, "load1|error|thrown|text|body|defer1,2|module1,2,3|unresolved|window") == 0, "events of the scripts of the page: %s", Value);
    free(Value);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        ScriptRequests = true;
        ScriptRequest = 0;
        snprintf(Code, sizeof(Code), "seen = []; ran = []; { const s = document.createElement('script'); s.type = '%s'; s.onload = () => seen.push('load' + ran);"
                 "s.onerror = () => seen.push('error'); s.src = '/js/%u.js'; document.head.appendChild(s); seen.push('after'); }", Cases[Index].Type, (unsigned)Index);
        Run(Context, Code);
        ScriptRequests = false;
        CHECK(ScriptRequest != 0, "the inserted script %u was not asked for in the background", (unsigned)Index);
        snprintf(Code, sizeof(Code), "__lntRequestDone(%d, %s)", ScriptRequest, Cases[Index].Result);
        Run(Context, Code);
        FireTimers(Runtime, Context);
        FireTimers(Runtime, Context);
        Value = Query(Context, "seen.join('|')");
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "events of an inserted script '%s' with %s: %s", Cases[Index].Type, Cases[Index].Result, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestInterfaceNames(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head><style>p { color: red }</style></head><body><p class=a style='top:0'>x<!--c--><b>y</b></p>"
                               "<slot></slot><video></video></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "document.createTextNode('') instanceof CharacterData && document.createComment('') instanceof CharacterData", "true" },
        { "document.body instanceof CharacterData", "false" },
        { "CDATASection.prototype instanceof Text && ProcessingInstruction.prototype instanceof CharacterData", "true" },
        { "p.getAttributeNode('class') instanceof Attr && p.attributes instanceof NamedNodeMap", "true" },
        { "p.classList instanceof DOMTokenList && document.doctype instanceof DocumentType", "true" },
        { "(() => { const seen = [], see = e => { seen.push(e.type, e.message, e.error.name); e.preventDefault(); }; addEventListener('error', see);"
          " reportError(new RangeError('far')); removeEventListener('error', see); return seen.join(); })()", "error,Uncaught RangeError: far,RangeError" },
        { "p.dataset instanceof DOMStringMap && (p.dataset.oneTwo = 3, p.getAttribute('data-one-two'))", "3" },
        { "(() => { 'use strict'; const seen = [], A = class extends HTMLElement { attributeChangedCallback(n) { seen.push(n); } }; A.observedAttributes = ['a'];"
          " customElements.define('own-a', A); const e = document.createElement('own-a'); e.setAttribute('a', 1); e.setAttribute('b', 1); return seen.join(); })()", "a" },
        { "p.style instanceof CSSStyleDeclaration && document.createRange() instanceof Range", "true" },
        { "sheet instanceof CSSStyleSheet && sheet instanceof StyleSheet && sheet.cssRules[0] instanceof CSSRule", "true" },
        { "document.body.children instanceof HTMLCollection && document.body instanceof HTMLCollection === false", "true" },
        { "customElements instanceof CustomElementRegistry && document.querySelector('slot') instanceof HTMLSlotElement", "true" },
        { "document.querySelector('video') instanceof HTMLMediaElement && p instanceof HTMLMediaElement === false", "true" },
        { "getSelection() instanceof Selection && window instanceof Window && window instanceof Object", "true" },
        { "Window.prototype.shared = 5, window.shared", "5" },
        { "(() => { let n = 0; const count = () => n++, W = Window.prototype; W.addEventListener.call(window, 'x', count); W.dispatchEvent.call(window, new Event('x'));"
          " W.removeEventListener.call(window, 'x', count); window.dispatchEvent(new Event('x')); return n; })()", "1" },
        { "p.getBoundingClientRect() instanceof DOMRect && new DOMRect(1, 2, -3, 4) instanceof DOMRectReadOnly", "true" },
        { "(r => [r.left, r.right, r.top, r.bottom, JSON.stringify(r)].join())(new DOMRect(1, 2, -3, 4))",
          "-2,1,2,6,{\"x\":1,\"y\":2,\"width\":-3,\"height\":4,\"top\":2,\"right\":1,\"bottom\":6,\"left\":-2}" },
        { "new MouseEvent('click') instanceof UIEvent && new KeyboardEvent('keydown') instanceof UIEvent && new UIEvent('x', { detail: 3 }).detail", "3" },
        { "new Event('x') instanceof UIEvent", "false" },
        { "[NodeFilter.SHOW_ALL, NodeFilter.SHOW_TEXT, NodeFilter.SHOW_COMMENT, NodeFilter.FILTER_REJECT].join()", "4294967295,4,128,2" },
        { "['Attr', 'CharacterData', 'Range', 'DOMTokenList', 'CSSRule', 'Window'].map(n => window[n].name).join()", "Attr,CharacterData,Range,DOMTokenList,CSSRule,Window" },
        { "['Selection', 'Window', 'CDATASection'].map(n => { try { new window[n](); return 'made'; } catch (e) { return e.name; } }).join()", "TypeError,TypeError,TypeError" },
        { "['WebSocket', 'Worker', 'indexedDB', 'MediaSource', 'WebAssembly'].map(n => typeof window[n]).join()", "undefined,undefined,undefined,undefined,undefined" },
        { "names(document.createTreeWalker(p, NodeFilter.SHOW_ALL), 'nextNode')", "#text #comment B #text" },
        { "names(document.createTreeWalker(p, NodeFilter.SHOW_TEXT), 'nextNode')", "#text #text" },
        { "names(document.createTreeWalker(p, NodeFilter.SHOW_ALL, n => n.nodeName === 'B' ? NodeFilter.FILTER_REJECT : NodeFilter.FILTER_ACCEPT), 'nextNode')", "#text #comment" },
        { "names(document.createTreeWalker(p, NodeFilter.SHOW_ALL, { acceptNode: n => n.nodeName === 'B' ? 3 : 1 }), 'nextNode')", "#text #comment #text" },
        { "(w => { w.currentNode = p.lastChild.firstChild; return names(w, 'previousNode'); })(document.createTreeWalker(p, NodeFilter.SHOW_ALL))", "B #comment #text P" },
        { "(w => [w.firstChild().nodeName, w.nextSibling().nodeName, w.nextSibling().nodeName, w.nextSibling(), w.previousSibling().nodeName, w.parentNode().nodeName,"
          " w.parentNode(), w.lastChild().nodeName, w.currentNode.nodeName].join())(document.createTreeWalker(p, NodeFilter.SHOW_ALL))", "#text,#comment,B,,#comment,P,,B,B" },
        { "(w => [w.firstChild().data, w.nextSibling().data, w.nextSibling()].join())(document.createTreeWalker(p, NodeFilter.SHOW_TEXT))", "x,y," },
        { "(i => names(i, 'nextNode') + '|' + names(i, 'previousNode'))(document.createNodeIterator(p, NodeFilter.SHOW_ALL))", "P #text #comment B #text|#text B #comment #text P" },
        { "document.createTreeWalker(p) instanceof TreeWalker && document.createNodeIterator(p) instanceof NodeIterator", "true" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, "var p = document.querySelector('p'), sheet = document.querySelector('style').sheet;"
                 "var names = (walker, step) => { var list = [], node; while ((node = walker[step]())) list.push(node.nodeName); return list.join(' '); };");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestRanges(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><body><div id=l><a id=a><i id=i></i></a><b id=b></b><u id=n></u><s id=s></s></div><p id=t>one<em id=e>two</em>three</p><script>"
        "var testBoxes = {}, testTexts = {}, $ = id => document.getElementById(id);"
        "var idOf = id => __lntSerialize().split('\" id=\"' + id + '\"')[0].split('\"').pop();"
        "var place = (id, x, y, w, h) => { testBoxes[idOf(id)] = [x, y, w, h, 0, 0, false, false, '', 16, '', true, [], w, h, 0, 0, 0, 0, 0, 0]; };"
        "var l = $('l'), a = $('a'), i = $('i'), b = $('b'), n = $('n'), s = $('s'), t = $('t');"
        "var show = f => { const r = document.createRange(); try { f(r); } catch (e) { return e.name; } const q = r.getBoundingClientRect();"
        " return [q.x, q.y, q.width, q.height] + '/' + r.getClientRects().length + '/' + [r.startContainer, r.endContainer].map(c => c.id || c.nodeName)"
        " + '/' + r.startOffset + ',' + r.endOffset + '/' + r.collapsed; };"
        "</script></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "show(r => 0)", "0,0,0,0/0/#document,#document/0,0/true" },
        { "show(r => r.selectNodeContents(l))", "10,20,138,30/3/l,l/0,4/false" },
        { "show(r => { r.selectNodeContents(l); r.setEndBefore(s); })", "10,20,120,30/2/l,l/0,3/false" },
        { "show(r => r.selectNode(b))", "80,30,50,20/1/l,l/1,2/false" },
        { "show(r => { r.selectNodeContents(l); r.setStartAfter(a); })", "80,20,68,30/2/l,l/1,4/false" },
        { "show(r => { r.selectNodeContents(l); r.setEndBefore(a); })", "0,0,0,0/0/l,l/0,0/true" },
        { "show(r => { r.selectNodeContents(l); r.setStartBefore(b); r.setEndAfter(b); })", "80,30,50,20/1/l,l/1,2/false" },
        { "show(r => { r.selectNodeContents(b); r.setStartBefore(s); })", "0,0,0,0/0/l,l/3,3/true" },
        { "show(r => { r.selectNodeContents(s); r.setEndBefore(b); })", "0,0,0,0/0/l,l/1,1/true" },
        { "show(r => r.selectNode(n))", "0,0,0,0/0/l,l/2,3/false" },
        { "show(r => { r.setStartBefore(i); r.setEndAfter(b); })", "15,25,115,25/2/a,l/0,2/false" },
        { "show(r => r.selectNodeContents(t))", "0,100,110,20/3/t,t/0,3/false" },
        { "show(r => { r.selectNodeContents(t); r.setEndBefore(t.lastChild); })", "0,100,60,20/2/t,t/0,2/false" },
        { "show(r => r.selectNode(t.lastChild))", "60,100,50,20/1/t,t/2,3/false" },
        { "show(r => r.selectNodeContents(t.firstChild))", "0,100,30,20/1/#text,#text/0,3/false" },
        { "show(r => r.selectNode(document.createElement('p')))", "InvalidNodeTypeError" },
        { "(() => { const r = document.createRange(); r.selectNode(b); const c = r.cloneRange(); r.selectNode(s);"
          " return [c.getBoundingClientRect().x, r.getBoundingClientRect().x, c.getBoundingClientRect() instanceof DOMRect].join(); })()", "80,140,true" },
        { "(() => { const r = document.createRange(); r.selectNode(b); const f = r.createContextualFragment('<p>x</p>y');"
          " return [f.childNodes.length, r.startContainer.id, r.startOffset].join(); })()", "2,l,1" },
        { "(() => { const r = document.createRange(); r.selectNode(n); r.deleteContents(); return l.innerHTML.includes('<u'); })()", "false" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, "place('l', 10, 20, 200, 40); place('a', 10, 20, 60, 30); place('i', 15, 25, 90, 10); place('b', 80, 30, 50, 20); place('s', 140, 20, 8, 16);"
                 "place('t', 0, 100, 640, 20); place('e', 30, 100, 30, 20); testTexts[idOf('t')] = [['', 0, 100, 30, 20], [idOf('e'), 60, 100, 50, 20]];");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestDocumentMembers(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html dir=rtl><head><script>var early = document.scripts.length;</script></head><body><form id=f name=login></form>"
        "<img id=i name=logo src=a.png><a id=l href=/x>1</a><a id=n name=top>2</a><embed id=e><map><area id=r href=/y></map>"
        "<input id=c name=pick><input id=d name=pick><p id=pick>3</p><script>1</script></body></html>";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "early + ' ' + document.scripts.length + ' ' + (document.scripts[1] instanceof HTMLScriptElement)", "1 2 true" },
        { "ids(document.images) + '|' + ids(document.links) + '|' + ids(document.anchors) + '|' + ids(document.embeds) + '|' + ids(document.plugins)", "i|l r|n|e|e" },
        { "[document.forms.login === f, document.forms['f'] === f, document.images.namedItem('logo') === i, document.links.item(1) === r,"
          " document.links.item(9), document.images.namedItem('none')].join()", "true,true,true,true,," },
        { "Object.keys(document.forms).join() + '|' + (document.images instanceof HTMLCollection)", "0|true" },
        { "document.body.appendChild(document.createElement('img')); document.images.length", "2" },
        { "ids(document.getElementsByName('pick'))", "c d" },
        { "[document.characterSet, document.charset, document.inputEncoding, document.contentType].join()", "UTF-8,UTF-8,UTF-8,text/html" },
        { "[document.documentURI, document.domain, document.referrer].join()", "http://test/,test," },
        { "document.scrollingElement === document.documentElement", "true" },
        { "[document.dir, (document.dir = 'ltr', document.documentElement.getAttribute('dir'))].join()", "rtl,ltr" },
        { "document.hasFocus() + ' ' + /^\\d\\d\\/\\d\\d\\/\\d{4} \\d\\d:\\d\\d:\\d\\d$/.test(document.lastModified)", "true true" },
        { "document.fullscreenEnabled + ' ' + document.fullscreenElement + ' ' + typeof document.elementFromPoint", "false null function" },
        { "(() => { const other = new DOMParser().parseFromString('<p id=z>4</p>', 'text/html'), z = other.getElementById('z');"
          " return document.adoptNode(z) === z && z.ownerDocument === document && z.parentNode === null && other.getElementById('z') === null; })()", "true" },
        { "document instanceof HTMLDocument && document instanceof Document && document.body instanceof HTMLDocument === false", "true" },
        { "(e => [e.localName, e.tagName, e.outerHTML, e instanceof HTMLScriptElement].join())(document.createElement('SCRIPT'))", "script,SCRIPT,<script></script>,true" },
        { "(() => { const s = document.createElement('SCRIPT'); s.textContent = 'window.capital = 1'; document.head.appendChild(s); return window.capital; })()", "1" },
        { "[window.origin, window.isSecureContext, window.crossOriginIsolated].join()", "http://test,false,false" },
        { "['HTMLParagraphElement', 'HTMLHeadElement', 'HTMLTableCellElement', 'HTMLHeadingElement'].map(n => [pick, document.head,"
          " document.createElement('th'), document.createElement('h3')].map(e => +(e instanceof window[n])).join('')).join()", "1000,0100,0010,0001" },
        { "(e => [e instanceof UIEvent, e.deltaY, e.deltaMode].join())(new WheelEvent('wheel', { deltaY: 5 }))", "true,5,0" },
        { "(e => [e instanceof Event, e.loaded, e.total, e.lengthComputable].join())(new ProgressEvent('progress', { loaded: 2, total: 3 }))", "true,2,3,false" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "http://test/", true);
    Run(Context, "var ids = list => [...list].map(e => e.id).join(' ');");
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestBinaryBodies(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head><script>1</script></head><body></body></html>";
    static const char Setup[] =
        "var url = 'https://portal.example/binary', out = '', show = b => [...new Uint8Array(b)].join(' '), say = p => { out = ''; Promise.resolve(p).then(v => out = String(v), e => out = 'failed ' + e); };"
        "var xhr = (type, body, header) => { const x = new XMLHttpRequest(); x.responseType = type; x.open('POST', url); if (header) x.setRequestHeader('Content-Type', header);"
        " return new Promise(ok => { x.onload = () => ok(x); x.send(body); }); };";
    static const struct { const char *Code, *Sent, *Expected; } Requests[] = {
        { "fetch(url).then(r => r.arrayBuffer()).then(show)", "GET||text ", "0 255 254 65" },
        { "fetch(url).then(r => r.bytes()).then(b => (b instanceof Uint8Array) + ' ' + show(b))", "GET||text ", "true 0 255 254 65" },
        { "fetch(url).then(r => r.blob()).then(b => b.arrayBuffer().then(a => b.size + ' ' + b.type + ' ' + show(a)))", "GET||text ", "4 image/png 0 255 254 65" },
        { "fetch(url).then(r => r.clone().text().then(t => t.length + ' ' + t.endsWith('A')))", "GET||text ", "4 true" },
        { "fetch(url, { method: 'POST', body: new Uint8Array([0, 200, 13]) }).then(r => r.status)", "POST||bytes 00 c8 0d", "200" },
        { "fetch(url, { method: 'POST', body: new Uint8Array([9, 0, 200, 9]).subarray(1, 3) }).then(r => r.status)", "POST||bytes 00 c8", "200" },
        { "fetch(url, { method: 'POST', body: new Uint16Array([0x1ff]).buffer }).then(r => r.status)", "POST||bytes ff 01", "200" },
        { "fetch(url, { method: 'POST', body: new Blob([new Uint8Array([255]), 'a'], { type: 'image/gif' }) }).then(r => r.status)", "POST|content-type: image/gif|bytes ff 61", "200" },
        { "fetch(url, { method: 'POST', body: 'text' }).then(r => r.status)", "POST|content-type: text/plain;charset=UTF-8|text text", "200" },
        { "xhr('arraybuffer').then(x => show(x.response) + ' ' + (x.response === x.response))", "POST||text ", "0 255 254 65 true" },
        { "xhr('blob').then(x => x.response.arrayBuffer().then(a => x.response.type + ' ' + show(a)))", "POST||text ", "image/png 0 255 254 65" },
        { "xhr('json').then(x => x.response)", "POST||text ", "null" },
        { "xhr('', new Uint8Array([0, 200])).then(x => x.status)", "POST||bytes 00 c8", "200" },
        { "xhr('', new Uint8Array([7]).buffer, 'a/b').then(x => x.status)", "POST|Content-Type: a/b|bytes 07", "200" },
        { "xhr('', new URLSearchParams({ a: 'b c' })).then(x => x.status)", "POST|Content-Type: application/x-www-form-urlencoded;charset=UTF-8|text a=b+c", "200" },
        { "xhr('', 'text').then(x => x.status)", "POST|Content-Type: text/plain;charset=UTF-8|text text", "200" },
    };
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "(d => d.decode(new Uint8Array([0xe2, 0x82]), { stream: true }) + '|' + d.decode(new Uint8Array([0xac, 0x41]), { stream: true }) + '|' + d.decode())(new TextDecoder())", "|\xe2\x82\xac" "A|" },
        { "(d => d.decode(new Uint8Array([0xf0, 0x9f]), { stream: true }).length + ' ' + (d.decode().length > 0))(new TextDecoder())", "0 true" },
        { "new TextDecoder().decode(new Uint8Array([0x41, 0xff, 0x42])) === 'A\\ufffdB'", "true" },
        { "(() => { try { return new TextDecoder('utf-8', { fatal: true }).decode(new Uint8Array([0xff])); } catch (e) { return e.name; } })()", "TypeError" },
        { "(() => { try { return new TextDecoder('none'); } catch (e) { return e.name; } })()", "RangeError" },
        { "new TextDecoder().decode(new Uint8Array([0xef, 0xbb, 0xbf, 0x41])).length + ' ' + new TextDecoder('utf8', { ignoreBOM: true }).decode(new Uint8Array([0xef, 0xbb, 0xbf, 0x41])).length", "1 2" },
        { "new TextDecoder().decode(new Uint8Array(300000).fill(65)).length", "300000" },
        { "new TextDecoder().decode(new Uint8Array([9, 65, 66, 9]).subarray(1, 3)) + new TextDecoder().decode(new DataView(new Uint8Array([67]).buffer))", "ABC" },
        { "new TextDecoder('utf-16le').decode(new Uint8Array([0x41, 0, 0x42, 0])) + new TextDecoder('latin1').decode(new Uint8Array([0x43])) + (new TextDecoder('ascii').decode(new Uint8Array([0x80])) === '\\u20ac')", "ABCtrue" },
        { "[new TextDecoder().encoding, new TextDecoder('Latin1').encoding, new TextEncoder().encoding].join()", "utf-8,windows-1252,utf-8" },
        { "show(new TextEncoder().encode('a\\u20ac\\ud800'))", "97 226 130 172 239 191 189" },
        { "(b => JSON.stringify(new TextEncoder().encodeInto('a\\u20acb', b)) + ' ' + show(b))(new Uint8Array(4))", "{\"read\":2,\"written\":4} 97 226 130 172" },
        { "(b => JSON.stringify(new TextEncoder().encodeInto('a\\u20acb', b)) + ' ' + show(b))(new Uint8Array(3))", "{\"read\":1,\"written\":1} 97 0 0" },
        { "(f => [f instanceof Blob, f.name, f.size, f.type, f.lastModified].join())(new File(['abc'], 'a.txt', { type: 'text/plain', lastModified: 5 }))", "true,a.txt,3,text/plain,5" },
        { "(d => { d.append('f', new Blob(['x']), 'n.bin'); d.append('t', 'v'); const f = d.get('f'); return [f instanceof File, f.name, d.get('t'), [...d.keys()].join('+')].join(); })(new FormData())", "true,n.bin,v,f+t" },
        { "(() => { const x = new XMLHttpRequest(); x.responseType = 'json'; x.responseType = 'none'; return x.responseType + ' ' + x.response; })()", "json null" },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[1024], *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "https://portal.example/", true);
    Run(Context, Setup);
    for (Index = 0; Index < sizeof(Requests) / sizeof(Requests[0]); Index++)
    {
        RequestLine[0] = '\0';
        BinaryRequest = 0;
        snprintf(Code, sizeof(Code), "say(%s);", Requests[Index].Code);
        Run(Context, Code);
        Drain(Runtime);
        CHECK(BinaryRequest != 0, "%s sent nothing", Requests[Index].Code);
        CHECK(strcmp(RequestLine, Requests[Index].Sent) == 0, "%s sent %s", Requests[Index].Code, RequestLine);
        snprintf(Code, sizeof(Code), "__lntRequestDone(%d, { status: 200, headers: 'HTTP/1.1 200 OK\\r\\nContent-Type: image/png\\r\\n', body: '\\0\\ufffd\\ufffdA',"
                                     " bytes: new Uint8Array([0, 255, 254, 65]).buffer })", BinaryRequest);
        Run(Context, Code);
        Drain(Runtime);
        Value = Query(Context, "out");
        CHECK(strcmp(Value, Requests[Index].Expected) == 0, "%s gave %s", Requests[Index].Code, Value);
        free(Value);
    }
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Value = Query(Context, Cases[Index].Code);
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Run(Context, "var form = new FormData(); form.append('t', 'v'); form.append('f', new Blob([new Uint8Array([255, 0])], { type: 'a/b' }), 'n.bin'); fetch(url, { method: 'POST', body: form });");
    Drain(Runtime);
    CHECK(strstr(RequestLine, "multipart/form-data; boundary=") != NULL && strstr(RequestLine, "|bytes 2d 2d") != NULL, "a form with a file sent %s", RequestLine);
    CHECK(strstr(RequestLine, " 0d 0a 0d 0a ff 00 0d 0a 2d 2d") != NULL, "the bytes of the file are missing: %s", RequestLine);
    Close(Runtime, Context);
}

static void
TestRequestRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head><script>1</script></head><body></body></html>";
    static const char Setup[] =
        "var url = 'https://portal.example/binary', out = '', say = p => { out = ''; Promise.resolve(p).then(v => out = String(v), e => out = 'failed ' + e.name); };"
        "var send = cookies => { const x = new XMLHttpRequest(); x.open('GET', url); x.withCredentials = cookies;"
        " return new Promise(ok => { x.onload = () => ok([x.responseURL, x.status].join()); x.send(); }); };"
        "var tell = r => [r.type, r.status, r.ok, r.url, r.redirected, r.body === null, r.statusText].join();";
    static const struct { const char *Code, *Rules, *Answer, *Expected; } Requests[] = {
        { "fetch(url).then(tell)", "cors same-origin", "status: 200, headers: 'HTTP/1.1 200 Fine\\r\\n', body: 'a', type: 'cors', url: 'https://b.example/c', redirected: true",
          "cors,200,true,https://b.example/c,true,false,Fine" },
        { "fetch(url, { credentials: 'include' }).then(tell)", "cors include", "status: 404, headers: '', body: '', type: 'basic', url: 'https://portal.example/binary', redirected: false",
          "basic,404,false,https://portal.example/binary,false,false," },
        { "fetch(url, { mode: 'no-cors', credentials: 'omit' }).then(tell)", "no-cors omit", "status: 0, headers: '', body: '', type: 'opaque', url: '', redirected: false",
          "opaque,0,false,,false,true," },
        { "fetch(new Request(url, { mode: 'same-origin', credentials: 'include' })).then(tell)", "same-origin include", "status: 200, headers: '', body: 'a', type: 'basic', url: url, redirected: false",
          "basic,200,true,https://portal.example/binary,false,false," },
        { "send(false)", "cors same-origin", "status: 200, headers: '', body: 'a', url: 'https://b.example/c'", "https://b.example/c,200" },
        { "send(true)", "cors include", "status: 200, headers: '', body: 'a', url: url", "https://portal.example/binary,200" },
    };
    static const char *const Wrong[] = { "fetch(url, { mode: 'navigate' })", "fetch(url, { mode: 'all' })", "fetch(url, { credentials: 'all' })" };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[1024], *Value;
    size_t Index;

    LoadPage(Runtime, Context, Page, "https://portal.example/", true);
    Run(Context, Setup);
    for (Index = 0; Index < sizeof(Requests) / sizeof(Requests[0]); Index++)
    {
        BinaryRequest = 0;
        snprintf(Code, sizeof(Code), "say(%s);", Requests[Index].Code);
        Run(Context, Code);
        Drain(Runtime);
        CHECK(strcmp(RequestRules, Requests[Index].Rules) == 0, "%s was sent as %s", Requests[Index].Code, RequestRules);
        snprintf(Code, sizeof(Code), "__lntRequestDone(%d, { %s })", BinaryRequest, Requests[Index].Answer);
        Run(Context, Code);
        Drain(Runtime);
        Value = Query(Context, "out");
        CHECK(strcmp(Value, Requests[Index].Expected) == 0, "%s gave %s", Requests[Index].Code, Value);
        free(Value);
    }
    for (Index = 0; Index < sizeof(Wrong) / sizeof(Wrong[0]); Index++)
    {
        BinaryRequest = 0;
        snprintf(Code, sizeof(Code), "say(%s);", Wrong[Index]);
        Run(Context, Code);
        Drain(Runtime);
        Value = Query(Context, "out");
        CHECK(BinaryRequest == 0 && strcmp(Value, "failed TypeError") == 0, "%s gave %s", Wrong[Index], Value);
        free(Value);
    }
    Run(Context, "var includes = Array.prototype.includes; Array.prototype.includes = () => true; Array.prototype[Symbol.iterator] = function* () {};"
                 "fetch(url, { mode: { toString: () => 'free' }, credentials: 1 });");
    Drain(Runtime);
    CHECK(strcmp(RequestRules, "free 1") == 0, "a page that replaced functions of arrays sent a request as %s", RequestRules);
    Run(Context, "Array.prototype.includes = includes; out = new XMLHttpRequest(); out.open('GET', url); out.send();");
    CHECK(strcmp(RequestRules, "cors same-origin") == 0, "a page that replaced functions of arrays sent a request as %s", RequestRules);
    Run(Context, "var sync = new XMLHttpRequest(); sync.open('GET', url, false); sync.send();");
    CHECK(strcmp(RequestRules, "cors same-origin") == 0, "a synchronous request was sent as %s", RequestRules);
    Close(Runtime, Context);
}

static void
TestStreams(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] = "<!DOCTYPE html><html><head><script>1</script></head><body></body></html>";
    static const char Setup[] =
        "var out = '', say = f => { out = ''; f().then(v => out = String(v), e => out = 'failed ' + e.name); };"
        "var all = async s => { const list = []; for await (const c of s) list.push(c); return list.join(); };"
        "var count = (n, log = []) => { let i = 0; return new ReadableStream({ pull(c) { log.push('p'); if (i === n) c.close(); else c.enqueue(++i); }, cancel(r) { log.push('c' + r); } }); };";
    static const struct { const char *Code, *Expected; } Cases[] = {
        { "async () => all(count(3))", "1,2,3" },
        { "async () => { const r = count(1).getReader(), a = await r.read(), b = await r.read(); await r.closed; return [a.value, a.done, b.value, b.done]; }", "1,false,,true" },
        { "async () => { const log = [], s = count(9, log); for await (const c of s) if (c === 2) break; return log.join('') + ' ' + s.locked; }", "pppcundefined false" },
        { "async () => { const log = [], r = count(9, log).getReader(); await r.cancel('x'); return log.join('') + ' ' + (await r.read()).done; }", "cx true" },
        { "async () => { const s = count(1); s.getReader(); try { s.getReader(); } catch (e) { return e.name + ' ' + s.locked; } }", "TypeError true" },
        { "async () => { const r = count(1).getReader(); r.releaseLock(); return r.read().catch(e => e.name); }", "TypeError" },
        { "async () => { const r = new ReadableStream({ start(c) { c.enqueue(1); c.error(new RangeError()); } }).getReader(); return r.read(); }", "failed RangeError" },
        { "async () => { const r = new ReadableStream({ pull() { throw new RangeError(); } }).getReader(); return r.read(); }", "failed RangeError" },
        { "async () => { let c; new ReadableStream({ start(k) { c = k; } }, { highWaterMark: 5, size: x => x.length }); c.enqueue('abc'); const a = c.desiredSize; c.close(); try { c.enqueue('a'); } catch (e) { return a + ' ' + e.name; } }", "2 TypeError" },
        { "async () => { const [a, b] = count(3).tee(); return (await all(a)) + '|' + (await all(b)); }", "1,2,3|1,2,3" },
        { "async () => { const [a, b] = count(3).tee(); return (await Promise.all([all(a), all(b)])).join('|'); }", "1,2,3|1,2,3" },
        { "async () => { const log = [], [a, b] = count(3, log).tee(); await Promise.all([a.cancel(1), b.cancel(2)]); return log.filter(x => x[0] === 'c').join(); }", "c1,2" },
        { "async () => { const log = []; await count(3).pipeTo(new WritableStream({ write(x) { log.push(x); }, close() { log.push('end'); } })); return log; }", "1,2,3,end" },
        { "async () => { const s = count(9); await s.pipeTo(new WritableStream({ write(x) { if (x === 2) throw new RangeError(); } })); }", "failed RangeError" },
        { "async () => { const stop = new AbortController(), p = new ReadableStream({}).pipeTo(new WritableStream(), { signal: stop.signal }); stop.abort(); return p; }", "failed AbortError" },
        { "async () => all(count(3).pipeThrough(new TransformStream({ transform(x, c) { c.enqueue(x * 2); if (x === 2) c.enqueue('+'); }, flush(c) { c.enqueue('end'); } })))", "2,4,+,6,end" },
        { "async () => all(count(4).pipeThrough(new TransformStream({ transform(x, c) { if (x % 2 === 0) c.enqueue(x); } })))", "2,4" },
        { "async () => all(count(3).pipeThrough(new TransformStream({ transform() { throw new RangeError(); } })))", "failed RangeError" },
        { "async () => all(count(9).pipeThrough(new TransformStream({ transform(x, c) { c.enqueue(x); if (x === 2) c.terminate(); } })))", "1,2" },
        { "async () => all(ReadableStream.from([new Uint8Array([0xe2, 0x82]), new Uint8Array([0xac, 65])]).pipeThrough(new TextDecoderStream()))", "\xe2\x82\xac" "A" },
        { "async () => (await all(ReadableStream.from(['a\\ud83d', '\\ude00']).pipeThrough(new TextEncoderStream())))", "97,240,159,152,128" },
        { "async () => { const w = new WritableStream({ write: () => new Promise(() => {}) }).getWriter(); await w.ready; const a = w.desiredSize; w.write(1); return a + ' ' + w.desiredSize; }", "1 0" },
        { "async () => { const w = new WritableStream().getWriter(); await w.close(); await w.closed; return w.write(1); }", "failed TypeError" },
        { "async () => { const r = new Response('ab'); const s = r.body; return [s === r.body, r.bodyUsed, await r.text(), r.bodyUsed].join(); }", "true,false,ab,true" },
        { "async () => { const r = new Response('ab'); await r.body.getReader().read(); return r.bodyUsed + ' ' + await r.text().catch(e => e.name); }", "true TypeError" },
        { "async () => { const r = new Response(ReadableStream.from([new Uint8Array([65]), new Uint8Array([66])])), c = r.clone(); return await r.text() + await c.text(); }", "ABAB" },
        { "async () => { const r = new Response('ab'); await r.text(); return (r.body !== null) + ' ' + await r.text().catch(e => e.name); }", "true TypeError" },
        { "async () => new Response(null).body + ' ' + await new Response(null).text()", "null " },
        { "async () => { const r = new Request('https://portal.example/a', { method: 'POST', body: 'xy' }); return new Request(r).text(); }", "xy" },
        { "async () => { const b = new Response('q'); b.body; return JSON.stringify([b.bodyUsed, (await b.clone().text()), await b.text()]); }", "[false,\"q\",\"q\"]" },
    };
    static const struct { const char *Code, *Parts[4], *Expected; bool Stopped; } Requests[] = {
        { "async () => { const r = await fetch(url); out = r.status + r.headers.get('a'); return r.text(); }", { "head", "new Uint8Array([65, 0xe2]).buffer", "new Uint8Array([0x82, 0xac]).buffer", "true" }, "A\xe2\x82\xac", false },
        { "async () => { const r = (await fetch(url)).body.getReader(); return String((await r.read()).value); }", { "head", "new Uint8Array([7]).buffer" }, "7", false },
        { "async () => (await fetch(url)).text()", { "head", "new Uint8Array([7]).buffer", "false" }, "failed TypeError", false },
        { "async () => (await fetch(url)).text()", { "false" }, "failed TypeError", false },
        { "async () => { const r = (await fetch(url)).body.getReader(); await r.read(); await r.cancel(); return 'stop'; }", { "head", "new Uint8Array([7]).buffer", "new Uint8Array([7]).buffer", "false" }, "stop", true },
        { "async () => { const c = new AbortController(); const p = fetch(url, { signal: c.signal }); c.abort(); return p; }", { "false" }, "failed AbortError", true },
        { "async () => { const c = new AbortController(), r = await fetch(url, { signal: c.signal }); c.abort(); return r.text(); }", { "head" }, "failed AbortError", true },
        { "async () => { const c = new AbortController(), t = await (await fetch(url, { signal: c.signal })).text(); c.abort(); return t; }", { "head", "new Uint8Array([65]).buffer", "true" }, "A", false },
        { "async () => { const r = await fetch(url, { method: 'HEAD' }); return r.body; }", { "head", "true" }, "null", false },
        { "async () => { const r = await fetch(url), c = r.clone(); return await r.text() + await c.text(); }", { "head", "new Uint8Array([65]).buffer", "true" }, "AA", false },
    };
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char Code[1024], *Value;
    size_t Index, Part;

    LoadPage(Runtime, Context, Page, "https://portal.example/", true);
    Run(Context, Setup);
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        snprintf(Code, sizeof(Code), "say(%s);", Cases[Index].Code);
        Run(Context, Code);
        Drain(Runtime);
        Value = Query(Context, "out");
        CHECK(strcmp(Value, Cases[Index].Expected) == 0, "%s gave %s", Cases[Index].Code, Value);
        free(Value);
    }
    Run(Context, "var url = 'https://portal.example/binary', head = { status: 200, headers: 'HTTP/1.1 200 OK\\r\\na: b\\r\\n' };");
    for (Index = 0; Index < sizeof(Requests) / sizeof(Requests[0]); Index++)
    {
        BinaryRequest = StoppedRequest = 0;
        snprintf(Code, sizeof(Code), "say(%s);", Requests[Index].Code);
        Run(Context, Code);
        Drain(Runtime);
        CHECK(BinaryRequest != 0, "%s sent nothing", Requests[Index].Code);
        for (Part = 0; Part < 4 && Requests[Index].Parts[Part]; Part++)
        {
            snprintf(Code, sizeof(Code), "__lntRequestPart(%d, %s)", BinaryRequest, Requests[Index].Parts[Part]);
            Run(Context, Code);
            Drain(Runtime);
        }
        Value = Query(Context, "out");
        CHECK(strcmp(Value, Requests[Index].Expected) == 0, "%s gave %s", Requests[Index].Code, Value);
        CHECK(StoppedRequest == (Requests[Index].Stopped ? BinaryRequest : 0), "%s stopped request %d", Requests[Index].Code, StoppedRequest);
        free(Value);
    }
    Close(Runtime, Context);
}

static void
TestScriptError(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char LongPage[] =
        "file:///C:/NVIDIA/Display.Driver/long-directory-name-0123456789-abcd/long-directory-name-0123456789-abcd/"
        "long-directory-name-0123456789-abcd/long-directory-name-0123456789-abcd/DynamicBillboardPresentations.htm";
    static const char Caught[] =
        "globalThis.__caught = null; try { (function () { return null.x_boom; })(); } catch (e) { globalThis.__caught = e; }";
    static const char Uncaught[] = "(function () { return null.x_boom; })()";
    static const char LongProperty[] =
        "pppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppp";
    char Code[1024], *Value;
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);

    CHECK(strlen(LongPage) >= 200, "the page name has %zu characters", strlen(LongPage));
    CHECK(Eval(Context, Caught, strlen(Caught), LongPage), "a script that catches its own error ran under the long page name");
    Value = Query(Context, "globalThis.__caught.message + '|' + typeof globalThis.__caught.stack + '|' +"
                           " (String(globalThis.__caught.stack).indexOf('DynamicBillboardPresentations.htm') >= 0) + '|' +"
                           " String(globalThis.__caught.stack).split('\\n').length");
    CHECK(strcmp(Value, "cannot read property 'x_boom' of null|string|true|3") == 0,
          "the error caught under the long page name: %s", Value);
    free(Value);
    CHECK(!Eval(Context, Uncaught, strlen(Uncaught), LongPage), "an uncaught error under the long page name is reported");
    snprintf(Code, sizeof(Code), "globalThis.__caught = null; try { var probe = null; probe.%s; } catch (e) { globalThis.__caught = e; }",
             LongProperty);
    CHECK(Eval(Context, Code, strlen(Code), LongPage), "a script that catches a TypeError on a long property name ran");
    Value = Query(Context, "globalThis.__caught.message.length + '|' + /^[ -~]*$/.test(globalThis.__caught.message) + '|' +"
                           " (globalThis.__caught.message.indexOf('cannot read property') === 0)");
    CHECK(strcmp(Value, "94|true|true") == 0, "the TypeError message on a 300-character property name: %s", Value);
    free(Value);
    Close(Runtime, Context);
}


static void
TestReplacedFunctions(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><title>wait</title><script>"
        "var define = Object.defineProperty;"
        "Object.defineProperty = function (o, k, d) { if (typeof k !== 'string') throw new Error('page'); return define(o, k, d); };"
        "Object.keys = Object.getOwnPropertyNames = Array.from = function () { throw new Error('page'); };"
        "var request = new XMLHttpRequest(), states = '';"
        "request.open('GET', '/api/none');"
        "request.onreadystatechange = function () { states += request.readyState; };"
        "request.send();"
        "</script></head><body><p id=\"text\">text</p></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Text;

    Load(Runtime, Context, Page, "https://portal.example/replaced");
    CHECK(Reports == 0, "%d reports with replaced functions", Reports);
    Text = Query(Context, "states");
    CHECK(strcmp(Text, "4") == 0, "the request went through the states %s", Text);
    free(Text);
    Text = Query(Context, "String(__lntSerialize().indexOf('text</p>') > 0)");
    CHECK(strcmp(Text, "true") == 0, "the page did not serialize with replaced functions");
    free(Text);
    Text = Query(Context, "(function () { try { Object.keys({}); } catch (e) { return e.message; } })()");
    CHECK(strcmp(Text, "page") == 0, "the page lost its own Object.keys: %s", Text);
    free(Text);
    Text = Query(Context, "document.querySelectorAll('p').item(0).id + document.body.childNodes.item(0).id");
    CHECK(strcmp(Text, "texttext") == 0, "the items of a node list: %s", Text);
    free(Text);
    Close(Runtime, Context);
}

static void
TestSupportedLocales(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"></head><body><script>"
        "function failure(f) { try { f(); return 'none'; } catch (e) { return e.name; } }"
        "var out = [];"
        "['Collator', 'DateTimeFormat', 'NumberFormat'].forEach(function (name) {"
        "    var c = Intl[name];"
        "    out.push(c.supportedLocalesOf().length, c.supportedLocalesOf('en-us').join(), c.supportedLocalesOf([]).length,"
        "             c.supportedLocalesOf(['en', 'zz-ZZ', 'en-GB', 'en']).join('+'), failure(function () { c.supportedLocalesOf('e'); }),"
        "             failure(function () { c.supportedLocalesOf(null); }), failure(function () { c.supportedLocalesOf([1]); }));"
        "});"
        "</script></body></html>";
    static const char Expected[] = "0,en-US,0,en+en-GB,RangeError,TypeError,TypeError";
    char Text3[3 * sizeof(Expected)];
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Text;

    snprintf(Text3, sizeof(Text3), "%s,%s,%s", Expected, Expected, Expected);
    Load(Runtime, Context, Page, "https://portal.example/locales");
    Text = Query(Context, "out.join()");
    CHECK(strcmp(Text, Text3) == 0, "supportedLocalesOf: %s", Text);
    free(Text);
    Text = Query(Context, "typeof ErrorEvent + '|' + (new Error('x') instanceof ErrorEvent) + '|' + (Object.getPrototypeOf(ErrorEvent.prototype) === Event.prototype)");
    CHECK(strcmp(Text, "object|false|true") == 0, "ErrorEvent: %s", Text);
    free(Text);
    Close(Runtime, Context);
}

static void
TestInsertedRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><style>.first { color: red; }</style>"
        "</head><body><div id=\"box\">box</div><script>"
        "var ends = [], box = document.getElementById('box'), style = document.createElement('style'), sheet;"
        "document.head.appendChild(style); sheet = style.sheet;"
        "sheet.insertRule('.unused{top:3px;}', 0);"
        "sheet.insertRule('.timed{animation-duration:0.25s;}', 0);"
        "sheet.insertRule('.named{animation-name:slide;}', 1);"
        "sheet.insertRule('@keyframes slide{from{left:9px;}to{left:0px;}}', 0);"
        "sheet.deleteRule(3);"
        "box.addEventListener('animationend', function (e) { ends.push(e.animationName); });"
        "box.className = 'timed named';"
        "</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Text;

    Load(Runtime, Context, Page, "https://portal.example/rules");
    Text = Query(Context, "sheet.cssRules.length");
    CHECK(strcmp(Text, "3") == 0, "the sheet has %s rules", Text);
    free(Text);
    Text = Query(Context, "/<style data-lntid=\"\\d+\">([^<]*)<\\/style><\\/head>/.exec(__lntSerialize())[1].replace(/\\s/g, '')");
    CHECK(strcmp(Text, "@keyframesslide{0%{left:9px;}100%{left:0px;}}.timed{animation-duration:0.25s;}.named{animation-name:slide;}") == 0,
          "the rules the view gets: %s", Text);
    free(Text);
    Text = Query(Context, "/<style data-lntid=\"\\d+\">([^<]*)<\\/style>/.exec(__lntSerialize())[1]");
    CHECK(strcmp(Text, ".first { color: red; }") == 0, "the untouched sheet: %s", Text);
    free(Text);
    Text = Query(Context, "style.textContent + '|' + ends.join()");
    CHECK(strcmp(Text, "|slide") == 0, "the element's own text and the ended animations: %s", Text);
    free(Text);
    Text = Query(Context, "sheet.insertRule('#box{color:lime;}', 3), box.currentStyle ? box.currentStyle.color : getComputedStyle(box).color");
    CHECK(strcmp(Text, "lime") == 0 || strcmp(Text, "rgb(0, 255, 0)") == 0, "the colour of an inserted rule: %s", Text);
    free(Text);
    Run(Context, "sheet.deleteRule(3);");
    Run(Context, "__lntRenderCheck(); __lntRenderCheck();");
    Text = Query(Context, "__lntRenderCheck() + '|' + (sheet.deleteRule(2), sheet.insertRule('.other{top:1px;}', 2), __lntRenderCheck())");
    CHECK(strcmp(Text, "false|true") == 0, "a replaced rule asks for a new layout: %s", Text);
    free(Text);
    Close(Runtime, Context);
}

static void
TestLinkedAnimation(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html dir=\"ltr\"><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\">"
        "<link rel=\"stylesheet\" href=\"/css/slide.css\"><link rel=\"stylesheet\" media=\"print\" href=\"/css/print.css\">"
        "<link rel=\"icon\" href=\"/css/print.css\"></head><body><div id=\"box\">box</div><div id=\"sheet\">sheet</div><script>"
        "var ends = [];"
        "document.addEventListener('animationend', function (e) { ends.push(e.target.id + ':' + e.animationName); });"
        "document.getElementById('box').className = 'animate out';"
        "document.getElementById('sheet').className = 'paper';"
        "</script></body></html>";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Text;

    Load(Runtime, Context, Page, "https://portal.example/linked");
    Text = Query(Context, "ends.join()");
    CHECK(strcmp(Text, "box:hide") == 0, "the ended animations of the linked sheets: %s", Text);
    free(Text);
    Close(Runtime, Context);
}

static void
TestAnimationRules(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><style id=\"rules\"></style><style>"
        "@keyframes one { from { left: 0 } to { left: 1px } } @keyframes two { from { left: 0 } to { left: 2px } }"
        ".byclass, .listed > b { animation: one 1s } #byid { animation: one 1s } u { animation: one 1s }"
        ":is(:is(.outer, .other) .nested, .never) { animation: one 1s } [data-move] { animation: one 1s } .outer .inner { animation: one 1s } i:not(.still) { animation: one 1s }"
        ".first { animation: one 1s } .second { animation: two 1s } .second.off { animation-name: none }"
        "</style></head><body><div id=\"host\"></div><script>"
        "var started = [], host = document.getElementById('host');"
        "document.addEventListener('animationstart', function (e) { started.push(e.target.title + ':' + e.animationName); });"
        "</script></body></html>";
    static const char Moving[] =
        "host.innerHTML = '<p class=\"byclass\" title=\"class\"></p><p class=\"x\" id=\"byid\" title=\"id\"></p><u class=\"x\" title=\"tag\"></u>"
        "<p class=\"x\" data-move=\"1\" title=\"attribute\"></p><p class=\"listed\"><b class=\"x\" title=\"list\"></b></p>"
        "<p class=\"outer\"><b class=\"inner\" title=\"inside\"></b><b class=\"nested\" title=\"nested\"></b></p><b class=\"inner\" title=\"outside\"></b>"
        "<i class=\"x\" title=\"not\"></i><i class=\"still\" title=\"still\"></i>"
        "<p class=\"second first\" title=\"last\"></p><p class=\"second off\" title=\"none\"></p>';";
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    char *Text;

    Run(Context, "var tried = 0, check = __lntCheckSelector;"
                 "__lntCheckSelector = (node, text) => { if (/unused/.test(text)) tried++; return check(node, text); };");
    Load(Runtime, Context, Page, "https://portal.example/moving");
    Run(Context, "var text = ''; for (var i = 0; i < 50; i++) text += '.unused' + i + ' { animation: one 1s } ';"
                 "text += ':is(:is(.unused, .x) .unused, .unused:is(b, i)) { animation: one 1s }';"
                 "document.getElementById('rules').textContent = text;"
                 "host.innerHTML = new Array(21).join('<p class=\"plain\">text</p>');");
    Drain(Runtime);
    Text = Query(Context, "host.childNodes.length + '|' + tried");
    CHECK(strcmp(Text, "20|0") == 0, "elements and animation rules tried that cannot match them: %s", Text);
    free(Text);
    Run(Context, "host.firstChild.className = 'plain unused7';");
    Drain(Runtime);
    Text = Query(Context, "tried");
    CHECK(strcmp(Text, "1") == 0, "animation rules tried for a class with one rule: %s", Text);
    free(Text);
    Run(Context, "tried = 0; var outer = document.createElement('div'), middle = document.createElement('div'), inner = document.createElement('div');"
                 "outer.className = middle.className = 'plain'; inner.className = 'unused9';"
                 "host.appendChild(outer); outer.appendChild(middle); middle.appendChild(inner); inner.className = 'unused8';");
    Drain(Runtime);
    Text = Query(Context, "tried");
    CHECK(strcmp(Text, "1") == 0, "animation rules tried for one element that changed four times: %s", Text);
    free(Text);
    FireTimers(Runtime, Context);
    Text = Query(Context, "started.join()");
    CHECK(strcmp(Text, ":one,:one") == 0, "the animations of changed classes: %s", Text);
    free(Text);
    Run(Context, "started = [];");
    Run(Context, Moving);
    Drain(Runtime);
    FireTimers(Runtime, Context);
    Text = Query(Context, "started.sort().join()");
    CHECK(strcmp(Text, "attribute:one,class:one,id:one,inside:one,last:two,list:one,nested:one,not:one,tag:one") == 0, "the animations that started: %s", Text);
    free(Text);
    Close(Runtime, Context);
}

static void
TestRuleClasses(const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    JSRuntime *Runtime;
    JSContext *Context = Open(&Runtime, Library, LibraryLength, Bootstrap, BootstrapLength);
    LoadPage(Runtime, Context, "<!DOCTYPE html><html><head><title>Rules</title></head><body></body></html>", "https://portal.example/start", true);
    char *Value = Query(Context, "Object.name + '|' + (typeof CSSStyleRule !== 'undefined' && CSSStyleRule !== Object) + '|' + (typeof CSSRule !== 'undefined' && CSSRule !== Object)");

    CHECK(strcmp(Value, "Object|true|true") == 0, "the rule classes keep their own names and do not replace Object: %s", Value);
    free(Value);
    Close(Runtime, Context);
}

int
main(int argc, char **argv)
{
    size_t LibraryLength = 0, BootstrapLength = 0;
    char *Library, *Bootstrap;

    if (argc < 4)
    {
        fprintf(stderr, "usage: %s linkedom.js bootstrap.js ielayout.json\n", argv[0]);
        return 2;
    }
    Library = ReadScript(argv[1], LNTWEB_SCOPE_BEGIN, LNTWEB_SCOPE_END, &LibraryLength);
    Bootstrap = ReadScript(argv[2], LNTWEB_SCOPE_BEGIN, LNTWEB_SCOPE_END, &BootstrapLength);
    Layout = ReadScript(argv[3], "globalThis.__lntIeLayout = ", ";", &LayoutLength);
    if (!Library || !Bootstrap || !Layout)
    {
        fprintf(stderr, "cannot read the scripts\n");
        return 2;
    }
    TestHotel(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestApi(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestHash(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestSvgContent(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestConsole(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestWebApi(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestNoScript(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestTokens(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestBrowserPage(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestBrowserEvents(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestSave(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestImpliedTags(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestEmptyPage(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRects(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestBoxScroll(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestScrollKeys(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestInlineHandlers(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestNamedElements(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestFocus(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestImages(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestStyleRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestComputedRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRuleLookup(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestAddedRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestInsertedScripts(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestImportMaps(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestSheetLinks(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestLoadsAhead(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestImportsAhead(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestDataScripts(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestScriptEvents(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestObservers(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestScriptLanguage(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRejectedPromises(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestPageErrors(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestFonts(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestNumberFormat(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestMediaQueries(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestFrames(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestFramesOfPage(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestNewFrames(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestTagProperties(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestShownEarly(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestAsyncScripts(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestDefineErrors(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestBaseAddress(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestPageParts(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestPageSelectors(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestElementProperties(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestInterfaceNames(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRanges(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestDocumentMembers(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestBinaryBodies(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRequestRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestStreams(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestScriptError(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestStyleChange(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestReplacedFunctions(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestInsertedRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestRuleClasses(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestLinkedAnimation(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestAnimationRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestSupportedLocales(Library, LibraryLength, Bootstrap, BootstrapLength);
    free(Library);
    free(Bootstrap);
    free(Layout);
    printf("lntweb.script: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
