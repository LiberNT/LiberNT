/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run VBScript text in a child process and return what it reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <ole2.h>
#include <initguid.h>
#include <activscp.h>

#ifdef _WIN64
#define ParseInterface IID_IActiveScriptParse64
typedef IActiveScriptParse64 SCRIPT_PARSE;
#define ScriptParse_InitNew IActiveScriptParse64_InitNew
#define ScriptParse_Text IActiveScriptParse64_ParseScriptText
#define ScriptParse_Release IActiveScriptParse64_Release
#else
#define ParseInterface IID_IActiveScriptParse32
typedef IActiveScriptParse32 SCRIPT_PARSE;
#define ScriptParse_InitNew IActiveScriptParse32_InitNew
#define ScriptParse_Text IActiveScriptParse32_ParseScriptText
#define ScriptParse_Release IActiveScriptParse32_Release
#endif

DEFINE_GUID(CLSID_TestVBScript, 0xb54f3741, 0x5b07, 0x11cf, 0xa4, 0xb0, 0x00, 0xaa, 0x00, 0x4a, 0x55, 0xe8);

typedef struct
{
    PCSTR Name;
    PCSTR Script;
    PCSTR Expected;
} SCRIPT_CASE;

static void
Report(PCWSTR Text)
{
    char Line[1024];

    WideCharToMultiByte(CP_ACP, 0, Text, -1, Line, sizeof(Line), NULL, NULL);
    Line[sizeof(Line) - 1] = 0;
    printf("%s;", Line);
    fflush(stdout);
}

static HRESULT WINAPI
Object_QueryInterface(IDispatch *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IDispatch))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
Object_AddRef(IDispatch *This)
{
    return 2;
}

static ULONG WINAPI
Object_Release(IDispatch *This)
{
    return 1;
}

static HRESULT WINAPI
Object_GetTypeInfoCount(IDispatch *This, UINT *Count)
{
    *Count = 0;
    return S_OK;
}

static HRESULT WINAPI
Object_GetTypeInfo(IDispatch *This, UINT Index, LCID Lcid, ITypeInfo **Info)
{
    *Info = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI
Object_GetIDsOfNames(IDispatch *This, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    if (_wcsicmp(Names[0], L"report"))
        return DISP_E_UNKNOWNNAME;
    Ids[0] = 1;
    return S_OK;
}

static HRESULT WINAPI
Object_Invoke(IDispatch *This, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
              EXCEPINFO *Exception, UINT *ArgError)
{
    VARIANT Text;
    HRESULT hr;

    if (Id != 1 || Params->cArgs != 1)
        return DISP_E_MEMBERNOTFOUND;
    VariantInit(&Text);
    hr = VariantChangeType(&Text, &Params->rgvarg[0], 0, VT_BSTR);
    Report(hr == S_OK ? V_BSTR(&Text) : L"(no text)");
    VariantClear(&Text);
    return S_OK;
}

static IDispatchVtbl ObjectVtbl =
{
    Object_QueryInterface, Object_AddRef, Object_Release, Object_GetTypeInfoCount, Object_GetTypeInfo,
    Object_GetIDsOfNames, Object_Invoke
};
static IDispatch HostObject = { &ObjectVtbl };

static HRESULT WINAPI
Site_QueryInterface(IActiveScriptSite *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IActiveScriptSite))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
Site_AddRef(IActiveScriptSite *This)
{
    return 2;
}

static ULONG WINAPI
Site_Release(IActiveScriptSite *This)
{
    return 1;
}

static HRESULT WINAPI
Site_GetLCID(IActiveScriptSite *This, LCID *Lcid)
{
    *Lcid = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);
    return S_OK;
}

static HRESULT WINAPI
Site_GetItemInfo(IActiveScriptSite *This, LPCOLESTR Name, DWORD Mask, IUnknown **Item, ITypeInfo **Info)
{
    if (Info)
        *Info = NULL;
    if (Mask & SCRIPTINFO_IUNKNOWN)
        *Item = (IUnknown *)&HostObject;
    return S_OK;
}

static HRESULT WINAPI
Site_GetDocVersionString(IActiveScriptSite *This, BSTR *Version)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Site_OnScriptTerminate(IActiveScriptSite *This, const VARIANT *Result, const EXCEPINFO *Exception)
{
    return S_OK;
}

