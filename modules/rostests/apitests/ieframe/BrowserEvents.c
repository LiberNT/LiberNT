/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for the browser events of frames and of addresses that no protocol serves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <stdio.h>
#include <objbase.h>
#include <oleauto.h>
#include <exdisp.h>
#include <exdispid.h>
#include <mshtml.h>
#include <servprov.h>
#include <urlmon.h>

typedef struct
{
    DISPID Id;
    INT Browser;
    WCHAR Page[32];
    WCHAR Name[32];
    BOOL HasName;
    LONG State;
} EVENT;

static IWebBrowser2 *s_Top;
static HWND s_Host;
static CHAR s_Folder[MAX_PATH];
static IUnknown *s_Browsers[8];
static INT s_BrowserCount;
static EVENT s_Events[64];
static INT s_EventCount;
static BOOL s_Addresses;
static BOOL s_Cancel;
static INT s_AddressCount;
static BOOL s_FromTop;
static WCHAR s_Address[256];
static LONG s_Status;

static const WCHAR *
FileOf(const WCHAR *Path)
{
    const WCHAR *Slash, *Other;

    if (!Path)
        return L"(null)";
    Slash = wcsrchr(Path, '\\');
    Other = wcsrchr(Path, '/');
    if (Other > Slash)
        Slash = Other;
    return Slash ? Slash + 1 : Path;
}

static INT
BrowserIndex(IUnknown *Object)
{
    IUnknown *Identity = NULL;
    INT i;

    if (!Object || FAILED(IUnknown_QueryInterface(Object, &IID_IUnknown, (void **)&Identity)))
        return -1;
    for (i = 0; i < s_BrowserCount; i++)
    {
        if (s_Browsers[i] == Identity)
        {
            IUnknown_Release(Identity);
            return i;
        }
    }
    if (s_BrowserCount == ARRAYSIZE(s_Browsers))
    {
        IUnknown_Release(Identity);
        return -1;
    }
    s_Browsers[s_BrowserCount] = Identity;
    return s_BrowserCount++;
}

