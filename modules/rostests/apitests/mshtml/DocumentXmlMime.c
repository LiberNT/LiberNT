/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An XML document reports the display name of its own content type and has no HTML anchors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <shlwapi.h>

static const CHAR XmlMimePage[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=11\">"
    "<script>"
    "function shape() {"
    " var p = new DOMParser(), t = [\"text/xmL\", \"aPPlication/xml\", \"application/xhtml+xml\", \"image/svg+xml\"], r = [];"
    " for (var i = 0; i < t.length; i++) {"
    "  try { r.push(p.parseFromString(\"<a name=\\\"test\\\">wine</a>\", t[i]).mimeType); } catch (e) { r.push(\"exception\"); }"
    " }"
    " try { r.push(String(p.parseFromString(\"<a name=\\\"test\\\">wine</a>\", \"text/xml\").anchors.length)); } catch (e) { r.push(\"exception\"); }"
    " return r.join(\"|\");"
    "}"
    "</script></head>"
    "<body onload=\"external.report(document.documentMode, shape())\">x</body></html>";

static VOID MimeName(PCWSTR ContentType, PWSTR Name, DWORD Length)
{
    WCHAR Key[128] = { 0 }, Extension[64];
    DWORD Size = sizeof(Extension);

    wcscpy(Name, L"File");
    _snwprintf(Key, ARRAYSIZE(Key) - 1, L"MIME\\Database\\Content Type\\%s", ContentType);
    if (SHGetValueW(HKEY_CLASSES_ROOT, Key, L"Extension", NULL, Extension, &Size) != ERROR_SUCCESS)
        return;
    if (!wcscmp(Extension, L".html"))
        wcscpy(Extension, L".htm");
    if (FAILED(AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_FRIENDLYDOCNAME, Extension, NULL, Name, &Length)))
        wcscpy(Name, L"File");
}

typedef struct
{
    IDispatch IDispatch;
    LONG Ref;
    LONG Calls;
    VARIANT Mode;
    VARIANT Result;
} MIME_EXTERNAL;

typedef struct
{
    IOleClientSite IOleClientSite;
    IDocHostUIHandler IDocHostUIHandler;
    LONG Ref;
    IDispatch *External;
} MIME_SITE;

#define EXTERNAL(iface) ((MIME_EXTERNAL *)((CHAR *)(iface) - offsetof(MIME_EXTERNAL, IDispatch)))
#define CLIENT(iface) ((MIME_SITE *)((CHAR *)(iface) - offsetof(MIME_SITE, IOleClientSite)))
#define HANDLER(iface) ((MIME_SITE *)((CHAR *)(iface) - offsetof(MIME_SITE, IDocHostUIHandler)))

static HRESULT WINAPI ExtQueryInterface(IDispatch *iface, REFIID Interface, VOID **Object)
{
    *Object = NULL;
    if (!IsEqualGUID(Interface, &IID_IUnknown) && !IsEqualGUID(Interface, &IID_IDispatch))
        return E_NOINTERFACE;
    *Object = iface;
    IDispatch_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI ExtAddRef(IDispatch *iface) { return InterlockedIncrement(&EXTERNAL(iface)->Ref); }

static ULONG WINAPI ExtRelease(IDispatch *iface)
{
    MIME_EXTERNAL *This = EXTERNAL(iface);
    LONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
    {
        VariantClear(&This->Mode);
        VariantClear(&This->Result);
        HeapFree(GetProcessHeap(), 0, This);
    }
    return Ref;
}

static HRESULT WINAPI ExtGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI ExtGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI ExtGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    if (Count != 1 || wcscmp(Names[0], L"report"))
        return DISP_E_UNKNOWNNAME;
    Ids[0] = 1;
    return S_OK;
}

