/*
 * PROJECT:     LiberNT Internet Browser
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Browser objects of the frames of a page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ieframe.h"
#include "shlwapi.h"
#include "wininet.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ieframe);

struct FrameBrowser {
    IWebBrowser2 IWebBrowser2_iface;
    IServiceProvider IServiceProvider_iface;

    LONG ref;

    struct list entry;
    IHTMLWindow2 *window;
    IWebBrowser2 *top;
    READYSTATE ready_state;
};

static inline FrameBrowser *impl_from_IWebBrowser2(IWebBrowser2 *iface)
{
    return CONTAINING_RECORD(iface, FrameBrowser, IWebBrowser2_iface);
}

static inline FrameBrowser *impl_from_IServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, FrameBrowser, IServiceProvider_iface);
}

static HRESULT WINAPI FrameBrowser_QueryInterface(IWebBrowser2 *iface, REFIID riid, void **ppv)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);

    if(IsEqualGUID(&IID_IUnknown, riid) || IsEqualGUID(&IID_IDispatch, riid) || IsEqualGUID(&IID_IWebBrowser, riid) ||
       IsEqualGUID(&IID_IWebBrowserApp, riid) || IsEqualGUID(&IID_IWebBrowser2, riid)) {
        *ppv = &This->IWebBrowser2_iface;
    }else if(IsEqualGUID(&IID_IServiceProvider, riid)) {
        *ppv = &This->IServiceProvider_iface;
    }else {
        /* TODO: IConnectionPointContainer, for the events of one frame */
        WARN("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IWebBrowser2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI FrameBrowser_AddRef(IWebBrowser2 *iface)
{
    return InterlockedIncrement(&impl_from_IWebBrowser2(iface)->ref);
}

static ULONG WINAPI FrameBrowser_Release(IWebBrowser2 *iface)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    if(!ref) {
        list_remove(&This->entry);
        IHTMLWindow2_Release(This->window);
        free(This);
    }
    return ref;
}