static VOID
CheckFrameBrowser(IDispatch *Dispatch, DISPID Id, const WCHAR *Page)
{
    IServiceProvider *Services = NULL;
    IHTMLDocument2 *Document = NULL;
    IWebBrowser2 *Browser = NULL, *Same = NULL;
    IDispatch *Object = NULL;
    IHTMLWindow2 *Window = NULL;
    IOleObject *Ole = NULL;
    VARIANT_BOOL Value;
    READYSTATE State;
    SHANDLE_PTR Handle = 0;
    BSTR Text = NULL;
    HRESULT hr;
    LONG Loading = Id == DISPID_BEFORENAVIGATE2;

    hr = IDispatch_QueryInterface(Dispatch, &IID_IWebBrowser2, (void **)&Browser);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok(IDispatch_QueryInterface(Dispatch, &IID_IHTMLWindow2, (void **)&Window) == E_NOINTERFACE, "%ls: it is a window\n", Page);
    ok(IDispatch_QueryInterface(Dispatch, &IID_IOleObject, (void **)&Ole) == E_NOINTERFACE, "%ls: it is a control\n", Page);

    ok_hex(IWebBrowser2_get_Application(Browser, &Object), S_OK);
    ok(Object && BrowserIndex((IUnknown *)Object) == BrowserIndex((IUnknown *)Dispatch), "%ls: another application\n", Page);
    if (Object)
        IDispatch_Release(Object);

    Object = NULL;
    ok_hex(IWebBrowser2_get_Parent(Browser, &Object), S_OK);
    ok(Object && SUCCEEDED(IDispatch_QueryInterface(Object, &IID_IHTMLDocument2, (void **)&Document)), "%ls: no parent page\n", Page);
    if (Document)
    {
        ok_hex(IHTMLDocument2_get_URL(Document, &Text), S_OK);
        ok(!wcscmp(FileOf(Text), L"main.htm"), "%ls: parent page %ls\n", Page, FileOf(Text));
        SysFreeString(Text);
        IHTMLDocument2_Release(Document);
    }
    if (Object)
        IDispatch_Release(Object);

    Object = NULL;
    Document = NULL;
    Text = NULL;
    ok_hex(IWebBrowser2_get_Document(Browser, &Object), S_OK);
    ok(Object && SUCCEEDED(IDispatch_QueryInterface(Object, &IID_IHTMLDocument2, (void **)&Document)), "%ls: no document\n", Page);
    if (Document)
    {
        ok_hex(IHTMLDocument2_get_URL(Document, &Text), S_OK);
        if (!Loading)
            ok(!wcscmp(FileOf(Text), Page), "%ls: document %ls\n", Page, FileOf(Text));
        SysFreeString(Text);
        IHTMLDocument2_Release(Document);
    }
    if (Object)
        IDispatch_Release(Object);

    if (!Loading)
    {
        Text = NULL;
        ok_hex(IWebBrowser2_get_LocationURL(Browser, &Text), S_OK);
        ok(!wcscmp(FileOf(Text), Page), "%ls: address %ls\n", Page, FileOf(Text));
        SysFreeString(Text);
        Text = NULL;
        ok_hex(IWebBrowser2_get_LocationName(Browser, &Text), S_OK);
        ok(Text && !wcsncmp(Text, L"title of ", 9) && !wcsncmp(Text + 9, Page, 2), "%ls: title %ls\n", Page, Text);
        SysFreeString(Text);
    }

    State = 9;
    ok_hex(IWebBrowser2_get_ReadyState(Browser, &State), S_OK);
    if (Id == DISPID_NAVIGATECOMPLETE2)
        ok(State == READYSTATE_LOADING, "%ls: state %d\n", Page, State);
    if (Id == DISPID_DOCUMENTCOMPLETE)
        ok(State == READYSTATE_COMPLETE, "%ls: state %d\n", Page, State);

    Value = 9;
    ok_hex(IWebBrowser2_get_TopLevelContainer(Browser, &Value), S_OK);
    ok(Value == VARIANT_FALSE, "%ls: top level %d\n", Page, Value);
    Value = 9;
    ok_hex(IWebBrowser2_get_Visible(Browser, &Value), S_OK);
    ok(Value == VARIANT_FALSE, "%ls: visible %d\n", Page, Value);
    Value = 9;
    ok_hex(IWebBrowser2_get_Silent(Browser, &Value), S_OK);
    ok(Value == VARIANT_FALSE, "%ls: silent %d\n", Page, Value);
    ok_hex(IWebBrowser2_get_HWND(Browser, &Handle), E_FAIL);
    Text = NULL;
    ok_hex(IWebBrowser2_get_Name(Browser, &Text), S_OK);
    ok(Text && !wcscmp(Text, L"Microsoft Web Browser Control"), "%ls: name %ls\n", Page, Text);
    SysFreeString(Text);

    hr = IDispatch_QueryInterface(Dispatch, &IID_IServiceProvider, (void **)&Services);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok_hex(IServiceProvider_QueryService(Services, &IID_IWebBrowserApp, &IID_IWebBrowser2, (void **)&Same), S_OK);
        ok(Same && BrowserIndex((IUnknown *)Same) == BrowserIndex((IUnknown *)Dispatch), "%ls: another browser\n", Page);
        if (Same)
            IWebBrowser2_Release(Same);
        IServiceProvider_Release(Services);
    }
    IWebBrowser2_Release(Browser);
}

static HRESULT WINAPI
Sink_QueryInterface(IDispatch *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IDispatch) && !IsEqualGUID(Iid, &DIID_DWebBrowserEvents2))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
Sink_AddRef(IDispatch *This)
{
    return 2;
}

static ULONG WINAPI
Sink_Release(IDispatch *This)
{
    return 1;
}

