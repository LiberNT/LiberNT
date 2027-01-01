/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations of the HTML document implementation
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "lntwebp.h"

#include <ole2.h>
#include <olectl.h>
#include <ocidl.h>
#include <docobj.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <mshtmcid.h>
#include <mshtmdid.h>
#include <urlmon.h>
#include <wininet.h>
#include <servprov.h>
#include <objsafe.h>
#include <hlink.h>
#include <dispex.h>
#include <perhist.h>
#include <idispids.h>
#include <activscp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <shdeprecated.h>
#include <docobjectservice.h>
#include <htiframe.h>
#include <mimeole.h>
#include <msxml2.h>
#include <exdispid.h>
#include <algorithm>
#include <cassert>
#include <cfloat>
#include <type_traits>
#include <cstdio>
#include <functional>

extern "C" ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...);

#define LNTWEB_TRACE_NOTIMPL() Trace(std::string("E_NOTIMPL ") + __PRETTY_FUNCTION__)

#include "bridges.h"
#include "markup.h"
#include "plugin.h"
#include "scripthost.h"
#include "secmgr.h"

#define LNTWEB_DOCUMENT_CLASS L"Internet Explorer_Hidden"
#define LNTWEB_FRAME_CLASS L"LiberNTWebDocumentFrame"
#define LNTWEB_DOCUMENT_PROP L"LiberNTWebDocument"
#define WM_LNTWEB_START (WM_APP + 0x110)
#define WM_LNTWEB_WRITTEN (WM_APP + 0x111)
#define WM_LNTWEB_SCROLLTO (WM_APP + 0x112)
#define WM_LNTWEB_PROGRESS (WM_APP + 0x113)
#define WM_LNTWEB_DOWNLOADING (WM_APP + 0x114)
#define WM_LNTWEB_DESIGNMODE (WM_APP + 0x115)
#define WM_LNTWEB_SCRIPTURL (WM_APP + 0x116)
#define WM_LNTWEB_LOADNAVIGATE (WM_APP + 0x120)
#define WM_LNTWEB_REFRESH (WM_APP + 0x121)
#define LNTWEB_UPDATE_TIMER 0x1000
#define LNTWEB_UPDATE_UI 0x1
#define LNTWEB_UPDATE_TITLE 0x2
#define DOCHOST_DOCCANNAVIGATE 0
#define LNTWEB_MESSAGE_BOX_TITLE 2213
#define LNTWEB_VIEW_STATE 0x5356544cu
#define LNTWEB_DISPID_BASE 0x60000000
#define LNTWEB_DISPID_FOREIGN 0x50000000
#define LNTWEB_BLANK "<html><head></head><body></body></html>"

void
Trace(const std::string &Text);

std::string
GuidText(REFGUID Guid);


namespace lntweb
{

static const GUID IID_LntWebObject = { 0x7d3c5a8e, 0x4b2f, 0x4e61, { 0x9a, 0x1d, 0x3e, 0x5b, 0x7c, 0x20, 0x91, 0x4f } };
static const GUID IID_LntWebCallback = { 0x2f6b8c41, 0x9e07, 0x4d5a, { 0xb3, 0x6e, 0x51, 0x0c, 0x8d, 0x27, 0xa4, 0x93 } };
static const GUID IID_LntWebWindow = { 0x5ae8f6a7, 0x0e6d, 0x4b34, { 0x8b, 0x1f, 0x6c, 0x0d, 0x92, 0x3e, 0x57, 0xd1 } };
static const GUID IID_LntWebLocation = { 0xc4b1d06e, 0x83f2, 0x4a9c, { 0xa7, 0x55, 0x1d, 0xe4, 0x3b, 0x68, 0x0f, 0x26 } };
static const CLSID CLSID_XmlDocument = { 0xf6d90f11, 0x9c73, 0x11d3, { 0xb3, 0x2e, 0x00, 0xc0, 0x4f, 0x99, 0x0b, 0xb4 } };
static const GUID CGID_DocHostCmdPriv = { 0x000214d4, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

HRESULT GetAmbient(IOleClientSite *Site, DISPID Id, VARIANT *Value);

#include "bridges.inc"
#include "delegates.inc"

std::string
Quote(const std::string &Text);

BSTR
ToBstr(const std::string &Text);

std::string
MimeDisplayName(PCWSTR ContentType);

class FetchCallback final : public IBindStatusCallback
{
public:
    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (Iid == IID_IUnknown || Iid == IID_IBindStatusCallback)
        {
            *Object = static_cast<IBindStatusCallback *>(this);
            AddRef();
            return S_OK;
        }
        *Object = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);
        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP OnStartBinding(DWORD, IBinding *) override { return S_OK; }
    STDMETHODIMP GetPriority(LONG *) override { return E_NOTIMPL; }
    STDMETHODIMP OnLowResource(DWORD) override { return S_OK; }
    STDMETHODIMP OnProgress(ULONG, ULONG, ULONG, LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnStopBinding(HRESULT Status, LPCWSTR) override
    {
        m_Status = Status;
        m_Done = true;
        return S_OK;
    }
    STDMETHODIMP GetBindInfo(DWORD *Flags, BINDINFO *Info) override
    {
        ULONG Size;

        if (!Flags || !Info)
            return E_INVALIDARG;
        *Flags = BINDF_ASYNCHRONOUS | BINDF_ASYNCSTORAGE | BINDF_PULLDATA;
        Size = Info->cbSize;
        ZeroMemory(Info, Size);
        Info->cbSize = Size;
        Info->dwBindVerb = BINDVERB_GET;
        Info->dwOptions = BINDINFO_OPTIONS_USE_IE_ENCODING;
        return S_OK;
    }
    STDMETHODIMP OnDataAvailable(DWORD, DWORD, FORMATETC *, STGMEDIUM *Medium) override
    {
        char Buffer[16384];
        ULONG Read;
        HRESULT hr;

        if (!Medium || Medium->tymed != TYMED_ISTREAM || !Medium->pstm)
            return S_OK;
        do
        {
            Read = 0;
            hr = Medium->pstm->Read(Buffer, sizeof(Buffer), &Read);
            m_Content.append(Buffer, Read);
        } while (hr == S_OK && Read);
        return S_OK;
    }
    STDMETHODIMP OnObjectAvailable(REFIID, IUnknown *) override { return S_OK; }

    bool m_Done = false;
    HRESULT m_Status = E_FAIL;
    std::string m_Content;

private:
    LONG m_Refs = 1;
};

std::string DecodeText(const std::string &Data);

class RequestCallback final : public IBindStatusCallback, public IHttpNegotiate
{
public:
    RequestCallback(PCSTR Method, PCSTR Headers, PCSTR Body, SIZE_T BodyLength)
        : m_Method(Method), m_Headers(Headers ? Headers : ""), m_HasBody(Body != nullptr),
          m_Body(Body ? std::string(Body, BodyLength) : std::string())
    {
    }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (Iid == IID_IUnknown || Iid == IID_IBindStatusCallback)
            *Object = static_cast<IBindStatusCallback *>(this);
        else if (Iid == IID_IHttpNegotiate)
            *Object = static_cast<IHttpNegotiate *>(this);
        else
        {
            *Object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);
        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP OnStartBinding(DWORD, IBinding *) override { return S_OK; }
    STDMETHODIMP GetPriority(LONG *) override { return E_NOTIMPL; }
    STDMETHODIMP OnLowResource(DWORD) override { return S_OK; }
    STDMETHODIMP OnProgress(ULONG, ULONG, ULONG, LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnStopBinding(HRESULT Status, LPCWSTR) override
    {
        assert(!m_Done);
        m_Status = Status;
        m_Done = true;
        return S_OK;
    }
    STDMETHODIMP GetBindInfo(DWORD *Flags, BINDINFO *Info) override
    {
        ULONG Size;

        if (!Flags || !Info)
            return E_INVALIDARG;
        *Flags = BINDF_ASYNCHRONOUS | BINDF_ASYNCSTORAGE | BINDF_PULLDATA | BINDF_GETNEWESTVERSION | BINDF_NOWRITECACHE;
        Size = Info->cbSize;
        ZeroMemory(Info, Size);
        Info->cbSize = Size;
        Info->dwOptions = BINDINFO_OPTIONS_USE_IE_ENCODING;
        if (m_Method == "GET")
            Info->dwBindVerb = BINDVERB_GET;
        else if (m_Method == "POST")
            Info->dwBindVerb = BINDVERB_POST;
        else if (m_Method == "PUT")
            Info->dwBindVerb = BINDVERB_PUT;
        else
        {
            std::wstring Verb = Utf8ToWide(m_Method);
            Info->dwBindVerb = BINDVERB_CUSTOM;
            Info->szCustomVerb = (LPWSTR)CoTaskMemAlloc((Verb.size() + 1) * sizeof(WCHAR));
            if (!Info->szCustomVerb)
                return E_OUTOFMEMORY;
            CopyMemory(Info->szCustomVerb, Verb.c_str(), (Verb.size() + 1) * sizeof(WCHAR));
        }
        if (m_HasBody && m_Method != "GET")
        {
            IStream *Body = nullptr;
            LARGE_INTEGER Start = {};
            HRESULT Status = CreateStreamOnHGlobal(nullptr, TRUE, &Body);

            if (FAILED(Status))
                return Status;
            Status = Body->Write(m_Body.data(), (ULONG)m_Body.size(), nullptr);
            if (SUCCEEDED(Status))
                Status = Body->Seek(Start, STREAM_SEEK_SET, nullptr);
            if (FAILED(Status))
            {
                Body->Release();
                return Status;
            }
            Info->stgmedData.tymed = TYMED_ISTREAM;
            Info->stgmedData.pstm = Body;
            Info->cbstgmedData = (DWORD)m_Body.size();
        }
        return S_OK;
    }
    STDMETHODIMP OnDataAvailable(DWORD, DWORD, FORMATETC *, STGMEDIUM *Medium) override
    {
        char Buffer[16384];
        ULONG Read;
        HRESULT hr;

        if (!Medium || Medium->tymed != TYMED_ISTREAM || !Medium->pstm)
            return S_OK;
        do
        {
            Read = 0;
            hr = Medium->pstm->Read(Buffer, sizeof(Buffer), &Read);
            m_Content.append(Buffer, Read);
        } while (hr == S_OK && Read);
        return S_OK;
    }
    STDMETHODIMP OnObjectAvailable(REFIID, IUnknown *) override { return S_OK; }
    STDMETHODIMP BeginningTransaction(LPCWSTR, LPCWSTR, DWORD, LPWSTR *Additional) override
    {
        std::wstring Header;

        if (!Additional)
            return E_INVALIDARG;
        *Additional = nullptr;
        if (m_Headers.empty())
            return S_OK;
        Header = Utf8ToWide(m_Headers) + L"\r\n";
        *Additional = (LPWSTR)CoTaskMemAlloc((Header.size() + 1) * sizeof(WCHAR));
        if (!*Additional)
            return E_OUTOFMEMORY;
        CopyMemory(*Additional, Header.c_str(), (Header.size() + 1) * sizeof(WCHAR));
        return S_OK;
    }
    STDMETHODIMP OnResponse(DWORD Code, LPCWSTR Headers, LPCWSTR, LPWSTR *Additional) override
    {
        if (Additional)
            *Additional = nullptr;
        m_Code = Code;
        m_ResponseHeaders = Headers ? WideToUtf8(Headers) : std::string();
        return S_OK;
    }

    bool m_Done = false;
    HRESULT m_Status = E_FAIL;
    DWORD m_Code = 0;
    std::string m_ResponseHeaders;
    std::string m_Content;

private:
    ~RequestCallback() = default;

    LONG m_Refs = 1;
    std::string m_Method;
    std::string m_Headers;
    bool m_HasBody;
    std::string m_Body;
};

std::string
ReadStream(IStream *Stream);

std::string
AnsiBytes(const std::string &Bytes);

class Document;

static const std::vector<std::string> DocumentBridges = {
    "IHTMLDocument2", "IHTMLDocument3", "IHTMLDocument4", "IHTMLDocument5", "IHTMLDocument6", "IHTMLDocument7",
    "IHTMLDocument8", "IDocumentEvent", "IDocumentSelector", "IDocumentRange", "IEventTarget",
};

static const std::vector<std::string> LegacyDocumentBridges = {
    "IHTMLDocument2", "IHTMLDocument3", "IHTMLDocument4", "IHTMLDocument5", "IHTMLDocument6",
    "IHTMLDocument8", "IDocumentEvent", "IDocumentSelector", "IDocumentRange",
};

static const std::vector<std::string> DocumentNodeBridges = {
    "IHTMLDOMNode", "IHTMLDOMNode2", "IHTMLDOMNode3",
};

static const std::vector<std::string> WindowBridges = {
    "IHTMLWindow2", "IHTMLWindow3", "IHTMLWindow4", "IHTMLWindow5", "IHTMLWindow6", "IHTMLWindow7", "IEventTarget",
};

bool
SameObject(IUnknown *First, IUnknown *Second);

class BridgeSet
{
public:
    BridgeSet() = default;
    BridgeSet(const BridgeSet &) = delete;
    BridgeSet &operator=(const BridgeSet &) = delete;
    ~BridgeSet();

    IUnknown *Find(REFIID Iid, BridgeOwner *Owner, const std::vector<std::string> &Allowed);
    IUnknown *Find(const BridgeEntry *Entry, BridgeOwner *Owner);

private:
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::map<const BridgeEntry *, BridgeBase *> m_Items;
};

class TypedNames
{
public:
    HRESULT Lookup(const std::vector<std::string> &Interfaces, LPOLESTR *Names, UINT Count, DISPID *Ids);
    const BridgeEntry *Owner(DISPID Id);
    const BridgeEntry *Resolve(const std::vector<std::string> &Interfaces, DISPID Id);

private:
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::map<DISPID, const BridgeEntry *> m_Ids;
};

class ConnectionPoint;

class ScriptObject : public IDispatchEx, public IMarkupContainer, public IConnectionPointContainer, public BridgeOwner
{
public:
    ScriptObject(Document *Owner, double Handle, std::vector<std::string> &&Interfaces);
    virtual ~ScriptObject();
    ScriptObject(const ScriptObject &) = delete;
    ScriptObject &operator=(const ScriptObject &) = delete;

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT Index, LCID, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                        UINT *ArgError) override;
    STDMETHODIMP GetDispID(BSTR Name, DWORD Flags, DISPID *Id) override;
    STDMETHODIMP InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                          IServiceProvider *Caller) override;
    STDMETHODIMP DeleteMemberByName(BSTR Name, DWORD Flags) override;
    STDMETHODIMP DeleteMemberByDispID(DISPID Id) override;
    STDMETHODIMP GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties) override;
    STDMETHODIMP GetMemberName(DISPID Id, BSTR *Name) override;
    STDMETHODIMP GetNextDispID(DWORD Flags, DISPID Id, DISPID *Next) override;
    STDMETHODIMP GetNameSpaceParent(IUnknown **Parent) override;
    STDMETHODIMP OwningDoc(IHTMLDocument2 **Document) override;
    STDMETHODIMP EnumConnectionPoints(IEnumConnectionPoints **Points) override;
    STDMETHODIMP FindConnectionPoint(REFIID Iid, IConnectionPoint **Point) override;

