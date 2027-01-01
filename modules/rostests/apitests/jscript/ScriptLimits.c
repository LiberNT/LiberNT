/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test JScript lengths and indices at the limits of the engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <ole2.h>
#include <activscp.h>

static const CLSID CLSID_JScriptTest = {0xf414c260,0x6ac0,0x11cf,{0xb6,0xd1,0x00,0xaa,0x00,0xbb,0xbb,0x58}};
static const CLSID CLSID_JScriptEncodeTest = {0xf414c262,0x6ac0,0x11cf,{0xb6,0xd1,0x00,0xaa,0x00,0xbb,0xbb,0x58}};

static HRESULT WINAPI Site_QueryInterface(IActiveScriptSite *iface, REFIID riid, void **ppv)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IActiveScriptSite))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Site_AddRef(IActiveScriptSite *iface) { return 2; }
static ULONG WINAPI Site_Release(IActiveScriptSite *iface) { return 1; }
static HRESULT WINAPI Site_GetLCID(IActiveScriptSite *iface, LCID *plcid) { return E_NOTIMPL; }
static HRESULT WINAPI Site_GetItemInfo(IActiveScriptSite *iface, LPCOLESTR name, DWORD mask, IUnknown **unk, ITypeInfo **ti) { return TYPE_E_ELEMENTNOTFOUND; }
static HRESULT WINAPI Site_GetDocVersionString(IActiveScriptSite *iface, BSTR *version) { return E_NOTIMPL; }
static HRESULT WINAPI Site_OnScriptTerminate(IActiveScriptSite *iface, const VARIANT *result, const EXCEPINFO *ei) { return S_OK; }
static HRESULT WINAPI Site_OnStateChange(IActiveScriptSite *iface, SCRIPTSTATE state) { return S_OK; }
static HRESULT WINAPI Site_OnScriptError(IActiveScriptSite *iface, IActiveScriptError *error) { return S_OK; }
static HRESULT WINAPI Site_OnEnterScript(IActiveScriptSite *iface) { return S_OK; }
static HRESULT WINAPI Site_OnLeaveScript(IActiveScriptSite *iface) { return S_OK; }

static IActiveScriptSiteVtbl SiteVtbl =
{
    Site_QueryInterface, Site_AddRef, Site_Release, Site_GetLCID, Site_GetItemInfo, Site_GetDocVersionString,
    Site_OnScriptTerminate, Site_OnStateChange, Site_OnScriptError, Site_OnEnterScript, Site_OnLeaveScript
};

static IActiveScriptSite Site = { &SiteVtbl };

#define EXEC(Expression, Text, Index) \
    "(function () { var r = " Expression ", m; r.lastIndex = " Index "; m = r.exec('" Text "');" \
    " return (m ? m.index + ':' + m[0] : 'none') + '|' + r.lastIndex; })()"
#define TEST(Expression, Text, Index) \
    "(function () { var r = " Expression ", m; r.lastIndex = " Index "; m = r.test('" Text "');" \
    " return m + '|' + r.lastIndex; })()"
#define ENGINE_OUT_OF_MEMORY 0x40010004
#define APPLY(Length) \
    "(function () { var a = [1, 2]; a.length = " Length "; try { (function () { }).apply(null, a); return 'called'; }" \
    " catch (e) { return 'error'; } })()"
#define APPLY_NATIVE(Length) \
    "(function () { var a = [1, 2]; a.length = " Length "; try { Math.max.apply(null, a); return 'called'; }" \
    " catch (e) { return 'error'; } })()"
#define FUNCTION(Count) \
    "(function () { var s = 'x', a = [], i; for (i = 0; i < 24; i++) s += s; for (i = 0; i < " Count "; i++) a[i] = s;" \
    " a[i] = ''; try { Function.apply(null, a); return 'called'; } catch (e) { return 'error'; } })()"