static HRESULT WINAPI
Sink_GetTypeInfoCount(IDispatch *This, UINT *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Sink_GetTypeInfo(IDispatch *This, UINT Index, LCID Lcid, ITypeInfo **Info)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Sink_GetIDsOfNames(IDispatch *This, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return E_NOTIMPL;
}

/* The events of addresses that are not files */
static VOID
RecordAddress(DISPID Id, DISPPARAMS *Params)
{
    VARIANT *Url;

    if ((Id != DISPID_BEFORENAVIGATE2 && Id != DISPID_NAVIGATEERROR) || Params->cArgs < 2)
        return;
    Url = &Params->rgvarg[Params->cArgs - 2];
    if (V_VT(Url) == (VT_BYREF | VT_VARIANT))
        Url = V_VARIANTREF(Url);
    if (V_VT(Url) != VT_BSTR || !V_BSTR(Url) || V_BSTR(Url)[1] == ':' || !_wcsnicmp(V_BSTR(Url), L"file:", 5))
        return;
    if (Id == DISPID_NAVIGATEERROR)
    {
        s_Status = V_I4(V_VARIANTREF(&Params->rgvarg[1]));
        return;
    }
    s_AddressCount++;
    s_FromTop = V_DISPATCH(&Params->rgvarg[Params->cArgs - 1]) == (IDispatch *)s_Top;
    lstrcpynW(s_Address, V_BSTR(Url), ARRAYSIZE(s_Address));
    *V_BOOLREF(&Params->rgvarg[0]) = s_Cancel ? VARIANT_TRUE : VARIANT_FALSE;
}

static HRESULT WINAPI
Sink_Invoke(IDispatch *This, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
            EXCEPINFO *Info, UINT *Error)
{
    IDispatch *Browser;
    VARIANT *Url, *Name;
    EVENT *Event;

    if (s_Addresses)
    {
        RecordAddress(Id, Params);
        return S_OK;
    }
    if (Id != DISPID_BEFORENAVIGATE2 && Id != DISPID_NAVIGATECOMPLETE2 && Id != DISPID_DOCUMENTCOMPLETE)
        return S_OK;
    ok(Params->cArgs >= 2 && s_EventCount < (INT)ARRAYSIZE(s_Events), "event %ld with %u arguments\n", Id, Params->cArgs);
    if (Params->cArgs < 2 || s_EventCount == ARRAYSIZE(s_Events))
        return S_OK;
    Browser = V_DISPATCH(&Params->rgvarg[Params->cArgs - 1]);
    Url = &Params->rgvarg[Params->cArgs - 2];
    if (V_VT(Url) == (VT_BYREF | VT_VARIANT))
        Url = V_VARIANTREF(Url);
    Event = &s_Events[s_EventCount++];
    Event->Id = Id;
    Event->Browser = BrowserIndex((IUnknown *)Browser);
    lstrcpynW(Event->Page, FileOf(V_BSTR(Url)), ARRAYSIZE(Event->Page));
    if (Id == DISPID_BEFORENAVIGATE2)
    {
        Name = V_VARIANTREF(&Params->rgvarg[3]);
        ok(V_VT(Name) == VT_BSTR, "%ls: name of type %d\n", Event->Page, V_VT(Name));
        if (V_VT(Name) == VT_BSTR && V_BSTR(Name))
        {
            Event->HasName = TRUE;
            lstrcpynW(Event->Name, V_BSTR(Name), ARRAYSIZE(Event->Name));
        }
    }
    if (Event->Page[0] == 'f')
        CheckFrameBrowser(Browser, Id, Event->Page);
    return S_OK;
}

static IDispatchVtbl s_SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_GetTypeInfoCount, Sink_GetTypeInfo, Sink_GetIDsOfNames, Sink_Invoke
};
static IDispatch s_Sink = { &s_SinkVtbl };

static HRESULT SiteQueryInterface(REFIID Iid, void **Object);

static HRESULT WINAPI
Client_QueryInterface(IOleClientSite *This, REFIID Iid, void **Object)
{
    return SiteQueryInterface(Iid, Object);
}

static ULONG WINAPI
Client_AddRef(IOleClientSite *This)
{
    return 2;
}

static ULONG WINAPI
Client_Release(IOleClientSite *This)
{
    return 1;
}