static HRESULT WINAPI FrameBrowser_GetTypeInfoCount(IWebBrowser2 *iface, UINT *count)
{
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI FrameBrowser_GetTypeInfo(IWebBrowser2 *iface, UINT index, LCID lcid, ITypeInfo **ret)
{
    ITypeInfo *typeinfo;
    HRESULT hres = get_typeinfo(IWebBrowser2_tid, &typeinfo);

    if(FAILED(hres))
        return hres;
    ITypeInfo_AddRef(typeinfo);
    *ret = typeinfo;
    return S_OK;
}

static HRESULT WINAPI FrameBrowser_GetIDsOfNames(IWebBrowser2 *iface, REFIID riid, LPOLESTR *names, UINT count, LCID lcid,
        DISPID *ids)
{
    ITypeInfo *typeinfo;
    HRESULT hres = get_typeinfo(IWebBrowser2_tid, &typeinfo);

    return FAILED(hres) ? hres : ITypeInfo_GetIDsOfNames(typeinfo, names, count, ids);
}

static HRESULT WINAPI FrameBrowser_Invoke(IWebBrowser2 *iface, DISPID id, REFIID riid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *ei, UINT *err)
{
    ITypeInfo *typeinfo;
    HRESULT hres = get_typeinfo(IWebBrowser2_tid, &typeinfo);

    return FAILED(hres) ? hres : ITypeInfo_Invoke(typeinfo, iface, id, flags, params, result, ei, err);
}

static HRESULT get_frame_document(FrameBrowser *This, IHTMLDocument2 **doc)
{
    HRESULT hres;

    *doc = NULL;
    hres = IHTMLWindow2_get_document(This->window, doc);
    if(SUCCEEDED(hres) && !*doc)
        hres = E_FAIL;
    return hres;
}

/* The members of the shared browser window are those of the browser of the page */
#define FORWARD_TO_TOP(name, params, call) \
static HRESULT WINAPI FrameBrowser_##name params \
{ \
    IWebBrowser2 *top = impl_from_IWebBrowser2(iface)->top; \
    return top ? IWebBrowser2_##name call : E_FAIL; \
}

#define FORWARD_BOOL(name) \
FORWARD_TO_TOP(get_##name, (IWebBrowser2 *iface, VARIANT_BOOL *value), (top, value)) \
FORWARD_TO_TOP(put_##name, (IWebBrowser2 *iface, VARIANT_BOOL value), (top, value))

#define FRAME_LONG(name) \
static HRESULT WINAPI FrameBrowser_get_##name(IWebBrowser2 *iface, LONG *value) \
{ \
    FIXME("(%p)->(%p)\n", iface, value); \
    return E_FAIL; \
} \
static HRESULT WINAPI FrameBrowser_put_##name(IWebBrowser2 *iface, LONG value) \
{ \
    FIXME("(%p)->(%ld)\n", iface, value); \
    return E_NOTIMPL; \
}

#define FRAME_FALSE(name) \
static HRESULT WINAPI FrameBrowser_get_##name(IWebBrowser2 *iface, VARIANT_BOOL *value) \
{ \
    *value = VARIANT_FALSE; \
    return S_OK; \
} \
static HRESULT WINAPI FrameBrowser_put_##name(IWebBrowser2 *iface, VARIANT_BOOL value) \
{ \
    FIXME("(%p)->(%x)\n", iface, value); \
    return E_NOTIMPL; \
}

FORWARD_TO_TOP(GoBack, (IWebBrowser2 *iface), (top))
FORWARD_TO_TOP(GoForward, (IWebBrowser2 *iface), (top))
FORWARD_TO_TOP(GoHome, (IWebBrowser2 *iface), (top))
FORWARD_TO_TOP(GoSearch, (IWebBrowser2 *iface), (top))
FORWARD_TO_TOP(Stop, (IWebBrowser2 *iface), (top))

static HRESULT WINAPI FrameBrowser_Navigate2(IWebBrowser2 *iface, VARIANT *url, VARIANT *flags, VARIANT *target,
        VARIANT *post_data, VARIANT *headers)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    WCHAR file_url[INTERNET_MAX_URL_LENGTH];
    DWORD len = ARRAY_SIZE(file_url);
    BSTR address;
    HRESULT hres;

    TRACE("(%p)->(%s %s %s %s %s)\n", This, debugstr_variant(url), debugstr_variant(flags), debugstr_variant(target),
            debugstr_variant(post_data), debugstr_variant(headers));

    if(url && V_VT(url) == (VT_BYREF|VT_VARIANT))
        url = V_VARIANTREF(url);
    if(!url || V_VT(url) != VT_BSTR) {
        FIXME("Unsupported address %s\n", debugstr_variant(url));
        return E_INVALIDARG;
    }

    if(!PathIsURLW(V_BSTR(url)) && UrlCreateFromPathW(V_BSTR(url), file_url, &len, 0) == S_OK)
        address = SysAllocString(file_url);
    else
        address = SysAllocString(V_BSTR(url));
    if(!address)
        return E_OUTOFMEMORY;
    hres = IHTMLWindow2_navigate(This->window, address);
    SysFreeString(address);
    return hres;
}

static HRESULT WINAPI FrameBrowser_Navigate(IWebBrowser2 *iface, BSTR url, VARIANT *flags, VARIANT *target,
        VARIANT *post_data, VARIANT *headers)
{
    VARIANT address;

    V_VT(&address) = VT_BSTR;
    V_BSTR(&address) = url;
    return IWebBrowser2_Navigate2(iface, &address, flags, target, post_data, headers);
}

static HRESULT WINAPI FrameBrowser_Refresh2(IWebBrowser2 *iface, VARIANT *level)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IHTMLLocation *location = NULL;
    HRESULT hres;

    TRACE("(%p)->(%s)\n", This, debugstr_variant(level));

    hres = IHTMLWindow2_get_location(This->window, &location);
    if(FAILED(hres) || !location)
        return FAILED(hres) ? hres : E_FAIL;
    hres = IHTMLLocation_reload(location, VARIANT_FALSE);
    IHTMLLocation_Release(location);
    return hres;
}

static HRESULT WINAPI FrameBrowser_Refresh(IWebBrowser2 *iface)
{
    return IWebBrowser2_Refresh2(iface, NULL);
}

static HRESULT WINAPI FrameBrowser_get_Application(IWebBrowser2 *iface, IDispatch **ret)
{
    if(!ret)
        return E_POINTER;
    IWebBrowser2_AddRef(iface);
    *ret = (IDispatch*)iface;
    return S_OK;
}

static HRESULT WINAPI FrameBrowser_get_Parent(IWebBrowser2 *iface, IDispatch **ret)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IHTMLWindow2 *parent = NULL;
    IHTMLDocument2 *doc = NULL;

    TRACE("(%p)->(%p)\n", This, ret);

    if(!ret)
        return E_POINTER;
    *ret = NULL;
    if(!This->top || FAILED(IHTMLWindow2_get_parent(This->window, &parent)) || !parent)
        return E_FAIL;
    if(!is_same_object((IUnknown*)parent, (IUnknown*)This->window) && SUCCEEDED(IHTMLWindow2_get_document(parent, &doc)))
        *ret = (IDispatch*)doc;
    IHTMLWindow2_Release(parent);
    return *ret ? S_OK : E_FAIL;
}