    HRESULT BridgeQueryInterface(REFIID Iid, void **Object) override { return QueryInterface(Iid, Object); }
    ULONG BridgeAddRef() override { return AddRef(); }
    ULONG BridgeRelease() override { return Release(); }
    HRESULT Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                   VARIANT *Result) override;
    bool FireSinks(const std::string &Type, IDispatch *Event);
    HRESULT BridgeObjectTypeInfo(REFIID Iid, UINT Index, ITypeInfo **Info) override;
    HRESULT BridgeNames(REFIID Iid, LPOLESTR *Names, UINT Count, DISPID *Ids) override;
    HRESULT BridgeDispatch(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                           EXCEPINFO *Exception, UINT *ArgError) override;

    double Handle() const { return m_Handle; }
    Document *Owner() const { return m_Owner; }
    bool Apply(const char *Function, ScriptValue &Value);
    bool TryAddRef();
    bool Lasting() const;

    /* set while only the page holds the object: it has no reference to its document then (under the host lock) */
    bool Parked = false;

private:
    std::string Target() const;
    bool DispName(std::string &Name);
    HRESULT RawMessageData(REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result);
    ITypeInfo *TypeInfo();
    HRESULT InvokeCaller(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                         UINT *ArgError, IServiceProvider *Caller);

    LONG m_Refs = 1;
    Document *m_Owner;
    double m_Handle;
    std::vector<std::string> m_Interfaces;
    BridgeSet m_Bridges;
    TypedNames m_Typed;
    std::vector<DISPID> m_PluginIds;
    std::vector<DISPID> m_Builtins;
    bool m_Listed = false;
    ConnectionPoint *m_EventsPoint = nullptr;
    ConnectionPoint *m_Events2Point = nullptr;
    SRWLOCK m_DispNameLock = SRWLOCK_INIT;
    bool m_HaveDispName = false;
    std::string m_DispName;
};

class ConnectionPoint final : public IConnectionPoint
{
public:
    ConnectionPoint(IUnknown *Owner, REFIID Iid) : m_Owner(Owner), m_Iid(Iid) {}
    ~ConnectionPoint();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetConnectionInterface(IID *Iid) override;
    STDMETHODIMP GetConnectionPointContainer(IConnectionPointContainer **Container) override;
    STDMETHODIMP Advise(IUnknown *Sink, DWORD *Cookie) override;
    STDMETHODIMP Unadvise(DWORD Cookie) override;
    STDMETHODIMP EnumConnections(IEnumConnections **Connections) override;

    const IID &Iid() const { return m_Iid; }
    std::vector<IUnknown *> Sinks() const;
    bool Connected() const { return std::any_of(m_Sinks.begin(), m_Sinks.end(), [](IUnknown *Sink) { return Sink != nullptr; }); }
    bool Fire(DISPID Id, IDispatch *Argument);
    bool FireParams(DISPID Id, DISPPARAMS *Params);

private:
    IUnknown *m_Owner;
    IID m_Iid;
    std::vector<IUnknown *> m_Sinks;
};

class EnumConnections : public IEnumConnections
{
public:
    explicit EnumConnections(const std::vector<CONNECTDATA> &Items, size_t Position = 0);
    virtual ~EnumConnections();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Next(ULONG Count, CONNECTDATA *Items, ULONG *Fetched) override;
    STDMETHODIMP Skip(ULONG Count) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(IEnumConnections **Clone) override;

private:
    LONG m_Refs = 1;
    std::vector<CONNECTDATA> m_Items;
    size_t m_Position;
};