static HRESULT WINAPI
Client_Unsupported(IOleClientSite *This)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Client_GetMoniker(IOleClientSite *This, DWORD Assign, DWORD Which, IMoniker **Moniker)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Client_GetContainer(IOleClientSite *This, IOleContainer **Container)
{
    *Container = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI
Client_ShowObject(IOleClientSite *This)
{
    return S_OK;
}

static HRESULT WINAPI
Client_OnShowWindow(IOleClientSite *This, BOOL Show)
{
    return S_OK;
}

static IOleClientSiteVtbl s_ClientVtbl =
{
    Client_QueryInterface, Client_AddRef, Client_Release, Client_Unsupported, Client_GetMoniker, Client_GetContainer,
    Client_ShowObject, Client_OnShowWindow, Client_Unsupported
};
static IOleClientSite s_Client = { &s_ClientVtbl };

static HRESULT WINAPI
Place_QueryInterface(IOleInPlaceSite *This, REFIID Iid, void **Object)
{
    return SiteQueryInterface(Iid, Object);
}

static ULONG WINAPI
Place_AddRef(IOleInPlaceSite *This)
{
    return 2;
}

static ULONG WINAPI
Place_Release(IOleInPlaceSite *This)
{
    return 1;
}

static HRESULT WINAPI
Place_GetWindow(IOleInPlaceSite *This, HWND *Window)
{
    *Window = s_Host;
    return S_OK;
}

static HRESULT WINAPI
Place_ContextSensitiveHelp(IOleInPlaceSite *This, BOOL Enter)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Place_Accept(IOleInPlaceSite *This)
{
    return S_OK;
}

static HRESULT WINAPI
Place_GetWindowContext(IOleInPlaceSite *This, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, LPRECT Position,
                       LPRECT Clip, LPOLEINPLACEFRAMEINFO Info)
{
    *Frame = NULL;
    *Window = NULL;
    GetClientRect(s_Host, Position);
    *Clip = *Position;
    Info->fMDIApp = FALSE;
    Info->hwndFrame = s_Host;
    Info->haccel = NULL;
    Info->cAccelEntries = 0;
    return S_OK;
}

static HRESULT WINAPI
Place_Scroll(IOleInPlaceSite *This, SIZE Extent)
{
    return S_OK;
}

static HRESULT WINAPI
Place_OnUIDeactivate(IOleInPlaceSite *This, BOOL Undoable)
{
    return S_OK;
}

static HRESULT WINAPI
Place_OnPosRectChange(IOleInPlaceSite *This, LPCRECT Position)
{
    return S_OK;
}

static IOleInPlaceSiteVtbl s_PlaceVtbl =
{
    Place_QueryInterface, Place_AddRef, Place_Release, Place_GetWindow, Place_ContextSensitiveHelp, Place_Accept, Place_Accept,
    Place_Accept, Place_GetWindowContext, Place_Scroll, Place_OnUIDeactivate, Place_Accept, Place_Accept, Place_Accept,
    Place_OnPosRectChange
};
static IOleInPlaceSite s_Place = { &s_PlaceVtbl };

static HRESULT
SiteQueryInterface(REFIID Iid, void **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IOleClientSite))
        *Object = &s_Client;
    if (IsEqualGUID(Iid, &IID_IOleWindow) || IsEqualGUID(Iid, &IID_IOleInPlaceSite))
        *Object = &s_Place;
    return *Object ? S_OK : E_NOINTERFACE;
}

static VOID
EmptyQueue(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static BOOL
NextMessage(VOID)
{
    MSG Msg;

    if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
        return FALSE;
    TranslateMessage(&Msg);
    DispatchMessageW(&Msg);
    return TRUE;
}

static BOOL
IsComplete(const WCHAR *Page)
{
    INT i;

    for (i = 0; i < s_EventCount; i++)
    {
        if (s_Events[i].Id == DISPID_DOCUMENTCOMPLETE && !wcscmp(s_Events[i].Page, Page))
            return TRUE;
    }
    return FALSE;
}

static VOID
WaitForPage(const WCHAR *Page)
{
    while (!IsComplete(Page) && NextMessage())
        ;
    EmptyQueue();
    ok(IsComplete(Page), "%ls did not complete\n", Page);
}

static BSTR
PageTitle(IWebBrowser2 *Browser)
{
    IHTMLDocument2 *Document = NULL;
    IDispatch *Dispatch = NULL;
    BSTR Title = NULL;

    IWebBrowser2_get_Document(Browser, &Dispatch);
    if (Dispatch)
    {
        IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument2, (void **)&Document);
        IDispatch_Release(Dispatch);
    }
    if (Document)
    {
        IHTMLDocument2_get_title(Document, &Title);
        IHTMLDocument2_Release(Document);
    }
    return Title;
}