static HRESULT WINAPI FrameBrowser_get_Container(IWebBrowser2 *iface, IDispatch **ret)
{
    return IWebBrowser2_get_Parent(iface, ret);
}

static HRESULT WINAPI FrameBrowser_get_Document(IWebBrowser2 *iface, IDispatch **ret)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IHTMLDocument2 *doc;
    HRESULT hres;

    TRACE("(%p)->(%p)\n", This, ret);

    if(!ret)
        return E_POINTER;
    hres = get_frame_document(This, &doc);
    *ret = (IDispatch*)doc;
    return hres;
}

static HRESULT WINAPI FrameBrowser_get_TopLevelContainer(IWebBrowser2 *iface, VARIANT_BOOL *value)
{
    *value = VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI FrameBrowser_get_Type(IWebBrowser2 *iface, BSTR *type)
{
    FIXME("(%p)->(%p)\n", iface, type);
    return E_NOTIMPL;
}

FRAME_LONG(Left)
FRAME_LONG(Top)
FRAME_LONG(Width)
FRAME_LONG(Height)

static HRESULT WINAPI FrameBrowser_get_LocationURL(IWebBrowser2 *iface, BSTR *url)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IHTMLDocument2 *doc;
    HRESULT hres;

    TRACE("(%p)->(%p)\n", This, url);

    *url = NULL;
    hres = get_frame_document(This, &doc);
    if(FAILED(hres))
        return hres;
    hres = IHTMLDocument2_get_URL(doc, url);
    IHTMLDocument2_Release(doc);
    return hres;
}

static HRESULT WINAPI FrameBrowser_get_LocationName(IWebBrowser2 *iface, BSTR *name)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IHTMLDocument2 *doc;
    HRESULT hres;

    TRACE("(%p)->(%p)\n", This, name);

    *name = NULL;
    hres = get_frame_document(This, &doc);
    if(FAILED(hres))
        return hres;
    hres = IHTMLDocument2_get_title(doc, name);
    IHTMLDocument2_Release(doc);
    if(FAILED(hres) || SysStringLen(*name))
        return hres;
    SysFreeString(*name);
    return IWebBrowser2_get_LocationURL(iface, name);
}

static HRESULT WINAPI FrameBrowser_get_Busy(IWebBrowser2 *iface, VARIANT_BOOL *busy)
{
    *busy = impl_from_IWebBrowser2(iface)->ready_state == READYSTATE_UNINITIALIZED ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI FrameBrowser_Quit(IWebBrowser2 *iface)
{
    return E_FAIL;
}

FORWARD_TO_TOP(ClientToWindow, (IWebBrowser2 *iface, int *cx, int *cy), (top, cx, cy))
FORWARD_TO_TOP(PutProperty, (IWebBrowser2 *iface, BSTR name, VARIANT value), (top, name, value))
FORWARD_TO_TOP(GetProperty, (IWebBrowser2 *iface, BSTR name, VARIANT *value), (top, name, value))
FORWARD_TO_TOP(get_Name, (IWebBrowser2 *iface, BSTR *name), (top, name))
FORWARD_TO_TOP(get_FullName, (IWebBrowser2 *iface, BSTR *name), (top, name))
FORWARD_TO_TOP(get_Path, (IWebBrowser2 *iface, BSTR *path), (top, path))

static HRESULT WINAPI FrameBrowser_get_HWND(IWebBrowser2 *iface, SHANDLE_PTR *hwnd)
{
    return E_FAIL;
}

FRAME_FALSE(Visible)
FORWARD_BOOL(StatusBar)

static HRESULT WINAPI FrameBrowser_get_StatusText(IWebBrowser2 *iface, BSTR *text)
{
    return E_FAIL;
}

FORWARD_TO_TOP(put_StatusText, (IWebBrowser2 *iface, BSTR text), (top, text))
FORWARD_TO_TOP(get_ToolBar, (IWebBrowser2 *iface, int *value), (top, value))
FORWARD_TO_TOP(put_ToolBar, (IWebBrowser2 *iface, int value), (top, value))
FORWARD_BOOL(MenuBar)
FORWARD_BOOL(FullScreen)

static HRESULT WINAPI FrameBrowser_QueryStatusWB(IWebBrowser2 *iface, OLECMDID id, OLECMDF *status)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IOleCommandTarget *target;
    IHTMLDocument2 *doc;
    OLECMD cmd = {id, 0};
    HRESULT hres;

    TRACE("(%p)->(%d %p)\n", This, id, status);

    hres = get_frame_document(This, &doc);
    if(FAILED(hres))
        return hres;
    hres = IHTMLDocument2_QueryInterface(doc, &IID_IOleCommandTarget, (void**)&target);
    IHTMLDocument2_Release(doc);
    if(FAILED(hres))
        return hres;
    hres = IOleCommandTarget_QueryStatus(target, NULL, 1, &cmd, NULL);
    IOleCommandTarget_Release(target);
    if(SUCCEEDED(hres))
        *status = cmd.cmdf;
    return hres;
}

