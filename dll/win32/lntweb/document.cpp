/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     HTML document object for OLE hosts, backed by the web view
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

void
Trace(const std::string &Text)
{
    OutputDebugStringA(("lntweb: " + Text + "\n").c_str());
}

std::string
GuidText(REFGUID Guid)
{
    WCHAR Text[40];

    StringFromGUID2(Guid, Text, 40);
    std::string Result;
    for (const WCHAR *p = Text; *p; p++)
        Result += (char)*p;
    return Result;
}

namespace lntweb
{
std::string
Quote(const std::string &Text)
{
    std::string Result = "\"";

    for (unsigned char Character : Text)
    {
        switch (Character)
        {
            case '"':
                Result += "\\\"";
                break;
            case '\\':
                Result += "\\\\";
                break;
            case '\n':
                Result += "\\n";
                break;
            case '\r':
                Result += "\\r";
                break;
            case '\t':
                Result += "\\t";
                break;
            default:
                if (Character < 0x20)
                {
                    char Escape[8];
                    snprintf(Escape, sizeof(Escape), "\\u%04x", Character);
                    Result += Escape;
                }
                else
                {
                    Result += (char)Character;
                }
        }
    }
    return Result + "\"";
}

static std::string
NumberLiteral(double Value)
{
    char Text[32];

    if (Value != Value)
        return "NaN";
    if (Value > DBL_MAX || Value < -DBL_MAX)
        return Value < 0 ? "-Infinity" : "Infinity";
    snprintf(Text, sizeof(Text), "%.17g", Value);
    return Text;
}

BSTR
ToBstr(const std::string &Text)
{
    std::wstring Wide = Utf8ToWide(Text);

    return SysAllocStringLen(Wide.data(), (UINT)Wide.size());
}

std::string
MimeDisplayName(PCWSTR ContentType)
{
    WCHAR Extension[64], Name[256];
    DWORD Size = sizeof(Extension), Length = ARRAYSIZE(Name);
    std::wstring Key = L"MIME\\Database\\Content Type\\";

    Key += ContentType;
    if (RegGetValueW(HKEY_CLASSES_ROOT, Key.c_str(), L"Extension", RRF_RT_REG_SZ, nullptr, Extension, &Size) != ERROR_SUCCESS)
        return std::string();
    if (!_wcsicmp(Extension, L".html"))
        wcscpy(Extension, L".htm");
    if (FAILED(AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_FRIENDLYDOCNAME, Extension, nullptr, Name, &Length)) || !Length)
        return std::string();
    return WideToUtf8(Name);
}

static PCWSTR
ResourceIdentifier(const std::wstring &Value)
{
    if (!Value.empty() && Value.find_first_not_of(L"0123456789") == std::wstring::npos)
    {
        unsigned long Id = wcstoul(Value.c_str(), nullptr, 10);
        if (Id <= std::numeric_limits<WORD>::max())
            return MAKEINTRESOURCEW(Id);
    }
    return Value.c_str();
}

static BOOL
FetchResource(const std::wstring &Url, PSTR *Data, SIZE_T *Length)
{
    std::wstring Path = Url.substr(6), Module, Type, Name;
    size_t Slash = Path.rfind(L'/');
    HMODULE Library;
    HRSRC Resource;
    HGLOBAL Loaded;
    DWORD Size;
    const void *Bytes;

    if (Slash == std::wstring::npos)
        return FALSE;
    Name = Path.substr(Slash + 1);
    Module = Path.substr(0, Slash);
    Slash = Module.rfind(L'/');
    if (Slash != std::wstring::npos)
    {
        Type = Module.substr(Slash + 1);
        Module.resize(Slash);
    }
    if (Module.empty() || Name.empty() || FAILED(UrlUnescapeW(&Module[0], nullptr, nullptr, URL_UNESCAPE_INPLACE)))
        return FALSE;
    Library = LoadLibraryExW(Module.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!Library)
        return FALSE;
    PCWSTR ResourceType = Type.empty() ? RT_HTML : ResourceIdentifier(Type);
    Resource = FindResourceW(Library, ResourceIdentifier(Name), ResourceType);
    Loaded = Resource ? LoadResource(Library, Resource) : nullptr;
    Bytes = Loaded ? LockResource(Loaded) : nullptr;
    Size = Resource ? SizeofResource(Library, Resource) : 0;
    std::string Text = Bytes ? std::string((const char *)Bytes, Size) : std::string();
    if (Bytes && Type.empty())
        Text = DecodeText(Text);
    *Data = Bytes ? (PSTR)HeapAlloc(GetProcessHeap(), 0, Text.size() + 1) : nullptr;
    if (*Data)
    {
        memcpy(*Data, Text.data(), Text.size());
        (*Data)[Text.size()] = '\0';
        *Length = Text.size();
    }
    FreeLibrary(Library);
    return *Data != nullptr;
}