static HRESULT WINAPI
Site_OnStateChange(IActiveScriptSite *This, SCRIPTSTATE State)
{
    return S_OK;
}

static HRESULT WINAPI
Site_OnScriptError(IActiveScriptSite *This, IActiveScriptError *Error)
{
    EXCEPINFO Exception = { 0 };
    WCHAR Text[32];

    IActiveScriptError_GetExceptionInfo(Error, &Exception);
    swprintf(Text, _countof(Text), L"error %lx", Exception.scode);
    Report(Text);
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    return S_OK;
}

static HRESULT WINAPI
Site_OnEnterScript(IActiveScriptSite *This)
{
    return S_OK;
}

static HRESULT WINAPI
Site_OnLeaveScript(IActiveScriptSite *This)
{
    return S_OK;
}

static IActiveScriptSiteVtbl SiteVtbl =
{
    Site_QueryInterface, Site_AddRef, Site_Release, Site_GetLCID, Site_GetItemInfo, Site_GetDocVersionString,
    Site_OnScriptTerminate, Site_OnStateChange, Site_OnScriptError, Site_OnEnterScript, Site_OnLeaveScript
};
static IActiveScriptSite ScriptSite = { &SiteVtbl };

static void
RunScript(PCSTR Script)
{
    IActiveScript *Engine;
    SCRIPT_PARSE *Parse;
    int Length;
    BSTR Text;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_TestVBScript, NULL, CLSCTX_INPROC_SERVER, &IID_IActiveScript, (void **)&Engine);
    if (FAILED(hr))
    {
        printf("no engine %#lx;", hr);
        return;
    }
    IActiveScript_QueryInterface(Engine, &ParseInterface, (void **)&Parse);
    ScriptParse_InitNew(Parse);
    IActiveScript_SetScriptSite(Engine, &ScriptSite);
    IActiveScript_AddNamedItem(Engine, L"test", SCRIPTITEM_ISVISIBLE | SCRIPTITEM_GLOBALMEMBERS);
    IActiveScript_SetScriptState(Engine, SCRIPTSTATE_STARTED);
    Length = MultiByteToWideChar(CP_ACP, 0, Script, -1, NULL, 0);
    Text = SysAllocStringLen(NULL, Length - 1);
    MultiByteToWideChar(CP_ACP, 0, Script, -1, Text, Length);
    ScriptParse_Text(Parse, Text, NULL, NULL, NULL, 0, 0, 0, NULL, NULL);
    SysFreeString(Text);
    Report(L"end");
    IActiveScript_Close(Engine);
    ScriptParse_Release(Parse);
    IActiveScript_Release(Engine);
    Report(L"closed");
    CoUninitialize();
}

static DWORD
ReadChild(PCSTR Test, UINT Index, char *Output, UINT Size)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup;
    HANDLE Read, Write;
    DWORD Count, Used = 0, Code = ~0;

    GetModuleFileNameA(NULL, Path, sizeof(Path));
    sprintf(CommandLine, "\"%s\" %s %u", Path, Test, Index);
    CreatePipe(&Read, &Write, &Inherit, 0);
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
       "CreateProcess failed with %lu\n", GetLastError());
    CloseHandle(Write);
    while (Used < Size - 1 && ReadFile(Read, Output + Used, Size - 1 - Used, &Count, NULL) && Count)
        Used += Count;
    Output[Used] = 0;
    CloseHandle(Read);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static void
RunCases(PCSTR Test, const SCRIPT_CASE *Cases, UINT Count)
{
    char **Arguments, *End, Output[4096];
    DWORD Code;
    UINT Index;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunScript(Cases[atoi(Arguments[2])].Script);
        fflush(stdout);
        ExitProcess(0);
    }
    for (Index = 0; Index < Count; ++Index)
    {
        winetest_push_context("%s", Cases[Index].Name);
        Code = ReadChild(Test, Index, Output, sizeof(Output));
        ok(Code == 0, "The process ended with %#lx\n", Code);
        End = strstr(Output, Cases[Index].Expected);
        ok(End == Output && !strcmp(Output, Cases[Index].Expected), "Got %s, expected %s\n", Output,
           Cases[Index].Expected);
        winetest_pop_context();
    }
}