static HRESULT WINAPI FrameBrowser_ExecWB(IWebBrowser2 *iface, OLECMDID id, OLECMDEXECOPT option, VARIANT *in, VARIANT *out)
{
    FrameBrowser *This = impl_from_IWebBrowser2(iface);
    IOleCommandTarget *target;
    IHTMLDocument2 *doc;
    HRESULT hres;

    TRACE("(%p)->(%d %d %s %p)\n", This, id, option, debugstr_variant(in), out);

    hres = get_frame_document(This, &doc);
    if(FAILED(hres))
        return hres;
    hres = IHTMLDocument2_QueryInterface(doc, &IID_IOleCommandTarget, (void**)&target);
    IHTMLDocument2_Release(doc);
    if(FAILED(hres))
        return hres;
    hres = IOleCommandTarget_Exec(target, NULL, id, option, in, out);
    IOleCommandTarget_Release(target);
    return hres;
}

FORWARD_TO_TOP(ShowBrowserBar, (IWebBrowser2 *iface, VARIANT *id, VARIANT *show, VARIANT *size), (top, id, show, size))

static HRESULT WINAPI FrameBrowser_get_ReadyState(IWebBrowser2 *iface, READYSTATE *state)
{
    *state = impl_from_IWebBrowser2(iface)->ready_state;
    return S_OK;
}

FRAME_FALSE(Offline)
FRAME_FALSE(Silent)
FRAME_FALSE(RegisterAsBrowser)
FORWARD_BOOL(RegisterAsDropTarget)
FORWARD_BOOL(TheaterMode)
FORWARD_BOOL(AddressBar)
FORWARD_BOOL(Resizable)

static const IWebBrowser2Vtbl FrameBrowserVtbl = {
    FrameBrowser_QueryInterface,
    FrameBrowser_AddRef,
    FrameBrowser_Release,
    FrameBrowser_GetTypeInfoCount,
    FrameBrowser_GetTypeInfo,
    FrameBrowser_GetIDsOfNames,
    FrameBrowser_Invoke,
    FrameBrowser_GoBack,
    FrameBrowser_GoForward,
    FrameBrowser_GoHome,
    FrameBrowser_GoSearch,
    FrameBrowser_Navigate,
    FrameBrowser_Refresh,
    FrameBrowser_Refresh2,
    FrameBrowser_Stop,
    FrameBrowser_get_Application,
    FrameBrowser_get_Parent,
    FrameBrowser_get_Container,
    FrameBrowser_get_Document,
    FrameBrowser_get_TopLevelContainer,
    FrameBrowser_get_Type,
    FrameBrowser_get_Left,
    FrameBrowser_put_Left,
    FrameBrowser_get_Top,
    FrameBrowser_put_Top,
    FrameBrowser_get_Width,
    FrameBrowser_put_Width,
    FrameBrowser_get_Height,
    FrameBrowser_put_Height,
    FrameBrowser_get_LocationName,
    FrameBrowser_get_LocationURL,
    FrameBrowser_get_Busy,
    FrameBrowser_Quit,
    FrameBrowser_ClientToWindow,
    FrameBrowser_PutProperty,
    FrameBrowser_GetProperty,
    FrameBrowser_get_Name,
    FrameBrowser_get_HWND,
    FrameBrowser_get_FullName,
    FrameBrowser_get_Path,
    FrameBrowser_get_Visible,
    FrameBrowser_put_Visible,
    FrameBrowser_get_StatusBar,
    FrameBrowser_put_StatusBar,
    FrameBrowser_get_StatusText,
    FrameBrowser_put_StatusText,
    FrameBrowser_get_ToolBar,
    FrameBrowser_put_ToolBar,
    FrameBrowser_get_MenuBar,
    FrameBrowser_put_MenuBar,
    FrameBrowser_get_FullScreen,
    FrameBrowser_put_FullScreen,
    FrameBrowser_Navigate2,
    FrameBrowser_QueryStatusWB,
    FrameBrowser_ExecWB,
    FrameBrowser_ShowBrowserBar,
    FrameBrowser_get_ReadyState,
    FrameBrowser_get_Offline,
    FrameBrowser_put_Offline,
    FrameBrowser_get_Silent,
    FrameBrowser_put_Silent,
    FrameBrowser_get_RegisterAsBrowser,
    FrameBrowser_put_RegisterAsBrowser,
    FrameBrowser_get_RegisterAsDropTarget,
    FrameBrowser_put_RegisterAsDropTarget,
    FrameBrowser_get_TheaterMode,
    FrameBrowser_put_TheaterMode,
    FrameBrowser_get_AddressBar,
    FrameBrowser_put_AddressBar,
    FrameBrowser_get_Resizable,
    FrameBrowser_put_Resizable
};

