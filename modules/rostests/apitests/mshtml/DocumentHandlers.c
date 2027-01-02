/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument on* handler properties of the document, the window and elements, fired by the view's
 *              mouse, keyboard, focus, size and scroll, by the ready state, stop and unload, and by fireEvent
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <olectl.h>
#include <docobj.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <strsafe.h>

static const CHAR Page[] =
    "<html><head><title>handlers</title></head><body style=\"margin:0\">"
    "<div id=t style=\"height:100px\">target</div>"
    "<a id=l href=\"#moved\" style=\"display:block;height:40px\">link</a>"
    "<input id=s style=\"height:20px\">"
    "<div id=f style=\"height:3000px\">tall</div>"
    "</body></html>";

#define TARGET_X 10
#define TARGET_Y 10
#define LINK_Y 120
#define TALL_Y 400

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID WaitMessage_(VOID)
{
    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
}

static LONG ReadyState(IUnknown *Document)
{
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    VARIANT Value;
    LONG State = -1;

    if (FAILED(IUnknown_QueryInterface(Document, &IID_IDispatch, (VOID **)&Dispatch)))
        return -1;
    VariantInit(&Value);
    if (SUCCEEDED(IDispatch_Invoke(Dispatch, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                                   &NoArgs, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4)
        State = V_I4(&Value);
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
    return State;
}

static VOID WaitComplete(IUnknown *Document)
{
    for (;;)
    {
        Pump();
        if (ReadyState(Document) == READYSTATE_COMPLETE)
            return;
        WaitMessage_();
    }
}

static IStream *TextStream(const CHAR *Text)
{
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };

    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
        return NULL;
    IStream_Write(Stream, Text, (ULONG)strlen(Text), NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Stream;
}

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = TextStream(Text);
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

static HRESULT Exec(IHTMLWindow2 *Window, LPCWSTR Code)
{
    BSTR Text = SysAllocString(Code), Language = SysAllocString(L"javascript");
    VARIANT Result;
    HRESULT hr;

    VariantInit(&Result);
    hr = IHTMLWindow2_execScript(Window, Text, Language, &Result);
    VariantClear(&Result);
    SysFreeString(Text);
    SysFreeString(Language);
    return hr;
}

/* ---------------- a handler object that records what window.event says ---------------- */

typedef struct
{
    IDispatch IDispatch;
    LONG Calls;
    LONG Order;
    BOOL Cancel;
    LONG KeyCode;
    LONG FirstKeyCode;
    WCHAR Type[32];
    WCHAR Source[32];
    WCHAR FirstSource[32];
    WCHAR Property[32];
    WCHAR State[32];
} HANDLER;

static IHTMLDocument2 *g_Document;
static IHTMLWindow2 *g_Window;
static LONG g_Order;

static VOID CopyText(WCHAR *Buffer, SIZE_T Size, BSTR Text)
{
    StringCchCopyW(Buffer, Size, Text ? Text : L"");
}

static VOID ReadSource(IHTMLEventObj *Event, WCHAR *Buffer, SIZE_T Size)
{
    IHTMLElement *Source = NULL;
    BSTR Text = NULL;

    Buffer[0] = 0;
    if (FAILED(IHTMLEventObj_get_srcElement(Event, &Source)) || !Source)
        return;
    if (SUCCEEDED(IHTMLElement_get_id(Source, &Text)) && Text && *Text)
        CopyText(Buffer, Size, Text);
    else
    {
        SysFreeString(Text);
        Text = NULL;
        if (SUCCEEDED(IHTMLElement_get_tagName(Source, &Text)))
            CopyText(Buffer, Size, Text);
    }
    SysFreeString(Text);
    IHTMLElement_Release(Source);
}

static HRESULT WINAPI HandlerQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI HandlerAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI HandlerRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI HandlerGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI HandlerGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerGetIDsOfNames(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI HandlerInvoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                    VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    HANDLER *This = CONTAINING_RECORD(iface, HANDLER, IDispatch);
    IHTMLEventObj *Event = NULL;
    IHTMLEventObj2 *Event2 = NULL;
    BSTR Text = NULL;

    if (Id != DISPID_VALUE)
        return DISP_E_MEMBERNOTFOUND;
    This->Calls++;
    This->Order = ++g_Order;
    This->Type[0] = This->Source[0] = This->Property[0] = This->State[0] = 0;
    This->KeyCode = 0;
    if (g_Window && SUCCEEDED(IHTMLWindow2_get_event(g_Window, &Event)) && Event)
    {
        if (SUCCEEDED(IHTMLEventObj_get_type(Event, &Text)))
            CopyText(This->Type, ARRAYSIZE(This->Type), Text);
        SysFreeString(Text);
        Text = NULL;
        ReadSource(Event, This->Source, ARRAYSIZE(This->Source));
        IHTMLEventObj_get_keyCode(Event, &This->KeyCode);
        if (SUCCEEDED(IHTMLEventObj_QueryInterface(Event, &IID_IHTMLEventObj2, (VOID **)&Event2)) && Event2)
        {
            if (SUCCEEDED(IHTMLEventObj2_get_propertyName(Event2, &Text)))
                CopyText(This->Property, ARRAYSIZE(This->Property), Text);
            SysFreeString(Text);
            Text = NULL;
            IHTMLEventObj2_Release(Event2);
        }
        IHTMLEventObj_Release(Event);
    }
    if (This->Calls == 1)
    {
        StringCchCopyW(This->FirstSource, ARRAYSIZE(This->FirstSource), This->Source);
        This->FirstKeyCode = This->KeyCode;
    }
    if (g_Document && SUCCEEDED(IHTMLDocument2_get_readyState(g_Document, &Text)))
        CopyText(This->State, ARRAYSIZE(This->State), Text);
    SysFreeString(Text);
    if (Result && This->Cancel)
    {
        V_VT(Result) = VT_BOOL;
        V_BOOL(Result) = VARIANT_FALSE;
    }
    return S_OK;
}

static const IDispatchVtbl HandlerVtbl = {
    HandlerQI, HandlerAddRef, HandlerRelease, HandlerGetTypeInfoCount, HandlerGetTypeInfo, HandlerGetIDsOfNames,
    HandlerInvoke
};

static VOID InitHandler(HANDLER *Handler)
{
    ZeroMemory(Handler, sizeof(*Handler));
    Handler->IDispatch.lpVtbl = &HandlerVtbl;
}

static VARIANT HandlerValue(HANDLER *Handler)
{
    VARIANT Value;

    V_VT(&Value) = Handler ? VT_DISPATCH : VT_NULL;
    if (Handler)
        V_DISPATCH(&Value) = &Handler->IDispatch;
    return Value;
}

static BOOL Saw(const HANDLER *Handler, LPCWSTR Type, LPCWSTR Source)
{
    return !wcscmp(Handler->Type, Type) && (!Source || !wcscmp(Handler->Source, Source));
}

/* ---------------- a container that in-place activates the document ---------------- */

typedef struct
{
    IOleClientSite IOleClientSite;
    IOleInPlaceSite IOleInPlaceSite;
    HWND Window;
} HOST;

static HOST g_Host;

static HRESULT HostQuery(REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &g_Host.IOleClientSite;
    else if (IsEqualIID(Iid, &IID_IOleWindow) || IsEqualIID(Iid, &IID_IOleInPlaceSite))
        *Object = &g_Host.IOleInPlaceSite;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    return S_OK;
}

static HRESULT WINAPI ClientQI(IOleClientSite *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return 2; }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return 1; }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker)
{
    *Moniker = NULL;
    return E_NOTIMPL;
}
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return E_NOTIMPL; }