class EventObject : public BridgeImplIHTMLEventObj, public BridgeOwner
{
public:
    explicit EventObject(const char *Type) : BridgeImplIHTMLEventObj(this), m_Type(Type) {}
    virtual ~EventObject() = default;

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *,
                        UINT *) override;

    STDMETHODIMP get_srcElement(IHTMLElement **p) override;
    STDMETHODIMP get_altKey(VARIANT_BOOL *p) override { return GetFalse(p); }
    STDMETHODIMP get_ctrlKey(VARIANT_BOOL *p) override { return GetFalse(p); }
    STDMETHODIMP get_shiftKey(VARIANT_BOOL *p) override { return GetFalse(p); }
    STDMETHODIMP put_returnValue(VARIANT v) override;
    STDMETHODIMP get_returnValue(VARIANT *p) override;
    STDMETHODIMP put_cancelBubble(VARIANT_BOOL v) override;
    STDMETHODIMP get_cancelBubble(VARIANT_BOOL *p) override;
    STDMETHODIMP get_fromElement(IHTMLElement **p) override { return get_srcElement(p); }
    STDMETHODIMP get_toElement(IHTMLElement **p) override { return get_srcElement(p); }
    STDMETHODIMP get_keyCode(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_button(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_type(BSTR *p) override;
    STDMETHODIMP get_reason(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_x(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_y(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_clientX(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_clientY(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_offsetX(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_offsetY(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_screenX(LONG *p) override { return GetZero(p); }
    STDMETHODIMP get_screenY(LONG *p) override { return GetZero(p); }

    HRESULT BridgeQueryInterface(REFIID Iid, void **Object) override { return QueryInterface(Iid, Object); }
    ULONG BridgeAddRef() override { return AddRef(); }
    ULONG BridgeRelease() override { return Release(); }
    HRESULT Bridge(const char *Interface, const char *Name, BridgeKind, VARIANT *, UINT, VARIANT *) override
    {
        return BridgeUnsupported(Interface, Name);
    }

    bool Cancelled() const;

private:
    static HRESULT GetFalse(VARIANT_BOOL *p);
    static HRESULT GetZero(LONG *p);

    LONG m_Refs = 1;
    std::string m_Type;
    VARIANT m_ReturnValue = { { { VT_EMPTY } } };
    bool m_CancelBubble = false;
};

class EnumConnectionPoints : public IEnumConnectionPoints
{
public:
    explicit EnumConnectionPoints(const std::vector<IConnectionPoint *> &Items, size_t Position = 0);
    virtual ~EnumConnectionPoints();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Next(ULONG Count, IConnectionPoint **Items, ULONG *Fetched) override;
    STDMETHODIMP Skip(ULONG Count) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(IEnumConnectionPoints **Clone) override;

private:
    LONG m_Refs = 1;
    std::vector<IConnectionPoint *> m_Items;
    size_t m_Position;
};

class Window;

class WindowDispatchEx : public IDispatchEx
{
public:
    explicit WindowDispatchEx(Window *Owner) : m_Owner(Owner) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *ArgError) override;
    STDMETHODIMP GetDispID(BSTR Name, DWORD Flags, DISPID *Id) override;
    STDMETHODIMP InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                          EXCEPINFO *Exception, IServiceProvider *Caller) override;
    STDMETHODIMP DeleteMemberByName(BSTR Name, DWORD Flags) override;
    STDMETHODIMP DeleteMemberByDispID(DISPID Id) override;
    STDMETHODIMP GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties) override;
    STDMETHODIMP GetMemberName(DISPID Id, BSTR *Name) override;
    STDMETHODIMP GetNextDispID(DWORD Flags, DISPID Id, DISPID *Next) override;
    STDMETHODIMP GetNameSpaceParent(IUnknown **Parent) override;

private:
    struct ForeignName
    {
        std::wstring Name;
        ULONG Engine;
        DISPID Id;
    };

    Window *m_Owner;
    std::vector<DISPID> m_Builtins;
    std::vector<ForeignName> m_Foreign;
    bool m_Listed = false;
};

class WindowServices : public IServiceProvider
{
public:
    explicit WindowServices(Window *Owner) : m_Owner(Owner) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override;

private:
    Window *m_Owner;
};

class ScriptSite final : public IActiveScriptSite, public IOleCommandTarget
{
public:
    explicit ScriptSite(Window *Owner) : m_Owner(Owner) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;

    STDMETHODIMP GetLCID(LCID *Lcid) override;
    STDMETHODIMP GetItemInfo(LPCOLESTR Name, DWORD Mask, IUnknown **Item, ITypeInfo **Info) override;
    STDMETHODIMP GetDocVersionString(BSTR *Version) override;
    STDMETHODIMP OnScriptTerminate(const VARIANT *Result, const EXCEPINFO *Exception) override;
    STDMETHODIMP OnStateChange(SCRIPTSTATE State) override;
    STDMETHODIMP OnScriptError(IActiveScriptError *Error) override;
    STDMETHODIMP OnEnterScript() override { return S_OK; }
    STDMETHODIMP OnLeaveScript() override { return S_OK; }

    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text) override;
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out) override;

    void Detach() { m_Owner = nullptr; }

private:
    LONG m_Refs = 1;
    Window *m_Owner;
};

HRESULT CurrentLocation(BridgeImplIHTMLWindow2 *Source, IHTMLLocation **Current);
HRESULT DetachedLocation(BridgeImplIHTMLWindow2 *Source, bool Protocol, BSTR *Value);
bool DetachedWindow(BridgeImplIHTMLWindow2 *Source);

bool LocationRefusesCaller(BridgeImplIHTMLWindow2 *Source, IServiceProvider *Caller);
HRESULT PermissionDenied(EXCEPINFO *Exception);

class ForeignCall
{
public:
    explicit ForeignCall(Document *Target);
    explicit ForeignCall(BridgeImplIHTMLWindow2 *Source);
    ForeignCall(const ForeignCall &) = delete;
    ForeignCall &operator=(const ForeignCall &) = delete;
    ~ForeignCall();

private:
    Document *m_Target;
};

class LocationProxy final : public IHTMLLocation, public IDispatchEx
{
public:
    explicit LocationProxy(BridgeImplIHTMLWindow2 *Source, bool Restricted = false)
        : m_Source(Source), m_Restricted(Restricted) {}

    void Detach() { m_Source = nullptr; }
    BridgeImplIHTMLWindow2 *Source() const { return m_Source; }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_IHTMLLocation) ||
            IsEqualIID(Iid, DIID_DispHTMLLocation) || IsEqualIID(Iid, IID_LntWebLocation))
            *Object = static_cast<IHTMLLocation *>(this);
        else if (IsEqualIID(Iid, IID_IDispatchEx))
            *Object = static_cast<IDispatchEx *>(this);
        else
        {
            *Object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override
    {
        LONG Refs = InterlockedIncrement(&m_Refs);

        if (Refs == 2 && m_Source)
            m_Source->AddRef();
        return Refs;
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        BridgeImplIHTMLWindow2 *Source = m_Source;
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        else if (Refs == 1 && Source)
            Source->Release();
        return Refs;
    }

#define LNTWEB_LOCATION_FORWARD(Call)                 \
    {                                                 \
        IHTMLLocation *Current = nullptr;             \
        HRESULT hr = Resolve(&Current);               \
        if (FAILED(hr))                               \
            return hr;                                \
        hr = Current->Call;                           \
        Current->Release();                           \
        return hr;                                    \
    }
#define LNTWEB_LOCATION_FORWARD_EX(Call)              \
    {                                                 \
        IDispatchEx *Current = nullptr;               \
        HRESULT hr = ResolveEx(&Current);             \
        if (FAILED(hr))                               \
            return hr;                                \
        hr = Current->Call;                           \
        Current->Release();                           \
        return hr;                                    \
    }

    STDMETHODIMP GetTypeInfoCount(UINT *Count) override LNTWEB_LOCATION_FORWARD(GetTypeInfoCount(Count))
    STDMETHODIMP GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info) override
        LNTWEB_LOCATION_FORWARD(GetTypeInfo(Index, Lcid, Info))
    STDMETHODIMP GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) override
        LNTWEB_LOCATION_FORWARD(GetIDsOfNames(Iid, Names, Count, Lcid, Ids))
    STDMETHODIMP Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *ArgError) override
    {
        if (m_Restricted && !OpenToAll(Id, Flags))
            return PermissionDenied(Exception);
        ForeignCall Scope(m_Restricted ? m_Source : nullptr);
        LNTWEB_LOCATION_FORWARD(Invoke(Id, Iid, Lcid, Flags, Params, Result, Exception, ArgError))
    }

    STDMETHODIMP put_href(BSTR v) override
    {
        /* The location of a window whose document is gone does not navigate */
        if (DetachedWindow(m_Source))
            return E_UNEXPECTED;
        LNTWEB_LOCATION_FORWARD(put_href(v))
    }
    STDMETHODIMP get_href(BSTR *p) override
    {
        HRESULT Detached = DetachedLocation(m_Source, false, p);
        if (Detached != S_FALSE)
            return Detached;
        LNTWEB_LOCATION_FORWARD(get_href(p))
    }
    STDMETHODIMP put_protocol(BSTR v) override LNTWEB_LOCATION_FORWARD(put_protocol(v))
    STDMETHODIMP get_protocol(BSTR *p) override
    {
        HRESULT Detached = DetachedLocation(m_Source, true, p);
        if (Detached != S_FALSE)
            return Detached;
        LNTWEB_LOCATION_FORWARD(get_protocol(p))
    }
    STDMETHODIMP put_host(BSTR v) override LNTWEB_LOCATION_FORWARD(put_host(v))
    STDMETHODIMP get_host(BSTR *p) override LNTWEB_LOCATION_FORWARD(get_host(p))
    STDMETHODIMP put_hostname(BSTR v) override LNTWEB_LOCATION_FORWARD(put_hostname(v))
    STDMETHODIMP get_hostname(BSTR *p) override LNTWEB_LOCATION_FORWARD(get_hostname(p))
    STDMETHODIMP put_port(BSTR v) override LNTWEB_LOCATION_FORWARD(put_port(v))
    STDMETHODIMP get_port(BSTR *p) override LNTWEB_LOCATION_FORWARD(get_port(p))
    STDMETHODIMP put_pathname(BSTR v) override LNTWEB_LOCATION_FORWARD(put_pathname(v))
    STDMETHODIMP get_pathname(BSTR *p) override
    {
        /* The host gets the path without its leading slash, a script with it */
        IHTMLLocation *Current = nullptr;
        HRESULT hr = Resolve(&Current);

        if (FAILED(hr))
            return hr;
        hr = Current->get_pathname(p);
        Current->Release();
        if (SUCCEEDED(hr) && p && *p && **p == L'/')
        {
            BSTR Short = SysAllocString(*p + 1);

            if (!Short)
                return E_OUTOFMEMORY;
            SysFreeString(*p);
            *p = Short;
        }
        return hr;
    }
    STDMETHODIMP put_search(BSTR v) override LNTWEB_LOCATION_FORWARD(put_search(v))
    STDMETHODIMP get_search(BSTR *p) override LNTWEB_LOCATION_FORWARD(get_search(p))
    STDMETHODIMP put_hash(BSTR v) override LNTWEB_LOCATION_FORWARD(put_hash(v))
    STDMETHODIMP get_hash(BSTR *p) override LNTWEB_LOCATION_FORWARD(get_hash(p))
    STDMETHODIMP reload(VARIANT_BOOL flag) override LNTWEB_LOCATION_FORWARD(reload(flag))
    STDMETHODIMP replace(BSTR bstr) override LNTWEB_LOCATION_FORWARD(replace(bstr))
    STDMETHODIMP assign(BSTR bstr) override LNTWEB_LOCATION_FORWARD(assign(bstr))
    STDMETHODIMP toString(BSTR *String) override
    {
        HRESULT Detached = DetachedLocation(m_Source, false, String);
        if (Detached != S_FALSE)
            return Detached;
        LNTWEB_LOCATION_FORWARD(toString(String))
    }

    STDMETHODIMP GetDispID(BSTR Name, DWORD Flags, DISPID *Id) override
        LNTWEB_LOCATION_FORWARD_EX(GetDispID(Name, Flags, Id))
    STDMETHODIMP InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                          IServiceProvider *Caller) override
    {
        const bool Foreign = m_Restricted || LocationRefusesCaller(m_Source, Caller);
        ForeignCall Scope(Foreign ? m_Source : nullptr);

        if (Foreign)
        {
            if (!OpenToAll(Id, Flags))
                return PermissionDenied(Exception);
            Caller = nullptr;
        }
        LNTWEB_LOCATION_FORWARD_EX(InvokeEx(Id, Lcid, Flags, Params, Result, Exception, Caller))
    }
    STDMETHODIMP DeleteMemberByName(BSTR Name, DWORD Flags) override
        LNTWEB_LOCATION_FORWARD_EX(DeleteMemberByName(Name, Flags))
    STDMETHODIMP DeleteMemberByDispID(DISPID Id) override LNTWEB_LOCATION_FORWARD_EX(DeleteMemberByDispID(Id))
    STDMETHODIMP GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties) override
        LNTWEB_LOCATION_FORWARD_EX(GetMemberProperties(Id, Fetch, Properties))
    STDMETHODIMP GetMemberName(DISPID Id, BSTR *Name) override LNTWEB_LOCATION_FORWARD_EX(GetMemberName(Id, Name))
    STDMETHODIMP GetNextDispID(DWORD Flags, DISPID Id, DISPID *Next) override
        LNTWEB_LOCATION_FORWARD_EX(GetNextDispID(Flags, Id, Next))
    STDMETHODIMP GetNameSpaceParent(IUnknown **Parent) override LNTWEB_LOCATION_FORWARD_EX(GetNameSpaceParent(Parent))

#undef LNTWEB_LOCATION_FORWARD
#undef LNTWEB_LOCATION_FORWARD_EX

