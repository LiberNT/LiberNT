/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Script bridges of the mshtml dual interfaces
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

namespace lntweb
{

enum class BridgeKind
{
    Call = 0,
    Get = 1,
    Put = 2,
    PutRef = 3
};

HRESULT BridgeIds(REFIID Iid, LPOLESTR *Names, UINT Count, DISPID *Ids);
HRESULT BridgeInvoke(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                     EXCEPINFO *Exception, UINT *ArgError, IServiceProvider *Caller = nullptr);
bool BridgeHasMember(REFIID Iid, DISPID Id);
bool BridgeMethodName(REFIID Iid, DISPID Id, BSTR *Name);

HRESULT BridgeTypeInfo(REFIID Iid, UINT Index, ITypeInfo **Info);

class BridgeOwner
{
public:
    virtual HRESULT BridgeQueryInterface(REFIID Iid, void **Object) = 0;
    virtual ULONG BridgeAddRef() = 0;
    virtual ULONG BridgeRelease() = 0;
    virtual HRESULT Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count,
                           VARIANT *Result) = 0;
    virtual HRESULT BridgeNames(REFIID Iid, LPOLESTR *Names, UINT Count, DISPID *Ids)
    {
        return BridgeIds(Iid, Names, Count, Ids);
    }
    virtual HRESULT BridgeObjectTypeInfo(REFIID Iid, UINT Index, ITypeInfo **Info) { return BridgeTypeInfo(Iid, Index, Info); }
    virtual HRESULT BridgeDispatch(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                                   EXCEPINFO *Exception, UINT *ArgError)
    {
        return BridgeInvoke(Object, Iid, Id, Flags, Params, Result, Exception, ArgError);
    }
};

class DelegateOwner
{
public:
    virtual HRESULT DelegateQueryInterface(REFIID Iid, void **Object) = 0;
    virtual ULONG DelegateAddRef() = 0;
    virtual ULONG DelegateRelease() = 0;
    virtual HRESULT DelegateTarget(REFIID Iid, void **Object) = 0;
};

class BridgeBase
{
public:
    virtual ~BridgeBase() = default;
    virtual IUnknown *Unknown() = 0;

protected:
    ULONG ReleaseBridge(BridgeOwner *Owner);

    LONG m_BridgeRefs = 1;
};

struct BridgeEntry
{
    const char *Name;
    const IID *Iid;
    BridgeBase *(*Create)(BridgeOwner *Owner);
};

const BridgeEntry *FindBridge(REFIID Iid);
const BridgeEntry *FindBridge(const std::string &Name);
IUnknown *NewBridge(const BridgeEntry *Entry, BridgeOwner *Owner);
IUnknown *QueryBridge(REFIID Iid, BridgeOwner *Owner, const std::vector<std::string> &Allowed);
HRESULT NewBridgeInvoke(const BridgeEntry *Entry, BridgeOwner *Owner, DISPID Id, WORD Flags, DISPPARAMS *Params,
                        VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError, IServiceProvider *Caller = nullptr);
HRESULT BridgeNamedTypeInfo(const std::wstring &Name, ITypeInfo **Info);
HRESULT BridgeClassInfo(IUnknown *Outer, const std::wstring &DispName, REFIID Iid, void **Object);
HRESULT BridgeDispInterfaceName(REFIID Iid, std::wstring &Name);
HRESULT BridgeEventId(REFIID Events, const std::string &Type, DISPID *Id);
HRESULT BridgeUnsupported(const char *Interface, const char *Name);
HRESULT BridgeOutObject(HRESULT Status, VARIANT &Result, REFIID Iid, void **Value);

inline HRESULT
BridgeTypeInfoCount(UINT *Count)
{
    if (!Count)
        return E_INVALIDARG;
    *Count = 1;
    return S_OK;
}