/* The title, once it is one of the two */
static BSTR
WaitForTitle(IWebBrowser2 *Browser, const WCHAR *First, const WCHAR *Second)
{
    BSTR Title = PageTitle(Browser);

    while (!Title || (wcscmp(Title, First) && wcscmp(Title, Second)))
    {
        SysFreeString(Title);
        if (!NextMessage())
            return NULL;
        Title = PageTitle(Browser);
    }
    EmptyQueue();
    return Title;
}

static VOID
SavePage(const CHAR *Name, const CHAR *Text)
{
    CHAR Path[MAX_PATH + 32];
    FILE *File;

    sprintf(Path, "%s\\%s", s_Folder, Name);
    File = fopen(Path, "wb");
    ok(File != NULL, "cannot write %s\n", Path);
    if (!File)
        return;
    fputs(Text, File);
    fclose(File);
}

static VOID
DeletePage(const CHAR *Name)
{
    CHAR Path[MAX_PATH + 32];

    sprintf(Path, "%s\\%s", s_Folder, Name);
    DeleteFileA(Path);
}

static VOID
Navigate(const CHAR *Name)
{
    CHAR Path[MAX_PATH + 32];
    WCHAR Wide[MAX_PATH + 32];
    VARIANT Url, Empty;

    sprintf(Path, "%s\\%s", s_Folder, Name);
    MultiByteToWideChar(CP_ACP, 0, Path, -1, Wide, ARRAYSIZE(Wide));
    V_VT(&Url) = VT_BSTR;
    V_BSTR(&Url) = SysAllocString(Wide);
    VariantInit(&Empty);
    s_EventCount = 0;
    ok_hex(IWebBrowser2_Navigate2(s_Top, &Url, &Empty, &Empty, &Empty, &Empty), S_OK);
    VariantClear(&Url);
}

/* Position of the only event of this kind for the page, or -1 */
static INT
FindEvent(DISPID Id, const WCHAR *Page)
{
    INT i, Found = -1, Count = 0;

    for (i = 0; i < s_EventCount; i++)
    {
        if (s_Events[i].Id != Id || wcscmp(s_Events[i].Page, Page))
            continue;
        Found = i;
        Count++;
    }
    ok(Count == 1, "%ls: event %ld came %d times\n", Page, Id, Count);
    return Found;
}

static const WCHAR s_AnyName[] = L"*";

static INT
CheckPage(const WCHAR *Page, const WCHAR *Name)
{
    INT Before = FindEvent(DISPID_BEFORENAVIGATE2, Page);
    INT Navigated = FindEvent(DISPID_NAVIGATECOMPLETE2, Page);
    INT Complete = FindEvent(DISPID_DOCUMENTCOMPLETE, Page);

    ok(Before < Navigated && Navigated < Complete, "%ls: order %d %d %d\n", Page, Before, Navigated, Complete);
    if (Before < 0)
        return -1;
    ok(Name == s_AnyName || (s_Events[Before].HasName == (Name != NULL) && (!Name || !wcscmp(s_Events[Before].Name, Name))), "%ls: name %d %ls\n",
       Page, s_Events[Before].HasName, s_Events[Before].Name);
    if (Navigated >= 0)
        ok(s_Events[Navigated].Browser == s_Events[Before].Browser, "%ls: another browser navigated\n", Page);
    if (Complete >= 0)
        ok(s_Events[Complete].Browser == s_Events[Before].Browser, "%ls: another browser completed\n", Page);
    return s_Events[Before].Browser;
}