private:
    ~LocationProxy() = default;

    static bool OpenToAll(DISPID Id, WORD Flags)
    {
        return (Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) ||
               (Id == DISPID_IHTMLLOCATION_REPLACE && (Flags & DISPATCH_METHOD));
    }
    HRESULT Resolve(IHTMLLocation **Current)
    {
        HRESULT hr;

        *Current = nullptr;
        if (!m_Source)
            return E_ACCESSDENIED;
        hr = CurrentLocation(m_Source, Current);
        if (SUCCEEDED(hr) && !*Current)
            hr = E_FAIL;
        assert(FAILED(hr) || static_cast<IUnknown *>(*Current) != static_cast<IUnknown *>(static_cast<IHTMLLocation *>(this)));
        return hr;
    }
    HRESULT ResolveEx(IDispatchEx **Current)
    {
        IHTMLLocation *Location = nullptr;
        HRESULT hr = Resolve(&Location);

        *Current = nullptr;
        if (FAILED(hr))
            return hr;
        hr = Location->QueryInterface(IID_IDispatchEx, (void **)Current);
        Location->Release();
        return hr;
    }

    LONG m_Refs = 1;
    BridgeImplIHTMLWindow2 *m_Source;
    const bool m_Restricted;
};

/* The window of window.open in a process without a browser application (see document.cpp) */
HRESULT OpenUnhostedWindow(BSTR Url, BSTR Name, IHTMLWindow2 **Result);

class Window : public BridgeImplIHTMLWindow2, public IConnectionPointContainer, public IHTMLPrivateWindow, public BridgeOwner
{
public:
    explicit Window(Document *Owner);
    virtual ~Window();

    HRESULT QueryService(REFGUID Service, REFIID Iid, void **Object);

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                        UINT *ArgError) override;

    STDMETHODIMP get_document(IHTMLDocument2 **Value) override;
    STDMETHODIMP execScript(BSTR Code, BSTR Language, VARIANT *Result) override;
    STDMETHODIMP get_external(IDispatch **Value) override;
    STDMETHODIMP get_parent(IHTMLWindow2 **Value) override;
    STDMETHODIMP get_top(IHTMLWindow2 **Value) override;
    STDMETHODIMP get_location(IHTMLLocation **Value) override;
    STDMETHODIMP open(BSTR Url, BSTR Name, BSTR Features, VARIANT_BOOL Replace, IHTMLWindow2 **Result) override;
    STDMETHODIMP close() override;
    STDMETHODIMP focus() override;
    STDMETHODIMP toString(BSTR *String) override;

    STDMETHODIMP EnumConnectionPoints(IEnumConnectionPoints **Points) override;
    STDMETHODIMP FindConnectionPoint(REFIID Iid, IConnectionPoint **Point) override;

    STDMETHODIMP SuperNavigate(BSTR Url, BSTR, BSTR, BSTR, VARIANT *PostData, VARIANT *Headers, ULONG Flags) override;
    STDMETHODIMP GetPendingUrl(BSTR *) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP SetPICSTarget(IOleCommandTarget *) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP PICSComplete(int) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP FindWindowByName(LPCWSTR, IHTMLWindow2 **) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP GetAddressBarUrl(BSTR *Url) override;

    HRESULT BridgeQueryInterface(REFIID Iid, void **Object) override { return QueryInterface(Iid, Object); }
    ULONG BridgeAddRef() override { return AddRef(); }
    ULONG BridgeRelease() override { return Release(); }
    HRESULT Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                   VARIANT *Result) override;
    HRESULT BridgeNames(REFIID, LPOLESTR *Names, UINT Count, DISPID *Ids) override
    {
        return GetIDsOfNames(IID_NULL, Names, Count, 0, Ids);
    }
    HRESULT BridgeDispatch(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                           EXCEPINFO *Exception, UINT *ArgError) override
    {
        const BridgeEntry *Entry = m_Typed.Owner(Id);
        HRESULT hr;

        if (Entry && !IsEqualIID(*Entry->Iid, Iid))
            return Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
        hr = BridgeInvoke(Object, Iid, Id, Flags, Params, Result, Exception, ArgError);
        if (hr == DISP_E_MEMBERNOTFOUND && !Entry)
            hr = Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
        return hr;
    }

    void FireLoad();
    void FireError(const std::string &Message, const std::wstring &Url, int Line);
    void Detach(const std::string &Url)
    {
        m_DetachedUrl = Url;
        m_Owner = nullptr;
    }
    Document *Owner() const { return m_Owner; }
    const std::string &DetachedUrl() const { return m_DetachedUrl; }
    HRESULT QueryScriptSite(REFIID Iid, void **Object);
    void ResetScriptSite();
    HRESULT InvokeCaller(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                         UINT *ArgError, IServiceProvider *Caller);
    HRESULT InvokeForeign(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                          IServiceProvider *Caller);
    HRESULT PostMessageCaller(DISPPARAMS *Params, VARIANT *Result, IServiceProvider *Caller);
    HRESULT WindowMembers(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                          VARIANT *Result);

private:
    LONG m_Refs = 1;
    Document *m_Owner;
    ScriptSite *m_ScriptSite = nullptr;
    BridgeSet m_Bridges;
    TypedNames m_Typed;
    ConnectionPoint m_EventsPoint{ static_cast<IHTMLWindow2 *>(this), DIID_HTMLWindowEvents };
    ConnectionPoint m_Events2Point{ static_cast<IHTMLWindow2 *>(this), DIID_HTMLWindowEvents2 };
    WindowDispatchEx m_DispatchEx{ this };
    WindowServices m_Services{ this };
    IHTMLDocument2 *m_Detached = nullptr;
    HRESULT Location(LocationProxy **Proxy, bool Restricted, IHTMLLocation **Value);

    LocationProxy *m_Location = nullptr;
    LocationProxy *m_RestrictedLocation = nullptr;
    VARIANT m_Performance{};
    bool m_OpenerSet = false;
    std::string m_DetachedUrl;
};

class DocumentNode;

class NodeServices : public IServiceProvider
{
public:
    explicit NodeServices(DocumentNode *Owner) : m_Owner(Owner) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override;

private:
    DocumentNode *m_Owner;
};

class DocumentNode : public DelegateImplIHTMLDocument2, public DelegateImplIHTMLDocument3, public DelegateOwner
{
public:
    explicit DocumentNode(Document *Owner);
    DocumentNode();
    virtual ~DocumentNode();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *ArgError) override;
    STDMETHODIMP get_readyState(BSTR *Value) override;
    STDMETHODIMP get_parentWindow(IHTMLWindow2 **Value) override;
    STDMETHODIMP getElementById(BSTR Id, IHTMLElement **Value) override;

    HRESULT DelegateQueryInterface(REFIID Iid, void **Object) override { return QueryInterface(Iid, Object); }
    ULONG DelegateAddRef() override { return AddRef(); }
    ULONG DelegateRelease() override { return Release(); }
    HRESULT DelegateTarget(REFIID Iid, void **Object) override;

    HRESULT QueryService(REFGUID Service, REFIID Iid, void **Object);
    void Detach();

private:
    LONG m_Refs = 1;
    Document *m_Owner;
    IHTMLWindow2 *m_Window = nullptr;
    NodeServices m_Services{ this };
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::map<const IID *, BridgeBase *> m_Delegates;
};

class ViewObject : public IViewObjectEx
{
public:
    explicit ViewObject(Document *Owner) : m_Owner(Owner) {}
    ~ViewObject();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Draw(DWORD Aspect, LONG, void *, DVTARGETDEVICE *, HDC, HDC Dc, LPCRECTL Bounds, LPCRECTL,
                      BOOL(STDMETHODCALLTYPE *)(ULONG_PTR), ULONG_PTR) override;
    STDMETHODIMP GetColorSet(DWORD, LONG, void *, DVTARGETDEVICE *, HDC, LOGPALETTE **ColorSet) override;
    STDMETHODIMP Freeze(DWORD Aspect, LONG, void *, DWORD *Key) override;
    STDMETHODIMP Unfreeze(DWORD Key) override;
    STDMETHODIMP SetAdvise(DWORD Aspects, DWORD Flags, IAdviseSink *Sink) override;
    STDMETHODIMP GetAdvise(DWORD *Aspects, DWORD *Flags, IAdviseSink **Sink) override;
    STDMETHODIMP GetExtent(DWORD Aspect, LONG, DVTARGETDEVICE *, LPSIZEL Size) override;
    STDMETHODIMP GetRect(DWORD Aspect, LPRECTL Rect) override;
    STDMETHODIMP GetViewStatus(DWORD *Status) override;
    STDMETHODIMP QueryHitPoint(DWORD Aspect, LPCRECT Bounds, POINT Location, LONG, DWORD *Result) override;
    STDMETHODIMP QueryHitRect(DWORD Aspect, LPCRECT Bounds, LPCRECT Location, LONG, DWORD *Result) override;
    STDMETHODIMP GetNaturalExtent(DWORD Aspect, LONG, DVTARGETDEVICE *, HDC, DVEXTENTINFO *Info, LPSIZEL Size) override;

    bool DrawFrozen(HDC Dc, const RECT &Bounds);
    void ViewChanged()
    {
        if (m_Sink)
            m_Sink->OnViewChange(DVASPECT_CONTENT, -1);
    }

private:
    Document *m_Owner;
    IAdviseSink *m_Sink = nullptr;
    DWORD m_Aspects = 0;
    DWORD m_Flags = 0;
    DWORD m_FrozenKey = 0;
    DWORD m_LastKey = 0;
    HBITMAP m_Frozen = nullptr;
    SIZE m_FrozenSize = {};
};

class ObjectWithSite : public IObjectWithSite
{
public:
    explicit ObjectWithSite(Document *Owner) : m_Owner(Owner) {}
    ~ObjectWithSite();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP SetSite(IUnknown *Site) override;
    STDMETHODIMP GetSite(REFIID Iid, void **Site) override;

private:
    Document *m_Owner;
    IUnknown *m_Site = nullptr;
};

template <class Interface>
class TearOff : public Interface
{
public:
    explicit TearOff(Document *Owner) : m_Owner(Owner) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

protected:
    Document *m_Owner;
};

class OleControl : public TearOff<IOleControl>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetControlInfo(CONTROLINFO *Info) override;
    STDMETHODIMP OnMnemonic(MSG *Message) override;
    STDMETHODIMP OnAmbientPropertyChange(DISPID Id) override;
    STDMETHODIMP FreezeEvents(BOOL Freeze) override;
};

class CommandTarget : public TearOff<IOleCommandTarget>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text) override;
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out) override;

private:
    DWORD MshtmlFlags(ULONG Id);
    HRESULT EditCommand(ULONG Id, VARIANT *In, VARIANT *Out);
};

