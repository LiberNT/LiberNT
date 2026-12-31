/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Flags of the calls that page script makes on the object of the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <strsafe.h>

#define MEMBERS 13
#define DISPID_DONE 100

typedef struct
{
    IDispatchEx IDispatchEx;
    IOleClientSite IOleClientSite;
    IDocHostUIHandler IDocHostUIHandler;
    LONG Ref;
    BOOL Extended;
    BOOL Done;
    INT Mode;
    UINT Calls[MEMBERS + 1];
    WORD Flags[MEMBERS + 1];
    BOOL HasResult[MEMBERS + 1];
} HOST;

#define HOST_OF(iface, Member) CONTAINING_RECORD(iface, HOST, Member)

static HRESULT HostQuery(HOST *This, REFIID Interface, VOID **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IOleClientSite))
        *Object = &This->IOleClientSite;
    else if (IsEqualGUID(Interface, &IID_IDocHostUIHandler))
        *Object = &This->IDocHostUIHandler;
    if (!*Object)
        return E_NOINTERFACE;
    InterlockedIncrement(&This->Ref);
    return S_OK;
}

static HRESULT WINAPI ScriptQueryInterface(IDispatchEx *iface, REFIID Interface, VOID **Object)
{
    HOST *This = HOST_OF(iface, IDispatchEx);

    *Object = NULL;
    if (!IsEqualGUID(Interface, &IID_IUnknown) && !IsEqualGUID(Interface, &IID_IDispatch) &&
        !(This->Extended && IsEqualGUID(Interface, &IID_IDispatchEx)))
        return E_NOINTERFACE;
    *Object = iface;
    InterlockedIncrement(&This->Ref);
    return S_OK;
}