START_TEST(FrameEvents)
{
    static const CHAR *const Pages[] = { "main.htm", "f1.htm", "f2.htm", "f3.htm", "plain.htm" };
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    IHTMLFrameBase *Frame = NULL;
    IHTMLDocument3 *Document = NULL;
    IHTMLElement *Element = NULL;
    IOleObject *Object = NULL;
    IDispatch *Dispatch = NULL;
    RECT Rect = { 0, 0, 600, 400 };
    INT First, Second, Main, i;
    DWORD Cookie = 0;
    BSTR Text;
    HRESULT hr;

    ok(SUCCEEDED(OleInitialize(NULL)), "OleInitialize failed\n");
    GetTempPathA(MAX_PATH - 16, s_Folder);
    strcat(s_Folder, "FrameEvents");
    CreateDirectoryA(s_Folder, NULL);
    SavePage("main.htm", "<html><head><title>main</title><script>var loads=0;</script></head><body><iframe id=i1 name=one src=f1.htm onload=\"document.title='frame '+(++loads)\"></iframe>"
                         "<iframe id=i2 src=f2.htm></iframe></body></html>");
    SavePage("f1.htm", "<html><head><title>title of f1</title></head><body>1</body></html>");
    SavePage("f2.htm", "<html><head><title>title of f2</title></head><body>2</body></html>");
    SavePage("f3.htm", "<html><head><title>title of f3</title></head><body>3</body></html>");
    SavePage("plain.htm", "<html><head><title>plain</title></head><body>p</body></html>");

    s_Host = CreateWindowW(L"static", L"FrameEvents", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    hr = CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IOleObject, (void **)&Object);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok_hex(IOleObject_SetClientSite(Object, &s_Client), S_OK);
    ok_hex(IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &s_Client, 0, s_Host, &Rect), S_OK);
    ok_hex(IOleObject_QueryInterface(Object, &IID_IWebBrowser2, (void **)&s_Top), S_OK);
    ok_hex(IWebBrowser2_put_Silent(s_Top, VARIANT_TRUE), S_OK);
    ok_int(BrowserIndex((IUnknown *)s_Top), 0);
    ok_hex(IWebBrowser2_QueryInterface(s_Top, &IID_IConnectionPointContainer, (void **)&Container), S_OK);
    ok_hex(IConnectionPointContainer_FindConnectionPoint(Container, &DIID_DWebBrowserEvents2, &Point), S_OK);
    ok_hex(IConnectionPoint_Advise(Point, (IUnknown *)&s_Sink, &Cookie), S_OK);

    Navigate("main.htm");
    WaitForPage(L"main.htm");
    Main = CheckPage(L"main.htm", NULL);
    First = CheckPage(L"f1.htm", L"one");
    Second = CheckPage(L"f2.htm", NULL);
    ok_int(Main, 0);
    ok(First > 0 && Second > 0 && First != Second, "browsers %d and %d\n", First, Second);
    ok(s_EventCount == 9, "%d events\n", s_EventCount);
    ok(s_EventCount && s_Events[s_EventCount - 1].Id == DISPID_DOCUMENTCOMPLETE && s_Events[s_EventCount - 1].Browser == 0,
       "the page was not the last to complete\n");

    ok_hex(IWebBrowser2_get_Document(s_Top, &Dispatch), S_OK);
    if (Dispatch)
    {
        IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument3, (void **)&Document);
        IDispatch_Release(Dispatch);
    }
    if (Document)
    {
        Text = SysAllocString(L"i1");
        IHTMLDocument3_getElementById(Document, Text, &Element);
        SysFreeString(Text);
        IHTMLDocument3_Release(Document);
    }
    if (Element)
    {
        IHTMLElement_QueryInterface(Element, &IID_IHTMLFrameBase, (void **)&Frame);
        IHTMLElement_Release(Element);
    }
    ok(Frame != NULL, "no frame\n");
    if (Frame)
    {
        s_EventCount = 0;
        Text = SysAllocString(L"f3.htm");
        ok_hex(IHTMLFrameBase_put_src(Frame, Text), S_OK);
        SysFreeString(Text);
        IHTMLFrameBase_Release(Frame);
        SysFreeString(WaitForTitle(s_Top, L"frame 2", L"frame 2"));
        ok_int(CheckPage(L"f3.htm", L"one"), First);
        ok(s_EventCount == 3, "%d events\n", s_EventCount);
    }

    Navigate("plain.htm");
    WaitForPage(L"plain.htm");
    ok_int(CheckPage(L"plain.htm", s_AnyName), 0);
    ok(s_EventCount == 3, "%d events\n", s_EventCount);

    if (First > 0)
    {
        IWebBrowser2 *Left = NULL;

        ok_hex(IUnknown_QueryInterface(s_Browsers[First], &IID_IWebBrowser2, (void **)&Left), S_OK);
        if (Left)
        {
            Dispatch = NULL;
            ok_hex(IWebBrowser2_get_Parent(Left, &Dispatch), E_FAIL);
            ok(!Dispatch, "a frame without a page has a parent\n");
            IWebBrowser2_Release(Left);
        }
    }

    IConnectionPoint_Unadvise(Point, Cookie);
    IConnectionPoint_Release(Point);
    IConnectionPointContainer_Release(Container);
    for (i = 0; i < s_BrowserCount; i++)
        IUnknown_Release(s_Browsers[i]);
    IWebBrowser2_Release(s_Top);
    IOleObject_Close(Object, OLECLOSE_NOSAVE);
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
    DestroyWindow(s_Host);
    for (i = 0; i < (INT)ARRAYSIZE(Pages); i++)
        DeletePage(Pages[i]);
    RemoveDirectoryA(s_Folder);
    OleUninitialize();
}