class MarkupServices : public TearOff<IMarkupServices>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP CreateMarkupPointer(IMarkupPointer **Pointer) override;
    STDMETHODIMP CreateMarkupContainer(IMarkupContainer **Container) override;
    STDMETHODIMP CreateElement(ELEMENT_TAG_ID Tag, OLECHAR *Attributes, IHTMLElement **Element) override;
    STDMETHODIMP CloneElement(IHTMLElement *Element, IHTMLElement **Clone) override;
    STDMETHODIMP InsertElement(IHTMLElement *Element, IMarkupPointer *Start, IMarkupPointer *Finish) override;
    STDMETHODIMP RemoveElement(IHTMLElement *Element) override;
    STDMETHODIMP Remove(IMarkupPointer *Start, IMarkupPointer *Finish) override;
    STDMETHODIMP Copy(IMarkupPointer *Start, IMarkupPointer *Finish, IMarkupPointer *Target) override;
    STDMETHODIMP Move(IMarkupPointer *Start, IMarkupPointer *Finish, IMarkupPointer *Target) override;
    STDMETHODIMP InsertText(OLECHAR *Text, LONG Length, IMarkupPointer *Target) override;
    STDMETHODIMP ParseString(OLECHAR *Html, DWORD Flags, IMarkupContainer **Container, IMarkupPointer *Start,
                             IMarkupPointer *Finish) override;
    STDMETHODIMP ParseGlobal(HGLOBAL Html, DWORD Flags, IMarkupContainer **Container, IMarkupPointer *Start,
                             IMarkupPointer *Finish) override;
    STDMETHODIMP IsScopedElement(IHTMLElement *Element, BOOL *Scoped) override;
    STDMETHODIMP GetElementTagId(IHTMLElement *Element, ELEMENT_TAG_ID *Tag) override;
    STDMETHODIMP GetTagIDForName(BSTR Name, ELEMENT_TAG_ID *Tag) override;
    STDMETHODIMP GetNameForTagID(ELEMENT_TAG_ID Tag, BSTR *Name) override;
    STDMETHODIMP MovePointersToRange(IHTMLTxtRange *Range, IMarkupPointer *Start, IMarkupPointer *Finish) override;
    STDMETHODIMP MoveRangeToPointers(IMarkupPointer *Start, IMarkupPointer *Finish, IHTMLTxtRange *Range) override;
    STDMETHODIMP BeginUndoUnit(OLECHAR *Title) override;
    STDMETHODIMP EndUndoUnit() override;

private:
    HRESULT Container(const char *Name, VARIANT *Args, UINT Count, IMarkupContainer **Result);
    HRESULT Unsupported(const char *Name);
};

class WindowForBindingUI : public TearOff<IWindowForBindingUI>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP GetWindow(REFGUID Reason, HWND *Window) override;
};

class ServiceProvider : public TearOff<IServiceProvider>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override;
};

class CustomDoc : public TearOff<ICustomDoc>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP SetUIHandler(IDocHostUIHandler *Handler) override;
};

class ObjectSafety : public TearOff<IObjectSafety>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetInterfaceSafetyOptions(REFIID Iid, DWORD *Supported, DWORD *Enabled) override;
    STDMETHODIMP SetInterfaceSafetyOptions(REFIID Iid, DWORD Mask, DWORD Enabled) override;

private:
    DWORD m_Enabled = 0;
};

class OleContainer : public TearOff<IOleContainer>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP ParseDisplayName(IBindCtx *, LPOLESTR, ULONG *, IMoniker **) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP EnumObjects(DWORD Flags, IEnumUnknown **Objects) override;
    STDMETHODIMP LockContainer(BOOL Lock) override;

private:
    LONG m_Locks = 0;
};

/* TODO: markup pointers and display pointers; these objects do no work */
class MarkupContainer : public TearOff<IMarkupContainer>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP OwningDoc(IHTMLDocument2 **Document) override;
};

class DisplayServices : public TearOff<IDisplayServices>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP CreateDisplayPointer(IDisplayPointer **) override;
    STDMETHODIMP TransformRect(RECT *, COORD_SYSTEM, COORD_SYSTEM, IHTMLElement *) override;
    STDMETHODIMP TransformPoint(POINT *, COORD_SYSTEM, COORD_SYSTEM, IHTMLElement *) override;
    STDMETHODIMP GetCaret(IHTMLCaret **) override;
    STDMETHODIMP GetComputedStyle(IMarkupPointer *, IHTMLComputedStyle **) override;
    STDMETHODIMP ScrollRectIntoView(IHTMLElement *, RECT) override;
    STDMETHODIMP HasFlowLayout(IHTMLElement *, BOOL *) override;
};

class TargetContainer : public TearOff<ITargetContainer>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetFrameUrl(LPWSTR *) override
    {
        LNTWEB_TRACE_NOTIMPL();
        return E_NOTIMPL;
    }
    STDMETHODIMP GetFramesContainer(IOleContainer **Container) override;
};

class SupportErrorInfo : public TearOff<ISupportErrorInfo>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP InterfaceSupportsErrorInfo(REFIID) override { return S_FALSE; }
};

class ClassInfo : public TearOff<IProvideMultipleClassInfo>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetClassInfo(ITypeInfo **Info) override;
    STDMETHODIMP GetGUID(DWORD Kind, GUID *Guid) override;
    STDMETHODIMP GetMultiTypeInfoCount(ULONG *Count) override;
    STDMETHODIMP GetInfoOfIndex(ULONG Index, DWORD Flags, ITypeInfo **CoClass, DWORD *TypeFlags, ULONG *Reserved,
                                IID *Primary, IID *Source) override;
};

class PersistFile : public TearOff<IPersistFile>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetClassID(CLSID *Clsid) override;
    STDMETHODIMP IsDirty() override { return S_FALSE; }
    STDMETHODIMP Load(LPCOLESTR Name, DWORD Mode) override;
    STDMETHODIMP Save(LPCOLESTR Name, BOOL Remember) override;
    STDMETHODIMP SaveCompleted(LPCOLESTR) override { return S_OK; }
    STDMETHODIMP GetCurFile(LPOLESTR *Name) override;

private:
    std::wstring m_File;
};

class PersistHistory : public TearOff<IPersistHistory>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetClassID(CLSID *Clsid) override;
    STDMETHODIMP LoadHistory(IStream *Stream, IBindCtx *) override;
    STDMETHODIMP SaveHistory(IStream *Stream) override;
    STDMETHODIMP SetPositionCookie(DWORD Cookie) override;
    STDMETHODIMP GetPositionCookie(DWORD *Cookie) override;
};

class MonikerProp : public TearOff<IMonikerProp>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP PutProperty(MONIKERPROPERTY Property, LPCWSTR Value) override;

private:
    std::wstring m_Mime;
};

class HlinkTarget : public TearOff<IHlinkTarget>
{
public:
    using TearOff::TearOff;
    ~HlinkTarget();

    STDMETHODIMP SetBrowseContext(IHlinkBrowseContext *Context) override;
    STDMETHODIMP GetBrowseContext(IHlinkBrowseContext **Context) override;
    STDMETHODIMP Navigate(DWORD Flags, LPCWSTR Location) override;
    STDMETHODIMP GetMoniker(LPCWSTR Location, DWORD Assign, IMoniker **Moniker) override;
    STDMETHODIMP GetFriendlyName(LPCWSTR Location, LPWSTR *Name) override;

private:
    IHlinkBrowseContext *m_Context = nullptr;
};

class DispatchEx : public TearOff<IDispatchEx>
{
public:
    using TearOff::TearOff;

    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *ArgError) override;
    STDMETHODIMP GetDispID(BSTR Name, DWORD Flags, DISPID *Id) override;
    STDMETHODIMP InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                          EXCEPINFO *Exception, IServiceProvider *Caller) override;
    STDMETHODIMP DeleteMemberByName(BSTR Name, DWORD Flags) override;
    STDMETHODIMP DeleteMemberByDispID(DISPID Id) override;
    STDMETHODIMP GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties) override;
    STDMETHODIMP GetMemberName(DISPID Id, BSTR *Name) override;
    STDMETHODIMP GetNextDispID(DWORD Flags, DISPID Id, DISPID *Next) override;
    STDMETHODIMP GetNameSpaceParent(IUnknown **Parent) override;

private:
    std::vector<DISPID> m_Builtins;
    bool m_Listed = false;
};

class DropTarget : public IDropTarget
{
public:
    explicit DropTarget(Document *Owner);

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP DragEnter(IDataObject *Data, DWORD Keys, POINTL Point, DWORD *Effect) override;
    STDMETHODIMP DragOver(DWORD Keys, POINTL Point, DWORD *Effect) override;
    STDMETHODIMP DragLeave() override;
    STDMETHODIMP Drop(IDataObject *Data, DWORD Keys, POINTL Point, DWORD *Effect) override;

private:
    virtual ~DropTarget();
    static DWORD Choose(bool Accept, DWORD Allowed);

    LONG m_Refs = 1;
    Document *m_Owner;
    bool m_Accept = false;
};

class LoadCallback : public IBindStatusCallback,
                     public IServiceProvider,
                     public IWindowForBindingUI,
                     public IBindCallbackRedirect,
                     public IHttpNegotiate
{
public:
    LoadCallback(Document *Owner, const std::string &Url);

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP OnStartBinding(DWORD Reserved, IBinding *Binding) override;
    STDMETHODIMP GetPriority(LONG *Priority) override;
    STDMETHODIMP OnLowResource(DWORD Reserved) override;
    STDMETHODIMP OnProgress(ULONG Progress, ULONG Maximum, ULONG Status, LPCWSTR Text) override;
    STDMETHODIMP OnStopBinding(HRESULT Result, LPCWSTR Error) override;
    STDMETHODIMP GetBindInfo(DWORD *Flags, BINDINFO *Info) override;
    STDMETHODIMP OnDataAvailable(DWORD Flags, DWORD Size, FORMATETC *Format, STGMEDIUM *Medium) override;
    STDMETHODIMP OnObjectAvailable(REFIID Iid, IUnknown *Object) override;
    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override;
    STDMETHODIMP GetWindow(REFGUID Reason, HWND *Window) override;
    STDMETHODIMP Redirect(LPCWSTR Url, VARIANT_BOOL *Cancel) override;
    STDMETHODIMP BeginningTransaction(LPCWSTR Url, LPCWSTR Headers, DWORD, LPWSTR *Additional) override;
    STDMETHODIMP OnResponse(DWORD Code, LPCWSTR Headers, LPCWSTR Request, LPWSTR *Additional) override;

    void Chain(IBindStatusCallback *Previous);
    void SetPost(std::string &&Body, std::string &&ContentType);
    void Abort();
    bool Started() const { return m_Started; }

private:
    virtual ~LoadCallback();
    void Drain(IStream *Stream);

    LONG m_Refs = 1;
    Document *m_Owner;
    std::string m_Url;
    std::string m_Data;
    std::string m_Body;
    std::string m_ContentType;
    bool m_Post = false;
    IBindStatusCallback *m_Previous = nullptr;
    IBinding *m_Binding = nullptr;
    bool m_Started = false;
    bool m_Done = false;
    bool m_Headers = false;
};