static ULONG WINAPI ScriptAddRef(IDispatchEx *iface) { return InterlockedIncrement(&HOST_OF(iface, IDispatchEx)->Ref); }
static ULONG WINAPI ScriptRelease(IDispatchEx *iface) { return InterlockedDecrement(&HOST_OF(iface, IDispatchEx)->Ref); }
static HRESULT WINAPI ScriptGetTypeInfoCount(IDispatchEx *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI ScriptGetTypeInfo(IDispatchEx *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT FindMember(LPCWSTR Name, DISPID *Id)
{
    *Id = DISPID_UNKNOWN;
    if (!wcscmp(Name, L"done"))
        *Id = DISPID_DONE;
    else if (Name[0] == L'm' && Name[1] >= L'1' && Name[1] <= L'9')
        *Id = _wtoi(Name + 1);
    return *Id == DISPID_UNKNOWN ? DISP_E_UNKNOWNNAME : S_OK;
}

static HRESULT WINAPI ScriptGetIDsOfNames(IDispatchEx *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return FindMember(Names[0], Ids);
}

static HRESULT WINAPI ScriptGetDispID(IDispatchEx *iface, BSTR Name, DWORD Flags, DISPID *Id) { return FindMember(Name, Id); }

static HRESULT WINAPI ScriptInvokeEx(IDispatchEx *iface, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                     VARIANT *Result, EXCEPINFO *Error, IServiceProvider *Caller)
{
    HOST *This = HOST_OF(iface, IDispatchEx);
    VARIANT Mode;

    if (Result)
        VariantInit(Result);
    if (Id == DISPID_DONE && (Flags & DISPATCH_METHOD))
    {
        VariantInit(&Mode);
        if (Parameters->cArgs == 1 && SUCCEEDED(VariantChangeType(&Mode, &Parameters->rgvarg[0], 0, VT_I4)))
            This->Mode = V_I4(&Mode);
        This->Done = TRUE;
        return S_OK;
    }
    if (Id < 1 || Id > MEMBERS)
        return DISP_E_MEMBERNOTFOUND;
    /* a member may be read before it is called: the read of a method fails */
    if (Flags == DISPATCH_PROPERTYGET && Id != MEMBERS)
        return DISP_E_MEMBERNOTFOUND;
    This->Calls[Id]++;
    This->Flags[Id] = Flags;
    This->HasResult[Id] = Result != NULL;
    if (Result)
    {
        V_VT(Result) = VT_BSTR;
        V_BSTR(Result) = SysAllocString(L"Value");
    }
    return S_OK;
}

static HRESULT WINAPI ScriptInvoke(IDispatchEx *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                   VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    return ScriptInvokeEx(iface, Id, Lcid, Flags, Parameters, Result, Error, NULL);
}

static HRESULT WINAPI ScriptDeleteMemberByName(IDispatchEx *iface, BSTR Name, DWORD Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ScriptDeleteMemberByDispID(IDispatchEx *iface, DISPID Id) { return E_NOTIMPL; }
static HRESULT WINAPI ScriptGetMemberProperties(IDispatchEx *iface, DISPID Id, DWORD Fetch, DWORD *Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ScriptGetMemberName(IDispatchEx *iface, DISPID Id, BSTR *Name) { return E_NOTIMPL; }
static HRESULT WINAPI ScriptGetNextDispID(IDispatchEx *iface, DWORD Flags, DISPID Id, DISPID *Next) { return E_NOTIMPL; }
static HRESULT WINAPI ScriptGetNameSpaceParent(IDispatchEx *iface, IUnknown **Parent) { return E_NOTIMPL; }

static const IDispatchExVtbl ScriptVtbl =
{
    ScriptQueryInterface, ScriptAddRef, ScriptRelease, ScriptGetTypeInfoCount, ScriptGetTypeInfo, ScriptGetIDsOfNames,
    ScriptInvoke, ScriptGetDispID, ScriptInvokeEx, ScriptDeleteMemberByName, ScriptDeleteMemberByDispID,
    ScriptGetMemberProperties, ScriptGetMemberName, ScriptGetNextDispID, ScriptGetNameSpaceParent
};

static HRESULT WINAPI SiteQueryInterface(IOleClientSite *iface, REFIID Interface, VOID **Object)
{
    return HostQuery(HOST_OF(iface, IOleClientSite), Interface, Object);
}

static ULONG WINAPI SiteAddRef(IOleClientSite *iface) { return InterlockedIncrement(&HOST_OF(iface, IOleClientSite)->Ref); }
static ULONG WINAPI SiteRelease(IOleClientSite *iface) { return InterlockedDecrement(&HOST_OF(iface, IOleClientSite)->Ref); }
static HRESULT WINAPI SiteSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI SiteGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI SiteShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI SiteRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl SiteVtbl =
{
    SiteQueryInterface, SiteAddRef, SiteRelease, SiteSaveObject, SiteGetMoniker, SiteGetContainer, SiteShowObject,
    SiteOnShowWindow, SiteRequestNewObjectLayout
};

static HRESULT WINAPI UiQueryInterface(IDocHostUIHandler *iface, REFIID Interface, VOID **Object)
{
    return HostQuery(HOST_OF(iface, IDocHostUIHandler), Interface, Object);
}

static ULONG WINAPI UiAddRef(IDocHostUIHandler *iface) { return InterlockedIncrement(&HOST_OF(iface, IDocHostUIHandler)->Ref); }
static ULONG WINAPI UiRelease(IDocHostUIHandler *iface) { return InterlockedDecrement(&HOST_OF(iface, IDocHostUIHandler)->Ref); }
static HRESULT WINAPI UiShowContextMenu(IDocHostUIHandler *iface, DWORD Id, POINT *Point, IUnknown *Reserved, IDispatch *Dispatch) { return S_FALSE; }
static HRESULT WINAPI UiGetHostInfo(IDocHostUIHandler *iface, DOCHOSTUIINFO *Info) { return E_NOTIMPL; }
static HRESULT WINAPI UiShowUI(IDocHostUIHandler *iface, DWORD Id, IOleInPlaceActiveObject *Active, IOleCommandTarget *Target,
                               IOleInPlaceFrame *Frame, IOleInPlaceUIWindow *Window) { return S_OK; }
static HRESULT WINAPI UiHideUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI UiUpdateUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI UiEnableModeless(IDocHostUIHandler *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI UiOnDocWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI UiOnFrameWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI UiResizeBorder(IDocHostUIHandler *iface, LPCRECT Border, IOleInPlaceUIWindow *Window, BOOL Frame) { return S_OK; }
static HRESULT WINAPI UiTranslateAccelerator(IDocHostUIHandler *iface, LPMSG Message, const GUID *Group, DWORD Id) { return S_FALSE; }
static HRESULT WINAPI UiGetOptionKeyPath(IDocHostUIHandler *iface, LPOLESTR *Key, DWORD Reserved) { *Key = NULL; return S_OK; }
static HRESULT WINAPI UiGetDropTarget(IDocHostUIHandler *iface, IDropTarget *Drop, IDropTarget **Result) { *Result = NULL; return E_NOTIMPL; }

static HRESULT WINAPI UiGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch)
{
    *Dispatch = (IDispatch *)&HOST_OF(iface, IDocHostUIHandler)->IDispatchEx;
    IDispatch_AddRef(*Dispatch);
    return S_OK;
}

static HRESULT WINAPI UiTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPWSTR In, LPWSTR *Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI UiFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }

static const IDocHostUIHandlerVtbl UiVtbl =
{
    UiQueryInterface, UiAddRef, UiRelease, UiShowContextMenu, UiGetHostInfo, UiShowUI, UiHideUI, UiUpdateUI, UiEnableModeless,
    UiOnDocWindowActivate, UiOnFrameWindowActivate, UiResizeBorder, UiTranslateAccelerator, UiGetOptionKeyPath, UiGetDropTarget,
    UiGetExternal, UiTranslateUrl, UiFilterDataObject
};

static const struct { PCSTR Script; WORD Flags; BOOL HasResult; } Cases[MEMBERS] =
{
    { "external.m1();", DISPATCH_METHOD, FALSE },
    { "external.m2('x');", DISPATCH_METHOD, FALSE },
    { "v = external.m3();", DISPATCH_METHOD, TRUE },
    { "v = external.m4('x');", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "v = external.m5('x', 1);", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "if (external.m6('x')) v = 1;", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "external.m7('x').toLowerCase();", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "(function () { return external.m8('x'); })();", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "v = external['m9']('x');", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "o = external; v = o.m10('x');", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "v = external.m11(undefined);", DISPATCH_METHOD | DISPATCH_PROPERTYGET, TRUE },
    { "(function () { return external.m12(); })();", DISPATCH_METHOD, TRUE },
    { "v = external.m13;", DISPATCH_PROPERTYGET, TRUE },
};

static void CheckHostCalls(INT Mode, BOOL Extended)
{
    HOST Host = { { &ScriptVtbl }, { &SiteVtbl }, { &UiVtbl }, 1, Extended };
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IOleObject *Object = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    DWORD Start = GetTickCount();
    CHAR Page[2048];
    MSG Message;
    HRESULT hr;
    UINT i;

    StringCchPrintfA(Page, ARRAYSIZE(Page), "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">"
                     "<title>calls</title><script>var v, o;\n", Mode);
    for (i = 0; i < MEMBERS; i++)
    {
        StringCchCatA(Page, ARRAYSIZE(Page), "try { ");
        StringCchCatA(Page, ARRAYSIZE(Page), Cases[i].Script);
        StringCchCatA(Page, ARRAYSIZE(Page), " } catch (e) { }\n");
    }
    StringCchCatA(Page, ARRAYSIZE(Page), "external.done(document.documentMode);</script></head><body></body></html>");

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Object && Persist && Stream)
    {
        hr = IOleObject_SetClientSite(Object, &Host.IOleClientSite);
        ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
        IStream_Write(Stream, Page, lstrlenA(Page), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
        while (!Host.Done && GetTickCount() - Start < 20000)
        {
            MsgWaitForMultipleObjectsEx(0, NULL, 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
        }
        IOleObject_SetClientSite(Object, NULL);
    }
    ok(Host.Done, "The script of the page did not end\n");
    ok(Host.Mode == Mode, "The document mode is %d, expected %d\n", Host.Mode, Mode);
    for (i = 0; i < MEMBERS; i++)
    {
        ok(Host.Calls[i + 1] == 1, "%s: %u calls, expected 1\n", Cases[i].Script, Host.Calls[i + 1]);
        ok(Host.Flags[i + 1] == Cases[i].Flags, "%s: flags %x, expected %x\n", Cases[i].Script, Host.Flags[i + 1], Cases[i].Flags);
        ok(Host.HasResult[i + 1] == Cases[i].HasResult, "%s: %s result pointer\n", Cases[i].Script,
           Host.HasResult[i + 1] ? "unexpected" : "no");
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
}

START_TEST(HostCallFlags)
{
    static const INT Modes[] = { 7, 8, 9, 10, 11 };
    UINT i, Extended;

    CoInitialize(NULL);
    for (i = 0; i < ARRAYSIZE(Modes); i++)
    {
        for (Extended = 0; Extended < 2; Extended++)
        {
            winetest_push_context("mode %d, %s", Modes[i], Extended ? "IDispatchEx" : "IDispatch");
            CheckHostCalls(Modes[i], Extended);
            winetest_pop_context();
        }
    }
    CoUninitialize();
}