static const IOleClientSiteVtbl ClientVtbl = {
    ClientQI, ClientAddRef, ClientRelease, ClientSaveObject, ClientGetMoniker, ClientGetContainer, ClientShowObject,
    ClientOnShowWindow, ClientRequestNewObjectLayout
};

static HRESULT WINAPI InPlaceQI(IOleInPlaceSite *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI InPlaceAddRef(IOleInPlaceSite *iface) { return 2; }
static ULONG WINAPI InPlaceRelease(IOleInPlaceSite *iface) { return 1; }
static HRESULT WINAPI InPlaceGetWindow(IOleInPlaceSite *iface, HWND *Window) { *Window = g_Host.Window; return S_OK; }
static HRESULT WINAPI InPlaceHelp(IOleInPlaceSite *iface, BOOL Enter) { return S_OK; }
static HRESULT WINAPI InPlaceCanActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnUIActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceWindowContext(IOleInPlaceSite *iface, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window,
                                           LPRECT Position, LPRECT Clip, LPOLEINPLACEFRAMEINFO Info)
{
    *Frame = NULL;
    *Window = NULL;
    SetRect(Position, 0, 0, 400, 300);
    SetRect(Clip, 0, 0, 400, 300);
    return S_OK;
}
static HRESULT WINAPI InPlaceScroll(IOleInPlaceSite *iface, SIZE Extent) { return S_OK; }
static HRESULT WINAPI InPlaceOnUIDeactivate(IOleInPlaceSite *iface, BOOL Undoable) { return S_OK; }
static HRESULT WINAPI InPlaceOnDeactivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceDiscardUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceDeactivateAndUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnPosRectChange(IOleInPlaceSite *iface, LPCRECT Rect) { return S_OK; }

static const IOleInPlaceSiteVtbl InPlaceVtbl = {
    InPlaceQI, InPlaceAddRef, InPlaceRelease, InPlaceGetWindow, InPlaceHelp, InPlaceCanActivate, InPlaceOnActivate,
    InPlaceOnUIActivate, InPlaceWindowContext, InPlaceScroll, InPlaceOnUIDeactivate, InPlaceOnDeactivate,
    InPlaceDiscardUndo, InPlaceDeactivateAndUndo, InPlaceOnPosRectChange
};

static LRESULT WINAPI HostProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID InitHost(VOID)
{
    WNDCLASSW Class = { 0 };

    ZeroMemory(&g_Host, sizeof(g_Host));
    g_Host.IOleClientSite.lpVtbl = &ClientVtbl;
    g_Host.IOleInPlaceSite.lpVtbl = &InPlaceVtbl;
    Class.lpfnWndProc = HostProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntWebHandlersHost";
    RegisterClassW(&Class);
    g_Host.Window = CreateWindowW(L"LntWebHandlersHost", L"host", WS_OVERLAPPEDWINDOW, 0, 0, 420, 340, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);
}

/* ---------------- the view and an ordering barrier ---------------- */

static HWND g_View;
static HANDLER g_Sentinel;

static IHTMLElement *ById(LPCWSTR Id)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    BSTR Name = SysAllocString(Id);

    if (SUCCEEDED(IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument3, (VOID **)&Document3)))
    {
        IHTMLDocument3_getElementById(Document3, Name, &Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Name);
    return Element;
}

static HWND Field(VOID)
{
    return FindWindowExW(g_View, NULL, L"Edit", NULL);
}

static VOID Barrier(VOID)
{
    LONG Target = g_Sentinel.Calls + 1;
    HWND Edit = Field();

    SendMessageW(g_View, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(Edit), EN_CHANGE), (LPARAM)Edit);
    while (g_Sentinel.Calls < Target)
    {
        Pump();
        if (g_Sentinel.Calls >= Target)
            break;
        WaitMessage_();
    }
}

static VOID Click(INT X, INT Y)
{
    SendMessageW(g_View, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(X, Y));
    SendMessageW(g_View, WM_LBUTTONUP, 0, MAKELPARAM(X, Y));
}

static VOID AttachElement(IHTMLElement *Element, LPCWSTR Name, HANDLER *Handler, BOOL Attach)
{
    IHTMLElement2 *Element2 = NULL;
    VARIANT_BOOL Attached = VARIANT_FALSE;
    BSTR Type = SysAllocString(Name);
    HRESULT hr;

    IHTMLElement_QueryInterface(Element, &IID_IHTMLElement2, (VOID **)&Element2);
    if (Element2)
    {
        if (Attach)
        {
            hr = IHTMLElement2_attachEvent(Element2, Type, &Handler->IDispatch, &Attached);
            ok(hr == S_OK && Attached == VARIANT_TRUE, "attachEvent(%ls) returned %08lx %d\n", Name, hr, Attached);
        }
        else
            IHTMLElement2_detachEvent(Element2, Type, &Handler->IDispatch);
        IHTMLElement2_Release(Element2);
    }
    SysFreeString(Type);
}