static const struct
{
    const char *Expression;
    const char *Expected;
    BOOL OutOfMemory;
} Tests[] =
{
    { "'abc'.replace(/(b)/, 'x$1')", "axbc" },
    { "'abc'.replace(/(b)/, 'x$01')", "axbc" },
    { "'abc'.replace(/(b)/, '$01')", "abc" },
    { "'abc'.replace(/(b)/, '01234567$01')", "a01234567bc" },
    { "'abc'.replace(/(b)/, '~~~$01')", "a~~~bc" },
    { "'abc'.replace(/(b)/, 'x$02')", "axb2c" },
    { "'abc'.replace(/(b)/, 'x$10')", "axb0c" },
    { "'abc'.replace(/(b)/, 'x$11')", "axb1c" },
    { "'abc'.replace(/(b)/, 'x$0')", "axbc" },
    { "'abc'.replace(/(b)/, 'x$00')", "axbc" },
    { "'abc'.replace(/(b)/, '$00')", "abc" },
    { "'abc'.replace(/b/, '$00')", "abc" },
    { "'abc'.replace(/b/, 'x$00')", "axbc" },
    { "'abc'.replace(/b/, 'x$01')", "axb1c" },
    { "'0123456789a'.replace(/(0)(1)(2)(3)(4)(5)(6)(7)(8)(9)/, 'x$10')", "x9a" },
    { "'0123456789a'.replace(/(0)(1)(2)(3)(4)(5)(6)(7)(8)(9)/, 'x$09')", "x8a" },
    { "'0123456789a'.replace(/(0)(1)(2)(3)(4)(5)(6)(7)(8)(9)/, 'x$11')", "x01a" },
    { "'0123456789a'.replace(/(0)(1)(2)(3)(4)(5)(6)(7)(8)(9)/, 'x$00')", "x0123456789a" },
    { EXEC("/a/g", "aba", "1"), "2:a|3" },
    { "(function () { var r = /$/g; r.lastIndex = 3; return '' + r.exec('abc').index; })()", "3" },
    { EXEC("/[\\s\\S]/g", "abc", "3"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "4"), "none|0" },
    { EXEC("/$/g", "abc", "4"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "0x3fffffff"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "0x40000000"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "0x40000001"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "0x7ffffffc"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "0x7fffffff"), "none|0" },
    { EXEC("/[\\s\\S]/g", "abc", "-1"), "none|0" },
    { EXEC("/[\\s\\S]/", "abc", "0x7fffffff"), "0:a|1" },
    { TEST("/[\\s\\S]/g", "abc", "4"), "false|0" },
    { TEST("/[\\s\\S]/g", "abc", "0x7fffffff"), "false|0" },
    { "'' + (function () { return arguments.length; }).apply(null, [])", "0" },
    { "'' + (function () { return arguments.length; }).apply(null, [1, 2, 3])", "3" },
    { "'' + (function () { return arguments.length; }).apply(null, new Array(5000))", "5000" },
#ifndef _WIN64
    { APPLY("0x20000000"), "error", TRUE },
    { APPLY("0x20000001"), "error", TRUE },
    { APPLY_NATIVE("0x20000001"), "error", TRUE },
#endif
    { APPLY("0x7fffffff"), "error", TRUE },
    { "'' + Function('a', 'b', 'return a + b')(1, 2)", "3" },
    { "'' + Function('a, b', 'return a + b')(1, 2)", "3" },
    { "'' + Function()()", "undefined" },
    { FUNCTION("64"), "error", TRUE },
    { FUNCTION("128"), "error", TRUE },
    { FUNCTION("256"), "error", TRUE },
};

static const struct
{
    const char *Text;
    ULONG Padding;
    const char *Expected;
} EncodedTests[] =
{
    { "#@~^BwAAAA==vmB~3P8SwEAAA==^#~@", 0, "a1" },
    { "#@~^BwAAAA==vmB~3P8SwEAAA==^#~@ + 'b'", 0, "a1b" },
    { "#@~^CAAAAA==vmB~3P8SwEAAA==^#~@", 0, NULL },
    { "#@~^BgAAAA==vmB~3P8SwEAAA==^#~@", 0, NULL },
    { "#@~^BwAAAA==vmB~3P8", 0, NULL },
    { "#@~^BwAAAA==vmB~3P", 0, NULL },
    { "#@~^BwAAAA==vmB~3@", 0, NULL },
    { "#@~^BwAAAA==", 0, NULL },
    { "#@~^BwAA", 0, NULL },
    { "#@~^////AA==vmB~3P8SwEAAA==^#~@", 0, NULL },
    { "#@~^/////w==vmB~3P8SwEAAA==^#~@", 0, NULL },
    { "#@~^////fw==", 100000, NULL },
    { "#@~^////fw==", 1000000, NULL },
    { "#@~^////fw==", 3000000, NULL },
};