class Document : public BridgeImplIHTMLDocument2,
                 public BridgeImplIHTMLDocument3,
                 public BridgeOwner,
                 public IOleObject,
                 public IOleDocument,
                 public IOleDocumentView,
                 public IOleInPlaceObjectWindowless,
                 public IOleInPlaceActiveObject,
                 public IPersistStreamInit,
                 public IPersistMoniker,
                 public IConnectionPointContainer,
                 public ViewSink,
                 public PluginOwner,
                 public ScriptHostOwner
{
public:
    explicit Document(IUnknown *Outer = nullptr);
    virtual ~Document();
    bool Initialize();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return m_Outer ? m_Outer->AddRef() : InnerAddRef(); }
    STDMETHODIMP_(ULONG) Release() override { return m_Outer ? m_Outer->Release() : InnerRelease(); }
    HRESULT InnerQueryInterface(REFIID Iid, void **Object);
    ULONG InnerAddRef() { return InterlockedIncrement(&m_Refs); }
    ULONG InnerRelease();
    IUnknown *Inner() { return &m_Inner; }

    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override;
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override;
    HRESULT NamesForFlags(LPOLESTR *Names, UINT Count, DWORD Flags, DISPID *Ids);
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                        UINT *ArgError) override;

    STDMETHODIMP get_Script(IDispatch **Value) override;
    STDMETHODIMP get_body(IHTMLElement **Value) override;
    STDMETHODIMP get_title(BSTR *Value) override;
    STDMETHODIMP put_title(BSTR Value) override;
    STDMETHODIMP get_readyState(BSTR *Value) override;
    STDMETHODIMP get_parentWindow(IHTMLWindow2 **Value) override;
    STDMETHODIMP get_location(IHTMLLocation **Value) override;
    STDMETHODIMP get_URL(BSTR *Value) override;
    STDMETHODIMP put_URL(BSTR Value) override;
    STDMETHODIMP getElementById(BSTR Id, IHTMLElement **Value) override;
    STDMETHODIMP get_documentElement(IHTMLElement **Value) override;

    STDMETHODIMP SetClientSite(IOleClientSite *Site) override;
    STDMETHODIMP GetClientSite(IOleClientSite **Site) override;
    STDMETHODIMP SetHostNames(LPCOLESTR, LPCOLESTR) override { return S_OK; }
    STDMETHODIMP Close(DWORD) override;
    STDMETHODIMP SetMoniker(DWORD Which, IMoniker *Moniker) override;
    STDMETHODIMP GetMoniker(DWORD Assign, DWORD Which, IMoniker **Moniker) override;
    STDMETHODIMP InitFromData(IDataObject *Data, BOOL, DWORD) override;
    STDMETHODIMP GetClipboardData(DWORD, IDataObject **Data) override;
    STDMETHODIMP DoVerb(LONG Verb, LPMSG, IOleClientSite *ActiveSite, LONG, HWND, LPCRECT Rect) override;
    STDMETHODIMP EnumVerbs(IEnumOLEVERB **Verbs) override;
    STDMETHODIMP Update() override { return S_OK; }
    STDMETHODIMP IsUpToDate() override { return S_OK; }
    STDMETHODIMP GetUserClassID(CLSID *Clsid) override;
    STDMETHODIMP GetUserType(DWORD, LPOLESTR *Type) override;
    STDMETHODIMP SetExtent(DWORD Aspect, SIZEL *Size) override;
    STDMETHODIMP GetExtent(DWORD Aspect, SIZEL *Size) override;
    STDMETHODIMP Advise(IAdviseSink *Sink, DWORD *Cookie) override;
    STDMETHODIMP Unadvise(DWORD Cookie) override;
    STDMETHODIMP EnumAdvise(IEnumSTATDATA **Advise) override;
    STDMETHODIMP GetMiscStatus(DWORD, DWORD *Status) override;
    STDMETHODIMP SetColorScheme(LOGPALETTE *Palette) override;

    STDMETHODIMP CreateView(IOleInPlaceSite *Site, IStream *State, DWORD, IOleDocumentView **View) override;
    STDMETHODIMP GetDocMiscStatus(DWORD *Status) override;
    STDMETHODIMP EnumViews(IEnumOleDocumentViews **Views, IOleDocumentView **View) override;

    STDMETHODIMP SetInPlaceSite(IOleInPlaceSite *Site) override;
    STDMETHODIMP GetInPlaceSite(IOleInPlaceSite **Site) override;
    STDMETHODIMP GetDocument(IUnknown **Unknown) override;
    STDMETHODIMP SetRect(LPRECT Rect) override;
    STDMETHODIMP GetRect(LPRECT Rect) override;
    STDMETHODIMP SetRectComplex(LPRECT View, LPRECT, LPRECT, LPRECT) override;
    STDMETHODIMP Show(BOOL Visible) override;
    STDMETHODIMP UIActivate(BOOL Activate) override;
    STDMETHODIMP Open() override;
    STDMETHODIMP CloseView(DWORD) override;
    STDMETHODIMP SaveViewState(LPSTREAM Stream) override;
    STDMETHODIMP ApplyViewState(LPSTREAM Stream) override;
    STDMETHODIMP Clone(IOleInPlaceSite *Site, IOleDocumentView **View) override;

    STDMETHODIMP GetWindow(HWND *Window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL Enter) override
    {
        m_HelpMode = Enter != FALSE;
        return S_OK;
    }
    STDMETHODIMP InPlaceDeactivate() override;
    STDMETHODIMP UIDeactivate() override;
    STDMETHODIMP SetObjectRects(LPCRECT Position, LPCRECT) override;
    STDMETHODIMP ReactivateAndUndo() override { return INPLACE_E_NOTUNDOABLE; }
    STDMETHODIMP OnWindowMessage(UINT, WPARAM, LPARAM, LRESULT *) override { return S_FALSE; }
    STDMETHODIMP GetDropTarget(IDropTarget **Target) override;

    STDMETHODIMP TranslateAccelerator(LPMSG) override { return S_FALSE; }
    STDMETHODIMP OnFrameWindowActivate(BOOL Activate) override;
    STDMETHODIMP OnDocWindowActivate(BOOL) override { return S_OK; }
    STDMETHODIMP ResizeBorder(LPCRECT, IOleInPlaceUIWindow *, BOOL) override { return S_OK; }
    STDMETHODIMP EnableModeless(BOOL) override { return S_OK; }

    STDMETHODIMP GetClassID(CLSID *Clsid) override;
    STDMETHODIMP IsDirty() override { return S_FALSE; }
    STDMETHODIMP Load(LPSTREAM Stream) override;
    STDMETHODIMP Save(LPSTREAM Stream, BOOL ClearDirty) override;
    STDMETHODIMP GetSizeMax(ULARGE_INTEGER *Size) override;
    STDMETHODIMP InitNew() override;

    STDMETHODIMP Load(BOOL, IMoniker *Moniker, LPBC, DWORD) override;
    HRESULT LoadMoniker(IMoniker *Moniker, LPBC Bind);
    void TakeClientSite(IBindCtx *Bind);
    void SetMhtml() { m_Mhtml = true; }
    void SetFrameParent(IHTMLWindow2 *Parent, const std::string &Name)
    {
        assert(!m_FrameParent);
        if (Parent)
            Parent->AddRef();
        m_FrameParent = Parent;
        m_FrameName = Name;
    }
    IHTMLWindow2 *FrameParent() const { return m_FrameParent; }
    HRESULT SetupEditMode();
    HRESULT EnterDesignMode();
    STDMETHODIMP put_designMode(BSTR Value) override;
    STDMETHODIMP Save(IMoniker *Moniker, LPBC Context, BOOL Remember) override;
    STDMETHODIMP SaveCompleted(IMoniker *Moniker, LPBC) override;
    STDMETHODIMP GetCurMoniker(IMoniker **Moniker) override;

    STDMETHODIMP EnumConnectionPoints(IEnumConnectionPoints **Points) override;
    STDMETHODIMP FindConnectionPoint(REFIID Iid, IConnectionPoint **Point) override;

    void External(ExternalCall &Call) override;
    void StateChanged(const std::string &State) override;
    static VOID CALLBACK NavigateThunk(PVOID Context, PCSTR Url, PCSTR Body, SIZE_T BodyLength, PCSTR ContentType);
    void Navigate(const std::string &Url, std::string &&Body, std::string &&ContentType, bool Post);
    void NotifyChanged(DISPID Id);
    void ScriptFailed(const ScriptError &Error) override;
    bool ShowMessage(HWND Window, const std::wstring &Text, const std::wstring &Caption, UINT Type, LRESULT &Result) override;
    double HostObject(IUnknown *Object) override { return RegisterHost(Object); }
    IUnknown *FrameOwner() override
    {
        IHTMLWindow2 *Window = nullptr;

        return SUCCEEDED(get_parentWindow(&Window)) ? Window : nullptr;
    }
    void FrameAddress(std::string &Url) override;
    bool FrameNavigating(IUnknown *Frame, const std::string &Name, std::string &Url, bool First) override;
    void FrameNavigated(IUnknown *Frame) override;
    void FrameLoaded(IUnknown *Frame, const std::string &Url) override;
    void FrameState(const std::string &Id, const std::string &State) override
    {
        ScriptValue Ignored;

        RunHook(("__lntFrameState(" + Quote(Id) + ", " + Quote(State) + ")").c_str(), Ignored);
    }
    PluginHost *FindPlugin(double Handle);
    HWND PluginParent() override { return m_View; }
    void PluginFrame(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, OLEINPLACEFRAMEINFO *Info) override;
    std::wstring PluginBaseUrl() override { return Utf8ToWide(m_Url); }
    HRESULT PluginService(REFGUID Service, REFIID Iid, void **Object) override;
    HRESULT PluginContainer(IOleContainer **Container) override;
    HRESULT ScriptWindow(IDispatch **Window) override;
    HRESULT ScriptServices(REFGUID Service, REFIID Iid, void **Object) override;
    HWND ScriptWindowHandle() override { return m_View; }
    HRESULT RunForeignScript(const std::wstring &Language, const std::wstring &Code, VARIANT *Result);
    void CloseForeignScripts();
    HRESULT ForeignGlobal(BSTR Name, DWORD Flags, ULONG *Engine, DISPID *Id)
    {
        return m_ScriptHost ? m_ScriptHost->FindGlobalName(Name, Flags, Engine, Id) : DISP_E_UNKNOWNNAME;
    }
    bool OtherOrigin(Document *Other);
    bool RefusesCaller(IServiceProvider *Caller);
    void EnterForeignCall() { m_ForeignCalls++; }
    void LeaveForeignCall()
    {
        assert(m_ForeignCalls > 0);
        m_ForeignCalls--;
    }
    HRESULT ForeignInvoke(ULONG Engine, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                          EXCEPINFO *Exception, IServiceProvider *Caller)
    {
        return m_ScriptHost ? m_ScriptHost->InvokeGlobal(Engine, Id, Lcid, Flags, Params, Result, Exception, Caller)
                            : DISP_E_MEMBERNOTFOUND;
    }
    HRESULT QueryForeignSite(REFIID Iid, void **Object)
    {
        return m_ScriptHost ? m_ScriptHost->QueryFirstSite(Iid, Object) : E_NOINTERFACE;
    }

    HRESULT BridgeQueryInterface(REFIID Iid, void **Object) override { return QueryInterface(Iid, Object); }
    ULONG BridgeAddRef() override { return AddRef(); }
    ULONG BridgeRelease() override { return Release(); }
    HRESULT BridgeNames(REFIID, LPOLESTR *Names, UINT Count, DISPID *Ids) override
    {
        return GetIDsOfNames(IID_NULL, Names, Count, 0, Ids);
    }
    HRESULT BridgeDispatch(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                           EXCEPINFO *Exception, UINT *ArgError) override
    {
        const BridgeEntry *Entry = m_Typed.Owner(Id);
        HRESULT hr;

        if (Entry && !IsEqualIID(*Entry->Iid, Iid))
            return Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
        hr = BridgeInvoke(Object, Iid, Id, Flags, Params, Result, Exception, ArgError);
        if (hr == DISP_E_MEMBERNOTFOUND && !Entry)
            hr = Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
        return hr;
    }
    HRESULT Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                   VARIANT *Result) override
    {
        return BridgeCall("document", Interface, Name, Kind, Args, Count, Result);
    }
    HRESULT BridgeCall(const std::string &Target, const char *Interface, const char *Name, BridgeKind Kind,
                       VARIANT *Args, UINT Count, VARIANT *Result);
    HRESULT WrapObject(double Handle, VARIANT *Result, bool Shared = true);
    void ObjectGone(double Handle, ScriptObject *Object);
    bool Park(ScriptObject *Object);
    void ReleaseParked();

    bool Evaluate(const std::string &Code, ScriptValue &Result, bool Report = false);
    HRESULT HostSecurity(REFIID Iid, void **Object);
    HRESULT CreateActiveX(const std::string &ProgId, IDispatch **Result);
    HRESULT DynamicIds(const std::string &Target, LPOLESTR *Names, UINT Count, DISPID *Ids);
    HRESULT DynamicId(const std::string &Target, const std::string &Name, bool Ensure, DISPID *Id);
    HRESULT DynamicNext(const std::string &Target, DISPID Id, DISPID *Next);
    HRESULT DynamicDelete(const std::string &Target, const std::string &Name);
    bool DynamicName(DISPID Id, std::string &Name);
    HRESULT DynamicInvoke(const std::string &Target, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result);
    HRESULT ToVariant(const ScriptValue &Value, VARIANT *Result);
    HRESULT ToElement(const ScriptValue &Value, IHTMLElement **Result);
    HRESULT CallScript(double Reference, DISPPARAMS *Params, VARIANT *Result);
    IDispatch *External();
    void WindowGone() { m_Window = nullptr; }
    HRESULT GetNode(IHTMLDocument2 **Value);
    void NodeGone() { m_Node = nullptr; }
    bool IsNode(IUnknown *Object);
    SIZEL Extent() const { return m_Extent; }
    void Draw(HDC Dc, const RECT &Bounds);
    void Start();
    void NotifyInPlace();
    HWND View() const { return m_View; }
    const LOGPALETTE *Palette() const { return m_Palette.empty() ? nullptr : (const LOGPALETTE *)m_Palette.data(); }
    HRESULT Markup(std::string &Text);
    void LoadData(const std::string &Html);
    void ReadHeaders(IBinding *Binding);
    void SetContentType(PCWSTR ContentType);
    HRESULT NodeInterface(REFIID Iid, void **Object);
    HRESULT XmlDocument(const std::string &Text, IDispatch **Result);
    bool NotifyWindowClosing();
    void BroadcastStorage(const std::string &Code);
    void SendHeadCommands(IOleCommandTarget *Target);
    bool NavigateExternal(LoadCallback *Callback, PCWSTR ContentType, const std::string &Url);
    void CommitNavigation(LoadCallback *Callback);
    void DropNavigation();
    bool ConfirmLeave(const std::wstring &Message);
    void ApplyScroll(int Y);
    void Reload();
    void LoadFinished(LoadCallback *Callback, HRESULT Result, const std::string &Data, const std::string &Url);
    HRESULT NavigateTo(const std::wstring &Url);
    HWND BindingWindow() const;
    HRESULT SuperNavigate(BSTR Url, VARIANT *PostData, VARIANT *Headers, ULONG Flags);
    HRESULT HostNavigate(const std::string &Target, BSTR Url, bool Replace);
    HRESULT Refresh(DWORD Option, VARIANT *In, VARIANT *Out, bool AskHost);
    void TranslateHostUrl(std::wstring &Url);
    HRESULT OpenWindow(BSTR Url, BSTR Name, BSTR Features, bool Replace, IHTMLWindow2 **Result);
    void HoldForWindow();
    void ReleaseWindowHold();
    bool IsMainLocation(const std::string &Target);
    bool TravelLogEntries(DWORD &Entries);
    const std::string &CurrentUrl() const { return m_Url; }

