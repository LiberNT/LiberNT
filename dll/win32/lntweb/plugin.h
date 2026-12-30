/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ActiveX controls hosted by object elements
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <ole2.h>
#include <ocidl.h>
#include <string>
#include <vector>

namespace lntweb
{

class PluginOwner
{
public:
    virtual HWND PluginParent() = 0;
    virtual void PluginFrame(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, OLEINPLACEFRAMEINFO *Info) = 0;
    virtual std::wstring PluginBaseUrl() = 0;
    virtual HRESULT PluginService(REFGUID Service, REFIID Iid, void **Object) = 0;
    virtual HRESULT PluginContainer(IOleContainer **Container) = 0;
};

struct PluginParam
{
    std::wstring Name;
    std::wstring Value;
};

struct PluginEvent
{
    std::wstring Name;
    IDispatch *Handler;
};

class EventSink;

class PluginHost final : public IOleClientSite,
                         public IAdviseSinkEx,
                         public IPropertyNotifySink,
                         public IDispatch,
                         public IOleInPlaceSiteEx,
                         public IOleControlSite,
                         public IBindHost,
                         public IServiceProvider
{
public:
    static HRESULT Create(PluginOwner *Owner, REFCLSID Clsid, const std::vector<PluginParam> &Params, bool Load,
                          bool Attached, const SIZE *Pixels, PluginHost **Created);

    HRESULT Activate(const RECT &Rect);
    void Move(const RECT &Rect);
    void AmbientChanged();
    HRESULT BindEvents(const std::vector<PluginEvent> &Events);
    HRESULT ControlDispatch(IDispatch **Dispatch);
    HRESULT ScriptDispatch(IDispatch **Dispatch);
    HRESULT ControlIdOfName(LPOLESTR Name, DISPID *Id);
    HRESULT InvokeControl(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception);
    HRESULT QueryControl(REFIID Iid, void **Object);
    bool Activated() const { return m_InPlaceActive; }
    void Detach();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    STDMETHODIMP SaveObject() override;
    STDMETHODIMP GetMoniker(DWORD Assign, DWORD Which, IMoniker **Moniker) override;
    STDMETHODIMP GetContainer(IOleContainer **Container) override;
    STDMETHODIMP ShowObject() override;
    STDMETHODIMP OnShowWindow(BOOL Show) override;
    STDMETHODIMP RequestNewObjectLayout() override;

    STDMETHODIMP_(void) OnDataChange(FORMATETC *Format, STGMEDIUM *Medium) override;
    STDMETHODIMP_(void) OnViewChange(DWORD Aspect, LONG Index) override;
    STDMETHODIMP_(void) OnRename(IMoniker *Moniker) override;
    STDMETHODIMP_(void) OnSave() override;
    STDMETHODIMP_(void) OnClose() override;
    STDMETHODIMP_(void) OnViewStatusChange(DWORD Status) override;

    STDMETHODIMP OnChanged(DISPID Id) override;
    STDMETHODIMP OnRequestEdit(DISPID Id) override;

    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *ArgError) override;

    STDMETHODIMP GetWindow(HWND *Window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL Enter) override;
    STDMETHODIMP CanInPlaceActivate() override;
    STDMETHODIMP OnInPlaceActivate() override;
    STDMETHODIMP OnUIActivate() override;
    STDMETHODIMP GetWindowContext(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Document, LPRECT Position,
                                  LPRECT Clip, LPOLEINPLACEFRAMEINFO Info) override;
    STDMETHODIMP Scroll(SIZE Extent) override;
    STDMETHODIMP OnUIDeactivate(BOOL Undoable) override;
    STDMETHODIMP OnInPlaceDeactivate() override;
    STDMETHODIMP DiscardUndoState() override;
    STDMETHODIMP DeactivateAndUndo() override;
    STDMETHODIMP OnPosRectChange(LPCRECT Rect) override;
    STDMETHODIMP OnInPlaceActivateEx(BOOL *NoRedraw, DWORD Flags) override;
    STDMETHODIMP OnInPlaceDeactivateEx(BOOL NoRedraw) override;
    STDMETHODIMP RequestUIActivate() override;

    STDMETHODIMP OnControlInfoChanged() override;
    STDMETHODIMP LockInPlaceActive(BOOL Lock) override;
    STDMETHODIMP GetExtendedControl(IDispatch **Dispatch) override;
    STDMETHODIMP TransformCoords(POINTL *Himetric, POINTF *Container, DWORD Flags) override;
    STDMETHODIMP TranslateAccelerator(MSG *Message, DWORD Modifiers) override;
    STDMETHODIMP OnFocus(BOOL Focus) override;
    STDMETHODIMP ShowPropertyFrame() override;

    STDMETHODIMP CreateMoniker(LPOLESTR Name, IBindCtx *Context, IMoniker **Moniker, DWORD Reserved) override;
    STDMETHODIMP MonikerBindToStorage(IMoniker *Moniker, IBindCtx *Context, IBindStatusCallback *Callback, REFIID Iid,
                                      void **Object) override;
    STDMETHODIMP MonikerBindToObject(IMoniker *Moniker, IBindCtx *Context, IBindStatusCallback *Callback, REFIID Iid,
                                     void **Object) override;

    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override;

private:
    PluginHost(PluginOwner *Owner, IUnknown *Control);
    ~PluginHost();

    HRESULT Initialize(const std::vector<PluginParam> &Params, bool Load, bool Attached, const SIZE *Pixels);
    void UpdateReadyState();
    void SetSize(SIZE Pixels);
    HRESULT CheckScriptAccess();

    LONG m_Refs = 1;
    PluginOwner *m_Owner;
    IUnknown *m_Control;
    IDispatch *m_Dispatch = nullptr;
    IOleObject *m_OleObject = nullptr;
    IOleInPlaceObject *m_InPlaceObject = nullptr;
    EventSink *m_Sink = nullptr;
    DWORD m_SinkCookie = 0;
    DWORD m_MiscStatus = 0;
    READYSTATE m_ReadyState = READYSTATE_UNINITIALIZED;
    HWND m_ControlWindow = nullptr;
    RECT m_Rect = {};
    bool m_SiteSet = false;
    bool m_InPlaceActive = false;
    bool m_UIActive = false;
    bool m_Detached = false;
};

HRESULT WrapInterface(IUnknown *Inner, IUnknown *Owner, IUnknown **Wrapper);
HRESULT WrapService(IUnknown *Inner, REFIID Iid, IUnknown **Wrapper);

}