static VOID
TestAddress(IWebBrowser2 *Browser, const CHAR *Body, const CHAR *Run, const WCHAR *Address, BOOL FromTop, BOOL Cancel)
{
    static CHAR Page[2048];
    static INT Number;
    WCHAR After[32], Failed[32];
    BSTR Title, Place = NULL;

    Number++;
    swprintf(After, ARRAYSIZE(After), L"after %d", Number);
    swprintf(Failed, ARRAYSIZE(Failed), L"failed %d", Number);
    sprintf(Page, "<html><head><title>loading</title></head><body onload=\"setTimeout(function(){try{run();document.title='after %d';}"
                  "catch(e){document.title='failed %d';}},0)\">%s<script>function run(){%s}</script></body></html>", Number, Number, Body, Run);
    SavePage("page.htm", Page);
    s_Cancel = Cancel;
    s_AddressCount = 0;
    s_Status = 0;
    s_Address[0] = UNICODE_NULL;
    Navigate("page.htm");
    s_AddressCount = 0;
    Title = WaitForTitle(Browser, After, Failed);
    ok(s_AddressCount == 1 && !wcscmp(s_Address, Address) && s_FromTop == FromTop,
       "%s, cancel %d: %d events, the last for %ls from the %s\n", Run, Cancel, s_AddressCount, s_Address, s_FromTop ? "page" : "frame");
    ok(Title && !wcscmp(Title, After), "%s, cancel %d: title %ls\n", Run, Cancel, Title ? Title : L"(null)");
    IWebBrowser2_get_LocationURL(Browser, &Place);
    ok(Place && !wcscmp(FileOf(Place), L"page.htm"), "%s, cancel %d: the browser is at %ls\n", Run, Cancel, Place ? Place : L"(null)");
    ok(s_Status == (Cancel ? 0 : INET_E_UNKNOWN_PROTOCOL), "%s, cancel %d: status %08lx\n", Run, Cancel, s_Status);
    SysFreeString(Title);
    SysFreeString(Place);
}

/* The program itself opens an address that no protocol serves */
static VOID
TestHostNavigation(IWebBrowser2 *Browser, BOOL Cancel)
{
    VARIANT Url, Empty;
    BSTR Place = NULL;
    HRESULT hr;

    TestAddress(Browser, "x", "location='foo://Before'", L"foo://Before/", TRUE, TRUE);
    s_Cancel = Cancel;
    s_AddressCount = 0;
    s_Status = 0;
    VariantInit(&Empty);
    V_VT(&Url) = VT_BSTR;
    V_BSTR(&Url) = SysAllocString(L"foo://Host");
    hr = IWebBrowser2_Navigate2(Browser, &Url, &Empty, &Empty, &Empty, &Empty);
    VariantClear(&Url);
    EmptyQueue();
    IWebBrowser2_get_LocationURL(Browser, &Place);
    ok(hr == S_OK && s_AddressCount == 1 && s_FromTop, "host, cancel %d: %08lx, %d events\n", Cancel, hr, s_AddressCount);
    ok(s_Status == (Cancel ? 0 : INET_E_UNKNOWN_PROTOCOL), "host, cancel %d: status %08lx\n", Cancel, s_Status);
    ok(Place && !wcscmp(FileOf(Place), L"page.htm"), "host, cancel %d: the browser is at %ls\n", Cancel, Place ? Place : L"(null)");
    SysFreeString(Place);
}