static HRESULT WINAPI ExtInvoke(IDispatch *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    MIME_EXTERNAL *This = EXTERNAL(iface);

    if (Result)
        VariantInit(Result);
    if (Id != 1 || !(Flags & DISPATCH_METHOD))
        return DISP_E_MEMBERNOTFOUND;
    ok(Parameters->cArgs == 2, "external.report got %u arguments, expected 2\n", Parameters->cArgs);
    if (Parameters->cArgs == 2)
    {
        VariantCopy(&This->Mode, &Parameters->rgvarg[1]);
        VariantCopy(&This->Result, &Parameters->rgvarg[0]);
    }
    This->Calls++;
    return S_OK;
}

static const IDispatchVtbl MimeExternalVtbl =
{
    .QueryInterface = ExtQueryInterface, .AddRef = ExtAddRef, .Release = ExtRelease,
    .GetTypeInfoCount = ExtGetTypeInfoCount, .GetTypeInfo = ExtGetTypeInfo, .GetIDsOfNames = ExtGetIDsOfNames,
    .Invoke = ExtInvoke
};

static HRESULT SiteQuery(MIME_SITE *This, REFIID Interface, VOID **Object)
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

static ULONG SiteRelease(MIME_SITE *This)
{
    LONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

static HRESULT WINAPI ClientQueryInterface(IOleClientSite *iface, REFIID Interface, VOID **Object) { return SiteQuery(CLIENT(iface), Interface, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return InterlockedIncrement(&CLIENT(iface)->Ref); }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return SiteRelease(CLIENT(iface)); }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl MimeClientVtbl =
{
    .QueryInterface = ClientQueryInterface, .AddRef = ClientAddRef, .Release = ClientRelease, .SaveObject = ClientSaveObject,
    .GetMoniker = ClientGetMoniker, .GetContainer = ClientGetContainer, .ShowObject = ClientShowObject,
    .OnShowWindow = ClientOnShowWindow, .RequestNewObjectLayout = ClientRequestNewObjectLayout
};

static HRESULT WINAPI HandlerQueryInterface(IDocHostUIHandler *iface, REFIID Interface, VOID **Object) { return SiteQuery(HANDLER(iface), Interface, Object); }
static ULONG WINAPI HandlerAddRef(IDocHostUIHandler *iface) { return InterlockedIncrement(&HANDLER(iface)->Ref); }
static ULONG WINAPI HandlerRelease(IDocHostUIHandler *iface) { return SiteRelease(HANDLER(iface)); }
static HRESULT WINAPI HandlerShowContextMenu(IDocHostUIHandler *iface, DWORD Id, POINT *Point, IUnknown *Reserved, IDispatch *Dispatch) { return S_FALSE; }
static HRESULT WINAPI HandlerGetHostInfo(IDocHostUIHandler *iface, DOCHOSTUIINFO *Info) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerShowUI(IDocHostUIHandler *iface, DWORD Id, IOleInPlaceActiveObject *Active, IOleCommandTarget *Target,
                                    IOleInPlaceFrame *Frame, IOleInPlaceUIWindow *Window) { return S_OK; }
static HRESULT WINAPI HandlerHideUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HandlerUpdateUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HandlerEnableModeless(IDocHostUIHandler *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI HandlerOnDocWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HandlerOnFrameWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HandlerResizeBorder(IDocHostUIHandler *iface, LPCRECT Border, IOleInPlaceUIWindow *Window, BOOL Frame) { return S_OK; }
static HRESULT WINAPI HandlerTranslateAccelerator(IDocHostUIHandler *iface, LPMSG Message, const GUID *Group, DWORD Id) { return S_FALSE; }
static HRESULT WINAPI HandlerGetOptionKeyPath(IDocHostUIHandler *iface, LPOLESTR *Key, DWORD Reserved) { *Key = NULL; return S_OK; }
static HRESULT WINAPI HandlerGetDropTarget(IDocHostUIHandler *iface, IDropTarget *Drop, IDropTarget **Result) { *Result = NULL; return E_NOTIMPL; }

static HRESULT WINAPI HandlerGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch)
{
    *Dispatch = HANDLER(iface)->External;
    IDispatch_AddRef(*Dispatch);
    return S_OK;
}

static HRESULT WINAPI HandlerTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPWSTR In, LPWSTR *Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI HandlerFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }

static const IDocHostUIHandlerVtbl MimeHandlerVtbl =
{
    .QueryInterface = HandlerQueryInterface, .AddRef = HandlerAddRef, .Release = HandlerRelease,
    .ShowContextMenu = HandlerShowContextMenu, .GetHostInfo = HandlerGetHostInfo, .ShowUI = HandlerShowUI, .HideUI = HandlerHideUI,
    .UpdateUI = HandlerUpdateUI, .EnableModeless = HandlerEnableModeless, .OnDocWindowActivate = HandlerOnDocWindowActivate,
    .OnFrameWindowActivate = HandlerOnFrameWindowActivate, .ResizeBorder = HandlerResizeBorder,
    .TranslateAccelerator = HandlerTranslateAccelerator, .GetOptionKeyPath = HandlerGetOptionKeyPath,
    .GetDropTarget = HandlerGetDropTarget, .GetExternal = HandlerGetExternal, .TranslateUrl = HandlerTranslateUrl,
    .FilterDataObject = HandlerFilterDataObject
};

static VOID LoadPage(IHTMLDocument2 *Document, const CHAR *Page)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        Zero.QuadPart = 0;
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
        IStream_Release(Stream);
    }
    IPersistStreamInit_Release(Persist);
}

START_TEST(DocumentXmlMime)
{
    MIME_EXTERNAL *External;
    MIME_SITE *Site;
    IHTMLDocument2 *Document = NULL;
    IOleObject *Object = NULL;
    VARIANT Value;
    MSG Message;
    HRESULT hr;

    CoInitialize(NULL);
    External = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*External));
    Site = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Site));
    ok(External && Site, "out of memory\n");
    if (!External || !Site)
    {
        CoUninitialize();
        return;
    }
    External->IDispatch.lpVtbl = &MimeExternalVtbl;
    External->Ref = 1;
    Site->IOleClientSite.lpVtbl = &MimeClientVtbl;
    Site->IDocHostUIHandler.lpVtbl = &MimeHandlerVtbl;
    Site->Ref = 1;
    Site->External = &External->IDispatch;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
        ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
        if (Object)
        {
            hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
            ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
        }
        LoadPage(Document, XmlMimePage);
        while (!External->Calls)
        {
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
        }

        ok(External->Calls == 1, "external.report was called %ld times, expected 1\n", External->Calls);
        VariantInit(&Value);
        hr = VariantChangeType(&Value, &External->Mode, 0, VT_I4);
        ok(hr == S_OK && V_I4(&Value) == 11, "documentMode is %ld (vt %u), expected 11\n",
           hr == S_OK ? V_I4(&Value) : -1, V_VT(&External->Mode));
        VariantClear(&Value);
        {
            WCHAR Xml[128], Xhtml[128], Svg[128], Expected[600] = { 0 };

            MimeName(L"text/xml", Xml, ARRAYSIZE(Xml));
            MimeName(L"application/xhtml+xml", Xhtml, ARRAYSIZE(Xhtml));
            MimeName(L"image/svg+xml", Svg, ARRAYSIZE(Svg));
            _snwprintf(Expected, ARRAYSIZE(Expected) - 1, L"%s|%s|%s|%s|0", Xml, Xml, Xhtml, Svg);
            ok(V_VT(&External->Result) == VT_BSTR && !wcscmp(V_BSTR(&External->Result), Expected),
               "XML document mime types and anchors are %S (vt %u), expected %S\n",
               V_VT(&External->Result) == VT_BSTR ? V_BSTR(&External->Result) : L"", V_VT(&External->Result), Expected);
        }

        if (Object)
        {
            IOleObject_SetClientSite(Object, NULL);
            IOleObject_Release(Object);
        }
        IHTMLDocument2_Release(Document);
    }
    SiteRelease(Site);
    IDispatch_Release(&External->IDispatch);
    CoUninitialize();
}