inline void BridgeIn(VARIANT &Arg, BSTR Value) { V_VT(&Arg) = VT_BSTR; V_BSTR(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, const OLECHAR *Value) { V_VT(&Arg) = VT_BSTR; V_BSTR(&Arg) = (BSTR)Value; }
inline void BridgeIn(VARIANT &Arg, const VARIANT &Value) { Arg = Value; }
inline void
BridgeIn(VARIANT &Arg, const VARIANT *Value)
{
    if (Value)
    {
        Arg = *Value;
        return;
    }
    V_VT(&Arg) = VT_ERROR;
    V_ERROR(&Arg) = DISP_E_PARAMNOTFOUND;
}
inline void BridgeIn(VARIANT &Arg, LONG Value) { V_VT(&Arg) = VT_I4; V_I4(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, int Value) { V_VT(&Arg) = VT_I4; V_I4(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, short Value) { V_VT(&Arg) = VT_I2; V_I2(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, USHORT Value) { V_VT(&Arg) = VT_UI2; V_UI2(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, ULONG Value) { V_VT(&Arg) = VT_UI4; V_UI4(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, float Value) { V_VT(&Arg) = VT_R4; V_R4(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, double Value) { V_VT(&Arg) = VT_R8; V_R8(&Arg) = Value; }
inline void BridgeIn(VARIANT &Arg, LONGLONG Value) { V_VT(&Arg) = VT_R8; V_R8(&Arg) = (double)Value; }
inline void BridgeIn(VARIANT &Arg, ULONGLONG Value) { V_VT(&Arg) = VT_R8; V_R8(&Arg) = (double)Value; }
inline void BridgeIn(VARIANT &Arg, SAFEARRAY *Value) { V_VT(&Arg) = VT_ARRAY | VT_VARIANT; V_ARRAY(&Arg) = Value; }
inline void BridgeInBool(VARIANT &Arg, VARIANT_BOOL Value)
{
    if (Value == VARIANT_TRUE || Value == VARIANT_FALSE)
    {
        V_VT(&Arg) = VT_BOOL;
        V_BOOL(&Arg) = Value;
    }
    else
    {
        V_VT(&Arg) = VT_I2;
        V_I2(&Arg) = Value;
    }
}
template <class T>
inline typename std::enable_if<std::is_enum<T>::value>::type
BridgeIn(VARIANT &Arg, T Value)
{
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = (LONG)Value;
}
class BridgeObject
{
public:
    BridgeObject(VARIANT &Arg, IUnknown *Value)
    {
        if (Value && SUCCEEDED(Value->QueryInterface(IID_IDispatch, (void **)&m_Dispatch)))
        {
            V_VT(&Arg) = VT_DISPATCH;
            V_DISPATCH(&Arg) = m_Dispatch;
            return;
        }
        m_Dispatch = nullptr;
        V_VT(&Arg) = VT_UNKNOWN;
        V_UNKNOWN(&Arg) = Value;
    }
    ~BridgeObject()
    {
        if (m_Dispatch)
            m_Dispatch->Release();
    }
    BridgeObject(const BridgeObject &) = delete;
    BridgeObject &operator=(const BridgeObject &) = delete;

private:
    IDispatch *m_Dispatch = nullptr;
};

HRESULT BridgeOutType(HRESULT Status, VARIANT &Result, VARTYPE Type, VARIANT *Converted);

inline HRESULT
BridgeOut(HRESULT Status, VARIANT &Result, VARIANT *Value)
{
    if (FAILED(Status))
    {
        VariantClear(&Result);
        VariantInit(Value);
        return Status;
    }
    *Value = Result;
    return S_OK;
}
inline HRESULT
BridgeOut(HRESULT Status, VARIANT &Result, BSTR *Value)
{
    VARIANT Converted;

    *Value = nullptr;
    Status = BridgeOutType(Status, Result, VT_BSTR, &Converted);
    if (Status == S_OK)
        *Value = V_BSTR(&Converted);
    return SUCCEEDED(Status) ? S_OK : Status;
}
#define LNTWEB_BRIDGE_SCALAR(Type, VarType, Field)                                                                 \
    inline HRESULT BridgeOut(HRESULT Status, VARIANT &Result, Type *Value)                                         \
    {                                                                                                              \
        VARIANT Converted;                                                                                         \
        *Value = 0;                                                                                                \
        Status = BridgeOutType(Status, Result, VarType, &Converted);                                               \
        if (Status == S_OK)                                                                                        \
            *Value = (Type)Field(&Converted);                                                                      \
        return SUCCEEDED(Status) ? S_OK : Status;                                                                  \
    }
LNTWEB_BRIDGE_SCALAR(LONG, VT_I4, V_I4)
LNTWEB_BRIDGE_SCALAR(int, VT_I4, V_I4)
LNTWEB_BRIDGE_SCALAR(short, VT_I2, V_I2)
LNTWEB_BRIDGE_SCALAR(USHORT, VT_UI2, V_UI2)
LNTWEB_BRIDGE_SCALAR(ULONG, VT_UI4, V_UI4)
LNTWEB_BRIDGE_SCALAR(float, VT_R4, V_R4)
LNTWEB_BRIDGE_SCALAR(double, VT_R8, V_R8)
LNTWEB_BRIDGE_SCALAR(LONGLONG, VT_R8, V_R8)
LNTWEB_BRIDGE_SCALAR(ULONGLONG, VT_R8, V_R8)
#undef LNTWEB_BRIDGE_SCALAR
inline HRESULT
BridgeOutBool(HRESULT Status, VARIANT &Result, VARIANT_BOOL *Value)
{
    VARIANT Converted;

    *Value = VARIANT_FALSE;
    Status = BridgeOutType(Status, Result, VT_BOOL, &Converted);
    if (Status == S_OK)
        *Value = V_BOOL(&Converted) ? VARIANT_TRUE : VARIANT_FALSE;
    return SUCCEEDED(Status) ? S_OK : Status;
}
template <class T>
inline typename std::enable_if<std::is_enum<T>::value, HRESULT>::type
BridgeOut(HRESULT Status, VARIANT &Result, T *Value)
{
    LONG Number;

    Status = BridgeOut(Status, Result, &Number);
    *Value = (T)Number;
    return Status;
}

}