static void
PumpUntil(const bool &Done)
{
    bool Quit = false;
    int Code = 0;
    MSG Message;

    while (!Done)
    {
        if (!PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
        {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
        }
        else if (Message.message == WM_QUIT)
        {
            Quit = true;
            Code = (int)Message.wParam;
        }
        else
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
    if (Quit)
        PostQuitMessage(Code);
}

static BOOL CALLBACK
FetchUrl(PVOID, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    FetchCallback *Callback;
    if (!_strnicmp(Url, "res://", 6))
        return FetchResource(Utf8ToWide(Url), Data, Length);
    IMoniker *Moniker = nullptr;
    IBindCtx *Context = nullptr;
    IStream *Stream = nullptr;
    std::wstring Wide = Utf8ToWide(Url);
    HRESULT hr;
    BOOL Fetched = FALSE;

    Callback = new (std::nothrow) FetchCallback;
    if (!Callback)
        return FALSE;
    hr = CreateURLMonikerEx(nullptr, Wide.c_str(), &Moniker, URL_MK_UNIFORM);
    if (SUCCEEDED(hr))
        hr = CreateAsyncBindCtx(0, Callback, nullptr, &Context);
    if (SUCCEEDED(hr))
        hr = Moniker->BindToStorage(Context, nullptr, IID_IStream, (void **)&Stream);
    if (SUCCEEDED(hr))
    {
        PumpUntil(Callback->m_Done);
        hr = Callback->m_Status;
    }
    if (Stream)
        Stream->Release();
    if (Context)
    {
        RevokeBindStatusCallback(Context, Callback);
        Context->Release();
    }
    if (Moniker)
        Moniker->Release();
    if (SUCCEEDED(hr))
    {
        *Data = (PSTR)HeapAlloc(GetProcessHeap(), 0, Callback->m_Content.size() + 1);
        if (*Data)
        {
            memcpy(*Data, Callback->m_Content.data(), Callback->m_Content.size());
            (*Data)[Callback->m_Content.size()] = '\0';
            *Length = Callback->m_Content.size();
            Fetched = TRUE;
        }
    }
    Callback->Release();
    return Fetched;
}

static VOID CALLBACK
FreeData(PVOID, PSTR Data)
{
    HeapFree(GetProcessHeap(), 0, Data);
}

static PSTR
HeapCopy(const std::string &Text)
{
    PSTR Copy = (PSTR)HeapAlloc(GetProcessHeap(), 0, Text.size() + 1);

    if (Copy)
    {
        memcpy(Copy, Text.data(), Text.size());
        Copy[Text.size()] = 0;
    }
    return Copy;
}

static BOOL CALLBACK
RequestUrl(PVOID, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG *Status,
           PSTR *ResponseHeaders, PSTR *Data, SIZE_T *Length)
{
    RequestCallback *Callback;
    IMoniker *Moniker = nullptr;
    IBindCtx *Context = nullptr;
    IStream *Stream = nullptr;
    HRESULT hr;
    BOOL Done = FALSE;

    assert(Method && Url && Status && ResponseHeaders && Data && Length);
    *Status = 0;
    *ResponseHeaders = *Data = nullptr;
    *Length = 0;
    Callback = new (std::nothrow) RequestCallback(Method, Headers, Body, BodyLength);
    if (!Callback)
        return FALSE;
    hr = CreateURLMonikerEx(nullptr, Utf8ToWide(Url).c_str(), &Moniker, URL_MK_UNIFORM);
    if (SUCCEEDED(hr))
        hr = CreateAsyncBindCtx(0, Callback, nullptr, &Context);
    if (SUCCEEDED(hr))
        hr = Moniker->BindToStorage(Context, nullptr, IID_IStream, (void **)&Stream);
    NotifyRequestStarted();
    if (SUCCEEDED(hr))
    {
        PumpUntil(Callback->m_Done);
        hr = Callback->m_Status;
    }
    if (Stream)
        Stream->Release();
    if (Context)
    {
        RevokeBindStatusCallback(Context, Callback);
        Context->Release();
    }
    if (Moniker)
        Moniker->Release();
    if (SUCCEEDED(hr) || Callback->m_Code)
    {
        *Status = Callback->m_Code ? Callback->m_Code : 200;
        *ResponseHeaders = HeapCopy(Callback->m_ResponseHeaders);
        *Data = HeapCopy(Callback->m_Content);
        *Length = Callback->m_Content.size();
        Done = *ResponseHeaders && *Data;
        if (!Done)
        {
            FreeData(nullptr, *ResponseHeaders);
            FreeData(nullptr, *Data);
            *ResponseHeaders = *Data = nullptr;
            *Length = 0;
        }
    }
    Callback->Release();
    return Done;
}

std::string
ReadStream(IStream *Stream)
{
    std::string Content;
    char Buffer[16384];
    ULONG Read;
    HRESULT hr;

    for (;;)
    {
        Read = 0;
        hr = Stream->Read(Buffer, sizeof(Buffer), &Read);
        if (FAILED(hr))
            break;
        assert(Read <= sizeof(Buffer));
        Content.append(Buffer, Read);
        if (hr == S_FALSE || !Read)
            break;
    }
    return Content;
}

std::string
DecodeText(const std::string &Data)
{
    if (Data.size() >= 3 && !memcmp(Data.data(), "\xEF\xBB\xBF", 3))
        return Data.substr(3);
    if (Data.size() >= 2 && !memcmp(Data.data(), "\xFF\xFE", 2))
        return WideToUtf8(std::wstring(reinterpret_cast<const wchar_t *>(Data.data() + 2), (Data.size() - 2) / sizeof(wchar_t)));
    if (Data.size() >= 2 && !(Data.size() % sizeof(wchar_t)) && Data[0] && !Data[1])
        return WideToUtf8(std::wstring(reinterpret_cast<const wchar_t *>(Data.data()), Data.size() / sizeof(wchar_t)));
    return Data;
}

std::string
AnsiBytes(const std::string &Bytes)
{
    size_t Length = strnlen(Bytes.data(), Bytes.size());
    int Count = MultiByteToWideChar(CP_ACP, 0, Bytes.data(), (int)Length, nullptr, 0);
    std::wstring Wide(Count > 0 ? Count : 0, L'\0');

    if (Count > 0)
        MultiByteToWideChar(CP_ACP, 0, Bytes.data(), (int)Length, &Wide[0], Count);
    return WideToUtf8(Wide);
}

static bool
FindMember(ITypeInfo *Info, DISPID Id, DWORD &Can, BSTR *Name, int Depth = 0)
{
    TYPEATTR *Attr = nullptr;
    bool Found = false;

    if (!Info || Depth > 8 || FAILED(Info->GetTypeAttr(&Attr)))
        return false;
    for (UINT Index = 0; Index < Attr->cFuncs; Index++)
    {
        FUNCDESC *Desc;

        if (FAILED(Info->GetFuncDesc(Index, &Desc)))
            continue;
        if (Desc->memid == Id && !(Desc->wFuncFlags & FUNCFLAG_FRESTRICTED))
        {
            Found = true;
            switch (Desc->invkind)
            {
                case INVOKE_FUNC: Can |= fdexPropCanCall; break;
                case INVOKE_PROPERTYGET: Can |= fdexPropCanGet; break;
                case INVOKE_PROPERTYPUT: Can |= fdexPropCanPut; break;
                case INVOKE_PROPERTYPUTREF: Can |= fdexPropCanPutRef; break;
            }
        }
        Info->ReleaseFuncDesc(Desc);
    }
    for (UINT Index = 0; Index < Attr->cVars; Index++)
    {
        VARDESC *Desc;

        if (FAILED(Info->GetVarDesc(Index, &Desc)))
            continue;
        if (Desc->memid == Id)
        {
            Found = true;
            Can |= fdexPropCanGet | ((Desc->wVarFlags & VARFLAG_FREADONLY) ? 0 : fdexPropCanPut);
        }
        Info->ReleaseVarDesc(Desc);
    }
    if (Found && Name && !*Name)
    {
        UINT Count = 0;

        if (FAILED(Info->GetNames(Id, Name, 1, &Count)) || !Count)
            *Name = nullptr;
    }
    for (UINT Index = 0; !Found && Index < Attr->cImplTypes; Index++)
    {
        HREFTYPE Reference;
        ITypeInfo *Base = nullptr;

        if (SUCCEEDED(Info->GetRefTypeOfImplType(Index, &Reference)) &&
            SUCCEEDED(Info->GetRefTypeInfo(Reference, &Base)) && Base)
        {
            Found = FindMember(Base, Id, Can, Name, Depth + 1);
            Base->Release();
        }
    }
    Info->ReleaseTypeAttr(Attr);
    return Found;
}

static bool
ScriptToString(ITypeInfo *Info, const FUNCDESC *Desc)
{
    BSTR Name = nullptr;
    bool Found;

    if (Desc->invkind != INVOKE_FUNC || FAILED(Info->GetDocumentation(Desc->memid, &Name, nullptr, nullptr, nullptr)))
        return false;
    Found = Name && !wcscmp(Name, L"toString");
    SysFreeString(Name);
    return Found;
}

static void
ListMembers(ITypeInfo *Info, std::vector<DISPID> &Ids, int Depth = 0)
{
    TYPEATTR *Attr = nullptr;

    if (!Info || Depth > 8 || FAILED(Info->GetTypeAttr(&Attr)))
        return;
    for (UINT Index = 0; Index < Attr->cImplTypes; Index++)
    {
        HREFTYPE Reference;
        ITypeInfo *Base = nullptr;

        if (SUCCEEDED(Info->GetRefTypeOfImplType(Index, &Reference)) &&
            SUCCEEDED(Info->GetRefTypeInfo(Reference, &Base)) && Base)
        {
            ListMembers(Base, Ids, Depth + 1);
            Base->Release();
        }
    }
    for (UINT Index = 0; Index < Attr->cFuncs; Index++)
    {
        FUNCDESC *Desc;

        if (FAILED(Info->GetFuncDesc(Index, &Desc)))
            continue;
        if (!(Desc->wFuncFlags & (FUNCFLAG_FRESTRICTED | FUNCFLAG_FHIDDEN)) && Desc->memid < LNTWEB_DISPID_BASE &&
            !ScriptToString(Info, Desc) && std::find(Ids.begin(), Ids.end(), Desc->memid) == Ids.end())
        {
            Ids.push_back(Desc->memid);
        }
        Info->ReleaseFuncDesc(Desc);
    }
    for (UINT Index = 0; Index < Attr->cVars; Index++)
    {
        VARDESC *Desc;

        if (FAILED(Info->GetVarDesc(Index, &Desc)))
            continue;
        if (!(Desc->wVarFlags & (VARFLAG_FRESTRICTED | VARFLAG_FHIDDEN)) && Desc->memid < LNTWEB_DISPID_BASE &&
            std::find(Ids.begin(), Ids.end(), Desc->memid) == Ids.end())
        {
            Ids.push_back(Desc->memid);
        }
        Info->ReleaseVarDesc(Desc);
    }
    Info->ReleaseTypeAttr(Attr);
}

static DWORD
MemberProperties(DWORD Can, DWORD Fetch)
{
    DWORD All = Can | fdexPropCannotConstruct | fdexPropCannotSourceEvents;

    if (!(Can & fdexPropCanGet))
        All |= fdexPropCannotGet;
    if (!(Can & fdexPropCanPut))
        All |= fdexPropCannotPut;
    if (!(Can & fdexPropCanPutRef))
        All |= fdexPropCannotPutRef;
    if (!(Can & fdexPropCanCall))
        All |= fdexPropCannotCall;
    return All & Fetch;
}

bool
SameObject(IUnknown *First, IUnknown *Second)
{
    IUnknown *A = nullptr, *B = nullptr;
    bool Same;

    if (FAILED(First->QueryInterface(IID_IUnknown, (void **)&A)))
        return false;
    if (FAILED(Second->QueryInterface(IID_IUnknown, (void **)&B)))
    {
        A->Release();
        return false;
    }
    Same = A == B;
    A->Release();
    B->Release();
    return Same;
}

class ScriptEnum : public IEnumVARIANT
{
public:
    ScriptEnum(Document *Owner, double Handle, ULONG Index);
    virtual ~ScriptEnum();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Next(ULONG Count, VARIANT *Items, ULONG *Fetched) override;
    STDMETHODIMP Skip(ULONG Count) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(IEnumVARIANT **Copy) override;

private:
    ULONG Length();

    LONG m_Refs = 1;
    Document *m_Owner;
    double m_Handle;
    ULONG m_Index;
};

class ScriptCallback : public IDispatch
{
public:
    ScriptCallback(Document *Owner, double Reference);
    virtual ~ScriptCallback();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override;
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override
    {
        if (Info)
            *Info = nullptr;
        return DISP_E_BADINDEX;
    }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override;
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *,
                        UINT *) override;

    double Reference() const { return m_Reference; }
    Document *Owner() const { return m_Owner; }

private:
    LONG m_Refs = 1;
    Document *m_Owner;
    double m_Reference;
};

BridgeSet::~BridgeSet()
{
    for (auto &Item : m_Items)
        delete Item.second;
}

IUnknown *
BridgeSet::Find(const BridgeEntry *Entry, BridgeOwner *Owner)
{
    BridgeBase *Found = nullptr;

    if (!Entry)
        return nullptr;
    AcquireSRWLockExclusive(&m_Lock);
    auto It = m_Items.find(Entry);
    if (It != m_Items.end())
    {
        Found = It->second;
    }
    else
    {
        Found = Entry->Create(Owner);
        if (Found)
            m_Items[Entry] = Found;
    }
    ReleaseSRWLockExclusive(&m_Lock);
    return Found ? Found->Unknown() : nullptr;
}

IUnknown *
BridgeSet::Find(REFIID Iid, BridgeOwner *Owner, const std::vector<std::string> &Allowed)
{
    const BridgeEntry *Entry = FindBridge(Iid);

    if (!Entry || std::find(Allowed.begin(), Allowed.end(), Entry->Name) == Allowed.end())
        return nullptr;
    return Find(Entry, Owner);
}

HRESULT
TypedNames::Lookup(const std::vector<std::string> &Interfaces, LPOLESTR *Names, UINT Count, DISPID *Ids)
{
    if (!Names || !Ids || !Count)
        return DISP_E_UNKNOWNNAME;
    for (const std::string &Name : Interfaces)
    {
        const BridgeEntry *Entry = FindBridge(Name);

        if (!Entry || FAILED(BridgeIds(*Entry->Iid, Names, Count, Ids)))
            continue;
        AcquireSRWLockExclusive(&m_Lock);
        m_Ids.emplace(Ids[0], Entry);
        ReleaseSRWLockExclusive(&m_Lock);
        return S_OK;
    }
    return DISP_E_UNKNOWNNAME;
}

const BridgeEntry *
TypedNames::Owner(DISPID Id)
{
    const BridgeEntry *Entry = nullptr;

    AcquireSRWLockShared(&m_Lock);
    auto It = m_Ids.find(Id);
    if (It != m_Ids.end())
        Entry = It->second;
    ReleaseSRWLockShared(&m_Lock);
    return Entry;
}

const BridgeEntry *
TypedNames::Resolve(const std::vector<std::string> &Interfaces, DISPID Id)
{
    const BridgeEntry *Entry = Owner(Id);

    if (Entry || (Id <= 0 && Id >= -20) || Id >= LNTWEB_DISPID_FOREIGN)
        return Entry;
    for (const std::string &Name : Interfaces)
    {
        Entry = FindBridge(Name);
        if (!Entry || !BridgeHasMember(*Entry->Iid, Id))
            continue;
        AcquireSRWLockExclusive(&m_Lock);
        m_Ids.emplace(Id, Entry);
        ReleaseSRWLockExclusive(&m_Lock);
        return Entry;
    }
    return nullptr;
}

HRESULT
ExMemberProperties(Document *Owner, ITypeInfo *Info, const std::string &Target, DISPID Id, DWORD Fetch,
                   DWORD *Properties)
{
    std::string Name;
    ScriptValue Kind;
    DWORD Can = 0;

    if (!Properties)
        return E_POINTER;
    *Properties = 0;
    if (Owner->DynamicName(Id, Name))
    {
        if (!Owner->Evaluate("(function (o, k) { return k in o ? typeof o[k] : null; })(Object(" + Target + "), " +
                                 Quote(Name) + ")",
                             Kind))
            return E_FAIL;
        if (Kind.Type != ScriptValue::Kind::String)
            return DISP_E_MEMBERNOTFOUND;
        Can = fdexPropCanGet | fdexPropCanPut | (Kind.Text == "function" ? fdexPropCanCall : 0);
        *Properties = MemberProperties(Can, Fetch);
        return S_OK;
    }
    if (!FindMember(Info, Id, Can, nullptr))
        return DISP_E_MEMBERNOTFOUND;
    *Properties = MemberProperties(Can, Fetch);
    return S_OK;
}

HRESULT
ExMemberName(Document *Owner, ITypeInfo *Info, DISPID Id, BSTR *Name)
{
    std::string Text;
    DWORD Can = 0;

    if (!Name)
        return E_POINTER;
    *Name = nullptr;
    if (Owner->DynamicName(Id, Text))
    {
        *Name = ToBstr(Text);
        return *Name ? S_OK : E_OUTOFMEMORY;
    }
    if (!FindMember(Info, Id, Can, Name) || !*Name)
        return DISP_E_MEMBERNOTFOUND;
    return S_OK;
}

HRESULT
ExNextDispID(Document *Owner, ITypeInfo *Info, const std::string &Target, std::vector<DISPID> &Builtins, bool &Listed,
             DISPID Id, DISPID *Next)
{
    std::string Name;
    size_t Index = 0;

    if (!Next)
        return E_POINTER;
    *Next = DISPID_STARTENUM;
    if (!Listed)
    {
        ListMembers(Info, Builtins);
        Listed = true;
    }
    if (Id != DISPID_STARTENUM && Owner->DynamicName(Id, Name))
        return Owner->DynamicNext(Target, Id, Next);
    if (Id != DISPID_STARTENUM)
    {
        auto Found = std::find(Builtins.begin(), Builtins.end(), Id);
        if (Found == Builtins.end())
            return DISP_E_MEMBERNOTFOUND;
        Index = (size_t)(Found - Builtins.begin()) + 1;
    }
    if (Index < Builtins.size())
    {
        *Next = Builtins[Index];
        return S_OK;
    }
    return Owner->DynamicNext(Target, DISPID_STARTENUM, Next);
}

HRESULT
ExDeleteByDispID(Document *Owner, ITypeInfo *Info, const std::string &Target, DISPID Id)
{
    std::string Name;
    DWORD Can = 0;

    if (Owner->DynamicName(Id, Name))
        return Owner->DynamicDelete(Target, Name);
    return FindMember(Info, Id, Can, nullptr) ? S_FALSE : DISP_E_MEMBERNOTFOUND;
}

ScriptObject::ScriptObject(Document *Owner, double Handle, std::vector<std::string> &&Interfaces)
    : m_Owner(Owner), m_Handle(Handle), m_Interfaces(std::move(Interfaces))
{
    m_Owner->AddRef();
}

ScriptObject::~ScriptObject()
{
    delete m_EventsPoint;
    delete m_Events2Point;
    m_Owner->ObjectGone(m_Handle, this);
    if (!Parked)
        m_Owner->Release();
}

/* The page holds its elements: an object with sinks stays with them, and the body stays as dom.c uses it after its release */
bool
ScriptObject::Lasting() const
{
    return (m_EventsPoint && m_EventsPoint->Connected()) || (m_Events2Point && m_Events2Point->Connected()) ||
           std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLBodyElement") != m_Interfaces.end();
}

/* called under the host lock of the document */
bool
ScriptObject::TryAddRef()
{
    if (Parked)
    {
        assert(m_Refs == 0);
        Parked = false;
        m_Owner->AddRef();
        InterlockedIncrement(&m_Refs);
        return true;
    }
    for (LONG Refs = m_Refs; Refs > 0; Refs = m_Refs)
    {
        if (InterlockedCompareExchange(&m_Refs, Refs + 1, Refs) == Refs)
            return true;
    }
    return false;
}

STDMETHODIMP
ScriptObject::QueryInterface(REFIID Iid, void **Object)
{
    bool DocumentLike;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    DocumentLike = std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLDocument2") != m_Interfaces.end();
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_LntWebObject))
        *Object = static_cast<IDispatch *>(this);
    else if (IsEqualIID(Iid, IID_IDispatchEx))
        *Object = static_cast<IDispatchEx *>(this);
    else if (IsEqualIID(Iid, IID_IMarkupContainer) &&
             std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLDocument2") != m_Interfaces.end())
        *Object = static_cast<IMarkupContainer *>(this);
    else if (IsEqualIID(Iid, IID_IConnectionPointContainer) &&
             (DocumentLike || std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLElement") != m_Interfaces.end()))
        *Object = static_cast<IConnectionPointContainer *>(this);
    else if ((IsEqualIID(Iid, IID_IProvideClassInfo) || IsEqualIID(Iid, IID_IProvideClassInfo2) ||
              IsEqualIID(Iid, IID_IProvideMultipleClassInfo)) &&
             (DocumentLike || std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLElement") != m_Interfaces.end() ||
              (!IsEqualIID(Iid, IID_IProvideMultipleClassInfo) &&
               std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLXMLHttpRequest") != m_Interfaces.end())))
    {
        std::string Name;

        if (!DispName(Name))
            return E_NOINTERFACE;
        return BridgeClassInfo(static_cast<IDispatch *>(this), Utf8ToWide(Name), Iid, Object);
    }
    else if (IsEqualIID(Iid, IID_IEventTarget) && LegacyDispatchMode(m_Owner))
        return E_NOINTERFACE;
    else if (IsEqualIID(Iid, IID_IOleCommandTarget) &&
             std::find(m_Interfaces.begin(), m_Interfaces.end(), "IHTMLTxtRange") != m_Interfaces.end())
    {
        RangeCommands *Commands = new (std::nothrow) RangeCommands(this);

        if (!Commands)
            return E_OUTOFMEMORY;
        *Object = static_cast<IOleCommandTarget *>(Commands);
        return S_OK;
    }
    else
    {
        const BridgeEntry *Entry = FindBridge(Iid);

        if (!Entry || std::find(m_Interfaces.begin(), m_Interfaces.end(), std::string("!") + Entry->Name) == m_Interfaces.end())
            *Object = m_Bridges.Find(Iid, this, m_Interfaces);
    }
    if (!*Object)
    {
        std::wstring DispInterface;
        std::string Name;

        if (SUCCEEDED(BridgeDispInterfaceName(Iid, DispInterface)) && DispName(Name) && Utf8ToWide(Name) == DispInterface)
        {
            *Object = static_cast<IDispatch *>(this);
        }
    }
    /* a document fragment gives the document's answers where it has none of its own */
    if (!*Object && DocumentLike &&
        (IsEqualIID(Iid, IID_IMarkupServices) || IsEqualIID(Iid, IID_IDisplayServices) || IsEqualIID(Iid, IID_IDocumentRange) ||
         IsEqualIID(Iid, IID_IOleContainer) || IsEqualIID(Iid, IID_IObjectSafety)))
        return m_Owner->QueryInterface(Iid, Object);
    if (!*Object && DocumentLike && IsEqualIID(Iid, IID_IInternetHostSecurityManager))
        return m_Owner->HostSecurity(Iid, Object);
    if (!*Object)
    {
        PluginHost *Plugin = m_Owner->FindPlugin(m_Handle);

        if (Plugin)
        {
            IUnknown *Control = nullptr;
            HRESULT hr = Plugin->QueryControl(Iid, (void **)&Control);

            Plugin->Release();
            if (SUCCEEDED(hr))
            {
                hr = WrapInterface(Control, static_cast<IDispatch *>(this), (IUnknown **)Object);
                Control->Release();
                return hr;
            }
        }
        Trace("object QI miss " + GuidText(Iid) + (m_Interfaces.empty() ? std::string() : " on " + m_Interfaces[0]));
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP
ScriptObject::EnumConnectionPoints(IEnumConnectionPoints **Points)
{
    IConnectionPoint *Ignored = nullptr;

    if (!Points)
        return E_POINTER;
    *Points = nullptr;
    if (SUCCEEDED(FindConnectionPoint(DIID_HTMLElementEvents, &Ignored)))
        Ignored->Release();
    if (!m_EventsPoint || !m_Events2Point)
        return E_OUTOFMEMORY;
    *Points = new (std::nothrow) lntweb::EnumConnectionPoints({ m_EventsPoint, m_Events2Point });
    return *Points ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
ScriptObject::FindConnectionPoint(REFIID Iid, IConnectionPoint **Point)
{
    ScriptValue Ignored;

    if (!Point)
        return E_POINTER;
    *Point = nullptr;
    if (!m_EventsPoint)
        m_EventsPoint = new (std::nothrow) ConnectionPoint(static_cast<IDispatch *>(this), DIID_HTMLElementEvents);
    if (!m_Events2Point)
        m_Events2Point = new (std::nothrow) ConnectionPoint(static_cast<IDispatch *>(this), DIID_HTMLElementEvents2);
    if (!m_EventsPoint || !m_Events2Point)
        return E_OUTOFMEMORY;
    for (ConnectionPoint *Candidate : { m_EventsPoint, m_Events2Point })
    {
        if (IsEqualIID(Iid, Candidate->Iid()))
        {
            m_Owner->Evaluate("__lntSinkListen(" + NumberLiteral(m_Handle) + ")", Ignored);
            *Point = Candidate;
            AddRef();
            return S_OK;
        }
    }
    return CONNECT_E_NOCONNECTION;
}

bool
ScriptObject::FireSinks(const std::string &Type, IDispatch *Event)
{
    DISPID Id;
    bool Cancel = false;

    if (!m_EventsPoint || !m_Events2Point)
        return false;
    AddRef();
    if (SUCCEEDED(BridgeEventId(DIID_HTMLElementEvents, Type, &Id)))
        Cancel = m_EventsPoint->Fire(Id, nullptr);
    if (Event && SUCCEEDED(BridgeEventId(DIID_HTMLElementEvents2, Type, &Id)))
        Cancel = m_Events2Point->Fire(Id, Event) || Cancel;
    Release();
    return Cancel;
}

STDMETHODIMP_(ULONG)
ScriptObject::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs && !m_Owner->Park(this))
        delete this;
    return Refs;
}

STDMETHODIMP
ScriptObject::GetTypeInfoCount(UINT *Count)
{
    ITypeInfo *Named = nullptr;
    std::string Name;

    if (!Count)
        return E_INVALIDARG;
    *Count = 0;
    /* an object named after a dispinterface of the type library has that type info, bridged interface or not */
    if (!m_Interfaces.empty() && FindBridge(m_Interfaces[0]))
        *Count = 1;
    else if (DispName(Name) && SUCCEEDED(BridgeNamedTypeInfo(Utf8ToWide(Name), &Named)) && Named)
    {
        *Count = 1;
        Named->Release();
    }
    return S_OK;
}

STDMETHODIMP
ScriptObject::GetTypeInfo(UINT Index, LCID, ITypeInfo **Info)
{
    const BridgeEntry *Entry = m_Interfaces.empty() ? nullptr : FindBridge(m_Interfaces[0]);
    std::string Name;

    if (!Info)
        return E_INVALIDARG;
    *Info = nullptr;
    if (Index)
        return DISP_E_BADINDEX;
    if (DispName(Name) && SUCCEEDED(BridgeNamedTypeInfo(Utf8ToWide(Name), Info)))
    {
        return S_OK;
    }
    if (!Entry)
        return DISP_E_BADINDEX;
    return BridgeTypeInfo(*Entry->Iid, Index, Info);
}

HRESULT
ScriptObject::BridgeObjectTypeInfo(REFIID Iid, UINT Index, ITypeInfo **Info)
{
    std::string Name;

    if (Info && !Index && DispName(Name) && SUCCEEDED(BridgeNamedTypeInfo(Utf8ToWide(Name), Info)))
        return S_OK;
    return BridgeTypeInfo(Iid, Index, Info);
}

static bool
SelectorHidden(Document *Owner, const BridgeEntry *Entry, DWORD Flags)
{
    return Entry && (!strcmp(Entry->Name, "IElementSelector") || !strcmp(Entry->Name, "IDocumentSelector")) &&
           (Flags >> 28) < 2 && LegacyDispatchMode(Owner);
}

static bool
AriaMember(const BridgeEntry *Entry)
{
    return Entry && (!strcmp(Entry->Name, "IHTMLElement5") || !strcmp(Entry->Name, "IHTMLElement7"));
}

static bool
QuirksHidden(Document *Owner, const BridgeEntry *Entry, LPOLESTR Name)
{
    ScriptValue Mode;
    double Below;

    if (!Entry || (strcmp(Entry->Name, "IHTMLElement5") && strcmp(Entry->Name, "IHTMLElement6") &&
                   strcmp(Entry->Name, "IHTMLElement7")))
        return false;
    if (!_wcsicmp(Name, L"hasAttribute"))
        Below = 8;
    else if (!_wcsnicmp(Name, L"onmspointer", 11))
        Below = 9;
    else
        return false;
    return Owner->Evaluate("__lntDocumentMode()", Mode) && Mode.Type == ScriptValue::Kind::Number && Mode.Number < Below;
}

static HRESULT
TypedElementId(Document *Owner, TypedNames &Typed, const std::vector<std::string> &Interfaces, LPOLESTR Name, DWORD Flags,
               DISPID *Id, const std::string &Target)
{
    static const WCHAR *const AttrOnly[] = { L"formaction", L"formenctype", L"formmethod", L"formnovalidate", L"formtarget",
                                             L"bgcolor", L"nofocusrect", L"align", L"codebase", L"type", L"cite", L"width",
                                             L"cache", L"datetime" };
    ScriptValue Only;

    if (!wcsncmp(Name, L"aria-", 5) || !wcscmp(Name, L"x-ms-acceleratorkey"))
    {
        std::wstring Plain;
        LPOLESTR Alias;

        for (const WCHAR *Character = Name; *Character; Character++)
        {
            if (*Character != L'-')
                Plain += *Character;
        }
        Alias = Plain.data();
        if (SUCCEEDED(Typed.Lookup(Interfaces, &Alias, 1, Id)) && AriaMember(Typed.Owner(*Id)))
            return S_OK;
        *Id = DISPID_UNKNOWN;
        return S_FALSE;
    }
    if (FAILED(Typed.Lookup(Interfaces, &Name, 1, Id)))
        return S_FALSE;
    if (std::any_of(std::begin(AttrOnly), std::end(AttrOnly), [Name](const WCHAR *Item) { return !_wcsicmp(Item, Name); }) &&
        Owner->Evaluate("__lntAttrOnlyName(" + Target + ", " + Quote(WideToUtf8(Name)) + ")", Only) &&
        Only.Type == ScriptValue::Kind::Boolean && Only.Boolean)
    {
        *Id = DISPID_UNKNOWN;
        return DISP_E_UNKNOWNNAME;
    }
    if (!SelectorHidden(Owner, Typed.Owner(*Id), Flags) && !QuirksHidden(Owner, Typed.Owner(*Id), Name) &&
        !(AriaMember(Typed.Owner(*Id)) && ((!_wcsnicmp(Name, L"aria", 4) && Name[4]) || !_wcsicmp(Name, L"xmsAcceleratorKey"))))
        return S_OK;
    *Id = DISPID_UNKNOWN;
    return DISP_E_UNKNOWNNAME;
}

STDMETHODIMP
ScriptObject::GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
{
    if (!Names || !Ids)
        return E_INVALIDARG;
    if (!Count)
        return S_OK;
    HRESULT Typed = TypedElementId(m_Owner, m_Typed, m_Interfaces, Names[0], 0, Ids, Target());

    if (Typed != S_FALSE)
        return Typed;
    return m_Owner->DynamicIds(Target(), Names, 1, Ids);
}

HRESULT
ScriptObject::BridgeNames(REFIID, LPOLESTR *Names, UINT Count, DISPID *Ids)
{
    return GetIDsOfNames(IID_NULL, Names, Count, 0, Ids);
}

HRESULT
ScriptObject::RawMessageData(REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result)
{
    ScriptValue Mode;
    DISPID Dynamic;
    HRESULT hr;

    if (Id != DISPID_IDOMMESSAGEEVENT_DATA || !IsEqualIID(Iid, IID_IDOMMessageEvent) || Flags != DISPATCH_PROPERTYGET ||
        !Result || !m_Owner->Evaluate("__lntDocumentMode()", Mode) || Mode.Type != ScriptValue::Kind::Number ||
        Mode.Number < 10)
    {
        return S_FALSE;
    }
    hr = m_Owner->DynamicId(Target(), "data", true, &Dynamic);
    if (FAILED(hr))
        return hr;
    hr = m_Owner->DynamicInvoke(Target(), Dynamic, Flags, Params, Result);
    /* the property is answered with a result: S_FALSE would leave the caller's variant untouched */
    return hr == S_FALSE ? E_FAIL : hr;
}

HRESULT
ScriptObject::BridgeDispatch(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                             EXCEPINFO *Exception, UINT *ArgError)
{
    const BridgeEntry *Entry = m_Typed.Owner(Id);

    HRESULT hr;

    hr = RawMessageData(Iid, Id, Flags, Params, Result);
    if (hr != S_FALSE)
        return hr;
    if (Entry && !IsEqualIID(*Entry->Iid, Iid))
        return Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
    hr = BridgeInvoke(Object, Iid, Id, Flags, Params, Result, Exception, ArgError);
    if (hr == DISP_E_MEMBERNOTFOUND && !Entry)
        hr = Invoke(Id, IID_NULL, 0, Flags, Params, Result, Exception, ArgError);
    return hr;
}

STDMETHODIMP
ScriptObject::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                     UINT *ArgError)
{
    return InvokeCaller(Id, Flags, Params, Result, Exception, ArgError, nullptr);
}

HRESULT
ScriptObject::InvokeCaller(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                           UINT *ArgError, IServiceProvider *Caller)
{
    const BridgeEntry *Entry = m_Typed.Resolve(m_Interfaces, Id);

    if (Entry)
    {
        if (std::find(m_Interfaces.begin(), m_Interfaces.end(), std::string("!") + Entry->Name) != m_Interfaces.end() &&
            LegacyDispatchMode(m_Owner))
        {
            if (Exception)
                Exception->scode = E_NOINTERFACE;
            return E_NOINTERFACE;
        }
        BSTR Method = nullptr;

        if ((Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) && !LegacyDispatchMode(m_Owner) &&
            BridgeMethodName(*Entry->Iid, Id, &Method))
        {
            DISPID Dynamic;
            HRESULT hr = m_Owner->DynamicId(Target(), WideToUtf8(Method), true, &Dynamic);

            SysFreeString(Method);
            return FAILED(hr) ? hr : m_Owner->DynamicInvoke(Target(), Dynamic, Flags, Params, Result);
        }
        HRESULT Raw = RawMessageData(*Entry->Iid, Id, Flags, Params, Result);

        if (Raw != S_FALSE)
            return Raw;
        IUnknown *Typed = m_Bridges.Find(Entry, this);

        if (!Typed)
            return E_OUTOFMEMORY;
        return BridgeInvoke(Typed, *Entry->Iid, Id, Flags, Params, Result, Exception, ArgError, Caller);
    }
    if (Id == DISPID_VALUE && (Flags & DISPATCH_CONSTRUCT))
    {
        WCHAR CreateName[] = L"create";
        LPOLESTR Names[1] = { CreateName };
        DISPID Create;

        if (FAILED(m_Typed.Lookup(m_Interfaces, Names, 1, &Create)) || !(Entry = m_Typed.Resolve(m_Interfaces, Create)))
            return DISP_E_MEMBERNOTFOUND;
        IUnknown *Typed = m_Bridges.Find(Entry, this);

        if (!Typed)
            return E_OUTOFMEMORY;
        return BridgeInvoke(Typed, *Entry->Iid, Create, DISPATCH_METHOD, Params, Result, Exception, ArgError, Caller);
    }
    if (Id == DISPID_VALUE && (Flags & DISPATCH_PROPERTYGET) && (!Params || !Params->cArgs))
    {
        ScriptValue Value;

        if (!Result)
            return S_OK;
        if (!m_Owner->Evaluate("__lntValue(" + Target() + ")", Value) || Value.Type != ScriptValue::Kind::String)
            return DISP_E_MEMBERNOTFOUND;
        V_VT(Result) = VT_BSTR;
        V_BSTR(Result) = ToBstr(Value.Text);
        return V_BSTR(Result) ? S_OK : E_OUTOFMEMORY;
    }
    return m_Owner->DynamicInvoke(Target(), Id, Flags, Params, Result);
}

STDMETHODIMP
ScriptObject::GetDispID(BSTR Name, DWORD Flags, DISPID *Id)
{
    if (!Name || !Id)
        return E_POINTER;
    HRESULT Typed = TypedElementId(m_Owner, m_Typed, m_Interfaces, Name, Flags, Id, Target());
    ScriptValue Hidden;

    if (Typed == S_OK && !(Flags & fdexNameEnsure) &&
        m_Owner->Evaluate("__lntHiddenName(" + Target() + ", " + Quote(WideToUtf8(Name)) + ")", Hidden) &&
        Hidden.Type == ScriptValue::Kind::Boolean && Hidden.Boolean)
    {
        *Id = DISPID_UNKNOWN;
        return DISP_E_UNKNOWNNAME;
    }
    if (Typed != S_FALSE)
        return Typed;
    PluginHost *Plugin = m_Owner->FindPlugin(m_Handle);
    if (Plugin)
    {
        HRESULT hr = Plugin->ControlIdOfName(Name, Id);

        Plugin->Release();
        if (SUCCEEDED(hr))
        {
            if (std::find(m_PluginIds.begin(), m_PluginIds.end(), *Id) == m_PluginIds.end())
                m_PluginIds.push_back(*Id);
            return S_OK;
        }
    }
    if (Flags & fdexNameCaseInsensitive)
    {
        ScriptValue Folded;

        if (m_Owner->Evaluate("__lntFoldedName(" + Target() + ", " + Quote(WideToUtf8(Name)) + ")", Folded) &&
            Folded.Type == ScriptValue::Kind::String)
            return m_Owner->DynamicId(Target(), Folded.Text, false, Id);
    }
    return m_Owner->DynamicId(Target(), WideToUtf8(Name), (Flags & fdexNameEnsure) != 0, Id);
}

STDMETHODIMP
ScriptObject::InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                       IServiceProvider *Caller)
{
    if (m_Owner->RefusesCaller(Caller))
        return PermissionDenied(Exception);
    if (std::find(m_PluginIds.begin(), m_PluginIds.end(), Id) != m_PluginIds.end())
    {
        PluginHost *Plugin = m_Owner->FindPlugin(m_Handle);

        if (Plugin)
        {
            HRESULT hr = Plugin->InvokeControl(Id, Lcid, Flags, Params, Result, Exception);

            Plugin->Release();
            return hr;
        }
    }
    EXCEPINFO Local;
    HRESULT hr;

    if (Exception)
        return InvokeCaller(Id, Flags, Params, Result, Exception, nullptr, Caller);
    memset(&Local, 0, sizeof(Local));
    hr = InvokeCaller(Id, Flags, Params, Result, &Local, nullptr, Caller);
    if (hr == DISP_E_EXCEPTION && FAILED(Local.scode))
        hr = Local.scode;
    SysFreeString(Local.bstrSource);
    SysFreeString(Local.bstrDescription);
    SysFreeString(Local.bstrHelpFile);
    return hr;
}

bool
LegacyDispatchMode(Document *Owner)
{
    ScriptValue Mode;

    return Owner->Evaluate("__lntDocumentMode()", Mode) && Mode.Type == ScriptValue::Kind::Number && Mode.Number < 9;
}

STDMETHODIMP
ScriptObject::DeleteMemberByName(BSTR Name, DWORD)
{
    DISPID Id;

    if (!Name)
        return E_POINTER;
    if (SUCCEEDED(m_Typed.Lookup(m_Interfaces, &Name, 1, &Id)))
        return S_FALSE;
    if (LegacyDispatchMode(m_Owner))
        return E_NOTIMPL;
    return m_Owner->DynamicDelete(Target(), WideToUtf8(Name));
}

STDMETHODIMP
ScriptObject::DeleteMemberByDispID(DISPID Id)
{
    ITypeInfo *Info = TypeInfo();
    HRESULT hr = ExDeleteByDispID(m_Owner, Info, Target(), Id);

    if (Info)
        Info->Release();
    return hr;
}

ITypeInfo *
ScriptObject::TypeInfo()
{
    ITypeInfo *Info = nullptr;

    if (FAILED(GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info)))
        return nullptr;
    return Info;
}

STDMETHODIMP
ScriptObject::GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties)
{
    ITypeInfo *Info = TypeInfo();
    HRESULT hr = ExMemberProperties(m_Owner, Info, Target(), Id, Fetch, Properties);

    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
ScriptObject::GetMemberName(DISPID Id, BSTR *Name)
{
    ITypeInfo *Info = TypeInfo();
    HRESULT hr = ExMemberName(m_Owner, Info, Id, Name);

    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
ScriptObject::GetNextDispID(DWORD, DISPID Id, DISPID *Next)
{
    ITypeInfo *Info = TypeInfo();
    HRESULT hr = ExNextDispID(m_Owner, Info, Target(), m_Builtins, m_Listed, Id, Next);

    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
ScriptObject::GetNameSpaceParent(IUnknown **Parent)
{
    if (!Parent)
        return E_POINTER;
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IUnknown, (void **)Parent);
}

HRESULT
ScriptObject::Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                     VARIANT *Result)
{
    if (!strcmp(Interface, "IHTMLLocation") && Count >= 1 && V_VT(&Args[0]) == VT_BSTR &&
        ((Kind == BridgeKind::Put && !strcmp(Name, "href")) || (Kind == BridgeKind::Call && !strcmp(Name, "replace"))))
    {
        HRESULT hr = m_Owner->HostNavigate(Target(), V_BSTR(&Args[0]), Kind == BridgeKind::Call);

        if (hr != S_FALSE)
        {
            VariantInit(Result);
            return hr;
        }
    }
    if (!strcmp(Interface, "IOmHistory") && Kind == BridgeKind::Get && !strcmp(Name, "length"))
    {
        DWORD Entries;

        if (m_Owner->TravelLogEntries(Entries))
        {
            V_VT(Result) = VT_I2;
            V_I2(Result) = (SHORT)Entries;
            return S_OK;
        }
    }
    if (!strcmp(Interface, "IHTMLLocation") && Kind == BridgeKind::Call && !strcmp(Name, "reload") &&
        m_Owner->IsMainLocation(Target()))
    {
        VariantInit(Result);
        return m_Owner->Refresh(0, nullptr, nullptr, false);
    }
    if (!strcmp(Interface, "IHTMLEventObj5") && Kind == BridgeKind::Put && !strcmp(Name, "url") && Count >= 1 &&
        V_VT(&Args[0]) == VT_BSTR && !V_BSTR(&Args[0]))
    {
        /* a NULL url is a pointer error only where the url takes a new one (the event object of a document's onstorage handler) */
        VARIANT Current;
        HRESULT hr;

        VariantInit(&Current);
        hr = m_Owner->BridgeCall(Target(), Interface, Name, BridgeKind::Get, nullptr, 0, &Current);
        if (SUCCEEDED(hr) && V_VT(&Current) == VT_BSTR && V_BSTR(&Current))
        {
            VariantClear(&Current);
            VariantInit(Result);
            return E_POINTER;
        }
        VariantClear(&Current);
    }
    return m_Owner->BridgeCall(Target(), Interface, Name, Kind, Args, Count, Result);
}

STDMETHODIMP
ScriptObject::OwningDoc(IHTMLDocument2 **Document)
{
    if (!Document)
        return E_POINTER;
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IHTMLDocument2, (void **)Document);
}

std::string
ScriptObject::Target() const
{
    return "__lntDeref(" + NumberLiteral(m_Handle) + ")";
}

bool
ScriptObject::DispName(std::string &Name)
{
    ScriptValue Value;

    AcquireSRWLockShared(&m_DispNameLock);
    if (m_HaveDispName)
    {
        Name = m_DispName;
        ReleaseSRWLockShared(&m_DispNameLock);
        return true;
    }
    ReleaseSRWLockShared(&m_DispNameLock);
    if (!m_Owner->Evaluate("__lntDispName(" + Target() + ")", Value) || Value.Type != ScriptValue::Kind::String)
        return false;
    AcquireSRWLockExclusive(&m_DispNameLock);
    m_DispName = Value.Text;
    m_HaveDispName = true;
    ReleaseSRWLockExclusive(&m_DispNameLock);
    Name = Value.Text;
    return true;
}

bool
ScriptObject::Apply(const char *Function, ScriptValue &Value)
{
    return m_Owner->Evaluate(std::string(Function) + "(" + Target() + ")", Value);
}

ScriptEnum::ScriptEnum(Document *Owner, double Handle, ULONG Index) : m_Owner(Owner), m_Handle(Handle), m_Index(Index)
{
    m_Owner->AddRef();
}

ScriptEnum::~ScriptEnum()
{
    m_Owner->Release();
}

STDMETHODIMP
ScriptEnum::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IEnumVARIANT))
    {
        *Object = static_cast<IEnumVARIANT *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
ScriptEnum::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

ULONG
ScriptEnum::Length()
{
    ScriptValue Value;

    if (!m_Owner->Evaluate("__lntDeref(" + NumberLiteral(m_Handle) + ").length", Value) ||
        Value.Type != ScriptValue::Kind::Number || Value.Number < 0)
    {
        return 0;
    }
    return (ULONG)Value.Number;
}

STDMETHODIMP
ScriptEnum::Next(ULONG Count, VARIANT *Items, ULONG *Fetched)
{
    ULONG Length = this->Length();
    ULONG Done = 0;
    HRESULT Status = S_OK;

    if (!Items)
        return E_INVALIDARG;
    while (Done < Count && m_Index < Length)
    {
        ScriptValue Value;

        if (!m_Owner->Evaluate("__lntDeref(" + NumberLiteral(m_Handle) + ")[" + std::to_string(m_Index) + "]", Value))
        {
            Status = E_FAIL;
            break;
        }
        Status = m_Owner->ToVariant(Value, &Items[Done]);
        if (FAILED(Status))
            break;
        Done++;
        m_Index++;
    }
    if (FAILED(Status))
    {
        for (ULONG Item = 0; Item < Done; Item++)
            VariantClear(&Items[Item]);
        Done = 0;
    }
    if (Fetched)
        *Fetched = Done;
    if (FAILED(Status))
        return Status;
    return Done == Count ? S_OK : S_FALSE;
}

STDMETHODIMP
ScriptEnum::Skip(ULONG Count)
{
    ULONG Length = this->Length();
    ULONG Left = m_Index < Length ? Length - m_Index : 0;

    m_Index += Count < Left ? Count : Left;
    return Count <= Left ? S_OK : S_FALSE;
}

STDMETHODIMP
ScriptEnum::Reset()
{
    m_Index = 0;
    return S_OK;
}

STDMETHODIMP
ScriptEnum::Clone(IEnumVARIANT **Copy)
{
    if (!Copy)
        return E_POINTER;
    *Copy = new (std::nothrow) ScriptEnum(m_Owner, m_Handle, m_Index);
    return *Copy ? S_OK : E_OUTOFMEMORY;
}

void
FireEvent(ConnectionPoint &Events, ConnectionPoint &Events2, DISPID Id, const char *Type)
{
    Events.Fire(Id, nullptr);
    EventObject *Event = new (std::nothrow) EventObject(Type);
    if (!Event)
        return;
    Events2.Fire(Id, static_cast<IHTMLEventObj *>(Event));
    Event->Release();
}

STDMETHODIMP
ScriptSite::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IActiveScriptSite))
        *Object = static_cast<IActiveScriptSite *>(this);
    else if (IsEqualIID(Iid, IID_IOleCommandTarget))
        *Object = static_cast<IOleCommandTarget *>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