private:
    friend class OleControl;
    friend class CommandTarget;
    friend class ServiceProvider;
    friend class WindowForBindingUI;
    friend class MarkupServices;
    friend class CustomDoc;
    friend class PersistFile;
    friend class PersistHistory;
    friend class HlinkTarget;

    enum class UserMode
    {
        Unknown,
        Browse,
        Edit
    };

    static LRESULT CALLBACK ParkingProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam);
    static LRESULT CALLBACK FrameProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam);
    static VOID CALLBACK UpdateTimerProc(HWND Hwnd, UINT, UINT_PTR, DWORD);

    IOleCommandTarget *ClientCommandTarget();
    void ReleaseHostServices();
    void PrepareForBinding(IMoniker *Moniker, const std::string &Url);
    void CallDocView84();
    void QueryLoadAmbients();
    void ExecNavigateWindow();
    HRESULT ScriptNavigate(const std::wstring &Url);
    void ScriptUrlTask();
    HRESULT NavigateUrl(const std::wstring &Url, bool Post, std::string &&Body, std::string &&ContentType,
                        bool Replace, bool FromHistory = false);
    void UpdateHistory();
    void NavigateTask();
    void ReportUnknownProtocol(const std::string &Url);
    void ExecDocView37();
    void QueryPendingUrl();
    void QueueDownload(const std::wstring &Url, bool SetDownload);
    void ProgressTask();
    void DownloadingTask();
    void SetDownloadState(LONG State);
    void SetProgress(IOleCommandTarget *Target);
    void SetStatusText(PCWSTR Text);
    void UpdateDoc(DWORD Flags);
    void UpdateTitle();
    void OnUpdateTimer();
    HRESULT ActivateWindow();
    void NotifyFocus();
    void ParseComplete();
    void DocObjLoad();
    void LoadCompleted();

    int DescribeMember(IDispatch *Target, DISPID Id);
    static Document *OriginHolder(Document *Page);
    static Document *PartOwner(IDispatch *Target, bool &OfLocation);
    bool CrossOriginRefused(IDispatch *Target, const ExternalCall &Call);
    void InvokeMember(IDispatch *Target, DISPID Id, ExternalCall &Call);
    void InvokeForeignGlobal(ExternalCall &Call);
    void InvokeThis(IDispatch *Target, DISPID Id, ExternalCall &Call);
    void Enumerate(IDispatch *Target, ExternalCall &Call);
    void NextItem(IUnknown *Object, ExternalCall &Call);
    double RegisterHost(IUnknown *Object);
    IUnknown *FindHost(double Handle);
    void ReleaseHost(double Handle);
    void ReleaseHosts();
    void PluginCall(ExternalCall &Call);
    void ReleasePlugins();
    bool RunHook(const char *Code, ScriptValue &Result);
    HRESULT SetBlankMoniker();
    void SetMoniker(IMoniker *Moniker);
    void LockContainer(bool Lock);

    std::string Literal(const VARIANT &Value);
    ScriptValue FromVariant(const VARIANT &Value);
    HRESULT GetString(const std::string &Code, BSTR *Value);
    void BeginLoad(const std::string &Data, const std::string &Url);
    void SetState(READYSTATE State);
    void FireStateEvents();
    void FreezeEvents(bool Freeze);
    void Raise(std::function<void()> &&Event);
    void StopLoading();
    void Register(IMoniker *Moniker);
    void Revoke();
    void CloseFrame();
    HRESULT Activate(IOleInPlaceSite *Site, LPCRECT Rect, bool UI);
    void ReleaseSite();

    class InnerUnknown : public IUnknown
    {
    public:
        explicit InnerUnknown(Document *Owner) : m_Owner(Owner) {}

        STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
        STDMETHODIMP_(ULONG) AddRef() override { return m_Owner->InnerAddRef(); }
        STDMETHODIMP_(ULONG) Release() override { return m_Owner->InnerRelease(); }

    private:
        Document *m_Owner;
    };

    LONG m_Refs = 1;
    IUnknown *m_Outer;
    InnerUnknown m_Inner{ this };
    ConnectionPoint m_DispatchPoint{ static_cast<IHTMLDocument2 *>(this), IID_IDispatch };
    ConnectionPoint m_NotifyPoint{ static_cast<IHTMLDocument2 *>(this), IID_IPropertyNotifySink };
    ConnectionPoint m_EventsPoint{ static_cast<IHTMLDocument2 *>(this), DIID_HTMLDocumentEvents };
    ConnectionPoint m_Events2Point{ static_cast<IHTMLDocument2 *>(this), DIID_HTMLDocumentEvents2 };
    ViewObject m_ViewObject{ this };
    ObjectWithSite m_ObjectWithSite{ this };
    OleControl m_OleControl{ this };
    CommandTarget m_CommandTarget{ this };
    ServiceProvider m_ServiceProvider{ this };
    WindowForBindingUI m_BindingUI{ this };
    MarkupServices m_MarkupServices{ this };
    MarkupContainer m_MarkupContainer{ this };
    DisplayServices m_DisplayServices{ this };
    CustomDoc m_CustomDoc{ this };
    ObjectSafety m_ObjectSafety{ this };
    OleContainer m_OleContainer{ this };
    TargetContainer m_TargetContainer{ this };
    SupportErrorInfo m_SupportErrorInfo{ this };
    ClassInfo m_ClassInfo{ this };
    PersistFile m_PersistFile{ this };
    PersistHistory m_PersistHistory{ this };
    MonikerProp m_MonikerProp{ this };
    HlinkTarget m_HlinkTarget{ this };
    DispatchEx m_DispatchEx{ this };
    BridgeSet m_Bridges;
    TypedNames m_Typed;
    std::map<double, ScriptObject *> m_Objects;
    bool m_CustomUI = false;
    SRWLOCK m_HostLock = SRWLOCK_INIT;
    std::map<double, IUnknown *> m_Hosts;
    double m_NextHost = 1;
    LONG m_DownloadControl = 0;
    IOleAdviseHolder *m_AdviseHolder = nullptr;
    SIZEL m_Extent = { 1, 1 };
    HWND m_Parking = nullptr;
    bool m_ProgressQueued = false;
    bool m_DownloadQueued = false;
    HWND m_View = nullptr;
    IOleClientSite *m_Site = nullptr;
    IDocHostUIHandler *m_UIHandler = nullptr;
    IOleInPlaceSite *m_ViewSite = nullptr;
    IOleInPlaceSite *m_ActiveSite = nullptr;
    IOleInPlaceFrame *m_Frame = nullptr;
    IOleInPlaceUIWindow *m_UIWindow = nullptr;
    OLEINPLACEFRAMEINFO m_FrameInfo = {};
    std::map<double, PluginHost *> m_Plugins;
    std::unique_ptr<ScriptHost> m_ScriptHost;
    HostSecurityManager *m_HostSecurity = nullptr;
    Window *m_Window = nullptr;
    DocumentNode *m_Node = nullptr;
    RECT m_Rect = {};
    bool m_InPlaceActive = false;
    bool m_UIActive = false;
    bool m_ViewShown = false;
    bool m_Pending = false;
    bool m_Started = false;
    bool m_HasPopup = false;
    ULONG m_ForeignCalls = 0;
    bool m_WindowHold = false;
    bool m_Written = false;
    bool m_EmptyLoad = false;
    bool m_StreamLoad = false;
    enum class BindMode
    {
        Load,
        Navigated,
        Refresh
    };
    BindMode m_BindMode = BindMode::Load;
    bool m_RefreshLoad = false;
    bool m_PendingReplace = false;
    bool m_PendingHistory = false;
    bool m_HistoryLoad = false;
    std::string m_AddressUrl;
    std::string m_PendingAddress;
    IMoniker *m_PendingNavigate = nullptr;
    bool m_Tentative = false;
    DocumentInfo m_KeptInfo;
    bool m_PendingPost = false;
    std::string m_PendingBody;
    std::string m_PendingContentType;
    std::string m_PendingReferrer;
    bool m_NavigatedLoad = false;
    std::wstring m_ScriptUrl;
    bool m_Mhtml = false;
    IMoniker *m_Moniker = nullptr;
    IMoniker *m_CommitMoniker = nullptr;
    std::string m_CommitUrl;
    bool m_ContainerLocked = false;
    std::string m_Html;
    std::string m_Url = "about:blank";
    READYSTATE m_State = READYSTATE_UNINITIALIZED;
    std::vector<std::string> m_Names;
    IMoniker *m_OleMonikers[OLEWHICHMK_OBJFULL] = {};
    DWORD m_RotCookie = 0;
    std::vector<BYTE> m_Palette;
    bool m_HelpMode = false;
    HACCEL m_Accel = nullptr;
    LONG m_EventFreeze = 0;
    std::vector<std::function<void()>> m_Held;
    LoadCallback *m_Loading = nullptr;
    DocumentInfo m_Info;
    std::string m_NextReferrer;
    int m_NextNavigationType = 0;
    bool m_NextPost = false;
    std::string m_NextBody;
    std::string m_NextContentType;
    HWND m_OpenFrame = nullptr;
    int m_PendingScroll = -1;
    IBrowserService *m_BrowserService = nullptr;
    ITravelLog *m_TravelLog = nullptr;
    IDocObjectService *m_DocObjectService = nullptr;
    IHTMLWindow2 *m_FrameParent = nullptr;
    std::string m_FrameName;
    IWebBrowser2 *m_WebBrowser = nullptr;
    bool m_HostUISetup = false;
    UserMode m_UserMode = UserMode::Unknown;
    LONG m_DownloadState = 0;
    DWORD m_Update = 0;
    bool m_RequestUIActivate = false;
    bool m_WindowActive = false;
    bool m_WindowCreated = false;
    bool m_Focus = false;
    std::wstring m_DownloadingUrl;
    bool m_SetDownload = false;
};

