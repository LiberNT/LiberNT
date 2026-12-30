/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Web view page scripts: QuickJS with the linkedom DOM and the browser bootstrap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "scriptscope.h"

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
static char NavigateUrl[1024];
static char NavigateMethod[16];
static char NavigateBody[1024];
static char NavigateType[128];
static int Navigations;
static char RequestLine[2048];
static int Requests;
static int PendingRequest;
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
NativeRequest(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Method[16], Url[512], Headers[512], Body[512];
    JSValue Result;

    (void)This;
    if (Count < 4)
        return JS_NULL;
    CopyString(Context, Arguments[0], Method, sizeof(Method));
    CopyString(Context, Arguments[1], Url, sizeof(Url));
    CopyString(Context, Arguments[2], Headers, sizeof(Headers));
    CopyString(Context, Arguments[3], Body, sizeof(Body));
    snprintf(RequestLine, sizeof(RequestLine), "%s %s|%s|%s", Method, Url, Headers, Body);
    Requests++;
    if (strcmp(Url, "https://portal.example/api/register") != 0)
        return JS_NULL;
    if (Count >= 5)
    {
        JS_ToInt32(Context, &PendingRequest, Arguments[4]);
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
NativeFetch(JSContext *Context, JSValueConst This, int Count, JSValueConst *Arguments)
{
    char Url[512];

    (void)This;
    if (Count < 1)
        return JS_NULL;
    CopyString(Context, Arguments[0], Url, sizeof(Url));
    if (strcmp(Url, "https://portal.example/js/app.js") == 0)
        return JS_NewString(Context, "window.appLoaded = document.currentScript.getAttribute('data-app');");
    if (strcmp(Url, "https://portal.example/css/slide.css") == 0)
        return JS_NewString(Context, "/* sheet */html[dir=ltr] .animate.out{animation-name:hide;-webkit-animation-name:hide}"
                                     ".animate{color:red;animation-duration:.25s}@keyframes hide{from{left:0}to{left:-200px}}");
    if (strcmp(Url, "https://portal.example/css/print.css") == 0)
        return JS_NewString(Context, ".paper{animation:hide .1s}");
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
            const char *Text = JS_ToCString(Context, Error);
            fprintf(stderr, "script error in %s: %s\n", Name, Text ? Text : "?");
            Reports++;
            if (Text)
                JS_FreeCString(Context, Text);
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

    while (JS_ExecutePendingJob(Runtime, &Job) != 0)
        ;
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

static void
Run(JSContext *Context, const char *Code)
{
    Eval(Context, Code, strlen(Code), "test");
}

static JSContext *
Open(JSRuntime **Runtime, const char *Library, size_t LibraryLength, const char *Bootstrap, size_t BootstrapLength)
{
    static const char *const Unused[] = { "discarded", "jscriptFunctions", "legacyScript", "limitScripts", "messageHandled",
                                          "messagePosted", "plainProtoLiterals", "scroll", "storage", "stylesheet", "syncSend" };
    JSContext *Context;
    JSValue Global, Native;

    memset(Timers, 0, sizeof(Timers));
    Navigations = Requests = Reports = PendingRequest = 0;
    NavigateUrl[0] = NavigateMethod[0] = NavigateBody[0] = NavigateType[0] = RequestLine[0] = 0;
    *Runtime = JS_NewRuntime();
    JS_SetMaxStackSize(*Runtime, 6 * 1024 * 1024);
    Context = JS_NewContext(*Runtime);
    Global = JS_GetGlobalObject(Context);
    Native = JS_NewObject(Context);
    JS_SetPropertyStr(Context, Native, "report", JS_NewCFunction(Context, NativeReport, "report", 1));
    JS_SetPropertyStr(Context, Native, "setTimer", JS_NewCFunction(Context, NativeSetTimer, "setTimer", 2));
    JS_SetPropertyStr(Context, Native, "clearTimer", JS_NewCFunction(Context, NativeClearTimer, "clearTimer", 1));
    JS_SetPropertyStr(Context, Native, "navigate", JS_NewCFunction(Context, NativeNavigate, "navigate", 4));
    JS_SetPropertyStr(Context, Native, "request", JS_NewCFunction(Context, NativeRequest, "request", 4));
    JS_SetPropertyStr(Context, Native, "fetch", JS_NewCFunction(Context, NativeFetch, "fetch", 1));
    JS_SetPropertyStr(Context, Native, "evalScript", JS_NewCFunction(Context, NativeEvalScript, "evalScript", 2));
    JS_SetPropertyStr(Context, Native, "external", JS_NewCFunction(Context, NativeExternal, "external", 1));
    for (size_t i = 0; i < sizeof(Unused) / sizeof(Unused[0]); i++)
        JS_SetPropertyStr(Context, Native, Unused[i], JS_NewCFunction(Context, NativeNothing, Unused[i], 0));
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
Load(JSRuntime *Runtime, JSContext *Context, const char *Html, const char *Url)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Function = JS_GetPropertyStr(Context, Global, "__lntLoad");
    JSValue Arguments[2] = { JS_NewString(Context, Html), JS_NewString(Context, Url) };
    JSValue Result = JS_Call(Context, Function, Global, 2, Arguments);

    CHECK(!JS_IsException(Result) && JS_ToBool(Context, Result) > 0, "__lntLoad failed for %s", Url);
    if (JS_IsException(Result))
        Eval(Context, "throw 0", 7, "load");
    JS_FreeValue(Context, Result);
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    JS_FreeValue(Context, Function);
    JS_FreeValue(Context, Global);
    Run(Context, "__lntRunScripts()");
    Drain(Runtime);
    Run(Context, "__lntReady()");
    Drain(Runtime);
    FireTimers(Runtime, Context);
}

static void
Close(JSRuntime *Runtime, JSContext *Context)
{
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
    CHECK(Reports == 0, "%d script errors while the style changed", Reports);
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
    TestEmptyPage(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestScriptError(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestStyleChange(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestReplacedFunctions(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestInsertedRules(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestLinkedAnimation(Library, LibraryLength, Bootstrap, BootstrapLength);
    TestSupportedLocales(Library, LibraryLength, Bootstrap, BootstrapLength);
    free(Library);
    free(Bootstrap);
    free(Layout);
    printf("lntweb.script: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