ScriptSite::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
ScriptSite::GetLCID(LCID *Lcid)
{
    if (!Lcid)
        return E_POINTER;
    *Lcid = GetUserDefaultLCID();
    return S_OK;
}

STDMETHODIMP
ScriptSite::GetItemInfo(LPCOLESTR Name, DWORD Mask, IUnknown **Item, ITypeInfo **Info)
{
    HRESULT hr;

    if (!Name || !(Mask & (SCRIPTINFO_IUNKNOWN | SCRIPTINFO_ITYPEINFO)) ||
        (Mask & ~(SCRIPTINFO_IUNKNOWN | SCRIPTINFO_ITYPEINFO)) || ((Mask & SCRIPTINFO_IUNKNOWN) && !Item) ||
        ((Mask & SCRIPTINFO_ITYPEINFO) && !Info))
    {
        return E_INVALIDARG;
    }
    if (Item)
        *Item = nullptr;
    if (Info)
        *Info = nullptr;
    if (wcscmp(Name, L"window"))
        return TYPE_E_ELEMENTNOTFOUND;
    if (!m_Owner)
        return E_FAIL;
    if (Mask & SCRIPTINFO_ITYPEINFO)
    {
        hr = static_cast<IHTMLWindow2 *>(m_Owner)->GetTypeInfo(0, LOCALE_USER_DEFAULT, Info);
        if (FAILED(hr))
            return hr;
    }
    if (Mask & SCRIPTINFO_IUNKNOWN)
    {
        *Item = static_cast<IHTMLWindow2 *>(m_Owner);
        (*Item)->AddRef();
    }
    return S_OK;
}

STDMETHODIMP
ScriptSite::GetDocVersionString(BSTR *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
ScriptSite::OnScriptTerminate(const VARIANT *, const EXCEPINFO *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
ScriptSite::OnStateChange(SCRIPTSTATE)
{
    return S_OK;
}

STDMETHODIMP
ScriptSite::OnScriptError(IActiveScriptError *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
ScriptSite::QueryStatus(const GUID *, ULONG, OLECMD *, OLECMDTEXT *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
ScriptSite::Exec(const GUID *Group, DWORD Id, DWORD, VARIANT *, VARIANT *Out)
{
    if (!Group || !IsEqualGUID(*Group, CGID_ScriptSite))
        return OLECMDERR_E_UNKNOWNGROUP;
    if (Id != CMDID_SCRIPTSITE_SECURITY_WINDOW)
        return OLECMDERR_E_NOTSUPPORTED;
    if (!Out)
        return E_POINTER;
    if (!m_Owner)
        return E_FAIL;
    V_VT(Out) = VT_DISPATCH;
    V_DISPATCH(Out) = static_cast<IHTMLWindow2 *>(m_Owner);
    V_DISPATCH(Out)->AddRef();
    return S_OK;
}

STDMETHODIMP
NodeServices::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
NodeServices::AddRef()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

STDMETHODIMP_(ULONG)
NodeServices::Release()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

STDMETHODIMP
NodeServices::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    return m_Owner->QueryService(Service, Iid, Object);
}

DocumentNode::DocumentNode(Document *Owner)
    : DelegateImplIHTMLDocument2(this), DelegateImplIHTMLDocument3(this), m_Owner(Owner)
{
    assert(Owner);
}

DocumentNode::DocumentNode()
    : DelegateImplIHTMLDocument2(this), DelegateImplIHTMLDocument3(this), m_Owner(nullptr)
{
}

DocumentNode::~DocumentNode()
{
    assert(!m_Refs);
    for (auto &Item : m_Delegates)
        delete Item.second;
    if (m_Owner)
        m_Owner->NodeGone();
    if (m_Window)
        m_Window->Release();
}

void
DocumentNode::Detach()
{
    if (m_Owner && !m_Window && FAILED(m_Owner->get_parentWindow(&m_Window)))
        m_Window = nullptr;
    m_Owner = nullptr;
}

STDMETHODIMP
DocumentNode::get_parentWindow(IHTMLWindow2 **Value)
{
    if (m_Owner)
        return DelegateImplIHTMLDocument2::get_parentWindow(Value);
    if (!Value)
        return E_POINTER;
    *Value = m_Window;
    if (!m_Window)
        return E_ACCESSDENIED;
    m_Window->AddRef();
    return S_OK;
}

STDMETHODIMP
DocumentNode::getElementById(BSTR Id, IHTMLElement **Value)
{
    if (m_Owner)
        return DelegateImplIHTMLDocument3::getElementById(Id, Value);
    if (!Value)
        return E_POINTER;
    /* The node of a document that is gone is an empty document */
    *Value = nullptr;
    return S_OK;
}

STDMETHODIMP
DocumentNode::QueryInterface(REFIID Iid, void **Object)
{
    const DelegateEntry *Entry = nullptr;
    const IID *Mapped = &Iid;
    IUnknown *Target = nullptr;
    BridgeBase *Found = nullptr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_IHTMLDocument) ||
        IsEqualIID(Iid, IID_IHTMLDocument2) || IsEqualIID(Iid, DIID_DispHTMLDocument))
    {
        *Object = static_cast<IHTMLDocument2 *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualIID(Iid, IID_IHTMLDocument3))
    {
        *Object = static_cast<IHTMLDocument3 *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualIID(Iid, IID_IServiceProvider))
    {
        *Object = static_cast<IServiceProvider *>(&m_Services);
        AddRef();
        return S_OK;
    }
    if (IsEqualIID(Iid, IID_IOleWindow) || IsEqualIID(Iid, IID_IOleInPlaceObject))
        Mapped = &IID_IOleInPlaceObjectWindowless;
    else if (IsEqualIID(Iid, IID_IPersist))
        Mapped = &IID_IPersistStreamInit;
    else if (IsEqualIID(Iid, IID_IProvideClassInfo) || IsEqualIID(Iid, IID_IProvideClassInfo2))
        Mapped = &IID_IProvideMultipleClassInfo;
    else if (IsEqualIID(Iid, IID_IParseDisplayName))
        Mapped = &IID_IOleContainer;
    /* the document node gives the document's markup and display services and its host security manager */
    if (m_Owner && (IsEqualIID(Iid, IID_IMarkupServices) || IsEqualIID(Iid, IID_IMarkupContainer) ||
                    IsEqualIID(Iid, IID_IDisplayServices)))
        return m_Owner->QueryInterface(Iid, Object);
    if (m_Owner && IsEqualIID(Iid, IID_IInternetHostSecurityManager))
        return m_Owner->HostSecurity(Iid, Object);
    for (const DelegateEntry &Candidate : Delegates)
    {
        if (IsEqualIID(*Candidate.Iid, *Mapped))
        {
            Entry = &Candidate;
            break;
        }
    }
    if (!Entry || FAILED(DelegateTarget(*Mapped, (void **)&Target)))
    {
        Trace("document node QI miss " + GuidText(Iid));
        return E_NOINTERFACE;
    }
    Target->Release();
    AcquireSRWLockExclusive(&m_Lock);
    auto It = m_Delegates.find(Entry->Iid);
    if (It != m_Delegates.end())
    {
        Found = It->second;
    }
    else
    {
        Found = IsEqualIID(*Entry->Iid, IID_IDispatchEx) ? new (std::nothrow) NodeDispatchEx(this) : Entry->Create(this);
        if (Found)
            m_Delegates[Entry->Iid] = Found;
    }
    ReleaseSRWLockExclusive(&m_Lock);
    if (!Found)
        return E_OUTOFMEMORY;
    *Object = Found->Unknown();
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
DocumentNode::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
DocumentNode::Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                     EXCEPINFO *Exception, UINT *ArgError)
{
    if (!m_Owner && Id == DISPID_READYSTATE && (Flags & DISPATCH_PROPERTYGET))
    {
        if (!Result)
            return E_POINTER;
        V_VT(Result) = VT_I4;
        V_I4(Result) = READYSTATE_UNINITIALIZED;
        return S_OK;
    }
    return DelegateImplIHTMLDocument2::Invoke(Id, Iid, Lcid, Flags, Params, Result, Exception, ArgError);
}

STDMETHODIMP
DocumentNode::get_readyState(BSTR *Value)
{
    if (!Value)
        return E_POINTER;
    if (m_Owner)
        return DelegateImplIHTMLDocument2::get_readyState(Value);
    *Value = SysAllocString(L"uninitialized");
    return *Value ? S_OK : E_OUTOFMEMORY;
}

HRESULT
DocumentNode::DelegateTarget(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!m_Owner)
        return E_ACCESSDENIED;
    if (IsEqualIID(Iid, IID_IHTMLDOMNode) || IsEqualIID(Iid, IID_IHTMLDOMNode2) || IsEqualIID(Iid, IID_IHTMLDOMNode3))
        return m_Owner->NodeInterface(Iid, Object);
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
}

HRESULT
Document::NodeInterface(REFIID Iid, void **Object)
{
    assert(Object);
    *Object = m_Bridges.Find(Iid, static_cast<BridgeOwner *>(this), DocumentNodeBridges);
    if (!*Object)
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

HRESULT
DocumentNode::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    IServiceProvider *Services = nullptr;
    IHTMLWindow2 *Found = nullptr;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualGUID(Service, SID_SContainerDispatch))
        return QueryInterface(Iid, Object);
    if (!m_Owner)
        return E_NOINTERFACE;
    if (IsEqualGUID(Service, IID_IActiveScriptSite))
    {
        if (SUCCEEDED(m_Owner->QueryForeignSite(Iid, Object)))
            return S_OK;
        hr = m_Owner->get_parentWindow(&Found);
        if (FAILED(hr))
            return hr;
        hr = static_cast<Window *>(Found)->QueryScriptSite(Iid, Object);
        Found->Release();
        return hr;
    }
    hr = static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IServiceProvider, (void **)&Services);
    if (FAILED(hr))
        return hr;
    hr = Services->QueryService(Service, Iid, Object);
    Services->Release();
    return hr;
}

HRESULT
Document::GetNode(IHTMLDocument2 **Value)
{
    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (m_Node)
    {
        m_Node->AddRef();
    }
    else
    {
        m_Node = new (std::nothrow) DocumentNode(this);
        if (!m_Node)
            return E_OUTOFMEMORY;
    }
    *Value = static_cast<IHTMLDocument2 *>(m_Node);
    return S_OK;
}

bool
Document::IsNode(IUnknown *Object)
{
    return m_Node && SameObject(Object, static_cast<IHTMLDocument2 *>(m_Node));
}

Document::Document(IUnknown *Outer) : BridgeImplIHTMLDocument2(this), BridgeImplIHTMLDocument3(this), m_Outer(Outer)
{
}

Document::~Document()
{
    assert(!m_OpenFrame);
    assert(!m_Loading);
    Revoke();
    if (m_PendingNavigate)
        m_PendingNavigate->Release();
    for (IMoniker *&Moniker : m_OleMonikers)
    {
        if (Moniker)
            Moniker->Release();
        Moniker = nullptr;
    }
    if (m_Accel)
        DestroyAcceleratorTable(m_Accel);
    if (m_Window)
        m_Window->Detach(m_Url);
    if (m_FrameParent)
        m_FrameParent->Release();
    if (m_Node)
        m_Node->Detach();
    if (m_HostSecurity)
    {
        m_HostSecurity->Detach();
        m_HostSecurity->Release();
    }
    if (m_AdviseHolder)
        m_AdviseHolder->Release();
    if (m_View)
    {
        KillTimer(m_View, LNTWEB_UPDATE_TIMER);
        RemovePropW(m_View, LNTWEB_DOCUMENT_PROP);
        SetViewSink(m_View, nullptr);
        DestroyWindow(m_View);
    }
    if (m_Parking)
    {
        SetWindowLongPtrW(m_Parking, GWLP_USERDATA, 0);
        DestroyWindow(m_Parking);
    }
    ReleaseSite();
    ReleasePlugins();
    ReleaseHosts();
    ReleaseHostServices();
    if (m_UIHandler)
        m_UIHandler->Release();
    if (m_Site)
        m_Site->Release();
    if (m_Moniker)
        m_Moniker->Release();
    if (m_CommitMoniker)
        m_CommitMoniker->Release();
}

bool
Document::Initialize()
{
    WNDCLASSEXW Class = { sizeof(Class) };
    LNTWEB_HOST Host = { sizeof(Host) };

    if (!GetClassInfoExW(Module, LNTWEB_DOCUMENT_CLASS, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = ParkingProc;
        Class.hInstance = Module;
        Class.lpszClassName = LNTWEB_DOCUMENT_CLASS;
        if (!RegisterClassExW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
    }
    m_Parking = CreateWindowExW(0, LNTWEB_DOCUMENT_CLASS, nullptr, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, Module,
                                nullptr);
    if (!m_Parking)
        return false;
    SetWindowLongPtrW(m_Parking, GWLP_USERDATA, (LONG_PTR)this);
    Host.Fetch = FetchUrl;
    Host.Request = RequestUrl;
    Host.Free = FreeData;
    Host.Context = this;
    Host.Navigate = NavigateThunk;
    m_View = CreateViewWindow(m_Parking, 1, &Host, L"Internet Explorer_Server", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_TABSTOP);
    if (!m_View)
        return false;
    ShowWindow(m_View, SW_HIDE);
    SetViewSink(m_View, this);
    SetPropW(m_View, LNTWEB_DOCUMENT_PROP, (HANDLE)this);
    return true;
}

LRESULT CALLBACK
Document::ParkingProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    Document *Self = (Document *)GetWindowLongPtrW(Hwnd, GWLP_USERDATA);

    if (Message == WM_LNTWEB_WRITTEN)
    {
        ScriptValue Ignored;

        if (Self)
            Self->Evaluate("__lntInteractive()", Ignored);
        return 0;
    }
    if (Message == WM_LNTWEB_START)
    {
        if (Self)
            Self->Start();
        return 0;
    }
    if (Message == WM_LNTWEB_SCROLLTO)
    {
        if (Self && Self->m_PendingScroll == (int)WParam)
        {
            Self->m_PendingScroll = -1;
            SetViewScroll(Self->m_View, (int)WParam);
        }
        return 0;
    }
    if (Message == WM_LNTWEB_PROGRESS)
    {
        if (Self)
        {
            Self->m_ProgressQueued = false;
            Self->ProgressTask();
        }
        return 0;
    }
    if (Message == WM_LNTWEB_DOWNLOADING)
    {
        if (Self)
        {
            Self->m_DownloadQueued = false;
            Self->DownloadingTask();
        }
        return 0;
    }
    if (Message == WM_LNTWEB_SCRIPTURL)
    {
        if (Self)
            Self->ScriptUrlTask();
        return 0;
    }
    if (Message == WM_LNTWEB_LOADNAVIGATE)
    {
        if (Self)
            Self->NavigateTask();
        return 0;
    }
    if (Message == WM_LNTWEB_REFRESH)
    {
        if (Self)
            Self->Reload();
        return 0;
    }
    if (Message == WM_LNTWEB_DESIGNMODE)
    {
        if (Self && Self->m_UserMode != UserMode::Edit)
            Self->EnterDesignMode();
        return 0;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

VOID CALLBACK
Document::UpdateTimerProc(HWND Hwnd, UINT, UINT_PTR, DWORD)
{
    Document *Self = (Document *)GetPropW(Hwnd, LNTWEB_DOCUMENT_PROP);

    if (Self)
        Self->OnUpdateTimer();
}

IOleCommandTarget *
Document::ClientCommandTarget()
{
    IOleCommandTarget *Target = nullptr;

    if (!m_Site || FAILED(m_Site->QueryInterface(IID_IOleCommandTarget, (void **)&Target)))
        return nullptr;
    return Target;
}

void
Document::ReleaseHostServices()
{
    if (m_DocObjectService)
        m_DocObjectService->Release();
    if (m_WebBrowser)
        m_WebBrowser->Release();
    if (m_BrowserService)
        m_BrowserService->Release();
    if (m_TravelLog)
        m_TravelLog->Release();
    m_DocObjectService = nullptr;
    m_WebBrowser = nullptr;
    m_BrowserService = nullptr;
    m_TravelLog = nullptr;
}

void
Document::SetProgress(IOleCommandTarget *Target)
{
    VARIANT Progress;

    V_VT(&Progress) = VT_I4;
    V_I4(&Progress) = 0;
    Target->Exec(nullptr, OLECMDID_SETPROGRESSMAX, OLECMDEXECOPT_DONTPROMPTUSER, &Progress, nullptr);
    V_VT(&Progress) = VT_I4;
    V_I4(&Progress) = 0;
    Target->Exec(nullptr, OLECMDID_SETPROGRESSPOS, OLECMDEXECOPT_DONTPROMPTUSER, &Progress, nullptr);
}

void
Document::SetStatusText(PCWSTR Text)
{
    if (m_Frame)
        m_Frame->SetStatusText(Text);
}

void
Document::CallDocView84()
{
    IOleCommandTarget *Target = ClientCommandTarget();
    VARIANT Result;

    if (!Target)
        return;
    VariantInit(&Result);
    if (SUCCEEDED(Target->Exec(&CGID_ShellDocView, 84, 0, nullptr, &Result)))
        VariantClear(&Result);
    Target->Release();
}

void
Document::QueryLoadAmbients()
{
    VARIANT Value;

    if (!m_Site)
        return;
    if (SUCCEEDED(GetAmbient(m_Site, DISPID_AMBIENT_SILENT, &Value)))
        VariantClear(&Value);
    if (SUCCEEDED(GetAmbient(m_Site, DISPID_AMBIENT_OFFLINEIFNOTCONNECTED, &Value)))
        VariantClear(&Value);
}

void
Document::ExecDocView37()
{
    IOleCommandTarget *Target = ClientCommandTarget();
    VARIANT Value;

    if (!Target)
        return;
    V_VT(&Value) = VT_I4;
    V_I4(&Value) = 0;
    Target->Exec(&CGID_ShellDocView, 37, 0, &Value, nullptr);
    Target->Release();
}

void
Document::ProgressTask()
{
    IOleCommandTarget *Target;

    AddRef();
    Target = ClientCommandTarget();
    if (Target)
    {
        SetProgress(Target);
        Target->Release();
    }
    if ((m_UserMode == UserMode::Edit || (m_NavigatedLoad && !m_CommitMoniker)) && m_UIHandler)
    {
        DOCHOSTUIINFO Info = {};

        Info.cbSize = sizeof(Info);
        if (SUCCEEDED(m_UIHandler->GetHostInfo(&Info)))
        {
            CoTaskMemFree(Info.pchHostCss);
            CoTaskMemFree(Info.pchHostNS);
        }
    }
    Release();
}

void
Document::UpdateDoc(DWORD Flags)
{
    if (!m_Update && m_WindowCreated)
        SetTimer(m_View, LNTWEB_UPDATE_TIMER, 100, UpdateTimerProc);
    m_Update |= Flags;
}

void
Document::UpdateTitle()
{
    IOleCommandTarget *Target;

    if (!(m_Update & LNTWEB_UPDATE_TITLE))
        return;
    m_Update &= ~LNTWEB_UPDATE_TITLE;
    Target = ClientCommandTarget();
    if (Target)
    {
        VARIANT Title;

        V_VT(&Title) = VT_BSTR;
        V_BSTR(&Title) = SysAllocString(L"");
        Target->Exec(nullptr, OLECMDID_SETTITLE, OLECMDEXECOPT_DONTPROMPTUSER, &Title, nullptr);
        SysFreeString(V_BSTR(&Title));
        Target->Release();
    }
}

void
Document::OnUpdateTimer()
{
    KillTimer(m_View, LNTWEB_UPDATE_TIMER);
    if (!m_Update)
        return;
    AddRef();
    if (m_Update & LNTWEB_UPDATE_UI)
    {
        IOleCommandTarget *Target;

        if (m_UIHandler)
            m_UIHandler->UpdateUI();
        Target = ClientCommandTarget();
        if (Target)
        {
            Target->Exec(nullptr, OLECMDID_UPDATECOMMANDS, OLECMDEXECOPT_DONTPROMPTUSER, nullptr, nullptr);
            Target->Release();
        }
    }
    UpdateTitle();
    m_Update = 0;
    Release();
}

void
Document::ParseComplete()
{
    IOleCommandTarget *Target = ClientCommandTarget();
    VARIANT Result;

    if (m_UserMode == UserMode::Edit)
        UpdateDoc(LNTWEB_UPDATE_UI);
    if (Target)
    {
        VariantInit(&Result);
        if (SUCCEEDED(Target->Exec(&CGID_Explorer, 69, 0, nullptr, &Result)))
            VariantClear(&Result);
    }
    m_ViewObject.ViewChanged();
    NotifyChanged(1005);
    if (Target)
    {
        VariantInit(&Result);
        if (SUCCEEDED(Target->Exec(&CGID_Explorer, 69, 0, nullptr, &Result)))
            VariantClear(&Result);
        Target->Release();
    }
    if (m_DocObjectService && m_UserMode != UserMode::Edit && !m_Mhtml && !m_RefreshLoad &&
        (m_WebBrowser || m_DownloadState))
    {
        IHTMLWindow2 *Window = nullptr;

        if (SUCCEEDED(get_parentWindow(&Window)) && Window)
        {
            m_DocObjectService->FireNavigateComplete2(Window, 0);
            Window->Release();
        }
    }
}

void
Document::DocObjLoad()
{
    IOleCommandTarget *Target = ClientCommandTarget();

    if (m_UserMode == UserMode::Edit)
        UpdateDoc(LNTWEB_UPDATE_UI);
    if (m_DownloadState)
    {
        if (Target)
        {
            VARIANT Progress;

            V_VT(&Progress) = VT_I4;
            V_I4(&Progress) = 0;
            Target->Exec(nullptr, OLECMDID_SETPROGRESSPOS, OLECMDEXECOPT_DONTPROMPTUSER, &Progress, nullptr);
        }
        SetDownloadState(0);
    }
    if (Target)
    {
        SendHeadCommands(Target);
        Target->Exec(&CGID_MSHTML, IDM_PARSECOMPLETE, 0, nullptr, nullptr);
        Target->Exec(nullptr, OLECMDID_HTTPEQUIV_DONE, 0, nullptr, nullptr);
        Target->Release();
    }
}

void
Document::SendHeadCommands(IOleCommandTarget *Target)
{
    ScriptValue Head;
    size_t Start = 0, End;

    assert(Target);
    if (!Evaluate("(() => { const d = document; if (!d || !d.querySelectorAll) return ''; "
                  "const items = [...d.querySelectorAll('meta[http-equiv]')].map(m => m.getAttribute('http-equiv') + ': ' + "
                  "(m.getAttribute('content') || '')); const t = d.querySelector('title'); "
                  "return (t ? t.textContent : '') + '\\n' + items.join('\\n'); })()", Head) ||
        Head.Type != ScriptValue::Kind::String)
        return;
    End = Head.Text.find('\n');
    std::string Title = Head.Text.substr(0, End);
    if (End == std::string::npos)
        return;
    for (Start = End + 1; Start < Head.Text.size(); Start = End + 1)
    {
        VARIANT Header;

        End = Head.Text.find('\n', Start);
        if (End == std::string::npos)
            End = Head.Text.size();
        V_VT(&Header) = VT_BSTR;
        /* FIXME: the text Windows passes with OLECMDID_HTTPEQUIV is not known; this sends "name: content" */
        V_BSTR(&Header) = ToBstr(Head.Text.substr(Start, End - Start));
        if (V_BSTR(&Header))
            Target->Exec(nullptr, OLECMDID_HTTPEQUIV, 0, &Header, nullptr);
        VariantClear(&Header);
    }
    if (!Title.empty())
    {
        VARIANT Value;

        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = ToBstr(Title);
        if (V_BSTR(&Value))
            Target->Exec(nullptr, OLECMDID_SETTITLE, OLECMDEXECOPT_DONTPROMPTUSER, &Value, nullptr);
        VariantClear(&Value);
    }
}

void
Document::LoadCompleted()
{
    m_ViewObject.ViewChanged();
    SetStatusText(L"Done");
    UpdateTitle();
    if (m_DocObjectService)
    {
        IHTMLWindow2 *Window = nullptr;
        IHTMLElement *Active = nullptr;

        if (m_UserMode != UserMode::Edit && !m_RefreshLoad && SUCCEEDED(get_parentWindow(&Window)) && Window)
        {
            BOOL Error = FALSE;

            if (m_DocObjectService)
            {
                m_DocObjectService->IsErrorUrl(Utf8ToWide(m_Url).c_str(), &Error);
                m_DocObjectService->FireDocumentComplete(Window, 0);
            }
            Window->Release();
        }
        if (SUCCEEDED(static_cast<IHTMLDocument2 *>(this)->get_activeElement(&Active)))
        {
            m_DocObjectService->ActiveElementChanged(Active);
            if (Active)
                Active->Release();
        }
    }
}

STDMETHODIMP
Document::InnerUnknown::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, IID_IUnknown))
    {
        *Object = static_cast<IUnknown *>(this);
        AddRef();
        return S_OK;
    }
    return m_Owner->InnerQueryInterface(Iid, Object);
}