static HRESULT WINAPI FrameServiceProvider_QueryInterface(IServiceProvider *iface, REFIID riid, void **ppv)
{
    return IWebBrowser2_QueryInterface(&impl_from_IServiceProvider(iface)->IWebBrowser2_iface, riid, ppv);
}

static ULONG WINAPI FrameServiceProvider_AddRef(IServiceProvider *iface)
{
    return IWebBrowser2_AddRef(&impl_from_IServiceProvider(iface)->IWebBrowser2_iface);
}

static ULONG WINAPI FrameServiceProvider_Release(IServiceProvider *iface)
{
    return IWebBrowser2_Release(&impl_from_IServiceProvider(iface)->IWebBrowser2_iface);
}

static HRESULT WINAPI FrameServiceProvider_QueryService(IServiceProvider *iface, REFGUID service, REFIID riid, void **ppv)
{
    FrameBrowser *This = impl_from_IServiceProvider(iface);

    if(IsEqualGUID(&IID_IWebBrowserApp, service))
        return IWebBrowser2_QueryInterface(&This->IWebBrowser2_iface, riid, ppv);

    WARN("(%p)->(%s %s %p)\n", This, debugstr_guid(service), debugstr_guid(riid), ppv);
    *ppv = NULL;
    return E_NOINTERFACE;
}

static const IServiceProviderVtbl FrameServiceProviderVtbl = {
    FrameServiceProvider_QueryInterface,
    FrameServiceProvider_AddRef,
    FrameServiceProvider_Release,
    FrameServiceProvider_QueryService
};

BOOL is_same_object(IUnknown *first, IUnknown *second)
{
    IUnknown *a = NULL, *b = NULL;
    BOOL ret;

    IUnknown_QueryInterface(first, &IID_IUnknown, (void**)&a);
    IUnknown_QueryInterface(second, &IID_IUnknown, (void**)&b);
    ret = a && a == b;
    if(a)
        IUnknown_Release(a);
    if(b)
        IUnknown_Release(b);
    return ret;
}

/* Each frame has one browser object for all of its events */
IWebBrowser2 *get_frame_browser(ShellBrowser *sb, IHTMLWindow2 *window, READYSTATE state)
{
    FrameBrowser *frame, *found = NULL;

    LIST_FOR_EACH_ENTRY(frame, &sb->frames, FrameBrowser, entry) {
        if(is_same_object((IUnknown*)frame->window, (IUnknown*)window)) {
            found = frame;
            break;
        }
    }

    if(!found) {
        found = calloc(1, sizeof(*found));
        if(!found)
            return NULL;
        found->IWebBrowser2_iface.lpVtbl = &FrameBrowserVtbl;
        found->IServiceProvider_iface.lpVtbl = &FrameServiceProviderVtbl;
        found->ref = 1;
        found->window = window;
        found->top = sb->doc_host->wb;
        IHTMLWindow2_AddRef(window);
        list_add_tail(&sb->frames, &found->entry);
    }

    if(state != READYSTATE_UNINITIALIZED)
        found->ready_state = state;
    IWebBrowser2_AddRef(&found->IWebBrowser2_iface);
    return &found->IWebBrowser2_iface;
}

/* The browser object of a frame that left its page belongs to the host alone */
void release_frame_browsers(ShellBrowser *sb, BOOL all)
{
    FrameBrowser *frame, *next;

    LIST_FOR_EACH_ENTRY_SAFE(frame, next, &sb->frames, FrameBrowser, entry) {
        VARIANT_BOOL closed = VARIANT_TRUE;

        if(!all && SUCCEEDED(IHTMLWindow2_get_closed(frame->window, &closed)) && !closed)
            continue;
        list_remove(&frame->entry);
        list_init(&frame->entry);
        frame->top = NULL;
        frame->ready_state = READYSTATE_UNINITIALIZED;
        IWebBrowser2_Release(&frame->IWebBrowser2_iface);
    }
}