HRESULT
ExMemberProperties(Document *Owner, ITypeInfo *Info, const std::string &Target, DISPID Id, DWORD Fetch,
                   DWORD *Properties);

HRESULT
ExMemberName(Document *Owner, ITypeInfo *Info, DISPID Id, BSTR *Name);

HRESULT
ExNextDispID(Document *Owner, ITypeInfo *Info, const std::string &Target, std::vector<DISPID> &Builtins, bool &Listed,
             DISPID Id, DISPID *Next);

HRESULT
ExDeleteByDispID(Document *Owner, ITypeInfo *Info, const std::string &Target, DISPID Id);

bool LegacyDispatchMode(Document *Owner);

class RangeCommands final : public IOleCommandTarget
{
public:
    explicit RangeCommands(ScriptObject *Range) : m_Range(Range) { m_Range->AddRef(); }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (!IsEqualIID(Iid, IID_IOleCommandTarget))
            return m_Range->QueryInterface(Iid, Object);
        *Object = static_cast<IOleCommandTarget *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
        {
            m_Range->Release();
            delete this;
        }
        return Refs;
    }
    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *) override
    {
        if (!Group || !IsEqualGUID(*Group, CGID_MSHTML))
            return OLECMDERR_E_UNKNOWNGROUP;
        if (Count && !Commands)
            return E_POINTER;
        for (ULONG Index = 0; Index < Count; Index++)
            Commands[Index].cmdf = Commands[Index].cmdID == IDM_INDENT ? OLECMDF_SUPPORTED | OLECMDF_ENABLED : 0;
        return S_OK;
    }
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD, VARIANT *, VARIANT *) override
    {
        ScriptValue Done;

        if (!Group || !IsEqualGUID(*Group, CGID_MSHTML))
            return OLECMDERR_E_UNKNOWNGROUP;
        /* TODO: text range commands other than IDM_INDENT */
        if (Id != IDM_INDENT)
            return OLECMDERR_E_NOTSUPPORTED;
        return m_Range->Apply("__lntRangeIndent", Done) ? S_OK : E_FAIL;
    }

private:
    LONG m_Refs = 1;
    ScriptObject *m_Range;
};

void
FireEvent(ConnectionPoint &Events, ConnectionPoint &Events2, DISPID Id, const char *Type);

class WindowIdentity final : public IObjectIdentity
{
public:
    explicit WindowIdentity(IHTMLWindow2 *Window) : m_Window(Window) { m_Window->AddRef(); }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (!IsEqualIID(Iid, IID_IObjectIdentity))
            return m_Window->QueryInterface(Iid, Object);
        *Object = static_cast<IObjectIdentity *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
        {
            m_Window->Release();
            delete this;
        }
        return Refs;
    }
    STDMETHODIMP IsEqualObject(IUnknown *Other) override
    {
        IServiceProvider *Provider = nullptr;
        HRESULT hr;

        if (!Other)
            return E_POINTER;
        hr = Other->QueryInterface(IID_IServiceProvider, (void **)&Provider);
        if (FAILED(hr))
            return hr;
        Provider->Release();
        return SameObject(Other, m_Window) ? S_OK : S_FALSE;
    }

private:
    LONG m_Refs = 1;
    IHTMLWindow2 *m_Window;
};

struct DelegateEntry
{
    const IID *Iid;
    BridgeBase *(*Create)(DelegateOwner *Owner);
};

#define LNTWEB_DELEGATE_ENTRY(Name)                                                                                \
    { &__uuidof(Name), [](DelegateOwner *Owner) -> BridgeBase * {                                                  \
          return new (std::nothrow) Delegate##Name(Owner);                                                         \
      } },

static const DelegateEntry Delegates[] = { LNTWEB_DELEGATES(LNTWEB_DELEGATE_ENTRY) };

class NodeDispatchEx : public DelegateIDispatchEx
{
public:
    explicit NodeDispatchEx(DelegateOwner *Owner) : DelegateIDispatchEx(Owner) {}

    STDMETHODIMP DeleteMemberByDispID(DISPID) override { return E_NOTIMPL; }
};

class ScriptCaller final : public IServiceProvider
{
public:
    explicit ScriptCaller(Window *Owner) : m_Owner(Owner) { static_cast<IHTMLWindow2 *>(m_Owner)->AddRef(); }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IServiceProvider))
            return E_NOINTERFACE;
        *Object = static_cast<IServiceProvider *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (IsEqualGUID(Service, SID_GetCaller))
            return S_OK;
        if (!IsEqualGUID(Service, IID_IActiveScriptSite))
            return E_NOINTERFACE;
        return m_Owner->QueryScriptSite(Iid, Object);
    }

private:
    ~ScriptCaller() { static_cast<IHTMLWindow2 *>(m_Owner)->Release(); }

    LONG m_Refs = 1;
    Window *m_Owner;
};

template <class Interface>
STDMETHODIMP
TearOff<Interface>::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
}

template <class Interface>
STDMETHODIMP_(ULONG)
TearOff<Interface>::AddRef()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

template <class Interface>
STDMETHODIMP_(ULONG)
TearOff<Interface>::Release()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

static const DWORD CommandFlags[] = {
    0,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    0,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    0, 0, 0, 0, 0, 0,
    OLECMDF_SUPPORTED,
    0,
    OLECMDF_SUPPORTED | OLECMDF_ENABLED,
    OLECMDF_SUPPORTED,
    0, 0,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    0, 0, 0, 0, 0,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
    0, 0,
    OLECMDF_SUPPORTED,
    0, 0, 0,
    OLECMDF_SUPPORTED,
    OLECMDF_SUPPORTED,
};

C_ASSERT(ARRAYSIZE(CommandFlags) == OLECMDID_GETPRINTTEMPLATE + 1);

struct EditCommandInfo
{
    ULONG Id;
    PCWSTR Name;
    bool Latches;
};

static const EditCommandInfo EditCommands[] = {
    { IDM_SELECTALL, L"selectall", false },
    { IDM_DELETE, L"delete", false },
    { IDM_FONTNAME, L"fontname", false },
    { IDM_FONTSIZE, L"fontsize", false },
    { IDM_BOLD, L"bold", true },
    { IDM_FORECOLOR, L"forecolor", false },
    { IDM_ITALIC, L"italic", true },
    { IDM_JUSTIFYCENTER, L"justifycenter", true },
    { IDM_JUSTIFYLEFT, L"justifyleft", true },
    { IDM_JUSTIFYRIGHT, L"justifyright", true },
    { IDM_UNDERLINE, L"underline", true },
    { IDM_HORIZONTALLINE, L"inserthorizontalrule", false },
    { IDM_ORDERLIST, L"insertorderedlist", true },
    { IDM_UNORDERLIST, L"insertunorderedlist", true },
    { IDM_INDENT, L"indent", false },
    { IDM_OUTDENT, L"outdent", false },
};

class EditServices : public IHTMLEditServices
{
public:
    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IHTMLEditServices))
            return E_NOINTERFACE;
        *Object = static_cast<IHTMLEditServices *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }
    /* TODO: edit designers and selection services */
    STDMETHODIMP AddDesigner(IHTMLEditDesigner *) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveDesigner(IHTMLEditDesigner *) override { return E_NOTIMPL; }
    STDMETHODIMP GetSelectionServices(IMarkupContainer *, ISelectionServices **Services) override
    {
        if (Services)
            *Services = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP MoveToSelectionAnchor(IMarkupPointer *) override { return E_NOTIMPL; }
    STDMETHODIMP MoveToSelectionEnd(IMarkupPointer *) override { return E_NOTIMPL; }
    STDMETHODIMP SelectRange(IMarkupPointer *, IMarkupPointer *, SELECTION_TYPE) override { return E_NOTIMPL; }

private:
    virtual ~EditServices() = default;

    LONG m_Refs = 1;
};

#define LNTWEB_SAFETY_OPTIONS (INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA)


static const struct
{
    LONG Verb;
    const WCHAR *Name;
    DWORD Attributes;
} DocumentVerbs[] = {
    { OLEIVERB_PRIMARY, L"&Open", OLEVERBATTRIB_ONCONTAINERMENU },
    { OLEIVERB_SHOW, L"&Show", 0 },
    { OLEIVERB_UIACTIVATE, L"&Edit", 0 },
    { OLEIVERB_INPLACEACTIVATE, L"&Activate", 0 },
    { OLEIVERB_HIDE, L"&Hide", 0 },
};


}