/* ---------------- window focus and blur from the view ---------------- */

static VOID TestFocus(VOID)
{
    static HANDLER Focus, Blur;

    InitHandler(&Focus);
    InitHandler(&Blur);
    IHTMLWindow2_put_onfocus(g_Window, HandlerValue(&Focus));
    IHTMLWindow2_put_onblur(g_Window, HandlerValue(&Blur));
    SendMessageW(g_View, WM_SETFOCUS, 0, 0);
    SendMessageW(g_View, WM_KILLFOCUS, 0, 0);
    Barrier();
    ok(Focus.Calls == 1 && Saw(&Focus, L"focus", NULL), "window onfocus: %ld calls, type %ls\n", Focus.Calls, Focus.Type);
    ok(Blur.Calls == 1 && Saw(&Blur, L"blur", NULL), "window onblur: %ld calls, type %ls\n", Blur.Calls, Blur.Type);
    IHTMLWindow2_put_onfocus(g_Window, HandlerValue(NULL));
    IHTMLWindow2_put_onblur(g_Window, HandlerValue(NULL));
}

/* ---------------- mouse buttons, order and replacement ---------------- */

static VOID TestClick(VOID)
{
    IHTMLElement *Target = ById(L"t");
    IHTMLDocument3 *Document3 = NULL;
    static HANDLER Down, Up, Old, DocClick, ElementClick, First, Second, Select, Witness;
    VARIANT_BOOL Attached = VARIANT_FALSE;
    BSTR Type = SysAllocString(L"onclick");
    VARIANT Got;

    ok(Target != NULL, "no element t\n");
    if (!Target)
        return;
    InitHandler(&Down);
    InitHandler(&Up);
    InitHandler(&Old);
    InitHandler(&DocClick);
    InitHandler(&ElementClick);
    InitHandler(&First);
    InitHandler(&Second);
    InitHandler(&Select);
    InitHandler(&Witness);
    IHTMLDocument2_put_onclick(g_Document, HandlerValue(&Old));
    IHTMLDocument2_put_onclick(g_Document, HandlerValue(&DocClick));
    AttachElement(Target, L"onclick", &First, TRUE);
    AttachElement(Target, L"onclick", &Second, TRUE);
    IHTMLElement_put_onclick(Target, HandlerValue(&ElementClick));
    IHTMLElement_put_onmousedown(Target, HandlerValue(&Down));
    IHTMLDocument2_put_onmouseup(g_Document, HandlerValue(&Up));
    IHTMLDocument2_put_onselectstart(g_Document, HandlerValue(&Select));

    Click(TARGET_X, TARGET_Y);
    Barrier();
    ok(Down.Calls == 1 && Saw(&Down, L"mousedown", L"t"), "element onmousedown: %ld calls, %ls on %ls\n", Down.Calls,
       Down.Type, Down.Source);
    ok(Up.Calls == 1 && Saw(&Up, L"mouseup", L"t"), "document onmouseup: %ld calls, %ls on %ls\n", Up.Calls, Up.Type,
       Up.Source);
    ok(DocClick.Calls == 1 && Old.Calls == 0 && Saw(&DocClick, L"click", L"t"),
       "document onclick: %ld calls (replaced handler %ld), %ls on %ls\n", DocClick.Calls, Old.Calls, DocClick.Type,
       DocClick.Source);
    /* Not confirmed on Windows 11: dll/win32/mshtml/htmlevent.c:call_event_handlers */
    ok(ElementClick.Calls == 1 && First.Calls == 1 && Second.Calls == 1 && ElementClick.Order < Second.Order &&
       Second.Order < First.Order, "element onclick ran %ld at %ld, attached ran %ld at %ld and %ld at %ld\n",
       ElementClick.Calls, ElementClick.Order, First.Calls, First.Order, Second.Calls, Second.Order);
    /* Not confirmed on Windows 11: dll/win32/mshtml/htmlevent.c:event_info */
    ok(Select.Calls == 1 && Saw(&Select, L"selectstart", L"t"), "document onselectstart: %ld calls, %ls on %ls\n",
       Select.Calls, Select.Type, Select.FirstSource);

    IHTMLDocument2_put_onclick(g_Document, HandlerValue(NULL));
    IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (Document3)
        IHTMLDocument3_attachEvent(Document3, Type, &Witness.IDispatch, &Attached);
    Click(TARGET_X, TARGET_Y);
    Barrier();
    VariantInit(&Got);
    IHTMLDocument2_get_onclick(g_Document, &Got);
    ok(Witness.Calls == 1 && DocClick.Calls == 1 && V_VT(&Got) == VT_NULL,
       "after clearing onclick: attached %ld, cleared handler %ld calls, get gave vt %u\n", Witness.Calls,
       DocClick.Calls, V_VT(&Got));
    VariantClear(&Got);

    if (Document3)
    {
        IHTMLDocument3_detachEvent(Document3, Type, &Witness.IDispatch);
        IHTMLDocument3_Release(Document3);
    }
    AttachElement(Target, L"onclick", &First, FALSE);
    AttachElement(Target, L"onclick", &Second, FALSE);
    IHTMLElement_put_onclick(Target, HandlerValue(NULL));
    IHTMLElement_put_onmousedown(Target, HandlerValue(NULL));
    IHTMLDocument2_put_onmouseup(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onselectstart(g_Document, HandlerValue(NULL));
    SysFreeString(Type);
    IHTMLElement_Release(Target);
}

static VOID TestDoubleClick(VOID)
{
    static HANDLER Double, Clicks;

    InitHandler(&Double);
    InitHandler(&Clicks);
    IHTMLDocument2_put_ondblclick(g_Document, HandlerValue(&Double));
    IHTMLDocument2_put_onclick(g_Document, HandlerValue(&Clicks));
    SendMessageW(g_View, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(TARGET_X, TARGET_Y));
    SendMessageW(g_View, WM_LBUTTONUP, 0, MAKELPARAM(TARGET_X, TARGET_Y));
    SendMessageW(g_View, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(TARGET_X, TARGET_Y));
    SendMessageW(g_View, WM_LBUTTONUP, 0, MAKELPARAM(TARGET_X, TARGET_Y));
    Barrier();
    ok(Double.Calls == 1 && Saw(&Double, L"dblclick", L"t"), "document ondblclick: %ld calls, %ls on %ls\n",
       Double.Calls, Double.Type, Double.Source);
    ok(Clicks.Calls == 1, "a double click gave %ld click events\n", Clicks.Calls);
    IHTMLDocument2_put_ondblclick(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onclick(g_Document, HandlerValue(NULL));
}

static VOID TestHover(VOID)
{
    static HANDLER Over, Move, Out;

    InitHandler(&Over);
    InitHandler(&Move);
    InitHandler(&Out);
    IHTMLDocument2_put_onmouseover(g_Document, HandlerValue(&Over));
    IHTMLDocument2_put_onmousemove(g_Document, HandlerValue(&Move));
    IHTMLDocument2_put_onmouseout(g_Document, HandlerValue(&Out));
    SendMessageW(g_View, WM_MOUSEMOVE, 0, MAKELPARAM(TARGET_X, TARGET_Y));
    Barrier();
    ok(Over.Calls >= 1 && !wcscmp(Over.FirstSource, L"t"), "document onmouseover: %ld calls, first on %ls\n",
       Over.Calls, Over.FirstSource);
    ok(Move.Calls >= 1 && !wcscmp(Move.FirstSource, L"t"), "document onmousemove: %ld calls, first on %ls\n",
       Move.Calls, Move.FirstSource);
    SendMessageW(g_View, WM_MOUSEMOVE, 0, MAKELPARAM(TARGET_X, TALL_Y));
    Barrier();
    ok(Out.Calls >= 1 && !wcscmp(Out.FirstSource, L"t"), "document onmouseout: %ld calls, first on %ls\n", Out.Calls,
       Out.FirstSource);
    IHTMLDocument2_put_onmouseover(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onmousemove(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onmouseout(g_Document, HandlerValue(NULL));
}

static VOID TestContextMenu(VOID)
{
    IHTMLDocument3 *Document3 = NULL;
    POINT Point = { TARGET_X, TARGET_Y };
    static HANDLER Menu;

    InitHandler(&Menu);
    IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (!Document3)
        return;
    IHTMLDocument3_put_oncontextmenu(Document3, HandlerValue(&Menu));
    ClientToScreen(g_View, &Point);
    SendMessageW(g_View, WM_CONTEXTMENU, (WPARAM)g_View, MAKELPARAM(Point.x, Point.y));
    Barrier();
    ok(Menu.Calls == 1 && Saw(&Menu, L"contextmenu", L"t"), "document oncontextmenu: %ld calls, %ls on %ls\n",
       Menu.Calls, Menu.Type, Menu.Source);
    IHTMLDocument3_put_oncontextmenu(Document3, HandlerValue(NULL));
    IHTMLDocument3_Release(Document3);
}

/* ---------------- a handler that returns false cancels the default action ---------------- */

static VOID TestCancelAndDrag(VOID)
{
    IHTMLElement *Link = ById(L"l");
    static HANDLER Cancel, Drag;
    BSTR Url = NULL;
    INT X = TARGET_X + 2 * GetSystemMetrics(SM_CXDRAG) + 2;

    ok(Link != NULL, "no element l\n");
    if (!Link)
        return;
    InitHandler(&Cancel);
    InitHandler(&Drag);
    Cancel.Cancel = TRUE;
    IHTMLElement_put_onclick(Link, HandlerValue(&Cancel));
    Click(TARGET_X, LINK_Y);
    Barrier();
    IHTMLDocument2_get_URL(g_Document, &Url);
    ok(Cancel.Calls == 1 && Url && !wcsstr(Url, L"#moved"), "link onclick returning false: %ld calls, URL %ls\n",
       Cancel.Calls, Url ? Url : L"(null)");
    SysFreeString(Url);

    IHTMLDocument2_put_ondragstart(g_Document, HandlerValue(&Drag));
    SendMessageW(g_View, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(TARGET_X, LINK_Y));
    SendMessageW(g_View, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(X, LINK_Y));
    SendMessageW(g_View, WM_LBUTTONUP, 0, MAKELPARAM(X, LINK_Y));
    Barrier();
    ok(Drag.Calls == 1 && Saw(&Drag, L"dragstart", L"l"), "document ondragstart: %ld calls, %ls on %ls\n", Drag.Calls,
       Drag.Type, Drag.Source);
    IHTMLDocument2_put_ondragstart(g_Document, HandlerValue(NULL));
    IHTMLElement_put_onclick(Link, HandlerValue(NULL));
    IHTMLElement_Release(Link);
}

/* ---------------- keyboard and help ---------------- */

static VOID TestKeys(VOID)
{
    IHTMLElement *Body = NULL;
    static HANDLER Down, Press, Up, BodyHelp, DocumentHelp, WindowHelp;

    IHTMLDocument2_get_body(g_Document, &Body);
    ok(Body != NULL, "no body\n");
    if (!Body)
        return;
    InitHandler(&Down);
    InitHandler(&Press);
    InitHandler(&Up);
    InitHandler(&BodyHelp);
    InitHandler(&DocumentHelp);
    InitHandler(&WindowHelp);
    IHTMLDocument2_put_onkeydown(g_Document, HandlerValue(&Down));
    IHTMLDocument2_put_onkeypress(g_Document, HandlerValue(&Press));
    IHTMLDocument2_put_onkeyup(g_Document, HandlerValue(&Up));
    IHTMLElement_put_onhelp(Body, HandlerValue(&BodyHelp));
    IHTMLDocument2_put_onhelp(g_Document, HandlerValue(&DocumentHelp));
    IHTMLWindow2_put_onhelp(g_Window, HandlerValue(&WindowHelp));
    SendMessageW(g_View, WM_KEYDOWN, 'A', 0x001E0001);
    SendMessageW(g_View, WM_CHAR, 'a', 0x001E0001);
    SendMessageW(g_View, WM_KEYUP, 'A', 0xC01E0001);
    SendMessageW(g_View, WM_KEYDOWN, VK_F1, 0x003B0001);
    Barrier();
    ok(Down.Calls == 2 && Down.FirstKeyCode == 'A' && Down.KeyCode == VK_F1 && Saw(&Down, L"keydown", L"BODY"),
       "document onkeydown: %ld calls, key codes %ld and %ld, %ls on %ls\n", Down.Calls, Down.FirstKeyCode, Down.KeyCode,
       Down.Type, Down.Source);
    ok(Press.Calls == 1 && Press.KeyCode == 'a' && Saw(&Press, L"keypress", L"BODY"),
       "document onkeypress: %ld calls, key code %ld, %ls on %ls\n", Press.Calls, Press.KeyCode, Press.Type, Press.Source);
    ok(Up.Calls == 1 && Up.KeyCode == 'A' && Saw(&Up, L"keyup", L"BODY"), "document onkeyup: %ld calls, key code %ld, %ls\n",
       Up.Calls, Up.KeyCode, Up.Type);
    ok(BodyHelp.Calls == 1 && Saw(&BodyHelp, L"help", L"BODY"), "body onhelp on F1: %ld calls, %ls on %ls\n",
       BodyHelp.Calls, BodyHelp.Type, BodyHelp.Source);
    ok(DocumentHelp.Calls == 1 && BodyHelp.Order < DocumentHelp.Order, "document onhelp: %ld calls at %ld, body at %ld\n",
       DocumentHelp.Calls, DocumentHelp.Order, BodyHelp.Order);
    /* Not confirmed on Windows 11: dll/win32/mshtml/htmldoc.c:HTMLDocumentNode_get_parent_event_target */
    ok(WindowHelp.Calls == 1 && DocumentHelp.Order < WindowHelp.Order, "window onhelp: %ld calls at %ld, document at %ld\n",
       WindowHelp.Calls, WindowHelp.Order, DocumentHelp.Order);
    IHTMLDocument2_put_onkeydown(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onkeypress(g_Document, HandlerValue(NULL));
    IHTMLDocument2_put_onkeyup(g_Document, HandlerValue(NULL));
    IHTMLElement_put_onhelp(Body, HandlerValue(NULL));
    IHTMLDocument2_put_onhelp(g_Document, HandlerValue(NULL));
    IHTMLWindow2_put_onhelp(g_Window, HandlerValue(NULL));
    IHTMLElement_Release(Body);
}

/* ---------------- window resize and scroll ---------------- */

static VOID TestResizeAndScroll(VOID)
{
    static HANDLER Resize, Scroll;
    HRESULT hr;

    InitHandler(&Resize);
    InitHandler(&Scroll);
    IHTMLWindow2_put_onresize(g_Window, HandlerValue(&Resize));
    SetWindowPos(g_View, NULL, 0, 0, 300, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Barrier();
    ok(Resize.Calls == 1 && Saw(&Resize, L"resize", NULL), "window onresize: %ld calls, type %ls\n", Resize.Calls,
       Resize.Type);
    IHTMLWindow2_put_onresize(g_Window, HandlerValue(NULL));

    IHTMLWindow2_put_onscroll(g_Window, HandlerValue(&Scroll));
    hr = IHTMLWindow2_scroll(g_Window, 0, 500);
    ok(hr == S_OK, "IHTMLWindow2::scroll returned %08lx\n", hr);
    Barrier();
    ok(Scroll.Calls == 1 && Saw(&Scroll, L"scroll", NULL), "window onscroll after scroll(0, 500): %ld calls, type %ls\n",
       Scroll.Calls, Scroll.Type);
    SendMessageW(g_View, WM_VSCROLL, SB_LINEDOWN, 0);
    Barrier();
    ok(Scroll.Calls == 2, "window onscroll after SB_LINEDOWN: %ld calls\n", Scroll.Calls);
    IHTMLWindow2_put_onscroll(g_Window, HandlerValue(NULL));
}

/* ---------------- propertychange from the COM side ---------------- */

static VOID TestPropertyChange(VOID)
{
    IHTMLElement *Target = ById(L"t");
    IHTMLElement2 *Target2 = NULL;
    static HANDLER Change;
    BSTR Title = SysAllocString(L"changed");

    InitHandler(&Change);
    if (Target)
        IHTMLElement_QueryInterface(Target, &IID_IHTMLElement2, (VOID **)&Target2);
    ok(Target2 != NULL, "no IHTMLElement2 on t\n");
    if (Target2)
    {
        IHTMLElement2_put_onpropertychange(Target2, HandlerValue(&Change));
        IHTMLElement_put_title(Target, Title);
        ok(Change.Calls == 1 && Saw(&Change, L"propertychange", L"t") && !wcscmp(Change.Property, L"title"),
           "element onpropertychange after put_title: %ld calls, %ls on %ls, property %ls\n", Change.Calls, Change.Type,
           Change.Source, Change.Property);
        IHTMLElement2_put_onpropertychange(Target2, HandlerValue(NULL));
        IHTMLElement2_Release(Target2);
    }
    SysFreeString(Title);
    if (Target)
        IHTMLElement_Release(Target);
}

/* ---------------- events with no source in the view fire through fireEvent ---------------- */

#define DEFINE_PUT(Iface, Member) \
    static HRESULT Put_##Iface##_##Member(IUnknown *Object, VARIANT Value) \
    { \
        Iface *Typed = NULL; \
        HRESULT hr = IUnknown_QueryInterface(Object, &IID_##Iface, (VOID **)&Typed); \
        if (FAILED(hr)) \
            return hr; \
        hr = Iface##_put_##Member(Typed, Value); \
        Iface##_Release(Typed); \
        return hr; \
    }

DEFINE_PUT(IHTMLElement, onrowenter)
DEFINE_PUT(IHTMLElement, onrowexit)
DEFINE_PUT(IHTMLElement, onbeforeupdate)
DEFINE_PUT(IHTMLElement, onafterupdate)
DEFINE_PUT(IHTMLElement, onerrorupdate)
DEFINE_PUT(IHTMLElement, ondatasetchanged)
DEFINE_PUT(IHTMLElement, ondataavailable)
DEFINE_PUT(IHTMLElement, ondatasetcomplete)
DEFINE_PUT(IHTMLElement, onfilterchange)
DEFINE_PUT(IHTMLElement, onhelp)
DEFINE_PUT(IHTMLElement, onselectstart)
DEFINE_PUT(IHTMLElement2, onrowsdelete)
DEFINE_PUT(IHTMLElement2, onrowsinserted)
DEFINE_PUT(IHTMLElement2, oncellchange)
DEFINE_PUT(IHTMLElement2, onbeforeeditfocus)
DEFINE_PUT(IHTMLDocument2, onrowenter)
DEFINE_PUT(IHTMLDocument2, onrowexit)
DEFINE_PUT(IHTMLDocument2, onbeforeupdate)
DEFINE_PUT(IHTMLDocument2, onafterupdate)
DEFINE_PUT(IHTMLDocument2, onerrorupdate)
DEFINE_PUT(IHTMLDocument2, onhelp)
DEFINE_PUT(IHTMLDocument2, onselectstart)
DEFINE_PUT(IHTMLDocument2, ondragstart)
DEFINE_PUT(IHTMLDocument3, onrowsdelete)
DEFINE_PUT(IHTMLDocument3, onrowsinserted)
DEFINE_PUT(IHTMLDocument3, oncellchange)
DEFINE_PUT(IHTMLDocument3, ondatasetchanged)
DEFINE_PUT(IHTMLDocument3, ondataavailable)
DEFINE_PUT(IHTMLDocument3, ondatasetcomplete)
DEFINE_PUT(IHTMLDocument3, onbeforeeditfocus)
DEFINE_PUT(IHTMLDocument3, onpropertychange)
DEFINE_PUT(IHTMLDocument3, onstop)

typedef struct
{
    LPCWSTR Name;
    HRESULT (*Put)(IUnknown *Object, VARIANT Value);
} PUT_ENTRY;

static const PUT_ENTRY ElementPuts[] = {
    { L"onrowenter", Put_IHTMLElement_onrowenter },
    { L"onrowexit", Put_IHTMLElement_onrowexit },
    { L"onbeforeupdate", Put_IHTMLElement_onbeforeupdate },
    { L"onafterupdate", Put_IHTMLElement_onafterupdate },
    { L"onerrorupdate", Put_IHTMLElement_onerrorupdate },
    { L"ondatasetchanged", Put_IHTMLElement_ondatasetchanged },
    { L"ondataavailable", Put_IHTMLElement_ondataavailable },
    { L"ondatasetcomplete", Put_IHTMLElement_ondatasetcomplete },
    { L"onfilterchange", Put_IHTMLElement_onfilterchange },
    { L"onhelp", Put_IHTMLElement_onhelp },
    { L"onselectstart", Put_IHTMLElement_onselectstart },
    { L"onrowsdelete", Put_IHTMLElement2_onrowsdelete },
    { L"onrowsinserted", Put_IHTMLElement2_onrowsinserted },
    { L"oncellchange", Put_IHTMLElement2_oncellchange },
    { L"onbeforeeditfocus", Put_IHTMLElement2_onbeforeeditfocus },
};

static const PUT_ENTRY DocumentPuts[] = {
    { L"onrowenter", Put_IHTMLDocument2_onrowenter },
    { L"onrowexit", Put_IHTMLDocument2_onrowexit },
    { L"onbeforeupdate", Put_IHTMLDocument2_onbeforeupdate },
    { L"onafterupdate", Put_IHTMLDocument2_onafterupdate },
    { L"onerrorupdate", Put_IHTMLDocument2_onerrorupdate },
    { L"onhelp", Put_IHTMLDocument2_onhelp },
    { L"onselectstart", Put_IHTMLDocument2_onselectstart },
    { L"ondragstart", Put_IHTMLDocument2_ondragstart },
    { L"onrowsdelete", Put_IHTMLDocument3_onrowsdelete },
    { L"onrowsinserted", Put_IHTMLDocument3_onrowsinserted },
    { L"oncellchange", Put_IHTMLDocument3_oncellchange },
    { L"ondatasetchanged", Put_IHTMLDocument3_ondatasetchanged },
    { L"ondataavailable", Put_IHTMLDocument3_ondataavailable },
    { L"ondatasetcomplete", Put_IHTMLDocument3_ondatasetcomplete },
    { L"onbeforeeditfocus", Put_IHTMLDocument3_onbeforeeditfocus },
    { L"onpropertychange", Put_IHTMLDocument3_onpropertychange },
    { L"onstop", Put_IHTMLDocument3_onstop },
};

static VOID TestFireEvent(VOID)
{
    IHTMLElement *Target = ById(L"t");
    IHTMLElement3 *Target3 = NULL;
    IHTMLDocument4 *Document4 = NULL;
    static HANDLER Handler;
    VARIANT Empty;
    VARIANT_BOOL Result;
    BSTR Name;
    SIZE_T Index;
    HRESULT hr;

    VariantInit(&Empty);
    if (Target)
        IHTMLElement_QueryInterface(Target, &IID_IHTMLElement3, (VOID **)&Target3);
    IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument4, (VOID **)&Document4);
    ok(Target3 && Document4, "no IHTMLElement3 or IHTMLDocument4\n");
    for (Index = 0; Target3 && Index < ARRAYSIZE(ElementPuts); Index++)
    {
        InitHandler(&Handler);
        hr = ElementPuts[Index].Put((IUnknown *)Target, HandlerValue(&Handler));
        ok(hr == S_OK, "element put_%ls returned %08lx\n", ElementPuts[Index].Name, hr);
        Name = SysAllocString(ElementPuts[Index].Name);
        hr = IHTMLElement3_fireEvent(Target3, Name, &Empty, &Result);
        SysFreeString(Name);
        ok(hr == S_OK && Handler.Calls == 1 && Saw(&Handler, ElementPuts[Index].Name + 2, L"t"),
           "element fireEvent(%ls): %08lx, %ld calls, %ls on %ls\n", ElementPuts[Index].Name, hr, Handler.Calls,
           Handler.Type, Handler.Source);
        ElementPuts[Index].Put((IUnknown *)Target, HandlerValue(NULL));
    }
    for (Index = 0; Document4 && Index < ARRAYSIZE(DocumentPuts); Index++)
    {
        InitHandler(&Handler);
        hr = DocumentPuts[Index].Put((IUnknown *)g_Document, HandlerValue(&Handler));
        ok(hr == S_OK, "document put_%ls returned %08lx\n", DocumentPuts[Index].Name, hr);
        Name = SysAllocString(DocumentPuts[Index].Name);
        hr = IHTMLDocument4_fireEvent(Document4, Name, &Empty, &Result);
        SysFreeString(Name);
        ok(hr == S_OK && Handler.Calls == 1 && Saw(&Handler, DocumentPuts[Index].Name + 2, NULL),
           "document fireEvent(%ls): %08lx, %ld calls, type %ls\n", DocumentPuts[Index].Name, hr, Handler.Calls,
           Handler.Type);
        DocumentPuts[Index].Put((IUnknown *)g_Document, HandlerValue(NULL));
    }
    if (Document4)
        IHTMLDocument4_Release(Document4);
    if (Target3)
        IHTMLElement3_Release(Target3);
    if (Target)
        IHTMLElement_Release(Target);
}

/* ---------------- ready state, stop, beforeunload and unload ---------------- */

static VOID TestReadyState(VOID)
{
    static HANDLER State;
    IDispatch *Opened = NULL;
    BSTR Type = SysAllocString(L"text/html");
    VARIANT Empty;
    HRESULT hr;

    InitHandler(&State);
    VariantInit(&Empty);
    IHTMLDocument2_put_onreadystatechange(g_Document, HandlerValue(&State));
    hr = IHTMLDocument2_open(g_Document, Type, Empty, Empty, Empty, &Opened);
    ok(hr == S_OK, "IHTMLDocument2::open returned %08lx\n", hr);
    if (Opened)
        IDispatch_Release(Opened);
    /* Opening the document takes its handlers away: modules/rostests/winetests/mshtml/dom.js, document.open */
    ok(State.Calls == 0, "open called the handler it took away %ld times\n", State.Calls);
    IHTMLDocument2_put_onreadystatechange(g_Document, HandlerValue(&State));
    hr = IHTMLDocument2_close(g_Document);
    ok(hr == S_OK, "IHTMLDocument2::close returned %08lx\n", hr);
    /* Not confirmed on Windows 11: dll/win32/mshtml/htmlevent.c:event_info */
    ok(State.Calls == 1 && Saw(&State, L"readystatechange", NULL) && !wcscmp(State.State, L"complete"),
       "document onreadystatechange over close: %ld calls, %ls, last state %ls\n", State.Calls, State.Type,
       State.State);
    IHTMLDocument2_put_onreadystatechange(g_Document, HandlerValue(NULL));
    SysFreeString(Type);
}

static VOID TestStopAndUnload(VOID)
{
    IOleCommandTarget *Target = NULL;
    IHTMLDocument3 *Document3 = NULL;
    static HANDLER Stop, BeforeUnload, Unload;
    VARIANT Out;
    HRESULT hr;

    InitHandler(&Stop);
    InitHandler(&BeforeUnload);
    InitHandler(&Unload);
    IHTMLDocument2_QueryInterface(g_Document, &IID_IOleCommandTarget, (VOID **)&Target);
    IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(Target && Document3, "no IOleCommandTarget or IHTMLDocument3\n");
    if (!Target || !Document3)
        goto Done;

    IHTMLDocument3_put_onstop(Document3, HandlerValue(&Stop));
    hr = IOleCommandTarget_Exec(Target, NULL, OLECMDID_STOP, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
    ok(hr == S_OK, "Exec(OLECMDID_STOP) returned %08lx\n", hr);
    ok(Stop.Calls == 1 && Saw(&Stop, L"stop", NULL), "document onstop: %ld calls, type %ls\n", Stop.Calls, Stop.Type);

    IHTMLWindow2_put_onbeforeunload(g_Window, HandlerValue(&BeforeUnload));
    VariantInit(&Out);
    hr = IOleCommandTarget_Exec(Target, NULL, OLECMDID_ONUNLOAD, OLECMDEXECOPT_DODEFAULT, NULL, &Out);
    ok(hr == S_OK && V_VT(&Out) == VT_BOOL && V_BOOL(&Out) == VARIANT_TRUE, "Exec(OLECMDID_ONUNLOAD) returned %08lx\n", hr);
    ok(BeforeUnload.Calls == 1 && Saw(&BeforeUnload, L"beforeunload", NULL), "window onbeforeunload: %ld calls, type %ls\n",
       BeforeUnload.Calls, BeforeUnload.Type);

    IHTMLWindow2_put_onunload(g_Window, HandlerValue(&Unload));
    LoadText(g_Document, Page);
    ok(Unload.Calls == 1 && Saw(&Unload, L"unload", NULL), "window onunload on a new load: %ld calls, type %ls\n",
       Unload.Calls, Unload.Type);

Done:
    if (Document3)
        IHTMLDocument3_Release(Document3);
    if (Target)
        IOleCommandTarget_Release(Target);
}

START_TEST(DocumentHandlers)
{
    IOleObject *Object = NULL;
    IOleWindow *OleWindow = NULL;
    IHTMLElement *Sentinel = NULL;
    RECT Rect = { 0, 0, 400, 300 };
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    InitHandler(&g_Sentinel);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&g_Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!g_Document)
        goto Done;
    IHTMLDocument2_QueryInterface(g_Document, &IID_IOleObject, (VOID **)&Object);
    ok(Object != NULL, "no IOleObject\n");
    if (!Object)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(g_Document, Page);
    hr = IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &g_Host.IOleClientSite, 0, g_Host.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_INPLACEACTIVATE) returned %08lx\n", hr);
    IHTMLDocument2_QueryInterface(g_Document, &IID_IOleWindow, (VOID **)&OleWindow);
    if (OleWindow)
    {
        IOleWindow_GetWindow(OleWindow, &g_View);
        IOleWindow_Release(OleWindow);
    }
    IHTMLDocument2_get_parentWindow(g_Document, &g_Window);
    ok(g_View && g_Window, "no view window %p or script window %p\n", g_View, g_Window);
    if (!g_View || !g_Window)
        goto Close;
    Exec(g_Window, L"window.scrollTo(0, 0)");
    Sentinel = ById(L"s");
    ok(Sentinel && Field(), "no sentinel field: element %p, window %p\n", Sentinel, Field());
    if (!Sentinel || !Field())
        goto Close;
    AttachElement(Sentinel, L"oninput", &g_Sentinel, TRUE);

    TestFocus();
    TestClick();
    TestDoubleClick();
    TestHover();
    TestContextMenu();
    TestCancelAndDrag();
    TestKeys();
    TestResizeAndScroll();
    TestPropertyChange();
    TestFireEvent();
    TestReadyState();
    TestStopAndUnload();

    AttachElement(Sentinel, L"oninput", &g_Sentinel, FALSE);
Close:
    if (Sentinel)
        IHTMLElement_Release(Sentinel);
    if (g_Window)
        IHTMLWindow2_Release(g_Window);
    g_Window = NULL;
    IOleObject_Close(Object, OLECLOSE_NOSAVE);
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
Release:
    IHTMLDocument2_Release(g_Document);
    g_Document = NULL;
Done:
    if (g_Host.Window)
        DestroyWindow(g_Host.Window);
    OleUninitialize();
}

static VOID CheckOverflow(const CHAR *Mode, const CHAR *Style, BOOL Placed, const CHAR *Box, COLORREF Expected)
{
    static UINT Pages;
    COLORREF Marker = RGB(0, 4 * ++Pages, 128), Pixel, Seen;
    IHTMLElement *Body = NULL;
    LONG Height = -1;
    CHAR Text[1024];
    UINT Attempt;
    HDC Dc;

    StringCchPrintfA(Text, ARRAYSIZE(Text),
                     "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=%s'><style>"
                     "html, body { margin: 0; padding: 0; background: #ffffff; } "
                     "body { height: 20px; border-top: 10px solid #00%02x80; } %s"
                     "</style></head><body>%s</body></html>", Mode, 4 * Pages, Style, Box);
    LoadText(g_Document, Text);
    IHTMLDocument2_get_body(g_Document, &Body);
    if (Body)
    {
        IHTMLElement_get_offsetHeight(Body, &Height);
        IHTMLElement_Release(Body);
    }
    ok(Height == 30, "IE=%s \"%s\": body height %ld\n", Mode, Style, Height);
    for (Attempt = 0; Attempt < 500; Attempt++)
    {
        Pump();
        RedrawWindow(g_View, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        Dc = GetDC(g_View);
        Seen = GetPixel(Dc, 20, 6);
        Pixel = GetPixel(Dc, 120, 120);
        ReleaseDC(g_View, Dc);
        if (Seen == Marker)
            break;
        Sleep(10);
    }
    ok(Seen == Marker, "IE=%s \"%s\": the page is not on the screen, %06lx\n", Mode, Style, Seen);
    ok(Pixel == Expected, "IE=%s \"%s\" %s: pixel %06lx, expected %06lx\n", Mode, Style, Placed ? "placed" : "in flow",
       Pixel, Expected);
}

START_TEST(DocumentPageOverflow)
{
    static const CHAR Placed[] =
        "<div style='position: absolute; left: 100px; top: 100px; width: 50px; height: 50px; background: #ff0000'></div>";
    static const CHAR Flow[] = "<div style='height: 150px; background: #ff0000'></div>";
    static const CHAR Inner[] =
        "<div style='height: 20px; overflow: hidden'><div style='height: 150px; background: #ff0000'></div></div>";
    static const CHAR *const Modes[] = { "7", "8", "9", "10", "11" };
    const COLORREF Red = RGB(255, 0, 0), White = RGB(255, 255, 255);
    RECT Rect = { 0, 0, 200, 200 };
    IOleObject *Object = NULL;
    IOleWindow *OleWindow = NULL;
    HRESULT hr;
    UINT Index;

    OleInitialize(NULL);
    InitHost();
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&g_Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (g_Document)
        IHTMLDocument2_QueryInterface(g_Document, &IID_IOleObject, (VOID **)&Object);
    ok(Object != NULL, "no IOleObject\n");
    if (Object)
    {
        IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
        LoadText(g_Document, Page);
        ShowWindow(g_Host.Window, SW_SHOWNA);
        hr = IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &g_Host.IOleClientSite, 0, g_Host.Window, &Rect);
        ok(hr == S_OK, "DoVerb(OLEIVERB_INPLACEACTIVATE) returned %08lx\n", hr);
        IHTMLDocument2_QueryInterface(g_Document, &IID_IOleWindow, (VOID **)&OleWindow);
        if (OleWindow)
        {
            IOleWindow_GetWindow(OleWindow, &g_View);
            IOleWindow_Release(OleWindow);
        }
        ok(g_View != NULL, "no view window\n");
        for (Index = 0; Index < ARRAYSIZE(Modes); Index++)
        {
            CheckOverflow(Modes[Index], "", TRUE, Placed, Red);
            CheckOverflow(Modes[Index], "html, body { overflow: hidden; }", TRUE, Placed, Red);
            CheckOverflow(Modes[Index], "html { overflow: hidden; }", TRUE, Placed, Red);
            CheckOverflow(Modes[Index], "body { overflow: hidden; }", TRUE, Placed, Red);
            CheckOverflow(Modes[Index], "html { overflow: hidden; }", FALSE, Flow, Red);
            CheckOverflow(Modes[Index], "body { overflow: hidden; }", FALSE, Flow, Index ? Red : White);
            CheckOverflow(Modes[Index], "html, body { overflow: hidden; }", FALSE, Flow, White);
            CheckOverflow(Modes[Index], "", FALSE, Inner, White);
        }
        IOleObject_Close(Object, OLECLOSE_NOSAVE);
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    if (g_Document)
        IHTMLDocument2_Release(g_Document);
    g_Document = NULL;
    if (g_Host.Window)
        DestroyWindow(g_Host.Window);
    OleUninitialize();
}