STDMETHODIMP
Document::QueryInterface(REFIID Iid, void **Object)
{
    if (m_Outer)
        return m_Outer->QueryInterface(Iid, Object);
    return InnerQueryInterface(Iid, Object);
}

HRESULT
Document::InnerQueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IHTMLDocument) || IsEqualIID(Iid, IID_IHTMLDocument2))
        *Object = static_cast<IHTMLDocument2 *>(this);
    else if (IsEqualIID(Iid, IID_IHTMLDocument3))
        *Object = static_cast<IHTMLDocument3 *>(this);
    else if (IsEqualIID(Iid, IID_IOleObject))
        *Object = static_cast<IOleObject *>(this);
    else if (IsEqualIID(Iid, IID_IOleDocument))
        *Object = static_cast<IOleDocument *>(this);
    else if (IsEqualIID(Iid, IID_IOleDocumentView))
        *Object = static_cast<IOleDocumentView *>(this);
    else if (IsEqualIID(Iid, IID_IOleWindow) || IsEqualIID(Iid, IID_IOleInPlaceObject) ||
             IsEqualIID(Iid, IID_IOleInPlaceObjectWindowless))
        *Object = static_cast<IOleInPlaceObjectWindowless *>(this);
    else if (IsEqualIID(Iid, IID_IOleInPlaceActiveObject))
        *Object = static_cast<IOleInPlaceActiveObject *>(this);
    else if (IsEqualIID(Iid, IID_IPersist) || IsEqualIID(Iid, IID_IPersistStreamInit))
        *Object = static_cast<IPersistStreamInit *>(this);
    else if (IsEqualIID(Iid, IID_IPersistMoniker))
        *Object = static_cast<IPersistMoniker *>(this);
    else if (IsEqualIID(Iid, IID_IConnectionPointContainer))
        *Object = static_cast<IConnectionPointContainer *>(this);
    else if (IsEqualIID(Iid, IID_IViewObject) || IsEqualIID(Iid, IID_IViewObject2) || IsEqualIID(Iid, IID_IViewObjectEx))
        *Object = static_cast<IViewObjectEx *>(&m_ViewObject);
    else if (IsEqualIID(Iid, IID_IObjectWithSite))
        *Object = static_cast<IObjectWithSite *>(&m_ObjectWithSite);
    else if (IsEqualIID(Iid, IID_IOleControl))
        *Object = static_cast<IOleControl *>(&m_OleControl);
    else if (IsEqualIID(Iid, IID_IOleCommandTarget))
        *Object = static_cast<IOleCommandTarget *>(&m_CommandTarget);
    else if (IsEqualIID(Iid, IID_IServiceProvider))
        *Object = static_cast<IServiceProvider *>(&m_ServiceProvider);
    else if (IsEqualIID(Iid, IID_ICustomDoc))
        *Object = static_cast<ICustomDoc *>(&m_CustomDoc);
    else if (IsEqualIID(Iid, IID_IObjectSafety))
        *Object = static_cast<IObjectSafety *>(&m_ObjectSafety);
    else if (IsEqualIID(Iid, IID_IOleContainer) || IsEqualIID(Iid, IID_IParseDisplayName))
        *Object = static_cast<IOleContainer *>(&m_OleContainer);
    else if (IsEqualIID(Iid, IID_ISupportErrorInfo))
        *Object = static_cast<ISupportErrorInfo *>(&m_SupportErrorInfo);
    else if (IsEqualIID(Iid, IID_IProvideClassInfo) || IsEqualIID(Iid, IID_IProvideClassInfo2) ||
             IsEqualIID(Iid, IID_IProvideMultipleClassInfo))
        *Object = static_cast<IProvideMultipleClassInfo *>(&m_ClassInfo);
    else if (IsEqualIID(Iid, IID_IPersistFile))
        *Object = static_cast<IPersistFile *>(&m_PersistFile);
    else if (IsEqualIID(Iid, IID_IPersistHistory))
        *Object = static_cast<IPersistHistory *>(&m_PersistHistory);
    else if (IsEqualIID(Iid, IID_IMonikerProp))
        *Object = static_cast<IMonikerProp *>(&m_MonikerProp);
    else if (IsEqualIID(Iid, IID_IHlinkTarget))
        *Object = static_cast<IHlinkTarget *>(&m_HlinkTarget);
    else if (IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_IDispatchEx))
        *Object = static_cast<IDispatchEx *>(&m_DispatchEx);
    else if (IsEqualIID(Iid, IID_ITargetContainer))
        *Object = static_cast<ITargetContainer *>(&m_TargetContainer);
    else if (IsEqualIID(Iid, IID_IMarkupServices))
        *Object = static_cast<IMarkupServices *>(&m_MarkupServices);
    else if (IsEqualIID(Iid, IID_IMarkupContainer))
        *Object = static_cast<IMarkupContainer *>(&m_MarkupContainer);
    else if (IsEqualIID(Iid, IID_IDisplayServices))
        *Object = static_cast<IDisplayServices *>(&m_DisplayServices);
    else if (IsEqualIID(Iid, DIID_DispHTMLDocument))
        *Object = static_cast<IHTMLDocument2 *>(this);
    else if (!IsEqualIID(Iid, IID_IEventTarget) || !LegacyDispatchMode(this))
        *Object = m_Bridges.Find(Iid, static_cast<BridgeOwner *>(this), DocumentBridges);
    if (!*Object)
    {
        Trace("document QI miss " + GuidText(Iid));
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

ULONG
Document::InnerRelease()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
    {
        m_Refs = 1;
        delete this;
    }
    return Refs;
}

STDMETHODIMP
Document::GetTypeInfoCount(UINT *Count)
{
    return BridgeTypeInfoCount(Count);
}

STDMETHODIMP
Document::GetTypeInfo(UINT Index, LCID, ITypeInfo **Info)
{
    return BridgeTypeInfo(DIID_DispHTMLDocument, Index, Info);
}

STDMETHODIMP
Document::GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
{
    return NamesForFlags(Names, Count, 0, Ids);
}

HRESULT
Document::NamesForFlags(LPOLESTR *Names, UINT Count, DWORD Flags, DISPID *Ids)
{
    bool Legacy = LegacyDispatchMode(this);
    ScriptValue Own;

    if (SUCCEEDED(m_Typed.Lookup(Legacy ? LegacyDocumentBridges : DocumentBridges, Names, Count, Ids)))
    {
        /* from mode 9 on a script that sets onstorage makes a member of its own: only the host sets the handler */
        bool OwnMember = !Legacy && Ids[0] == DISPID_IHTMLDOCUMENT6_ONSTORAGE;

        if (OwnMember)
            return DynamicIds("document", Names, Count, Ids);
        if (!SelectorHidden(this, m_Typed.Owner(Ids[0]), Flags))
            return S_OK;
        Ids[0] = DISPID_UNKNOWN;
        return DISP_E_UNKNOWNNAME;
    }
    if (Legacy && Names && Ids && Count)
    {
        std::string Name = Quote(WideToUtf8(Names[0]));

        if (!Evaluate("Object.prototype.hasOwnProperty.call(document, " + Name + ") || __lntNamedItem(document, " + Name + ")",
                      Own) ||
            Own.Type != ScriptValue::Kind::Boolean || !Own.Boolean)
        {
            Ids[0] = DISPID_UNKNOWN;
            return DISP_E_UNKNOWNNAME;
        }
    }
    return DynamicIds("document", Names, Count, Ids);
}

STDMETHODIMP
Document::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                 UINT *ArgError)
{
    if (Id == DISPID_READYSTATE && (Flags & DISPATCH_PROPERTYGET))
    {
        if (!Result)
            return E_POINTER;
        V_VT(Result) = VT_I4;
        V_I4(Result) = m_State;
        return S_OK;
    }
    if (Id == DISPID_VALUE && (Flags & DISPATCH_PROPERTYGET) && (!Params || !Params->cArgs))
    {
        HRESULT hr;

        if (!Result)
            return E_POINTER;
        V_VT(Result) = VT_BSTR;
        hr = static_cast<IHTMLDocument2 *>(this)->toString(&V_BSTR(Result));
        if (FAILED(hr))
            V_VT(Result) = VT_EMPTY;
        return hr;
    }
    if (const BridgeEntry *Entry = m_Typed.Owner(Id))
    {
        IUnknown *Typed;

        if (IsEqualIID(*Entry->Iid, IID_IHTMLDocument2))
            Typed = static_cast<IHTMLDocument2 *>(this);
        else if (IsEqualIID(*Entry->Iid, IID_IHTMLDocument3))
            Typed = static_cast<IHTMLDocument3 *>(this);
        else
            Typed = m_Bridges.Find(Entry, static_cast<BridgeOwner *>(this));
        if (!Typed)
            return E_OUTOFMEMORY;
        return BridgeInvoke(Typed, *Entry->Iid, Id, Flags, Params, Result, Exception, ArgError);
    }
    return DynamicInvoke("document", Id, Flags, Params, Result);
}

HRESULT
Document::GetString(const std::string &Code, BSTR *Value)
{
    ScriptValue Found;

    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!Evaluate(Code, Found) || Found.Type == ScriptValue::Kind::Error)
        return E_FAIL;
    *Value = ToBstr(Found.Type == ScriptValue::Kind::String ? Found.Text : std::string());
    return S_OK;
}

STDMETHODIMP
Document::get_Script(IDispatch **Value)
{
    IHTMLWindow2 *Found = nullptr;
    HRESULT hr;

    if (!Value)
        return E_POINTER;
    hr = get_parentWindow(&Found);
    *Value = Found;
    return hr;
}

bool
DetachedWindow(BridgeImplIHTMLWindow2 *Source)
{
    return Source && !static_cast<Window *>(Source)->Owner();
}

HRESULT
DetachedLocation(BridgeImplIHTMLWindow2 *Source, bool Protocol, BSTR *Value)
{
    if (!Source || static_cast<Window *>(Source)->Owner())
        return S_FALSE;
    if (!Value)
        return E_POINTER;
    /* FIXME: only href, protocol and toString answer from the released document's URL; the other members fail */
    std::wstring Url = Utf8ToWide(static_cast<Window *>(Source)->DetachedUrl());
    size_t Colon = Url.find(L':');
    if (Url.empty())
        Url = L"about:blank";
    if (Protocol)
        Url = Colon == std::wstring::npos ? std::wstring(L"about:") : Url.substr(0, Colon + 1);
    *Value = SysAllocString(Url.c_str());
    return *Value ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
Document::get_location(IHTMLLocation **Value)
{
    IHTMLWindow2 *Owner = nullptr;
    HRESULT hr;

    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    hr = get_parentWindow(&Owner);
    if (FAILED(hr))
        return hr;
    if (!Owner)
        return E_UNEXPECTED;
    hr = Owner->get_location(Value);
    Owner->Release();
    return hr;
}

STDMETHODIMP
Document::get_parentWindow(IHTMLWindow2 **Value)
{
    if (!Value)
        return E_POINTER;
    if (m_Window)
    {
        m_Window->AddRef();
    }
    else
    {
        m_Window = new (std::nothrow) Window(this);
        if (!m_Window)
            return E_OUTOFMEMORY;
    }
    *Value = m_Window;
    return S_OK;
}

STDMETHODIMP
Document::get_body(IHTMLElement **Value)
{
    ScriptValue Found;

    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!Evaluate("document.body", Found))
        return E_FAIL;
    return ToElement(Found, Value);
}

STDMETHODIMP
Document::get_documentElement(IHTMLElement **Value)
{
    ScriptValue Found;

    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!Evaluate("document.documentElement", Found))
        return E_FAIL;
    return ToElement(Found, Value);
}

STDMETHODIMP
Document::getElementById(BSTR Id, IHTMLElement **Value)
{
    ScriptValue Found;

    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!Evaluate("document.getElementById(" + Quote(Id ? WideToUtf8(Id) : std::string()) + ")", Found))
        return E_FAIL;
    return ToElement(Found, Value);
}

STDMETHODIMP
Document::get_title(BSTR *Value)
{
    return GetString("document.title", Value);
}

STDMETHODIMP
Document::put_title(BSTR Value)
{
    ScriptValue Found;

    if (!Evaluate("__lntBridge(document, \"IHTMLDocument2\", \"title\", 2, [" + Quote(Value ? WideToUtf8(Value) : std::string()) + "])",
                  Found) ||
        Found.Type == ScriptValue::Kind::Error)
    {
        return E_FAIL;
    }
    return S_OK;
}