START_TEST(HostAddresses)
{
    static const struct
    {
        const CHAR *Body;
        const CHAR *Run;
        const WCHAR *Address;
        BOOL FromTop;
    } Tests[] =
    {
        { "x", "location='foo://Loaded'", L"foo://Loaded/", TRUE },
        { "x", "location.href='foo://Loaded'", L"foo://Loaded/", TRUE },
        { "x", "location.replace('foo://Loaded')", L"foo://Loaded/", TRUE },
        { "x", "location.assign('foo://Loaded')", L"foo://Loaded/", TRUE },
        { "x", "document.location='foo://Loaded'", L"foo://Loaded/", TRUE },
        { "x", "location='foo:bar'", L"foo:bar", TRUE },
        { "x", "location='foo:/bar'", L"foo:/bar", TRUE },
        { "x", "location='FOO://ABC/Def'", L"foo://ABC/Def", TRUE },
        { "x", "location='foo://a b/c d?e f'", L"foo://a%20b/c%20d?e%20f", TRUE },
        { "x", "location='foo://a%20b/%C3%A9'", L"foo://a%20b/%C3%A9", TRUE },
        { "x", "location='foo://x?y=1&z=<2>'", L"foo://x/?y=1&z=<2>", TRUE },
        { "x", "location='foo://a/../b/./c'", L"foo://a/b/c", TRUE },
        { "<a id=a href='foo://Link/Path'>l</a>", "document.getElementById('a').click()", L"foo://Link/Path", TRUE },
        { "<form id=f action='foo://Form'><input name=n value=v></form>", "document.getElementById('f').submit()", L"foo://Form/?n=v", TRUE },
        { "<form id=f method=post action='foo://Form'><input name=n value=v></form>", "document.getElementById('f').submit()", L"foo://Form/", TRUE },
        { "<iframe id=i src=inner.htm></iframe>", "document.getElementById('i').src='foo://Frame'", L"foo://Frame/", FALSE },
    };
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    IOleObject *Object = NULL;
    RECT Rect = { 0, 0, 600, 400 };
    DWORD Cookie = 0;
    HRESULT hr;
    INT i;

    ok(SUCCEEDED(OleInitialize(NULL)), "OleInitialize failed\n");
    GetTempPathA(MAX_PATH - 16, s_Folder);
    strcat(s_Folder, "HostAddresses");
    CreateDirectoryA(s_Folder, NULL);
    SavePage("inner.htm", "<html><head><title>inner</title></head><body>i</body></html>");
    s_Host = CreateWindowW(L"static", L"HostAddresses", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    hr = CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IOleObject, (void **)&Object);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok_hex(IOleObject_SetClientSite(Object, &s_Client), S_OK);
    ok_hex(IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &s_Client, 0, s_Host, &Rect), S_OK);
    ok_hex(IOleObject_QueryInterface(Object, &IID_IWebBrowser2, (void **)&s_Top), S_OK);
    ok_hex(IWebBrowser2_put_Silent(s_Top, VARIANT_TRUE), S_OK);
    ok_hex(IWebBrowser2_QueryInterface(s_Top, &IID_IConnectionPointContainer, (void **)&Container), S_OK);
    ok_hex(IConnectionPointContainer_FindConnectionPoint(Container, &DIID_DWebBrowserEvents2, &Point), S_OK);
    ok_hex(IConnectionPoint_Advise(Point, (IUnknown *)&s_Sink, &Cookie), S_OK);

    s_Addresses = TRUE;
    for (i = 0; i < (INT)ARRAYSIZE(Tests); i++)
    {
        TestAddress(s_Top, Tests[i].Body, Tests[i].Run, Tests[i].Address, Tests[i].FromTop, TRUE);
        if (Tests[i].FromTop)
            TestAddress(s_Top, Tests[i].Body, Tests[i].Run, Tests[i].Address, Tests[i].FromTop, FALSE);
    }
    TestHostNavigation(s_Top, TRUE);
    TestHostNavigation(s_Top, FALSE);
    s_Addresses = FALSE;

    IConnectionPoint_Unadvise(Point, Cookie);
    IConnectionPoint_Release(Point);
    IConnectionPointContainer_Release(Container);
    IWebBrowser2_Release(s_Top);
    IOleObject_Close(Object, OLECLOSE_NOSAVE);
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
    DestroyWindow(s_Host);
    DeletePage("page.htm");
    DeletePage("inner.htm");
    RemoveDirectoryA(s_Folder);
    OleUninitialize();
}