static void Evaluate(const CLSID *Engine, const WCHAR *Code, const char *Name, const char *Expected)
{
    IActiveScriptParse *Parse;
    IActiveScript *Script;
    WCHAR ExpectedW[64];
    EXCEPINFO ExcepInfo;
    VARIANT Result;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(Engine, NULL, CLSCTX_INPROC_SERVER, &IID_IActiveScript, (void **)&Script);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IActiveScript_QueryInterface(Script, &IID_IActiveScriptParse, (void **)&Parse);
    ok(hr == S_OK, "QueryInterface returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Parse->lpVtbl->InitNew(Parse) == S_OK, "InitNew failed\n");
    ok(IActiveScript_SetScriptSite(Script, &Site) == S_OK, "SetScriptSite failed\n");
    ok(IActiveScript_SetScriptState(Script, SCRIPTSTATE_STARTED) == S_OK, "SetScriptState failed\n");

    VariantInit(&Result);
    memset(&ExcepInfo, 0, sizeof(ExcepInfo));
    hr = Parse->lpVtbl->ParseScriptText(Parse, Code, NULL, NULL, NULL, 0, 0, SCRIPTTEXT_ISEXPRESSION, &Result, &ExcepInfo);
    if (Expected)
    {
        MultiByteToWideChar(CP_ACP, 0, Expected, -1, ExpectedW, _countof(ExpectedW));
        ok(hr == S_OK, "%s: hr 0x%08lx\n", Name, hr);
        ok(V_VT(&Result) == VT_BSTR, "%s: vt %u\n", Name, V_VT(&Result));
        if (V_VT(&Result) == VT_BSTR)
            ok(!wcscmp(V_BSTR(&Result), ExpectedW), "%s: got %ls, expected %s\n", Name, V_BSTR(&Result), Expected);
    }
    else
    {
        ok(FAILED(hr), "%s: hr 0x%08lx\n", Name, hr);
    }
    VariantClear(&Result);
    SysFreeString(ExcepInfo.bstrSource);
    SysFreeString(ExcepInfo.bstrDescription);
    SysFreeString(ExcepInfo.bstrHelpFile);
    IActiveScript_Close(Script);
    Parse->lpVtbl->Release(Parse);
    IActiveScript_Release(Script);
    CoUninitialize();
}

static void RunCase(ULONG Index)
{
    ULONG Length, Padding;
    PWSTR Code;

    if (Index < _countof(Tests))
    {
        Length = strlen(Tests[Index].Expression);
        Code = calloc(Length + 1, sizeof(WCHAR));
        MultiByteToWideChar(CP_ACP, 0, Tests[Index].Expression, Length, Code, Length);
        Evaluate(&CLSID_JScriptTest, Code, Tests[Index].Expression, Tests[Index].Expected);
        free(Code);
        return;
    }

    Index -= _countof(Tests);
    Length = strlen(EncodedTests[Index].Text);
    Code = calloc(Length + EncodedTests[Index].Padding + 1, sizeof(WCHAR));
    MultiByteToWideChar(CP_ACP, 0, EncodedTests[Index].Text, Length, Code, Length);
    for (Padding = 0; Padding < EncodedTests[Index].Padding; Padding++)
        Code[Length + Padding] = 'a';
    Evaluate(&CLSID_JScriptEncodeTest, Code, EncodedTests[Index].Text, EncodedTests[Index].Expected);
    free(Code);
}

START_TEST(ScriptLimits)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    DWORD ExitCode;
    ULONG Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunCase(atoi(Arguments[2]));
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Tests) + _countof(EncodedTests); Index++)
    {
        sprintf(CommandLine, "\"%s\" ScriptLimits %lu", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %lu: CreateProcessA failed with %lu\n", Index, GetLastError());
        ok(WaitForSingleObject(Process.hProcess, 120000) == WAIT_OBJECT_0, "Case %lu does not end\n", Index);
        TerminateProcess(Process.hProcess, 1);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0 || broken(ExitCode == ENGINE_OUT_OF_MEMORY && Index < _countof(Tests) && Tests[Index].OutOfMemory),
           "Case %lu ended with 0x%08lx\n", Index, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