STDMETHODIMP
Document::get_URL(BSTR *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = SysAllocString(Utf8ToWide(m_Url).c_str());
    return *Value ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
Document::get_readyState(BSTR *Value)
{
    static const PCWSTR Names[] = { L"uninitialized", L"loading", L"loaded", L"interactive", L"complete" };

    if (!Value)
        return E_POINTER;
    *Value = SysAllocString(Names[m_State]);
    return *Value ? S_OK : E_OUTOFMEMORY;
}

void
Document::Draw(HDC Dc, const RECT &Bounds)
{
    RECT Client = {};
    HDC Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;

    if (m_View)
        GetClientRect(m_View, &Client);
    int Width = Client.right > 0 ? Client.right : 1;
    int Height = Client.bottom > 0 ? Client.bottom : 1;
    Memory = CreateCompatibleDC(Dc);
    Bitmap = Memory ? CreateCompatibleBitmap(Dc, Width, Height) : nullptr;
    if (!Bitmap)
    {
        if (Memory)
            DeleteDC(Memory);
        FillRect(Dc, &Bounds, (HBRUSH)GetStockObject(WHITE_BRUSH));
        return;
    }
    Old = SelectObject(Memory, Bitmap);
    PatBlt(Memory, 0, 0, Width, Height, WHITENESS);
    if (m_View && Client.right > 0 && Client.bottom > 0)
        SendMessageW(m_View, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
    SetStretchBltMode(Dc, COLORONCOLOR);
    StretchBlt(Dc, Bounds.left, Bounds.top, Bounds.right - Bounds.left, Bounds.bottom - Bounds.top, Memory, 0, 0, Width,
               Height, SRCCOPY);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
}

HRESULT
Document::Activate(IOleInPlaceSite *Site, LPCRECT Rect, bool UI)
{
    HRESULT hr;

    if (m_ActiveSite && m_ActiveSite != Site)
        InPlaceDeactivate();
    if (!m_InPlaceActive)
    {
        OLEINPLACEFRAMEINFO Info = { sizeof(Info) };
        IOleInPlaceSiteEx *SiteEx = nullptr;
        IOleCommandTarget *Target;
        RECT Position = {}, Clip = {};
        HWND Parent = nullptr;

        hr = Site->CanInPlaceActivate();
        if (hr != S_OK)
            return FAILED(hr) ? hr : E_FAIL;
        if (FAILED(Site->GetWindowContext(&m_Frame, &m_UIWindow, &Position, &Clip, &Info)))
        {
            m_Frame = nullptr;
            m_UIWindow = nullptr;
        }
        else
        {
            m_FrameInfo = Info;
            if (!Rect)
                m_Rect = Position;
        }
        if (Rect)
            m_Rect = *Rect;
        Site->GetWindow(&Parent);
        m_ActiveSite = Site;
        m_ActiveSite->AddRef();
        LockContainer(true);
        SetParent(m_View, Parent ? Parent : m_Parking);
        SetWindowPos(m_View, HWND_TOP, m_Rect.left, m_Rect.top, m_Rect.right - m_Rect.left, m_Rect.bottom - m_Rect.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (!m_WindowCreated)
        {
            m_WindowCreated = true;
            SetTimer(m_View, LNTWEB_UPDATE_TIMER, 100, UpdateTimerProc);
        }
        m_InPlaceActive = true;
        NotifyInPlace();
        if (SUCCEEDED(Site->QueryInterface(IID_IOleInPlaceSiteEx, (void **)&SiteEx)) && SiteEx)
        {
            BOOL NoRedraw = FALSE;

            hr = SiteEx->OnInPlaceActivateEx(&NoRedraw, 0);
            SiteEx->Release();
        }
        else
        {
            hr = Site->OnInPlaceActivate();
        }
        if (FAILED(hr))
        {
            m_InPlaceActive = false;
            NotifyInPlace();
            ShowWindow(m_View, SW_HIDE);
            SetParent(m_View, m_Parking);
            ReleaseSite();
            return hr;
        }
        Target = ClientCommandTarget();
        if (Target)
        {
            SetStatusText(nullptr);
            SetProgress(Target);
            Target->Release();
        }
        if (!m_RequestUIActivate && SUCCEEDED(Site->QueryInterface(IID_IOleInPlaceSiteEx, (void **)&SiteEx)) && SiteEx)
        {
            SiteEx->RequestUIActivate();
            SiteEx->Release();
        }
        m_WindowActive = true;
    }
    if (UI && !m_UIActive)
    {
        m_Focus = true;
        NotifyFocus();
        UpdateDoc(LNTWEB_UPDATE_UI);
        hr = m_ActiveSite->OnUIActivate();
        if (FAILED(hr))
            return hr;
        if (m_Frame)
            m_Frame->SetActiveObject(static_cast<IOleInPlaceActiveObject *>(this), L"HTML Document");
        if (m_UIHandler)
        {
            hr = m_UIHandler->ShowUI(m_UserMode == UserMode::Edit ? DOCHOSTUITYPE_AUTHOR : DOCHOSTUITYPE_BROWSE,
                                     static_cast<IOleInPlaceActiveObject *>(this),
                                     static_cast<IOleCommandTarget *>(&m_CommandTarget), m_Frame, m_UIWindow);
            if (FAILED(hr))
                m_UIHandler->HideUI();
        }
        if (m_UIWindow)
            m_UIWindow->SetActiveObject(static_cast<IOleInPlaceActiveObject *>(this), L"HTML Document");
        if (m_Frame)
        {
            RECT Borders;

            SetRectEmpty(&Borders);
            m_Frame->SetBorderSpace(&Borders);
        }
        m_UIActive = true;
    }
    return S_OK;
}

void
Document::ReleaseSite()
{
    if (m_Frame)
        m_Frame->Release();
    if (m_UIWindow)
        m_UIWindow->Release();
    if (m_ActiveSite)
        m_ActiveSite->Release();
    m_Frame = nullptr;
    m_UIWindow = nullptr;
    m_ActiveSite = nullptr;
}

STDMETHODIMP
Document::GetDropTarget(IDropTarget **Target)
{
    IDropTarget *Ours, *Host = nullptr;

    if (!Target)
        return E_POINTER;
    *Target = nullptr;
    Ours = new (std::nothrow) DropTarget(this);
    if (!Ours)
        return E_OUTOFMEMORY;
    if (m_UIHandler && m_UIHandler->GetDropTarget(Ours, &Host) == S_OK && Host)
    {
        Ours->Release();
        *Target = Host;
        return S_OK;
    }
    *Target = Ours;
    return S_OK;
}

void
Document::BeginLoad(const std::string &Data, const std::string &Url)
{
    ScriptValue Ignored;

    Trace("load " + std::to_string(Data.size()) + " bytes from " + Url);
    RunHook("__lntUnload()", Ignored);
    ReleasePlugins();
    ReleaseHosts();
    if (m_Node && !m_FrameParent)
    {
        m_Node->Detach();
        m_Node = nullptr;
        if (m_Window)
            m_Window->ResetScriptSite();
    }
    m_Html = DecodeText(Data);
    m_Url = Url;
    m_Pending = true;
    m_Started = true;
    m_Written = false;
    m_EmptyLoad = false;
    SetState(READYSTATE_LOADING);
    PostMessageW(m_Parking, WM_LNTWEB_START, 0, 0);
}

static int
FrameParentMode(IHTMLWindow2 *Parent)
{
    IHTMLDocument2 *ParentDocument = nullptr;
    IHTMLDocument6 *ParentDocument6 = nullptr;
    VARIANT Mode;
    int Result = 0;

    if (!Parent || FAILED(Parent->get_document(&ParentDocument)) || !ParentDocument)
        return 0;
    VariantInit(&Mode);
    if (SUCCEEDED(ParentDocument->QueryInterface(IID_IHTMLDocument6, (void **)&ParentDocument6)) && ParentDocument6)
    {
        if (SUCCEEDED(ParentDocument6->get_documentMode(&Mode)) && SUCCEEDED(VariantChangeType(&Mode, &Mode, 0, VT_I4)))
            Result = V_I4(&Mode);
        ParentDocument6->Release();
    }
    VariantClear(&Mode);
    ParentDocument->Release();
    return Result;
}

void
Document::Start()
{
    int ParentMode;

    if (!m_Pending)
        return;
    ParentMode = FrameParentMode(m_FrameParent);
    if (!m_Pending)
        return;
    m_Pending = false;
    m_Info.InPlaceActive = m_InPlaceActive;
    m_Info.DesignMode = m_UserMode == UserMode::Edit;
    m_Info.ParentMode = ParentMode;
    m_Info.WindowName = m_FrameName;
    if (!LoadView(m_View, m_Html, m_Url, true, m_Info))
    {
        SetState(READYSTATE_INTERACTIVE);
        SetState(READYSTATE_COMPLETE);
    }
}

HRESULT
Document::SetBlankMoniker()
{
    IMoniker *Blank = nullptr;
    HRESULT hr = CreateURLMoniker(nullptr, L"about:blank", &Blank);
    if (FAILED(hr))
        return hr;
    SetMoniker(Blank);
    Blank->Release();
    LockContainer(true);
    return S_OK;
}

void
Document::LockContainer(bool Lock)
{
    IOleContainer *Container = nullptr;

    if (!m_Site || m_ContainerLocked == Lock)
        return;
    if (FAILED(m_Site->GetContainer(&Container)) || !Container)
        return;
    Container->LockContainer(Lock);
    Container->Release();
    m_ContainerLocked = Lock;
}

void
Document::TakeClientSite(IBindCtx *Bind)
{
    IUnknown *Param = nullptr;
    IOleClientSite *Site = nullptr;

    if (!Bind)
        return;
    if (SUCCEEDED(Bind->GetObjectParam((LPOLESTR)SZ_HTML_CLIENTSITE_OBJECTPARAM, &Param)) && Param)
    {
        if (SUCCEEDED(Param->QueryInterface(IID_IOleClientSite, (void **)&Site)) && Site)
        {
            SetClientSite(Site);
            Site->Release();
        }
        Param->Release();
    }
}

HRESULT
Document::LoadMoniker(IMoniker *Moniker, LPBC Bind)
{
    IBindCtx *Context = Bind;
    IBindStatusCallback *Previous = nullptr;
    LoadCallback *Callback;
    LPOLESTR Name = nullptr;
    IStream *Stream = nullptr;
    HRESULT hr;

    assert(Moniker);
    if (Context)
        Context->AddRef();
    else if (FAILED(hr = CreateBindCtx(0, &Context)))
        return hr;
    hr = Moniker->GetDisplayName(Context, nullptr, &Name);
    if (FAILED(hr))
    {
        Trace("moniker GetDisplayName failed");
        Context->Release();
        return hr;
    }
    std::string Url = WideToUtf8(Name);
    StopLoading();
    m_Tentative = m_BindMode == BindMode::Navigated && !IsWebAddress(Name);
    m_KeptInfo = m_Tentative ? m_Info : DocumentInfo();
    m_Info = DocumentInfo();
    m_Info.MimeName = MimeDisplayName(L"text/html");
    m_Info.Referrer = std::move(m_NextReferrer);
    m_NextReferrer.clear();
    m_Info.NavigationType = m_NextNavigationType;
    m_NextNavigationType = 0;
    if (m_BindMode == BindMode::Navigated)
    {
        m_Update &= ~LNTWEB_UPDATE_UI;
        m_StreamLoad = false;
        DropNavigation();
        Moniker->AddRef();
        m_CommitMoniker = Moniker;
        m_CommitUrl = Url;
        if (!m_Tentative)
            m_State = READYSTATE_UNINITIALIZED;
    }
    else
    {
        if (m_BindMode == BindMode::Refresh)
        {
            m_State = READYSTATE_UNINITIALIZED;
            ExecDocView37();
        }
        PrepareForBinding(Moniker, Url);
        if (m_BindMode == BindMode::Load)
        {
            CallDocView84();
            QueryPendingUrl();
        }
    }
    m_NavigatedLoad = m_BindMode != BindMode::Load;
    if (m_BindMode != BindMode::Navigated)
        m_HistoryLoad = false;
    m_RefreshLoad = m_BindMode == BindMode::Refresh;
    if (m_BindMode != BindMode::Load && !m_AddressUrl.empty())
    {
        Url = m_AddressUrl;
        if (m_CommitMoniker)
            m_CommitUrl = Url;
        else
            m_Url = Url;
    }
    m_AddressUrl.clear();
    if (!m_Tentative)
    {
        SetState(READYSTATE_LOADING);
        LockContainer(true);
        QueueDownload(Name, true);
    }
    Callback = new (std::nothrow) LoadCallback(this, Url);
    if (!Callback)
    {
        CoTaskMemFree(Name);
        Context->Release();
        return E_OUTOFMEMORY;
    }
    hr = RegisterBindStatusCallback(Context, Callback, &Previous, 0);
    if (SUCCEEDED(hr))
    {
        Callback->Chain(Previous);
        if (Previous)
            Previous->Release();
    }
    if (m_NextPost)
    {
        Callback->SetPost(std::move(m_NextBody), std::move(m_NextContentType));
        m_NextPost = false;
    }
    m_Loading = Callback;
    Callback->AddRef();
    hr = Moniker->BindToStorage(Context, nullptr, IID_IStream, (void **)&Stream);
    if (SUCCEEDED(hr) && Stream)
    {
        if (m_Loading == Callback && !Callback->Started())
        {
            std::string Data = ReadStream(Stream);

            Callback->Abort();
            LoadFinished(Callback, S_OK, Data, Url);
        }
        Stream->Release();
    }
    else if (FAILED(hr))
    {
        Trace("BindToStorage of " + Url + " failed: " + std::to_string(hr));
        if (m_Loading == Callback)
        {
            hr = URLOpenBlockingStreamW(nullptr, Name, &Stream, 0, nullptr);
            if (SUCCEEDED(hr))
            {
                std::string Data = ReadStream(Stream);

                Stream->Release();
                Callback->Abort();
                LoadFinished(Callback, S_OK, Data, Url);
            }
            else
            {
                StopLoading();
            }
        }
    }
    else
    {
        hr = S_OK;
    }
    RevokeBindStatusCallback(Context, Callback);
    Callback->Release();
    CoTaskMemFree(Name);
    Context->Release();
    return FAILED(hr) ? hr : S_OK;
}

STDMETHODIMP
Document::GetCurMoniker(IMoniker **Moniker)
{
    if (!Moniker)
        return E_POINTER;
    if (!m_Moniker)
        return E_UNEXPECTED;
    m_Moniker->AddRef();
    *Moniker = m_Moniker;
    return S_OK;
}

void
Document::SetState(READYSTATE State)
{
    if (State == m_State)
        return;
    Trace("ready state " + std::to_string((int)State) + " for " + m_Url);
    AddRef();
    if (State == READYSTATE_COMPLETE && m_State < READYSTATE_INTERACTIVE && !m_Written)
        SetState(READYSTATE_INTERACTIVE);
    if (State == READYSTATE_INTERACTIVE && m_State < READYSTATE_INTERACTIVE)
        ParseComplete();
    else if (State == READYSTATE_COMPLETE && m_State == READYSTATE_INTERACTIVE)
        DocObjLoad();
    m_State = State;
    if (State == READYSTATE_INTERACTIVE && m_ScriptHost)
        m_ScriptHost->ConnectScripts();
    if (State == READYSTATE_INTERACTIVE || State == READYSTATE_COMPLETE)
    {
        ScriptValue Ignored;

        RunHook(State == READYSTATE_INTERACTIVE ? "__lntTiming('interactive')" : "__lntTiming('complete')", Ignored);
    }
    if (State != READYSTATE_INTERACTIVE || !m_EmptyLoad)
    {
        Raise([this]() {
            m_DispatchPoint.Fire(DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE, nullptr);
            FireEvent(m_EventsPoint, m_Events2Point, DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE, "readystatechange");
        });
    }
    const char *Hook = State == READYSTATE_LOADING ? "__lntDocumentState('loading')"
                     : State == READYSTATE_INTERACTIVE ? "__lntDocumentState('interactive')"
                     : State == READYSTATE_COMPLETE ? "__lntDocumentState('complete')" : nullptr;
    ScriptValue Fired;

    /* a frame document hears its readystatechange before its frame element does */
    if (Hook && m_FrameParent)
        RunHook(Hook, Fired);
    NotifyChanged(DISPID_READYSTATE);
    if (State == READYSTATE_COMPLETE)
    {
        if (m_PendingScroll >= 0)
            PostMessageW(m_Parking, WM_LNTWEB_SCROLLTO, (WPARAM)m_PendingScroll, 0);
        LoadCompleted();
        Raise([this]() {
            if (m_Window)
                m_Window->FireLoad();
        });
    }
    if (Hook && !m_FrameParent)
        RunHook(Hook, Fired);
    Release();
}

void
Document::ScriptFailed(const ScriptError &Error)
{
    IOleCommandTarget *Target = nullptr;
    VARIANT In, Out;
    HRESULT hr;

    AddRef();
    Trace("script error: " + Error.Message + " at " + Error.Source + ":" + std::to_string(Error.Line));
    if (m_Window)
        m_Window->FireError(Error.Message, Error.Source == "<host>" ? std::wstring() : Utf8ToWide(m_Url), Error.Line);
    if (m_Site && SUCCEEDED(m_Site->QueryInterface(IID_IOleCommandTarget, (void **)&Target)) && Target)
    {
        VariantInit(&In);
        VariantInit(&Out);
        V_VT(&In) = VT_UNKNOWN;
        V_UNKNOWN(&In) = static_cast<IHTMLDocument2 *>(this);
        hr = Target->Exec(&CGID_DocHostCommandHandler, OLECMDID_SHOWSCRIPTERROR, OLECMDEXECOPT_DODEFAULT, &In, &Out);
        if (FAILED(hr))
            Trace("the host did not handle the script error: " + std::to_string(hr));
        VariantClear(&Out);
        Target->Release();
    }
    Release();
}

void
Document::StateChanged(const std::string &State)
{
    if (State == "title")
    {
        if (!m_HistoryLoad)
            NotifyChanged(DISPID_IHTMLDOCUMENT2_TITLE);
    }
    else if (State == "written")
        PostMessageW(m_Parking, WM_LNTWEB_WRITTEN, 0, 0);
    else if (State == "loading")
    {
        m_Written = true;
        SetState(READYSTATE_LOADING);
    }
    else if (State == "interactive" && m_State < READYSTATE_INTERACTIVE)
        SetState(READYSTATE_INTERACTIVE);
    else if (State == "complete")
        SetState(READYSTATE_COMPLETE);
    else if ((State == "loadfires" || State == "loadfired") && m_FrameParent)
    {
        IFrameAddress *Parent = nullptr;

        if (m_Site && SUCCEEDED(m_Site->QueryInterface(IID_IFrameAddress, (void **)&Parent)))
        {
            Parent->LoadFires(State == "loadfired");
            Parent->Release();
        }
    }
    else if (State == "designmode")
        PostMessageW(m_Parking, WM_LNTWEB_DESIGNMODE, 0, 0);
    else if (State == "reload")
        Refresh(0, nullptr, nullptr, false);
    else if (State == "started" && m_FrameParent && m_State == READYSTATE_LOADING)
        NotifyChanged(DISPID_READYSTATE);
}

HRESULT
Document::SetupEditMode()
{
    IOleCommandTarget *Target;
    IMoniker *Moniker = nullptr;
    HRESULT hr;

    if (m_UserMode == UserMode::Edit)
        return S_OK;
    m_UserMode = UserMode::Edit;
    if (m_Moniker)
    {
        CLSID Clsid = IID_NULL;

        /* TODO: save the edited document through the moniker class before it is reloaded */
        m_Moniker->GetClassID(&Clsid);
    }
    if (m_Frame)
        m_Frame->SetStatusText(nullptr);
    m_State = READYSTATE_UNINITIALIZED;
    Target = ClientCommandTarget();
    if (Target)
    {
        VARIANT Value;

        V_VT(&Value) = VT_I4;
        V_I4(&Value) = 0;
        Target->Exec(&CGID_ShellDocView, 37, 0, &Value, nullptr);
        Target->Release();
    }
    if (m_UIHandler)
    {
        DOCHOSTUIINFO Info = {};

        Info.cbSize = sizeof(Info);
        if (SUCCEEDED(m_UIHandler->GetHostInfo(&Info)))
        {
            CoTaskMemFree(Info.pchHostCss);
            CoTaskMemFree(Info.pchHostNS);
        }
    }
    if (m_Moniker)
    {
        Moniker = m_Moniker;
        Moniker->AddRef();
    }
    else if (FAILED(hr = CreateURLMoniker(nullptr, L"about:blank", &Moniker)))
    {
        return hr;
    }
    assert(Moniker);
    m_NextNavigationType = 1;
    hr = LoadMoniker(Moniker, nullptr);
    Moniker->Release();
    if (FAILED(hr))
        return hr;
    UpdateDoc(LNTWEB_UPDATE_UI);
    if (m_UIActive)
    {
        RECT Borders;

        if (m_UIWindow)
            m_UIWindow->SetActiveObject(nullptr, nullptr);
        if (m_UIHandler)
        {
            m_UIHandler->HideUI();
            m_UIHandler->ShowUI(DOCHOSTUITYPE_AUTHOR, static_cast<IOleInPlaceActiveObject *>(this),
                                static_cast<IOleCommandTarget *>(&m_CommandTarget), m_Frame, m_UIWindow);
        }
        if (m_UIWindow)
            m_UIWindow->SetActiveObject(static_cast<IOleInPlaceActiveObject *>(this), L"HTML Document");
        SetRectEmpty(&Borders);
        if (m_Frame)
            m_Frame->SetBorderSpace(&Borders);
    }
    return S_OK;
}

HRESULT
Document::EnterDesignMode()
{
    HRESULT hr;

    AddRef();
    if (m_UserMode != UserMode::Edit)
    {
        NotifyChanged(1005);
        if (m_DocObjectService)
        {
            IHTMLElement *Active = nullptr;

            if (SUCCEEDED(static_cast<IHTMLDocument2 *>(this)->get_activeElement(&Active)))
            {
                m_DocObjectService->ActiveElementChanged(Active);
                if (Active)
                    Active->Release();
            }
        }
    }
    if (m_StreamLoad)
    {
        /* FIXME: a document loaded from a stream switches in place; whether Windows reloads it is unverified */
        m_UserMode = UserMode::Edit;
        UpdateDoc(LNTWEB_UPDATE_UI);
        hr = S_OK;
    }
    else
    {
        hr = SetupEditMode();
    }
    if (SUCCEEDED(hr))
        NotifyChanged(DISPID_IHTMLDOCUMENT2_DESIGNMODE);
    Release();
    return hr;
}

STDMETHODIMP
Document::put_designMode(BSTR Value)
{
    HRESULT hr;

    if (!Value || _wcsicmp(Value, L"on"))
        return BridgeImplIHTMLDocument2::put_designMode(Value);
    if (!m_StreamLoad)
        return EnterDesignMode();
    hr = BridgeImplIHTMLDocument2::put_designMode(Value);
    if (FAILED(hr))
        return hr;
    return EnterDesignMode();
}

IDispatch *
Document::External()
{
    IDispatch *Found = nullptr;

    if (!m_UIHandler || FAILED(m_UIHandler->GetExternal(&Found)))
        return nullptr;
    return Found;
}

static void
SendStorageEvent(IHTMLWindow2 *Window, IHTMLWindow2 *Origin, const std::wstring &Code, bool Top, int Depth)
{
    IHTMLFramesCollection2 *Frames = nullptr;
    LONG Count = 0;

    if (Depth > 32)
        return;
    if (SUCCEEDED(Window->get_frames(&Frames)) && Frames)
    {
        if (FAILED(Frames->get_length(&Count)))
            Count = 0;
        for (LONG Index = 0; Index < Count; Index++)
        {
            VARIANT Which, Item;
            IHTMLWindow2 *Child = nullptr;

            V_VT(&Which) = VT_I4;
            V_I4(&Which) = Index;
            VariantInit(&Item);
            if (SUCCEEDED(Frames->item(&Which, &Item)) && (V_VT(&Item) == VT_DISPATCH || V_VT(&Item) == VT_UNKNOWN) &&
                V_UNKNOWN(&Item) && SUCCEEDED(V_UNKNOWN(&Item)->QueryInterface(IID_IHTMLWindow2, (void **)&Child)) && Child)
            {
                if (!SameObject(Child, Window))
                    SendStorageEvent(Child, Origin, Code, false, Depth + 1);
                Child->Release();
            }
            VariantClear(&Item);
        }
        Frames->Release();
    }
    if (!SameObject(Window, Origin))
    {
        BSTR Script = SysAllocString((Code + (Top ? L"true)" : L"false)")).c_str());
        BSTR Language = SysAllocString(L"JScript");
        VARIANT Ignored;

        VariantInit(&Ignored);
        if (Script && Language)
            Window->execScript(Script, Language, &Ignored);
        VariantClear(&Ignored);
        SysFreeString(Language);
        SysFreeString(Script);
    }
}

void
Document::BroadcastStorage(const std::string &Code)
{
    IHTMLWindow2 *Self = nullptr, *Top = nullptr;

    if (FAILED(get_parentWindow(&Self)) || !Self)
        return;
    if (FAILED(Self->get_top(&Top)) || !Top)
    {
        Top = Self;
        Top->AddRef();
    }
    SendStorageEvent(Top, Self, Utf8ToWide(Code), true, 0);
    Top->Release();
    Self->Release();
}

HRESULT
Document::XmlDocument(const std::string &Text, IDispatch **Result)
{
    const DWORD Safety = INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA |
                         INTERFACE_USES_SECURITY_MANAGER;
    IXMLDOMDocument *Xml = nullptr;
    IObjectSafety *Options = nullptr;
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    BSTR Source;
    HRESULT hr;

    assert(Result);
    *Result = nullptr;
    hr = CoCreateInstance(CLSID_XmlDocument, nullptr, CLSCTX_INPROC_SERVER, IID_IXMLDOMDocument, (void **)&Xml);
    if (FAILED(hr))
    {
        Trace("responseXML: no DOMDocument " + std::to_string(hr));
        return hr;
    }
    Source = ToBstr(Text);
    if (Source)
    {
        if (FAILED(Xml->loadXML(Source, &Loaded)) || Loaded != VARIANT_TRUE)
            Trace("responseXML: response is not XML");
        SysFreeString(Source);
    }
    if (SUCCEEDED(Xml->QueryInterface(IID_IObjectSafety, (void **)&Options)))
    {
        Options->SetInterfaceSafetyOptions(IID_NULL, Safety, Safety);
        Options->Release();
    }
    *Result = Xml;
    return S_OK;
}

/* scheme and authority of a URL, as the same-origin policy compares them: a URL without an authority is its scheme */
static std::string
OriginOf(const std::string &Url)
{
    size_t Scheme = Url.find("://");
    size_t End;

    if (!_strnicmp(Url.c_str(), "file:", 5))
    {
        size_t Host = Url.find_first_not_of("/\\", 5);

        if (Host == std::string::npos || (Host + 1 < Url.size() && (Url[Host + 1] == ':' || Url[Host + 1] == '|')))
            return "file:";
        return "file://" + Url.substr(Host, Url.find_first_of("/\\?#", Host) - Host);
    }
    if (Scheme == std::string::npos)
        return Url.substr(0, Url.find(':'));
    End = Url.find_first_of("/?#", Scheme + 3);
    return Url.substr(0, End);
}

/* the document whose URL gives the origin: the about: page of a frame has the origin of its parent; none for an about: page alone */
Document *
Document::OriginHolder(Document *Page)
{
    while (Page && !_strnicmp(Page->m_Url.c_str(), "about", 5))
    {
        /* the document lends its parent window here: it is read and not released */
        IHTMLWindow2 *Parent = Page->FrameParent();
        Document *Ancestor = Parent ? static_cast<Window *>(Parent)->Owner() : nullptr;

        Page = Ancestor == Page ? nullptr : Ancestor;
    }
    return Page;
}

bool
Document::OtherOrigin(Document *Other)
{
    Document *Asking = OriginHolder(this), *Asked = OriginHolder(Other);

    if (!Asked || Asking == Asked)
        return false;
    return !Asking || _stricmp(OriginOf(Asked->m_Url).c_str(), OriginOf(Asking->m_Url).c_str()) != 0;
}

/* A window of another origin gives only these members, as Windows 11 does */
Document *
Document::PartOwner(IDispatch *Target, bool &OfLocation)
{
    IHTMLWindow2 *AsWindow = nullptr;
    IHTMLLocation *Location = nullptr;
    BridgeImplIHTMLWindow2 *Source = nullptr;
    Document *Owner = nullptr;

    OfLocation = false;
    if (SUCCEEDED(Target->QueryInterface(IID_LntWebWindow, (void **)&AsWindow)) && AsWindow)
        Owner = static_cast<Window *>(AsWindow)->Owner();
    else if (SUCCEEDED(Target->QueryInterface(IID_LntWebLocation, (void **)&Location)) && Location &&
             (Source = static_cast<LocationProxy *>(Location)->Source()))
    {
        Owner = static_cast<Window *>(Source)->Owner();
        OfLocation = true;
    }
    if (AsWindow)
        AsWindow->Release();
    if (Location)
        Location->Release();
    return Owner;
}

bool
Document::CrossOriginRefused(IDispatch *Target, const ExternalCall &Call)
{
    static const char * const Allowed[] = { "window", "self", "location", "close", "closed", "focus", "blur", "frames",
                                            "length", "top", "parent", "opener", "postMessage" };
    bool OfLocation;
    Document *Owner = PartOwner(Target, OfLocation);

    if (!Owner || Owner == this || !OtherOrigin(Owner))
        return false;
    if (OfLocation)
        return Call.Operation != ExternalOperation::Put && Call.Name != "replace";
    return std::none_of(std::begin(Allowed), std::end(Allowed),
                        [&Call](const char *Member) { return !_stricmp(Call.Name.c_str(), Member); });
}

static bool
IsPagePart(IUnknown *Target)
{
    IUnknown *Part = nullptr;
    bool Found = SUCCEEDED(Target->QueryInterface(IID_IHTMLWindow2, (void **)&Part)) ||
                 SUCCEEDED(Target->QueryInterface(IID_IHTMLDocument2, (void **)&Part)) ||
                 SUCCEEDED(Target->QueryInterface(IID_IHTMLDOMNode, (void **)&Part));

    if (Part)
        Part->Release();
    return Found;
}

/* The name that an object of another document gives itself there; undefined for an object that is of no document of ours */
static ScriptValue
ForeignClassName(IDispatch *Target)
{
    IHTMLDocument2 *Page = nullptr;
    IHTMLWindow2 *Parent = nullptr, *Found = nullptr;
    IUnknown *Object = nullptr;
    Document *Owner = nullptr;
    std::string Code;
    ScriptValue Name;

    if (SUCCEEDED(Target->QueryInterface(IID_LntWebObject, (void **)&Object)) && Object)
    {
        ScriptObject *Script = reinterpret_cast<ScriptObject *>(static_cast<IDispatch *>(Object));

        Owner = Script->Owner();
        Code = "__lntClassName(__lntDeref(" + NumberLiteral(Script->Handle()) + "))";
    }
    else if (SUCCEEDED(Target->QueryInterface(IID_LntWebWindow, (void **)&Found)) && Found)
    {
        Owner = static_cast<Window *>(Found)->Owner();
        Code = "__lntClassName(globalThis)";
    }
    else if (SUCCEEDED(Target->QueryInterface(IID_IHTMLDocument2, (void **)&Page)) && Page &&
             SUCCEEDED(Page->get_parentWindow(&Parent)) && Parent &&
             SUCCEEDED(Parent->QueryInterface(IID_LntWebWindow, (void **)&Found)) && Found)
    {
        Owner = static_cast<Window *>(Found)->Owner();
        Code = "__lntClassName(document)";
    }
    if (Owner && (!Owner->Evaluate(Code, Name) || Name.Type != ScriptValue::Kind::String))
        Name = ScriptValue();
    if (Object)
        Object->Release();
    if (Found)
        Found->Release();
    if (Parent)
        Parent->Release();
    if (Page)
        Page->Release();
    return Name;
}

void
Document::External(ExternalCall &Call)
{
    IUnknown *Object = nullptr;
    IDispatch *Target = nullptr;
    DISPID Id = DISPID_UNKNOWN;
    bool Refused = false;
    HRESULT hr;

    AddRef();
    if (Call.Operation == ExternalOperation::Release)
    {
        ReleaseHost(Call.Target);
        Call.Result = ScriptValue();
        goto Done;
    }
    if (Call.Operation == ExternalOperation::Sink)
    {
        VARIANT Event;
        DISPID Id;

        bool Cancel = false;

        VariantInit(&Event);
        Call.Result = ScriptValue();
        if (!Call.Arguments.empty())
            ToVariant(Call.Arguments[0], &Event);
        if (Call.Target == 0)
        {
            if (SUCCEEDED(BridgeEventId(DIID_HTMLDocumentEvents, Call.Name, &Id)))
            {
                Cancel = m_EventsPoint.Fire(Id, nullptr);
                if (Call.Name != "readystatechange")
                    Cancel = m_DispatchPoint.Fire(Id, nullptr) || Cancel;
            }
            if (V_VT(&Event) == VT_DISPATCH && SUCCEEDED(BridgeEventId(DIID_HTMLDocumentEvents2, Call.Name, &Id)))
                Cancel = m_Events2Point.Fire(Id, V_DISPATCH(&Event)) || Cancel;
        }
        else
        {
            ScriptObject *Found = nullptr;

            AcquireSRWLockExclusive(&m_HostLock);
            auto It = m_Objects.find(Call.Target);
            if (It != m_Objects.end() && It->second->TryAddRef())
                Found = It->second;
            ReleaseSRWLockExclusive(&m_HostLock);
            if (Found)
            {
                Cancel = Found->FireSinks(Call.Name, V_VT(&Event) == VT_DISPATCH ? V_DISPATCH(&Event) : nullptr);
                Found->Release();
            }
        }
        if (Cancel)
        {
            Call.Result.Type = ScriptValue::Kind::Boolean;
            Call.Result.Boolean = false;
        }
        VariantClear(&Event);
        goto Done;
    }
    if (Call.Operation == ExternalOperation::ForeignScript)
    {
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Null;
        if (!Call.Arguments.empty() && Call.Arguments[0].Type == ScriptValue::Kind::String)
        {
            if (!m_ScriptHost)
                m_ScriptHost.reset(new (std::nothrow) ScriptHost(this));
            if (m_ScriptHost)
            {
                ULONG Line = Call.Arguments.size() > 1 && Call.Arguments[1].Type == ScriptValue::Kind::Number
                    ? (ULONG)Call.Arguments[1].Number : 0;
                if (Call.Arguments.size() > 2 && Call.Arguments[2].Type == ScriptValue::Kind::Boolean && Call.Arguments[2].Boolean)
                    m_ScriptHost->RunHandler(Utf8ToWide(Call.Name), Utf8ToWide(Call.Arguments[0].Text));
                else
                    m_ScriptHost->RunScriptElement(Utf8ToWide(Call.Name), Utf8ToWide(Call.Arguments[0].Text), Line);
            }
        }
        goto Done;
    }
    if (Call.Operation == ExternalOperation::ForeignGlobal)
    {
        InvokeForeignGlobal(Call);
        goto Done;
    }
    if (Call.Operation == ExternalOperation::StorageEvent)
    {
        BroadcastStorage(Call.Name);
        Call.Result = ScriptValue();
        goto Done;
    }
    if (Call.Operation == ExternalOperation::ParentWindow)
    {
        /* the window of the frame's parent, or of the top page: none when this document is not a frame */
        IHTMLWindow2 *Window = FrameParent(), *Top = nullptr;

        Call.Result = ScriptValue();
        if (Call.Name == "base")
        {
            Document *Owner = Window ? static_cast<lntweb::Window *>(Window)->Owner() : nullptr;

            if (Owner && Owner != this && !Owner->Evaluate("document.baseURI", Call.Result))
                Call.Result = ScriptValue();
            goto Done;
        }
        if (Window && Call.Name == "top")
        {
            Window = SUCCEEDED(FrameParent()->get_top(&Top)) && Top ? Top : FrameParent();
        }
        Call.Result.Type = Window ? ScriptValue::Kind::Host : ScriptValue::Kind::Null;
        if (Window)
            Call.Result.Number = RegisterHost(Window);
        if (Top)
            Top->Release();
        goto Done;
    }
    if (Call.Operation == ExternalOperation::ActiveX)
    {
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Null;
        if (SUCCEEDED(CreateActiveX(Call.Name, &Target)))
        {
            Call.Result.Type = ScriptValue::Kind::Host;
            Call.Result.Number = RegisterHost(Target);
        }
        goto Done;
    }
    if (Call.Operation >= ExternalOperation::Plugin && Call.Operation != ExternalOperation::ClassName)
    {
        PluginCall(Call);
        goto Done;
    }
    if (Call.Operation == ExternalOperation::WindowClosing)
    {
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Boolean;
        Call.Result.Boolean = NotifyWindowClosing();
        goto Done;
    }
    if (Call.Operation == ExternalOperation::XmlDocument)
    {
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Null;
        if (SUCCEEDED(XmlDocument(Call.Name, &Target)))
        {
            Call.Result.Type = ScriptValue::Kind::Number;
            Call.Result.Number = RegisterHost(Target);
        }
        goto Done;
    }
    if (Call.Operation == ExternalOperation::Object)
    {
        Target = External();
        Call.Result = ScriptValue();
        Call.Result.Type = Target ? ScriptValue::Kind::Host : ScriptValue::Kind::Null;
        if (Target)
            Call.Result.Number = RegisterHost(Target);
        goto Done;
    }
    if (Call.Target == 0)
    {
        Target = External();
        if (!Target)
        {
            Trace("external." + Call.Name + ": host gives no external object");
            goto Done;
        }
    }
    else
    {
        Object = FindHost(Call.Target);
        if (!Object)
        {
            Call.Result.Text = "host object is gone";
            goto Done;
        }
        if (Call.Operation == ExternalOperation::Next)
        {
            NextItem(Object, Call);
            goto Done;
        }
        if (FAILED(Object->QueryInterface(IID_IDispatch, (void **)&Target)) || !Target)
        {
            Call.Result.Text = "host object is not scriptable";
            goto Done;
        }
    }
    if (Call.Operation == ExternalOperation::Enumerate)
    {
        Enumerate(Target, Call);
        goto Done;
    }
    if (Call.Operation == ExternalOperation::ClassName)
    {
        Call.Result = ForeignClassName(Target);
        goto Done;
    }
    if (Call.Name.empty())
    {
        Id = DISPID_VALUE;
        hr = S_OK;
    }
    else
    {
        std::wstring Name = Utf8ToWide(Call.Name);
        LPOLESTR Names[1] = { &Name[0] };
        IDispatchEx *Ex = nullptr;

        if (SUCCEEDED(Target->QueryInterface(IID_IDispatchEx, (void **)&Ex)) && Ex)
        {
            BSTR Text = SysAllocString(Name.c_str());
            DWORD Ensure = 0;

            /* a put on a window, a document or a node of another document may make a new member of it, as a page may in IE */
            Refused = Call.Operation == ExternalOperation::Put && CrossOriginRefused(Target, Call);
            if (Call.Operation == ExternalOperation::Put && !Refused && IsPagePart(Target))
                Ensure = fdexNameEnsure;
            hr = Text ? Ex->GetDispID(Text, fdexNameCaseSensitive | Ensure, &Id) : E_OUTOFMEMORY;
            SysFreeString(Text);
            Ex->Release();
        }
        else
            hr = Target->GetIDsOfNames(IID_NULL, Names, 1, LOCALE_USER_DEFAULT, &Id);
    }
    Refused = Refused || (SUCCEEDED(hr) && CrossOriginRefused(Target, Call));
    if (Call.Operation == ExternalOperation::Describe && Call.Name.empty())
    {
        /* a window, a document or a node is never called */
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Boolean;
        Call.Result.Boolean = IsPagePart(Target);
        goto Done;
    }
    if (Call.Operation == ExternalOperation::Describe)
    {
        Call.Result.Type = ScriptValue::Kind::Number;
        /* a member that the policy refuses is read as a plain value, and that read is refused */
        Call.Result.Number = FAILED(hr) ? 0 : Refused ? 2 : DescribeMember(Target, Id);
        Trace("external describe " + Call.Name + " -> " + NumberLiteral(Call.Result.Number));
        goto Done;
    }
    if (FAILED(hr) && !Refused)
    {
        Trace("external." + Call.Name + ": unknown name");
        Call.Result.Text = "Object doesn't support property or method '" + Call.Name + "'";
        goto Done;
    }
    if (Refused)
    {
        Trace("external." + Call.Name + ": refused, the window is of another origin");
        Call.Result = ScriptValue();
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = "Permission denied";
        Call.Result.Number = static_cast<double>(static_cast<int>(0x800A0046u));
    }
    else
    {
        bool OfLocation;
        Document *Owner = PartOwner(Target, OfLocation);
        ForeignCall Scope(Owner && Owner != this && OtherOrigin(Owner) ? Owner : nullptr);

        if (Call.Operation == ExternalOperation::CallThis || Call.Operation == ExternalOperation::CallEx)
            InvokeThis(Target, Id, Call);
        else
            InvokeMember(Target, Id, Call);
    }

Done:
    if (Target)
        Target->Release();
    if (Object)
        Object->Release();
    Release();
}

static void
ScanMember(ITypeInfo *Info, DISPID Id, bool &Found, bool &Getter, bool &Callable, int Depth)
{
    TYPEATTR *Attributes = nullptr;

    if (Depth > 4 || FAILED(Info->GetTypeAttr(&Attributes)) || !Attributes)
        return;
    if (Attributes->typekind == TKIND_COCLASS)
    {
        for (UINT Index = 0; Index < Attributes->cImplTypes; Index++)
        {
            INT Flags = 0;
            HREFTYPE Reference;
            ITypeInfo *Implemented = nullptr;

            if (FAILED(Info->GetImplTypeFlags(Index, &Flags)) || (Flags & IMPLTYPEFLAG_FSOURCE))
                continue;
            if (SUCCEEDED(Info->GetRefTypeOfImplType(Index, &Reference)) &&
                SUCCEEDED(Info->GetRefTypeInfo(Reference, &Implemented)) && Implemented)
            {
                ScanMember(Implemented, Id, Found, Getter, Callable, Depth + 1);
                Implemented->Release();
            }
        }
        Info->ReleaseTypeAttr(Attributes);
        return;
    }
    for (UINT Index = 0; Index < Attributes->cFuncs; Index++)
    {
        FUNCDESC *Function = nullptr;
        UINT Parameters = 0;

        if (FAILED(Info->GetFuncDesc(Index, &Function)) || !Function)
            continue;
        if (Function->memid == Id)
        {
            Found = true;
            for (SHORT Parameter = 0; Parameter < Function->cParams; Parameter++)
            {
                if (!(Function->lprgelemdescParam[Parameter].paramdesc.wParamFlags & PARAMFLAG_FRETVAL))
                    Parameters++;
            }
            if (Function->invkind == INVOKE_FUNC || (Function->invkind == INVOKE_PROPERTYGET && Parameters))
                Callable = true;
            else if (Function->invkind == INVOKE_PROPERTYGET)
                Getter = true;
        }
        Info->ReleaseFuncDesc(Function);
    }
    for (UINT Index = 0; Index < Attributes->cVars; Index++)
    {
        VARDESC *Variable = nullptr;

        if (FAILED(Info->GetVarDesc(Index, &Variable)) || !Variable)
            continue;
        if (Variable->memid == Id)
            Found = Getter = true;
        Info->ReleaseVarDesc(Variable);
    }
    Info->ReleaseTypeAttr(Attributes);
}

int
Document::DescribeMember(IDispatch *Target, DISPID Id)
{
    IDispatchEx *Extended = nullptr;
    ITypeInfo *Info = nullptr;
    UINT Count = 0;
    DWORD Properties = 0;
    bool Getter = false, Callable = false, Found = false;

    if (SUCCEEDED(Target->QueryInterface(IID_IDispatchEx, (void **)&Extended)) && Extended)
    {
        Extended->Release();
        return 3;
    }
    if (SUCCEEDED(Target->GetTypeInfoCount(&Count)) && Count &&
        SUCCEEDED(Target->GetTypeInfo(0, LOCALE_USER_DEFAULT, &Info)) && Info)
    {
        ScanMember(Info, Id, Found, Getter, Callable, 0);
        Info->Release();
    }
    if (Found)
        return Getter ? 2 : Callable ? 1 : 3;
    if (SUCCEEDED(Target->QueryInterface(IID_IDispatchEx, (void **)&Extended)) && Extended)
    {
        HRESULT hr = Extended->GetMemberProperties(Id, grfdexPropCanAll, &Properties);
        Extended->Release();
        if (SUCCEEDED(hr))
        {
            if (Properties & fdexPropCanGet)
                return 2;
            if (Properties & fdexPropCanCall)
                return 1;
        }
    }
    return 3;
}

void
Document::InvokeMember(IDispatch *Target, DISPID Id, ExternalCall &Call)
{
    std::vector<VARIANT> Arguments(Call.Arguments.size());
    DISPID Named = DISPID_PROPERTYPUT;
    DISPPARAMS Params = { nullptr, nullptr, (UINT)Arguments.size(), 0 };
    EXCEPINFO Exception = {};
    VARIANT NoArgument = {};
    VARIANT Result;
    WORD Flags;
    HRESULT hr;

    for (size_t Index = 0; Index < Arguments.size(); Index++)
    {
        VariantInit(&Arguments[Arguments.size() - 1 - Index]);
        ToVariant(Call.Arguments[Index], &Arguments[Arguments.size() - 1 - Index]);
    }
    /* a script's call of a member has an argument array even when it is empty, a read and a callback have none (script.c, events.c) */
    if (!Arguments.empty())
        Params.rgvarg = Arguments.data();
    else if (Call.Operation == ExternalOperation::Call && Id != DISPID_VALUE)
        Params.rgvarg = &NoArgument;
    switch (Call.Operation)
    {
        case ExternalOperation::Get:
            Flags = DISPATCH_PROPERTYGET;
            break;
        case ExternalOperation::Put:
            Flags = DISPATCH_PROPERTYPUT;
            Params.rgdispidNamedArgs = &Named;
            Params.cNamedArgs = 1;
            break;
        default:
            Flags = DISPATCH_METHOD;
            if (!Arguments.empty() && !Call.Discarded && Id != DISPID_VALUE)
                Flags |= DISPATCH_PROPERTYGET;
            break;
    }
    VariantInit(&Result);
    IDispatchEx *TargetEx = nullptr;
    IServiceProvider *Caller = nullptr;
    if (Id == DISPID_VALUE || FAILED(Target->QueryInterface(IID_IDispatchEx, (void **)&TargetEx)))
        TargetEx = nullptr;
    if (TargetEx)
    {
        IHTMLWindow2 *CallerWindow = nullptr;

        if (SUCCEEDED(get_parentWindow(&CallerWindow)) && CallerWindow)
        {
            assert(m_Window && static_cast<IHTMLWindow2 *>(m_Window) == CallerWindow);
            Caller = new (std::nothrow) ScriptCaller(m_Window);
            CallerWindow->Release();
        }
    }
    auto Call0 = [&](WORD How, VARIANT *Out) {
        return TargetEx ? TargetEx->InvokeEx(Id, LOCALE_USER_DEFAULT, How, &Params, Out, &Exception, Caller)
                        : Target->Invoke(Id, IID_NULL, 0, How, &Params, Out, &Exception, nullptr);
    };
    hr = Call0(Flags, Flags == DISPATCH_PROPERTYPUT || (Call.Discarded && Flags == DISPATCH_METHOD) ? nullptr : &Result);
    if (hr == DISP_E_MEMBERNOTFOUND && Flags == DISPATCH_METHOD && !TargetEx)
    {
        Flags = DISPATCH_METHOD | DISPATCH_PROPERTYGET;
        hr = Call0(Flags, &Result);
    }
    else if (FAILED(hr) && Flags == DISPATCH_PROPERTYPUT && Arguments.size() == 1 &&
             (V_VT(&Arguments[0]) == VT_DISPATCH || V_VT(&Arguments[0]) == VT_UNKNOWN))
    {
        hr = Call0(DISPATCH_PROPERTYPUTREF, nullptr);
    }
    if (TargetEx)
        TargetEx->Release();
    if (Caller)
        Caller->Release();
    for (VARIANT &Argument : Arguments)
        VariantClear(&Argument);
    if (SUCCEEDED(hr))
    {
        Call.Result = FromVariant(Result);
    }
    else
    {
        char Text[64];
        snprintf(Text, sizeof(Text), "external call failed: 0x%08lx", (unsigned long)hr);
        Trace("external." + Call.Name + " (flags " + std::to_string(Flags) + "): " + Text);
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = Exception.bstrDescription ? WideToUtf8(Exception.bstrDescription) : Text;
        if (hr == DISP_E_EXCEPTION && Exception.scode == (SCODE)0x800A0046)
            Call.Result.Number = static_cast<double>(Exception.scode);
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    VariantClear(&Result);
}

void
Document::InvokeForeignGlobal(ExternalCall &Call)
{
    std::wstring Wide = Utf8ToWide(Call.Name);
    BSTR Name = SysAllocStringLen(Wide.data(), (UINT)Wide.size());
    std::vector<VARIANT> Arguments(Call.Arguments.size());
    DISPID Named = DISPID_PROPERTYPUT, Id = DISPID_UNKNOWN;
    DISPPARAMS Params = { nullptr, nullptr, (UINT)Arguments.size(), 0 };
    EXCEPINFO Exception = {};
    VARIANT NoArgument = {};
    ULONG Engine = 0;
    VARIANT Result;
    WORD Flags;
    HRESULT hr;

    assert(Call.Operation == ExternalOperation::ForeignGlobal);
    Call.Result = ScriptValue();
    if (!Name)
        return;
    hr = ForeignGlobal(Name, fdexNameCaseInsensitive, &Engine, &Id);
    SysFreeString(Name);
    if (Call.Target == 0 || FAILED(hr))
    {
        Call.Result.Type = ScriptValue::Kind::Boolean;
        Call.Result.Boolean = SUCCEEDED(hr);
        return;
    }
    if (Call.Target == 2 && Arguments.size() != 1)
        return;
    for (size_t Index = 0; Index < Arguments.size(); Index++)
    {
        VariantInit(&Arguments[Arguments.size() - 1 - Index]);
        ToVariant(Call.Arguments[Index], &Arguments[Arguments.size() - 1 - Index]);
    }
    if (!Arguments.empty())
        Params.rgvarg = Arguments.data();
    else if (Call.Target != 1)
        Params.rgvarg = &NoArgument;
    Flags = Call.Target == 1 ? DISPATCH_PROPERTYGET : Call.Target == 2 ? DISPATCH_PROPERTYPUT : DISPATCH_METHOD;
    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Params.rgdispidNamedArgs = &Named;
        Params.cNamedArgs = 1;
    }
    VariantInit(&Result);
    hr = ForeignInvoke(Engine, Id, ScriptLocale(), Flags, &Params, Flags == DISPATCH_PROPERTYPUT ? nullptr : &Result, &Exception, nullptr);
    for (VARIANT &Argument : Arguments)
        VariantClear(&Argument);
    if (SUCCEEDED(hr))
    {
        Call.Result = FromVariant(Result);
    }
    else
    {
        char Text[64];
        snprintf(Text, sizeof(Text), "foreign global call failed: 0x%08lx", (unsigned long)hr);
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = Exception.bstrDescription ? WideToUtf8(Exception.bstrDescription) : Text;
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    VariantClear(&Result);
}

void
Document::InvokeThis(IDispatch *Target, DISPID Id, ExternalCall &Call)
{
    const bool WithThis = Call.Operation == ExternalOperation::CallThis;
    std::vector<VARIANT> Arguments(Call.Arguments.size());
    DISPID Named = DISPID_THIS;
    DISPPARAMS Params = { nullptr, WithThis ? &Named : nullptr, (UINT)Arguments.size(), WithThis ? 1u : 0u };
    IDispatchEx *Extended = nullptr;
    EXCEPINFO Exception = {};
    VARIANT Result;
    HRESULT hr;

    if (WithThis && Arguments.empty())
    {
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = "handler call without this";
        return;
    }
    for (VARIANT &Argument : Arguments)
        VariantInit(&Argument);
    if (WithThis)
    {
        ToVariant(Call.Arguments[0], &Arguments[0]);
        for (size_t Index = 1; Index < Arguments.size(); Index++)
            ToVariant(Call.Arguments[Index], &Arguments[Arguments.size() - Index]);
    }
    else
    {
        for (size_t Index = 0; Index < Arguments.size(); Index++)
            ToVariant(Call.Arguments[Index], &Arguments[Arguments.size() - 1 - Index]);
    }
    Params.rgvarg = Arguments.data();
    VariantInit(&Result);
    if (SUCCEEDED(Target->QueryInterface(IID_IDispatchEx, (void **)&Extended)) && Extended)
    {
        hr = Extended->InvokeEx(Id, 0, DISPATCH_METHOD, &Params, &Result, &Exception, nullptr);
        Extended->Release();
    }
    else
    {
        hr = Target->Invoke(Id, IID_NULL, 0, DISPATCH_METHOD, &Params, &Result, &Exception, nullptr);
    }
    for (VARIANT &Argument : Arguments)
        VariantClear(&Argument);
    if (SUCCEEDED(hr))
    {
        Call.Result = FromVariant(Result);
    }
    else
    {
        char Text[64];
        snprintf(Text, sizeof(Text), "handler call failed: 0x%08lx", (unsigned long)hr);
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = Exception.bstrDescription ? WideToUtf8(Exception.bstrDescription) : Text;
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    VariantClear(&Result);
}

void
Document::Enumerate(IDispatch *Target, ExternalCall &Call)
{
    DISPPARAMS NoArgs = {};
    IEnumVARIANT *Items = nullptr;
    VARIANT Result;
    HRESULT hr;

    VariantInit(&Result);
    hr = Target->Invoke(DISPID_NEWENUM, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD | DISPATCH_PROPERTYGET, &NoArgs,
                        &Result, nullptr, nullptr);
    if (SUCCEEDED(hr) && (V_VT(&Result) == VT_UNKNOWN || V_VT(&Result) == VT_DISPATCH) && V_UNKNOWN(&Result))
        hr = V_UNKNOWN(&Result)->QueryInterface(IID_IEnumVARIANT, (void **)&Items);
    else if (SUCCEEDED(hr))
        hr = E_NOINTERFACE;
    VariantClear(&Result);
    if (FAILED(hr) || !Items)
    {
        Trace("Enumerator: object is not a collection: " + std::to_string((unsigned long)hr));
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = "Object is not a collection";
        return;
    }
    Call.Result.Type = ScriptValue::Kind::Number;
    Call.Result.Number = RegisterHost(Items);
    Items->Release();
}

void
Document::NextItem(IUnknown *Object, ExternalCall &Call)
{
    IEnumVARIANT *Items = nullptr;
    VARIANT Item;
    ULONG Fetched = 0;

    if (FAILED(Object->QueryInterface(IID_IEnumVARIANT, (void **)&Items)) || !Items)
    {
        Call.Result.Type = ScriptValue::Kind::Error;
        Call.Result.Text = "host object is not an enumerator";
        return;
    }
    VariantInit(&Item);
    if (Items->Next(1, &Item, &Fetched) == S_OK && Fetched == 1)
    {
        Call.Result = FromVariant(Item);
        Call.End = false;
    }
    else
    {
        Call.Result = ScriptValue();
        Call.End = true;
    }
    VariantClear(&Item);
    Items->Release();
}

double
Document::RegisterHost(IUnknown *Object)
{
    double Handle;

    AcquireSRWLockExclusive(&m_HostLock);
    for (const auto &Entry : m_Hosts)
    {
        if (Entry.second == Object)
        {
            Handle = Entry.first;
            ReleaseSRWLockExclusive(&m_HostLock);
            return Handle;
        }
    }
    Object->AddRef();
    Handle = m_NextHost++;
    m_Hosts[Handle] = Object;
    ReleaseSRWLockExclusive(&m_HostLock);
    return Handle;
}

IUnknown *
Document::FindHost(double Handle)
{
    IUnknown *Object = nullptr;

    AcquireSRWLockShared(&m_HostLock);
    auto Found = m_Hosts.find(Handle);
    if (Found != m_Hosts.end())
    {
        Object = Found->second;
        Object->AddRef();
    }
    ReleaseSRWLockShared(&m_HostLock);
    return Object;
}

void
Document::ReleaseHost(double Handle)
{
    IUnknown *Object = nullptr;

    AcquireSRWLockExclusive(&m_HostLock);
    auto Found = m_Hosts.find(Handle);
    if (Found != m_Hosts.end())
    {
        Object = Found->second;
        m_Hosts.erase(Found);
    }
    ReleaseSRWLockExclusive(&m_HostLock);
    if (Object)
        Object->Release();
}

PluginHost *
Document::FindPlugin(double Handle)
{
    auto Found = m_Plugins.find(Handle);

    if (Found == m_Plugins.end())
        return nullptr;
    Found->second->AddRef();
    return Found->second;
}

void
Document::ReleasePlugins()
{
    std::map<double, PluginHost *> Plugins;

    CloseForeignScripts();

    Plugins.swap(m_Plugins);
    for (const auto &Entry : Plugins)
    {
        Entry.second->Detach();
        Entry.second->Release();
    }
    assert(m_Plugins.empty());
}

HRESULT
Document::PluginService(REFGUID Service, REFIID Iid, void **Object)
{
    assert(Object);
    if (IsEqualGUID(Service, IID_IHTMLWindow2))
    {
        IUnknown *Inner = nullptr, *Wrapper = nullptr;
        HRESULT hr;

        if (!m_Window)
            return E_NOINTERFACE;
        hr = m_Window->QueryInterface(IID_IHTMLWindow2, (void **)&Inner);
        if (FAILED(hr))
            return hr;
        hr = WrapService(Inner, IID_IHTMLWindow2, &Wrapper);
        Inner->Release();
        if (FAILED(hr))
            return hr;
        hr = Wrapper->QueryInterface(Iid, Object);
        Wrapper->Release();
        return hr;
    }
    return m_ServiceProvider.QueryService(Service, Iid, Object);
}

HRESULT
Document::ScriptWindow(IDispatch **Window)
{
    IHTMLWindow2 *Found = nullptr;
    HRESULT hr;

    assert(Window);
    *Window = nullptr;
    hr = get_parentWindow(&Found);
    if (FAILED(hr))
        return hr;
    hr = Found->QueryInterface(IID_IDispatch, (void **)Window);
    Found->Release();
    return hr;
}

HRESULT
Document::ScriptServices(REFGUID Service, REFIID Iid, void **Object)
{
    IHTMLDocument2 *Node = nullptr;
    IServiceProvider *Services = nullptr;
    HRESULT hr;

    assert(Object);
    *Object = nullptr;
    hr = GetNode(&Node);
    if (FAILED(hr))
        return hr;
    hr = Node->QueryInterface(IID_IServiceProvider, (void **)&Services);
    Node->Release();
    if (FAILED(hr))
        return hr;
    hr = Services->QueryService(Service, Iid, Object);
    Services->Release();
    return hr;
}

HRESULT
Document::RunForeignScript(const std::wstring &Language, const std::wstring &Code, VARIANT *Result)
{
    if (!m_ScriptHost)
        m_ScriptHost.reset(new (std::nothrow) ScriptHost(this));
    if (!m_ScriptHost)
        return E_OUTOFMEMORY;
    return m_ScriptHost->ExecScript(Language, Code, Result);
}

void
Document::CloseForeignScripts()
{
    std::unique_ptr<ScriptHost> Host;

    Host.swap(m_ScriptHost);
    if (Host)
        Host->Close();
}

HRESULT
Document::PluginContainer(IOleContainer **Container)
{
    IHTMLDocument2 *Node = nullptr;
    HRESULT hr;

    assert(Container);
    hr = GetNode(&Node);
    if (FAILED(hr))
        return hr;
    hr = Node->QueryInterface(IID_IOleContainer, (void **)Container);
    Node->Release();
    return hr;
}

void
Document::PluginCall(ExternalCall &Call)
{
    const std::vector<ScriptValue> &Arguments = Call.Arguments;
    PluginHost *Plugin = nullptr;
    IDispatch *Dispatch = nullptr;

    Call.Result = ScriptValue();
    Call.Result.Type = ScriptValue::Kind::Null;
    if (Call.Operation == ExternalOperation::Plugin)
    {
        std::vector<PluginParam> Params;
        std::wstring Text = Utf8ToWide(Call.Name);
        CLSID Clsid;
        SIZE Pixels;
        size_t Start = 0;

        if (Arguments.size() < 5 || Arguments[0].Type != ScriptValue::Kind::Object ||
            Arguments[1].Type != ScriptValue::Kind::String || FAILED(CLSIDFromString(Text.c_str(), &Clsid)) ||
            m_Plugins.count(Arguments[0].Number))
        {
            return;
        }
        while (Start < Arguments[1].Text.size())
        {
            size_t End = Arguments[1].Text.find('\x1f', Start);
            std::string Item = Arguments[1].Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
            size_t Split = Item.find('\x1e');

            if (Split != std::string::npos)
                Params.push_back({ Utf8ToWide(Item.substr(0, Split)), Utf8ToWide(Item.substr(Split + 1)) });
            if (End == std::string::npos)
                break;
            Start = End + 1;
        }
        Pixels.cx = (LONG)Arguments[3].Number;
        Pixels.cy = (LONG)Arguments[4].Number;
        if (FAILED(PluginHost::Create(static_cast<PluginOwner *>(this), Clsid, Params, ((int)Arguments[2].Number & 1) != 0,
                                      ((int)Arguments[2].Number & 2) != 0, &Pixels, &Plugin)))
        {
            return;
        }
        m_Plugins[Arguments[0].Number] = Plugin;
        Call.Result.Type = ScriptValue::Kind::Boolean;
        Call.Result.Boolean = true;
        if (SUCCEEDED(Plugin->ScriptDispatch(&Dispatch)))
        {
            Call.Result.Type = ScriptValue::Kind::Host;
            Call.Result.Number = RegisterHost(Dispatch);
            Dispatch->Release();
        }
        return;
    }
    Plugin = FindPlugin(Call.Target);
    if (!Plugin)
        return;
    switch (Call.Operation)
    {
        case ExternalOperation::PluginEvents:
        {
            std::vector<PluginEvent> Events;
            std::vector<VARIANT> Handlers(Arguments.size() / 2);

            for (size_t Index = 0; Index + 1 < Arguments.size(); Index += 2)
            {
                VARIANT &Handler = Handlers[Index / 2];

                VariantInit(&Handler);
                ToVariant(Arguments[Index + 1], &Handler);
                if (Arguments[Index].Type == ScriptValue::Kind::String && V_VT(&Handler) == VT_DISPATCH &&
                    V_DISPATCH(&Handler))
                {
                    Events.push_back({ Utf8ToWide(Arguments[Index].Text), V_DISPATCH(&Handler) });
                }
            }
            Plugin->BindEvents(Events);
            for (VARIANT &Handler : Handlers)
                VariantClear(&Handler);
            break;
        }
        case ExternalOperation::PluginActivate:
            if (Arguments.size() >= 4)
            {
                RECT Rect = { (LONG)Arguments[0].Number, (LONG)Arguments[1].Number, (LONG)Arguments[2].Number,
                              (LONG)Arguments[3].Number };

                Plugin->Activate(Rect);
            }
            break;
        case ExternalOperation::PluginAmbient:
            Plugin->AmbientChanged();
            break;
        case ExternalOperation::PluginObject:
            if (SUCCEEDED(Plugin->ControlDispatch(&Dispatch)))
            {
                Call.Result.Type = ScriptValue::Kind::Host;
                Call.Result.Number = RegisterHost(Dispatch);
                Dispatch->Release();
            }
            break;
        default:
            assert(false);
            break;
    }
    Plugin->Release();
}

void
Document::ReleaseHosts()
{
    std::map<double, IUnknown *> Hosts;

    AcquireSRWLockExclusive(&m_HostLock);
    Hosts.swap(m_Hosts);
    ReleaseSRWLockExclusive(&m_HostLock);
    for (const auto &Entry : Hosts)
        Entry.second->Release();
    ReleaseParked();
}

HRESULT
Document::CallScript(double Reference, DISPPARAMS *Params, VARIANT *Result)
{
    std::string Code = "__lntCall(" + NumberLiteral(Reference) + ", [";
    ScriptValue Value;

    if (Params)
    {
        for (UINT Index = Params->cArgs; Index > Params->cNamedArgs; Index--)
        {
            if (Index != Params->cArgs)
                Code += ", ";
            Code += Literal(Params->rgvarg[Index - 1]);
        }
    }
    Code += "])";
    if (!Evaluate(Code, Value))
        return E_FAIL;
    if (Value.Type == ScriptValue::Kind::Error)
        return DISP_E_EXCEPTION;
    return Result ? ToVariant(Value, Result) : S_OK;
}

ScriptCallback::ScriptCallback(Document *Owner, double Reference) : m_Owner(Owner), m_Reference(Reference)
{
    static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

ScriptCallback::~ScriptCallback()
{
    static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

STDMETHODIMP
ScriptCallback::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_LntWebCallback))
    {
        *Object = static_cast<IDispatch *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
ScriptCallback::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
ScriptCallback::GetTypeInfoCount(UINT *Count)
{
    if (!Count)
        return E_POINTER;
    *Count = 0;
    return S_OK;
}

STDMETHODIMP
ScriptCallback::GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
{
    if (!Names || !Ids)
        return E_POINTER;
    for (UINT Index = 0; Index < Count; Index++)
        Ids[Index] = DISPID_UNKNOWN;
    return DISP_E_UNKNOWNNAME;
}

STDMETHODIMP
ScriptCallback::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *, UINT *)
{
    if (Id != DISPID_VALUE)
        return DISP_E_MEMBERNOTFOUND;
    if (!(Flags & (DISPATCH_METHOD | DISPATCH_PROPERTYGET)))
        return DISP_E_MEMBERNOTFOUND;
    if (Result)
        VariantInit(Result);
    return m_Owner->CallScript(m_Reference, Params, Result);
}

bool
Document::RunHook(const char *Code, ScriptValue &Result)
{
    if (!m_Started || !ViewScript(m_View))
        return false;
    bool Ran = EvaluateScript(ViewScript(m_View), Code, Result);
    return Ran;
}

bool
Document::Evaluate(const std::string &Code, ScriptValue &Result, bool Report)
{
    bool Done;

    AddRef();
    /* What a caller sets on the empty page has to outlive the posted start */
    if (m_Pending && m_EmptyLoad && !ViewScript(m_View))
        Start();
    if (!m_Started || (m_Pending && !ViewScript(m_View)))
    {
        DocumentInfo Blank;

        Blank.InPlaceActive = m_InPlaceActive;
        Blank.ParentMode = FrameParentMode(m_FrameParent);
        Blank.WindowName = m_FrameName;
        LoadView(m_View, std::string(), m_Started ? std::string("about:blank") : m_Url, true, Blank);
        m_Started = true;
    }
    Done = EvaluateScript(ViewScript(m_View), Code, Result, Report);
    if (!Done)
        Trace("eval not run: " + Code.substr(0, 200));
    else if (Result.Type == ScriptValue::Kind::Error)
        Trace("eval error: " + Code.substr(0, 200) + " -> " + Result.Text);
    Release();
    return Done;
}

HRESULT
Document::WrapObject(double Handle, VARIANT *Result, bool Shared)
{
    std::vector<std::string> Interfaces;
    ScriptObject *Created;
    ScriptValue Kind;
    std::string Text;

    VariantInit(Result);
    AcquireSRWLockExclusive(&m_HostLock);
    auto It = m_Objects.find(Handle);
    if (Shared && It != m_Objects.end() && It->second->TryAddRef())
    {
        V_VT(Result) = VT_DISPATCH;
        V_DISPATCH(Result) = static_cast<IDispatch *>(It->second);
        ReleaseSRWLockExclusive(&m_HostLock);
        return S_OK;
    }
    ReleaseSRWLockExclusive(&m_HostLock);
    if (Evaluate("__lntInterfaces(__lntDeref(" + NumberLiteral(Handle) + "))", Kind) &&
        Kind.Type == ScriptValue::Kind::String)
    {
        Text = Kind.Text;
    }
    if (Text == "#document")
    {
        IHTMLDocument2 *Node = nullptr;
        HRESULT Status = GetNode(&Node);

        if (FAILED(Status))
            return Status;
        V_VT(Result) = VT_DISPATCH;
        V_DISPATCH(Result) = Node;
        return S_OK;
    }
    if (Text == "#window")
    {
        IHTMLWindow2 *Found = nullptr;
        HRESULT Status = get_parentWindow(&Found);

        if (FAILED(Status))
            return Status;
        V_VT(Result) = VT_DISPATCH;
        V_DISPATCH(Result) = Found;
        return S_OK;
    }
    if (Text == "#enum")
    {
        V_UNKNOWN(Result) = new (std::nothrow) ScriptEnum(this, Handle, 0);
        if (!V_UNKNOWN(Result))
            return E_OUTOFMEMORY;
        V_VT(Result) = VT_UNKNOWN;
        return S_OK;
    }
    for (size_t Start = 0; Start < Text.size();)
    {
        size_t End = Text.find(',', Start);

        if (End == std::string::npos)
            End = Text.size();
        if (End > Start)
            Interfaces.push_back(Text.substr(Start, End - Start));
        Start = End + 1;
    }
    Created = new (std::nothrow) ScriptObject(this, Handle, std::move(Interfaces));
    if (!Created)
        return E_OUTOFMEMORY;
    if (!Shared)
    {
        V_VT(Result) = VT_DISPATCH;
        V_DISPATCH(Result) = static_cast<IDispatch *>(Created);
        return S_OK;
    }
    AcquireSRWLockExclusive(&m_HostLock);
    It = m_Objects.find(Handle);
    if (It != m_Objects.end() && It->second->TryAddRef())
    {
        V_DISPATCH(Result) = static_cast<IDispatch *>(It->second);
    }
    else
    {
        m_Objects[Handle] = Created;
        V_DISPATCH(Result) = static_cast<IDispatch *>(Created);
        Created = nullptr;
    }
    V_VT(Result) = VT_DISPATCH;
    ReleaseSRWLockExclusive(&m_HostLock);
    if (Created)
        Created->Release();
    return S_OK;
}

/* The document takes an object that outlives the references of the host: the last of them may have been the document's too */
bool
Document::Park(ScriptObject *Object)
{
    bool Taken = false;

    if (!Object->Lasting())
        return false;
    AcquireSRWLockExclusive(&m_HostLock);
    auto It = m_Objects.find(Object->Handle());
    if (It != m_Objects.end() && It->second == Object && !Object->Parked)
        Object->Parked = Taken = true;
    ReleaseSRWLockExclusive(&m_HostLock);
    if (Taken)
        Release();
    return Taken;
}

void
Document::ReleaseParked()
{
    std::vector<ScriptObject *> Objects;

    AcquireSRWLockExclusive(&m_HostLock);
    for (auto It = m_Objects.begin(); It != m_Objects.end();)
    {
        if (It->second->Parked)
        {
            Objects.push_back(It->second);
            It = m_Objects.erase(It);
        }
        else
            ++It;
    }
    ReleaseSRWLockExclusive(&m_HostLock);
    for (ScriptObject *Object : Objects)
        delete Object;
}

void
Document::ObjectGone(double Handle, ScriptObject *Object)
{
    AcquireSRWLockExclusive(&m_HostLock);
    auto It = m_Objects.find(Handle);
    if (It != m_Objects.end() && It->second == Object)
        m_Objects.erase(It);
    ReleaseSRWLockExclusive(&m_HostLock);
}

HRESULT
Document::BridgeCall(const std::string &Target, const char *Interface, const char *Name, BridgeKind Kind,
                     VARIANT *Args, UINT Count, VARIANT *Result)
{
    ScriptValue Value;
    std::string Code = "__lntBridge(" + Target + ", " + Quote(Interface) + ", " + Quote(Name) + ", " +
                       std::to_string((int)Kind) + ", [";

    VariantInit(Result);
    for (UINT Item = 0; Item < Count; Item++)
        Code += (Item ? ", " : "") + Literal(Args[Item]);
    Code += "])";
    if (!Evaluate(Code, Value))
    {
        Trace(std::string("E_FAIL ") + Interface + "::" + Name + ": no script");
        return E_FAIL;
    }
    if (Value.Type == ScriptValue::Kind::Error)
    {
        if (Value.Text.find("lntweb-missing") != std::string::npos)
            return BridgeUnsupported(Interface, Name);
        size_t Status = Value.Text.find("lntweb-hresult:");
        if (Status != std::string::npos)
            return (HRESULT)strtoul(Value.Text.c_str() + Status + 15, nullptr, 10);
        Trace(std::string(Interface) + "::" + Name + ": " + Value.Text);
        return E_FAIL;
    }
    return ToVariant(Value, Result);
}

HRESULT
Document::DynamicIds(const std::string &Target, LPOLESTR *Names, UINT Count, DISPID *Ids)
{
    HRESULT Status;

    if (!Names || !Ids)
        return E_POINTER;
    if (!Count)
        return S_OK;
    Status = DynamicId(Target, WideToUtf8(Names[0]), false, &Ids[0]);
    if (FAILED(Status))
        Ids[0] = DISPID_UNKNOWN;
    return Status;
}

HRESULT
Document::DynamicId(const std::string &Target, const std::string &Name, bool Ensure, DISPID *Id)
{
    ScriptValue Found;
    std::string Key = Name;
    size_t Index;

    *Id = DISPID_UNKNOWN;
    if (!Ensure)
    {
        if (!Evaluate("__lntDynamicName(" + Target + ", " + Quote(Name) + ")", Found) ||
            !((Found.Type == ScriptValue::Kind::Boolean && Found.Boolean) || Found.Type == ScriptValue::Kind::String))
        {
            Trace("unknown name " + Target + "." + Name);
            return DISP_E_UNKNOWNNAME;
        }
        if (Found.Type == ScriptValue::Kind::String)
            Key = Found.Text;
    }
    for (Index = 0; Index < m_Names.size() && m_Names[Index] != Key; Index++)
        ;
    if (Index == m_Names.size())
        m_Names.push_back(Key);
    *Id = LNTWEB_DISPID_BASE + (DISPID)Index;
    return S_OK;
}

bool
Document::DynamicName(DISPID Id, std::string &Name)
{
    size_t Index = (size_t)(Id - LNTWEB_DISPID_BASE);

    if (Id < LNTWEB_DISPID_BASE || Index >= m_Names.size())
        return false;
    Name = m_Names[Index];
    return true;
}

HRESULT
Document::DynamicNext(const std::string &Target, DISPID Id, DISPID *Next)
{
    std::string After = "null", Name;
    ScriptValue Found;

    *Next = DISPID_STARTENUM;
    if (Id != DISPID_STARTENUM)
    {
        if (!DynamicName(Id, Name))
            return DISP_E_MEMBERNOTFOUND;
        After = Quote(Name);
    }
    if (!Evaluate("(function (k, c) { var i = c === null ? 0 : k.indexOf(c) + 1;"
                  " return (c === null || i > 0) && i < k.length ? k[i] : null; })(__lntDynamicKeys(" +
                      Target + "), " + After + ")",
                  Found))
        return E_FAIL;
    if (Found.Type != ScriptValue::Kind::String)
        return S_FALSE;
    return DynamicId(Target, Found.Text, true, Next);
}

HRESULT
Document::DynamicDelete(const std::string &Target, const std::string &Name)
{
    ScriptValue Done;

    if (!Evaluate("__lntDelete(" + Target + ", " + Quote(Name) + ")", Done))
        return E_FAIL;
    return Done.Type == ScriptValue::Kind::Boolean && !Done.Boolean ? S_FALSE : S_OK;
}

HRESULT
Document::DynamicInvoke(const std::string &Target, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result)
{
    size_t Index = (size_t)(Id - LNTWEB_DISPID_BASE);
    UINT Count = Params ? Params->cArgs : 0;
    ScriptValue Value;
    std::string Code;

    if (Id < LNTWEB_DISPID_BASE || Index >= m_Names.size())
        return DISP_E_MEMBERNOTFOUND;
    if (Count && !Params->rgvarg)
        return E_INVALIDARG;
    std::string Member = Target + "[" + Quote(m_Names[Index]) + "]";
    if ((Flags & DISPATCH_METHOD) && !(Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) &&
        Evaluate(Member, Value) && Value.Type == ScriptValue::Kind::Host)
    {
        VARIANT Callee, This;
        IDispatchEx *Extended = nullptr;
        std::vector<VARIANT> Arguments(Count + 1);
        DISPID Named = DISPID_THIS;
        DISPPARAMS Forward = { nullptr, &Named, Count + 1, 1 };
        EXCEPINFO Exception = {};
        HRESULT hr;

        VariantInit(&Callee);
        hr = ToVariant(Value, &Callee);
        if (FAILED(hr) || V_VT(&Callee) != VT_DISPATCH || !V_DISPATCH(&Callee))
        {
            VariantClear(&Callee);
            return FAILED(hr) ? hr : DISP_E_TYPEMISMATCH;
        }
        VariantInit(&This);
        if (Evaluate(Target, Value))
            ToVariant(Value, &This);
        Arguments[0] = This;
        for (UINT Item = 0; Item < Count; Item++)
            Arguments[Item + 1] = Params->rgvarg[Item];
        Forward.rgvarg = Arguments.data();
        if (Result)
            VariantInit(Result);
        if (SUCCEEDED(V_DISPATCH(&Callee)->QueryInterface(IID_IDispatchEx, (void **)&Extended)) && Extended)
        {
            hr = Extended->InvokeEx(DISPID_VALUE, 0, DISPATCH_METHOD, &Forward, Result, &Exception, nullptr);
            Extended->Release();
        }
        else
        {
            hr = V_DISPATCH(&Callee)->Invoke(DISPID_VALUE, IID_NULL, 0, DISPATCH_METHOD, &Forward, Result, &Exception,
                                             nullptr);
        }
        SysFreeString(Exception.bstrSource);
        SysFreeString(Exception.bstrDescription);
        SysFreeString(Exception.bstrHelpFile);
        VariantClear(&This);
        VariantClear(&Callee);
        return hr;
    }
    if (Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF))
    {
        if (!Count)
            return DISP_E_PARAMNOTOPTIONAL;
        const VARIANT &Assigned = Params->rgvarg[0];

        Code = Member + " = " +
               (V_VT(&Assigned) == VT_BSTR && !V_BSTR(&Assigned) ? std::string("Object.assign(new String(\"\"), { __lntVt: 8, v: null })")
                                                                 : Literal(Assigned));
    }
    else if ((Flags & DISPATCH_METHOD) && (Count || !(Flags & DISPATCH_PROPERTYGET)))
    {
        Code = Member + "(";
        for (UINT Item = 0; Item < Count; Item++)
            Code += (Item ? ", " : "") + Literal(Params->rgvarg[Count - 1 - Item]);
        Code += ")";
    }
    else
    {
        Code = Member;
    }
    if (Result)
        VariantInit(Result);
    if (!Evaluate(Code, Value))
        return E_FAIL;
    if (Value.Type == ScriptValue::Kind::Error)
        return DISP_E_EXCEPTION;
    if (Result && Target == "document" && Flags == DISPATCH_PROPERTYGET && Value.Type == ScriptValue::Kind::Object)
    {
        ScriptValue Plugin;

        if (Evaluate("__lntDeref(" + NumberLiteral(Value.Number) + ").localName === \"object\"", Plugin) &&
            Plugin.Type == ScriptValue::Kind::Boolean && Plugin.Boolean)
            return WrapObject(Value.Number, Result, false);
    }
    return Result ? ToVariant(Value, Result) : S_OK;
}

std::string
Document::Literal(const VARIANT &Value)
{
    const VARIANT *Source = &Value;
    VARIANT Number;
    IUnknown *Object;
    std::string Text;

    if (V_VT(Source) == (VT_BYREF | VT_VARIANT))
        Source = V_VARIANTREF(Source);
    switch (V_VT(Source))
    {
        case VT_EMPTY:
            return "undefined";
        case VT_NULL:
            return "null";
        case VT_BOOL:
            return V_BOOL(Source) ? "true" : "false";
        case VT_BSTR:
            return Quote(V_BSTR(Source) ? WideToUtf8(V_BSTR(Source)) : std::string());
        case VT_ERROR:
            return "undefined";
        case VT_ARRAY | VT_VARIANT:
        {
            LONG Lower, Upper;

            if (!V_ARRAY(Source) || SafeArrayGetDim(V_ARRAY(Source)) != 1 ||
                FAILED(SafeArrayGetLBound(V_ARRAY(Source), 1, &Lower)) ||
                FAILED(SafeArrayGetUBound(V_ARRAY(Source), 1, &Upper)))
            {
                return "[]";
            }
            Text = "[";
            for (LONG Index = Lower; Index <= Upper; Index++)
            {
                VARIANT Item;

                VariantInit(&Item);
                if (SUCCEEDED(SafeArrayGetElement(V_ARRAY(Source), &Index, &Item)))
                {
                    Text += (Index > Lower ? ", " : "") + Literal(Item);
                    VariantClear(&Item);
                }
            }
            return Text + "]";
        }
        case VT_DISPATCH:
        case VT_UNKNOWN:
            if (!V_UNKNOWN(Source))
                return "null";
            if (SameObject(V_UNKNOWN(Source), static_cast<IHTMLDocument2 *>(this)) || IsNode(V_UNKNOWN(Source)))
                return "document";
            if (m_Window && SameObject(V_UNKNOWN(Source), static_cast<IHTMLWindow2 *>(m_Window)))
                return "globalThis";
            if (SUCCEEDED(V_UNKNOWN(Source)->QueryInterface(IID_LntWebObject, (void **)&Object)))
            {
                ScriptObject *Script = reinterpret_cast<ScriptObject *>(static_cast<IDispatch *>(Object));

                /* the handle of a script object names an object in the engine of its own document only */
                Text = Script->Owner() == this
                           ? "__lntDeref(" + NumberLiteral(Script->Handle()) + ")"
                           : "__lntHost(" + NumberLiteral(RegisterHost(V_UNKNOWN(Source))) + ")";
                Object->Release();
                return Text;
            }
            if (SUCCEEDED(V_UNKNOWN(Source)->QueryInterface(IID_LntWebCallback, (void **)&Object)))
            {
                ScriptCallback *Callback = reinterpret_cast<ScriptCallback *>(static_cast<IDispatch *>(Object));

                Text = Callback->Owner() == this
                           ? "__lntDeref(" + NumberLiteral(Callback->Reference()) + ")"
                           : "__lntHost(" + NumberLiteral(RegisterHost(V_UNKNOWN(Source))) + ")";
                Object->Release();
                return Text;
            }
            return "__lntHost(" + NumberLiteral(RegisterHost(V_UNKNOWN(Source))) + ")";
        default:
            VariantInit(&Number);
            if (SUCCEEDED(VariantChangeType(&Number, (VARIANT *)Source, 0, VT_R8)))
                return NumberLiteral(V_R8(&Number));
            return "undefined";
    }
}

ScriptValue
Document::FromVariant(const VARIANT &Value)
{
    const VARIANT *Source = &Value;
    ScriptValue Result;
    VARIANT Converted;

    if (V_VT(Source) == (VT_BYREF | VT_VARIANT))
        Source = V_VARIANTREF(Source);
    switch (V_VT(Source))
    {
        case VT_EMPTY:
            break;
        case VT_NULL:
            Result.Type = ScriptValue::Kind::Null;
            break;
        case VT_BOOL:
            Result.Type = ScriptValue::Kind::Boolean;
            Result.Boolean = V_BOOL(Source) != VARIANT_FALSE;
            break;
        case VT_BSTR:
            Result.Type = ScriptValue::Kind::String;
            Result.Text = V_BSTR(Source) ? WideToUtf8(V_BSTR(Source)) : std::string();
            break;
        case VT_DISPATCH:
        case VT_UNKNOWN:
        {
            IUnknown *Object = nullptr;

            if (!V_UNKNOWN(Source))
            {
                Result.Type = ScriptValue::Kind::Null;
                break;
            }
            if (SUCCEEDED(V_UNKNOWN(Source)->QueryInterface(IID_LntWebObject, (void **)&Object)))
            {
                ScriptObject *Script = reinterpret_cast<ScriptObject *>(static_cast<IDispatch *>(Object));
                const bool Own = Script->Owner() == this;

                Result.Type = Own ? ScriptValue::Kind::Object : ScriptValue::Kind::Host;
                Result.Number = Own ? Script->Handle() : RegisterHost(V_UNKNOWN(Source));
                Object->Release();
                break;
            }
            if (SUCCEEDED(V_UNKNOWN(Source)->QueryInterface(IID_LntWebCallback, (void **)&Object)))
            {
                ScriptCallback *Callback = reinterpret_cast<ScriptCallback *>(static_cast<IDispatch *>(Object));
                const bool Own = Callback->Owner() == this;

                Result.Type = Own ? ScriptValue::Kind::Function : ScriptValue::Kind::Host;
                Result.Number = Own ? Callback->Reference() : RegisterHost(V_UNKNOWN(Source));
                Object->Release();
                break;
            }
            Result.Type = ScriptValue::Kind::Host;
            Result.Number = RegisterHost(V_UNKNOWN(Source));
            break;
        }
        default:
            VariantInit(&Converted);
            if (SUCCEEDED(VariantChangeType(&Converted, (VARIANT *)Source, 0, VT_R8)))
            {
                Result.Type = ScriptValue::Kind::Number;
                Result.Number = V_R8(&Converted);
            }
            else if (SUCCEEDED(VariantChangeType(&Converted, (VARIANT *)Source, 0, VT_BSTR)))
            {
                Result.Type = ScriptValue::Kind::String;
                Result.Text = V_BSTR(&Converted) ? WideToUtf8(V_BSTR(&Converted)) : std::string();
                VariantClear(&Converted);
            }
            break;
    }
    return Result;
}

HRESULT
Document::ToVariant(const ScriptValue &Value, VARIANT *Result)
{
    VariantInit(Result);
    if (Value.Vt != VT_EMPTY)
    {
        ScriptValue Plain = Value;
        HRESULT hr;

        Plain.Vt = VT_EMPTY;
        if (Value.Vt == VT_BSTR && (Value.Type == ScriptValue::Kind::Null || Value.Type == ScriptValue::Kind::Undefined))
        {
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = nullptr;
            return S_OK;
        }
        hr = ToVariant(Plain, Result);
        if (FAILED(hr) || V_VT(Result) == Value.Vt)
            return hr;
        hr = VariantChangeType(Result, Result, 0, Value.Vt);
        assert(SUCCEEDED(hr) || V_VT(Result) != Value.Vt);
        return hr;
    }
    switch (Value.Type)
    {
        case ScriptValue::Kind::Null:
            V_VT(Result) = VT_NULL;
            break;
        case ScriptValue::Kind::Boolean:
            V_VT(Result) = VT_BOOL;
            V_BOOL(Result) = Value.Boolean ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case ScriptValue::Kind::Number:
            if (Value.Number >= -2147483648.0 && Value.Number <= 2147483647.0 &&
                Value.Number == (double)(LONG)Value.Number)
            {
                V_VT(Result) = VT_I4;
                V_I4(Result) = (LONG)Value.Number;
            }
            else
            {
                V_VT(Result) = VT_R8;
                V_R8(Result) = Value.Number;
            }
            break;
        case ScriptValue::Kind::String:
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = ToBstr(Value.Text);
            if (!V_BSTR(Result))
            {
                V_VT(Result) = VT_EMPTY;
                return E_OUTOFMEMORY;
            }
            break;
        case ScriptValue::Kind::Object:
            return WrapObject(Value.Number, Result);
        case ScriptValue::Kind::Function:
        {
            ScriptCallback *Callback = new (std::nothrow) ScriptCallback(this, Value.Number);
            if (!Callback)
                return E_OUTOFMEMORY;
            V_VT(Result) = VT_DISPATCH;
            V_DISPATCH(Result) = static_cast<IDispatch *>(Callback);
            break;
        }
        case ScriptValue::Kind::Host:
        {
            IUnknown *Object = Value.Number == 0 ? External() : FindHost(Value.Number);
            if (!Object)
                break;
            if (SUCCEEDED(Object->QueryInterface(IID_IDispatch, (void **)&V_DISPATCH(Result))))
            {
                V_VT(Result) = VT_DISPATCH;
            }
            else
            {
                V_VT(Result) = VT_UNKNOWN;
                V_UNKNOWN(Result) = Object;
                Object->AddRef();
            }
            Object->Release();
            break;
        }
        default:
            break;
    }
    return S_OK;
}

HRESULT
Document::ToElement(const ScriptValue &Value, IHTMLElement **Result)
{
    *Result = nullptr;
    if (Value.Type == ScriptValue::Kind::Error)
        return E_FAIL;
    if (Value.Type != ScriptValue::Kind::Object)
        return S_OK;
    VARIANT Wrapped;
    HRESULT Status = WrapObject(Value.Number, &Wrapped);
    if (FAILED(Status))
        return Status;
    if (V_VT(&Wrapped) == VT_DISPATCH && V_DISPATCH(&Wrapped) &&
        FAILED(V_DISPATCH(&Wrapped)->QueryInterface(IID_IHTMLElement, (void **)Result)))
    {
        *Result = nullptr;
    }
    VariantClear(&Wrapped);
    return S_OK;
}

HRESULT
GetAmbient(IOleClientSite *Site, DISPID Id, VARIANT *Value)
{
    IDispatch *Dispatch = nullptr;
    DISPPARAMS NoArgs = {};
    UINT ArgError = 0;
    HRESULT hr;

    VariantInit(Value);
    hr = Site->QueryInterface(IID_IDispatch, (void **)&Dispatch);
    if (FAILED(hr) || !Dispatch)
        return FAILED(hr) ? hr : E_NOINTERFACE;
    hr = Dispatch->Invoke(Id, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET, &NoArgs, Value, nullptr, &ArgError);
    Dispatch->Release();
    return hr;
}

HRESULT
Document::HostSecurity(REFIID Iid, void **Object)
{
    return m_ServiceProvider.QueryService(SID_SInternetHostSecurityManager, Iid, Object);
}

HRESULT
Document::CreateActiveX(const std::string &ProgId, IDispatch **Result)
{
    IInternetHostSecurityManager *Security = nullptr;
    IUnknown *Created = nullptr;
    IObjectWithSite *WithSite = nullptr;
    IHTMLDocument2 *Node = nullptr;
    CONFIRMSAFETY Safety = {};
    DWORD Policy = URLPOLICY_DISALLOW, Size = 0;
    BYTE *Custom = nullptr;
    CLSID Clsid;
    HRESULT hr;

    assert(Result);
    *Result = nullptr;
    hr = CLSIDFromProgID(Utf8ToWide(ProgId).c_str(), &Clsid);
    if (FAILED(hr))
        return hr;
    hr = HostSecurity(IID_IInternetHostSecurityManager, (void **)&Security);
    if (FAILED(hr))
        return hr;
    hr = Security->ProcessUrlAction(URLACTION_ACTIVEX_RUN, (BYTE *)&Policy, sizeof(Policy), (BYTE *)&Clsid, sizeof(Clsid), 0, 0);
    if (SUCCEEDED(hr) && Policy != URLPOLICY_ALLOW)
        hr = E_ACCESSDENIED;
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(Clsid, nullptr, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, IID_IUnknown, (void **)&Created);
    if (SUCCEEDED(hr))
    {
        Safety.clsid = Clsid;
        Safety.pUnk = Created;
        hr = Security->QueryCustomPolicy(ConfirmObjectSafetyPolicy, &Custom, &Size, (BYTE *)&Safety, sizeof(Safety), 0);
    }
    if (SUCCEEDED(hr))
    {
        if (!Custom || Size < sizeof(DWORD) || *(DWORD *)Custom != URLPOLICY_ALLOW)
            hr = E_ACCESSDENIED;
        CoTaskMemFree(Custom);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(Created->QueryInterface(IID_IObjectWithSite, (void **)&WithSite)))
    {
        hr = GetNode(&Node);
        if (SUCCEEDED(hr))
        {
            hr = WithSite->SetSite(Node);
            Node->Release();
        }
        WithSite->Release();
    }
    if (SUCCEEDED(hr))
        hr = Created->QueryInterface(IID_IDispatch, (void **)Result);
    if (Created)
        Created->Release();
    Security->Release();
    return hr;
}

STDMETHODIMP
MarkupContainer::OwningDoc(IHTMLDocument2 **Document)
{
    if (!Document)
        return E_POINTER;
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IHTMLDocument2, (void **)Document);
}

STDMETHODIMP
DisplayServices::CreateDisplayPointer(IDisplayPointer **Pointer)
{
    (VOID)Pointer;
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::TransformRect(RECT *, COORD_SYSTEM, COORD_SYSTEM, IHTMLElement *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::TransformPoint(POINT *, COORD_SYSTEM, COORD_SYSTEM, IHTMLElement *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::GetCaret(IHTMLCaret **)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::GetComputedStyle(IMarkupPointer *, IHTMLComputedStyle **)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::ScrollRectIntoView(IHTMLElement *, RECT)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
DisplayServices::HasFlowLayout(IHTMLElement *, BOOL *)
{
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

HRESULT
MarkupServices::Container(const char *Name, VARIANT *Args, UINT Count, IMarkupContainer **Result)
{
    VARIANT Value;
    HRESULT hr;

    assert(Result);
    *Result = nullptr;
    hr = m_Owner->BridgeCall("document", "IMarkupServices", Name, BridgeKind::Call, Args, Count, &Value);
    if (FAILED(hr))
        return hr;
    if (V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value))
        hr = V_DISPATCH(&Value)->QueryInterface(IID_IMarkupContainer, (void **)Result);
    else
        hr = E_FAIL;
    VariantClear(&Value);
    return hr;
}

HRESULT
MarkupServices::Unsupported(const char *Name)
{
    Trace(std::string("E_NOTIMPL IMarkupServices::") + Name);
    return E_NOTIMPL;
}

STDMETHODIMP
MarkupServices::CreateMarkupContainer(IMarkupContainer **Result)
{
    if (!Result)
        return E_POINTER;
    return Container("CreateMarkupContainer", nullptr, 0, Result);
}

STDMETHODIMP
MarkupServices::ParseString(OLECHAR *Html, DWORD Flags, IMarkupContainer **Result, IMarkupPointer *Start,
                            IMarkupPointer *Finish)
{
    VARIANT Args[1];

    if (!Result)
        return E_POINTER;
    *Result = nullptr;
    if (Start || Finish)
        return Unsupported("ParseString with markup pointers");
    if (Flags)
        Trace("IMarkupServices::ParseString ignores flags " + std::to_string(Flags));
    V_VT(&Args[0]) = VT_BSTR;
    V_BSTR(&Args[0]) = Html;
    return Container("ParseString", Args, 1, Result);
}

/* TODO: markup pointers, element and text editing, tag ids and undo units are not implemented */
STDMETHODIMP
MarkupServices::CreateMarkupPointer(IMarkupPointer **Pointer)
{
    IHTMLDocument2 *Owning = nullptr;
    HRESULT hr;

    if (!Pointer)
        return E_POINTER;
    *Pointer = nullptr;
    hr = m_Owner->QueryInterface(IID_IHTMLDocument2, (void **)&Owning);
    if (FAILED(hr))
        return hr;
    hr = MarkupPointer::Create(Owning, Pointer);
    Owning->Release();
    return hr;
}

STDMETHODIMP
MarkupServices::CreateElement(ELEMENT_TAG_ID, OLECHAR *, IHTMLElement **)
{
    return Unsupported("CreateElement");
}

STDMETHODIMP
MarkupServices::CloneElement(IHTMLElement *, IHTMLElement **)
{
    return Unsupported("CloneElement");
}

STDMETHODIMP
MarkupServices::InsertElement(IHTMLElement *, IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("InsertElement");
}

STDMETHODIMP
MarkupServices::RemoveElement(IHTMLElement *)
{
    return Unsupported("RemoveElement");
}

STDMETHODIMP
MarkupServices::Remove(IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("Remove");
}

STDMETHODIMP
MarkupServices::Copy(IMarkupPointer *, IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("Copy");
}

STDMETHODIMP
MarkupServices::Move(IMarkupPointer *, IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("Move");
}

STDMETHODIMP
MarkupServices::InsertText(OLECHAR *, LONG, IMarkupPointer *)
{
    return Unsupported("InsertText");
}

STDMETHODIMP
MarkupServices::ParseGlobal(HGLOBAL, DWORD, IMarkupContainer **, IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("ParseGlobal");
}

STDMETHODIMP
MarkupServices::IsScopedElement(IHTMLElement *, BOOL *)
{
    return Unsupported("IsScopedElement");
}

STDMETHODIMP
MarkupServices::GetElementTagId(IHTMLElement *, ELEMENT_TAG_ID *)
{
    return Unsupported("GetElementTagId");
}

STDMETHODIMP
MarkupServices::GetTagIDForName(BSTR, ELEMENT_TAG_ID *)
{
    return Unsupported("GetTagIDForName");
}

STDMETHODIMP
MarkupServices::GetNameForTagID(ELEMENT_TAG_ID, BSTR *)
{
    return Unsupported("GetNameForTagID");
}

STDMETHODIMP
MarkupServices::MovePointersToRange(IHTMLTxtRange *, IMarkupPointer *, IMarkupPointer *)
{
    return Unsupported("MovePointersToRange");
}

STDMETHODIMP
MarkupServices::MoveRangeToPointers(IMarkupPointer *, IMarkupPointer *, IHTMLTxtRange *)
{
    return Unsupported("MoveRangeToPointers");
}

STDMETHODIMP
MarkupServices::BeginUndoUnit(OLECHAR *)
{
    return Unsupported("BeginUndoUnit");
}

STDMETHODIMP
MarkupServices::EndUndoUnit()
{
    return Unsupported("EndUndoUnit");
}

void
Document::SetContentType(PCWSTR ContentType)
{
    std::string Name = MimeDisplayName(ContentType);

    assert(ContentType);
    if (!Name.empty())
        m_Info.MimeName = std::move(Name);
}

void
Document::ReadHeaders(IBinding *Binding)
{
    IWinInetHttpInfo *Http = nullptr;
    IWinInetInfo *Info = nullptr;
    char Buffer[256];
    char Certificate[4096];
    DWORD Size;

    Size = sizeof(Certificate) - 1;
    if (SUCCEEDED(Binding->QueryInterface(IID_IWinInetInfo, (void **)&Info)) && Info)
    {
        if (Info->QueryOption(INTERNET_OPTION_SECURITY_CERTIFICATE, Certificate, &Size) == S_OK && Size < sizeof(Certificate))
            m_Info.Security = AnsiBytes(std::string(Certificate, Size));
        Info->Release();
    }
    if (FAILED(Binding->QueryInterface(IID_IWinInetHttpInfo, (void **)&Http)) || !Http)
        return;
    Size = sizeof(Buffer) - 1;
    if (Http->QueryInfo(HTTP_QUERY_LAST_MODIFIED, Buffer, &Size, nullptr, nullptr) == S_OK && Size < sizeof(Buffer))
        m_Info.LastModified.assign(Buffer, Size);
    Size = sizeof(Buffer) - 1;
    if (Http->QueryInfo(HTTP_QUERY_CONTENT_LENGTH, Buffer, &Size, nullptr, nullptr) == S_OK && Size < sizeof(Buffer))
    {
        Buffer[Size] = 0;
        m_Info.FileSize = _atoi64(Buffer);
    }
    Http->Release();
}

bool
Document::ShowMessage(HWND Window, const std::wstring &Text, const std::wstring &Caption, UINT Type, LRESULT &Result)
{
    IDocHostShowUI *Show = nullptr;
    HRESULT hr;

    if (!m_Site || FAILED(m_Site->QueryInterface(IID_IDocHostShowUI, (void **)&Show)) || !Show)
        return false;
    hr = Show->ShowMessage(Window, (LPOLESTR)Text.c_str(), (LPOLESTR)Caption.c_str(), Type, nullptr, 0, &Result);
    Show->Release();
    return hr == S_OK;
}

bool
Document::ConfirmLeave(const std::wstring &Message)
{
    WCHAR Title[100] = L"";
    HMODULE Strings = LoadLibraryExW(L"shdoclc.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE);
    bool Titled = Strings && LoadStringW(Strings, LNTWEB_MESSAGE_BOX_TITLE, Title, ARRAYSIZE(Title)) > 0;
    std::wstring Text = L"Are you sure you want to navigate away from this page?\n\n" + Message +
                        L"\n\nPress OK to continue, or Cancel to stay on the current page.";
    HWND Owner = m_View ? m_View : m_Parking;
    LRESULT Answer = 0;

    if (Strings)
        FreeLibrary(Strings);
    if (ShowMessage(Owner, Text, Title, MB_OKCANCEL | MB_ICONWARNING, Answer))
        return Answer == IDOK;
    if (!Titled)
        return true;
    return MessageBoxW(Owner, Text.c_str(), Title, MB_OKCANCEL | MB_ICONWARNING) == IDOK;
}

void
Document::StopLoading()
{
    LoadCallback *Loading = m_Loading;

    if (!Loading)
        return;
    m_Loading = nullptr;
    Loading->Abort();
    Loading->Release();
}

void
Document::LoadFinished(LoadCallback *Callback, HRESULT Result, const std::string &Data, const std::string &Url)
{
    if (Callback != m_Loading)
        return;
    if (m_Tentative && m_CommitMoniker && (Result == INET_E_UNKNOWN_PROTOCOL || Result == MK_E_SYNTAX))
    {
        Trace("no protocol for " + Url);
        m_Loading = nullptr;
        Callback->Release();
        DropNavigation();
        m_Tentative = false;
        m_Info = std::move(m_KeptInfo);
        ReportUnknownProtocol(Url);
        return;
    }
    CommitNavigation(Callback);
    m_Loading = nullptr;
    Callback->Release();
    if (FAILED(Result))
    {
        Trace("loading " + Url + " failed: " + std::to_string(Result));
        BeginLoad(LNTWEB_BLANK, Url);
        return;
    }
    BeginLoad(Data, Url);
}

void
Document::LoadData(const std::string &Html)
{
    StopLoading();
    m_Info = DocumentInfo();
    m_Info.MimeName = MimeDisplayName(L"text/html");
    m_HistoryLoad = false;
    if (FAILED(SetBlankMoniker()))
        Trace("cannot set the blank moniker");
    BeginLoad(Html, "about:blank");
}

bool
Document::TravelLogEntries(DWORD &Entries)
{
    if (!m_TravelLog)
        return false;
    Entries = m_TravelLog->CountEntries(m_BrowserService);
    return true;
}

bool
Document::IsMainLocation(const std::string &Target)
{
    ScriptValue Same;

    return Evaluate("(" + Target + ") === location", Same) && Same.Type == ScriptValue::Kind::Boolean && Same.Boolean;
}

void
Document::Raise(std::function<void()> &&Event)
{
    if (m_EventFreeze > 0)
    {
        m_Held.push_back(std::move(Event));
        return;
    }
    Event();
}

void
Document::Register(IMoniker *Moniker)
{
    IRunningObjectTable *Table = nullptr;
    IUnknown *Self = m_Outer ? m_Outer : static_cast<IUnknown *>(static_cast<IHTMLDocument2 *>(this));

    Revoke();
    if (!Moniker || FAILED(GetRunningObjectTable(0, &Table)))
        return;
    if (FAILED(Table->Register(0, Self, Moniker, &m_RotCookie)))
        m_RotCookie = 0;
    Table->Release();
}

void
Document::Revoke()
{
    IRunningObjectTable *Table = nullptr;
    DWORD Cookie = m_RotCookie;

    if (!Cookie)
        return;
    m_RotCookie = 0;
    if (SUCCEEDED(GetRunningObjectTable(0, &Table)))
    {
        Table->Revoke(Cookie);
        Table->Release();
    }
}

void
Document::ApplyScroll(int Y)
{
    assert(Y >= 0);
    if (m_State == READYSTATE_COMPLETE && !m_Pending && !m_Loading)
    {
        m_PendingScroll = -1;
        SetViewScroll(m_View, Y);
        return;
    }
    m_PendingScroll = Y;
}

HRESULT
Document::Markup(std::string &Text)
{
    ScriptValue Found;

    if (!Evaluate("document.documentElement ? document.documentElement.outerHTML : ''", Found) ||
        Found.Type != ScriptValue::Kind::String)
    {
        return E_FAIL;
    }
    Text = Found.Text;
    return S_OK;
}

STDMETHODIMP
Document::put_URL(BSTR Value)
{
    WCHAR Combined[L_MAX_URL_LENGTH];
    DWORD Size = ARRAYSIZE(Combined);
    std::wstring Base = Utf8ToWide(m_Url);

    if (!Value || !*Value)
        return E_INVALIDARG;
    if (FAILED(UrlCombineW(Base.c_str(), Value, Combined, &Size, 0)))
        return NavigateTo(Value);
    return NavigateTo(Combined);
}
}

using namespace lntweb;

static HRESULT
CreateDocument(IUnknown *Outer, REFIID Iid, void **Object, bool Mhtml)
{
    Document *Created;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (Outer && !IsEqualIID(Iid, IID_IUnknown))
        return E_INVALIDARG;
    Trace("create document for " + GuidText(Iid) + " on thread " + std::to_string(GetCurrentThreadId()) +
          " (" + std::to_string(sizeof(void *) * 8) + "-bit)");
    Created = new (std::nothrow) Document(Outer);
    if (!Created)
        return E_OUTOFMEMORY;
    if (Mhtml)
        Created->SetMhtml();
    if (!Created->Initialize())
    {
        Created->InnerRelease();
        return E_FAIL;
    }
    if (Outer)
    {
        *Object = Created->Inner();
        return S_OK;
    }
    hr = Created->QueryInterface(Iid, Object);
    Created->Release();
    return hr;
}

extern "C" HRESULT WINAPI
LntWebCreateDocument(IUnknown *Outer, REFIID Iid, void **Object)
{
    return CreateDocument(Outer, Iid, Object, false);
}

extern "C" HRESULT WINAPI
LntWebCreateMhtmlDocument(IUnknown *Outer, REFIID Iid, void **Object)
{
    return CreateDocument(Outer, Iid, Object, true);
}

HRESULT
lntweb::CreateFrameDocument(IUnknown *Parent, const std::string &Name, REFIID Iid, void **Object)
{
    IHTMLWindow2 *Window = nullptr;
    Document *Created;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    Created = new (std::nothrow) Document(nullptr);
    if (!Created)
        return E_OUTOFMEMORY;
    if (!Created->Initialize())
    {
        Created->InnerRelease();
        return E_FAIL;
    }
    if (Parent && SUCCEEDED(Parent->QueryInterface(IID_IHTMLWindow2, (void **)&Window)))
    {
        Created->SetFrameParent(Window, Name);
        Window->Release();
    }
    hr = Created->QueryInterface(Iid, Object);
    Created->Release();
    return hr;
}

/* The window of window.open without a browser application lives until it is closed */
HRESULT lntweb::OpenUnhostedWindow(BSTR Url, BSTR Name, IHTMLWindow2 **Result)
{
    Document *Opened = new (std::nothrow) Document(nullptr);
    IPersistMoniker *Persist = nullptr;
    IMoniker *Moniker = nullptr;
    HRESULT hr;

    if (!Opened)
        return E_OUTOFMEMORY;
    hr = CreateURLMoniker(nullptr, Url && *Url ? Url : L"about:blank", &Moniker);
    if (SUCCEEDED(hr))
        hr = Opened->Initialize() ? Opened->QueryInterface(IID_IPersistMoniker, (void **)&Persist) : E_FAIL;
    if (SUCCEEDED(hr))
        hr = Persist->Load(FALSE, Moniker, nullptr, 0);
    if (Persist)
        Persist->Release();
    if (SUCCEEDED(hr))
    {
        hr = Opened->get_parentWindow(Result);
        if (Name && Name[0] && Name[0] != L'_')
            (*Result)->put_name(Name);
        Opened->HoldForWindow();
    }
    Opened->Release();
    if (Moniker)
        Moniker->Release();
    return hr;
}
