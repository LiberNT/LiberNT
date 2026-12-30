/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Custom data of functions, parameters, variables and implemented interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>

static const GUID InterfaceId = {0x6a1c1f30,0x52c1,0x4d1b,{0x9d,0x51,0x10,0x4f,0x6a,0x3b,0x7c,0x01}};
static const GUID ClassId = {0x6a1c1f30,0x52c1,0x4d1b,{0x9d,0x51,0x10,0x4f,0x6a,0x3b,0x7c,0x02}};
static const GUID FirstId = {0x6a1c1f30,0x52c1,0x4d1b,{0x9d,0x51,0x10,0x4f,0x6a,0x3b,0x7c,0x03}};
static const GUID SecondId = {0x6a1c1f30,0x52c1,0x4d1b,{0x9d,0x51,0x10,0x4f,0x6a,0x3b,0x7c,0x04}};
static const GUID MissingId = {0x6a1c1f30,0x52c1,0x4d1b,{0x9d,0x51,0x10,0x4f,0x6a,0x3b,0x7c,0x05}};

#ifdef _WIN64
#define TEST_SYSKIND SYS_WIN64
#else
#define TEST_SYSKIND SYS_WIN32
#endif

static void
CheckText_(ULONG Line, HRESULT hr, VARIANT *Value, PCWSTR Expected)
{
    ok_(__FILE__, Line)(hr == S_OK, "got 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    if (Expected)
        ok_(__FILE__, Line)(V_VT(Value) == VT_BSTR && !lstrcmpW(V_BSTR(Value), Expected), "type %u, %s, expected %s\n", V_VT(Value),
                            V_VT(Value) == VT_BSTR ? wine_dbgstr_w(V_BSTR(Value)) : "-", wine_dbgstr_w(Expected));
    else
        ok_(__FILE__, Line)(V_VT(Value) == VT_EMPTY, "type %u, expected none\n", V_VT(Value));
    VariantClear(Value);
}

static void
CheckCount_(ULONG Line, HRESULT hr, CUSTDATA *Data, ULONG Expected)
{
    ok_(__FILE__, Line)(hr == S_OK, "got 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    ok_(__FILE__, Line)(Data->cCustData == Expected, "%lu entries, expected %lu\n", Data->cCustData, Expected);
    ClearCustData(Data);
}

#define CheckText(Info, Get, Id, Expected, ...) do { \
    VARIANT Value_; \
    HRESULT hr_; \
    VariantInit(&Value_); \
    hr_ = ITypeInfo2_##Get(Info, __VA_ARGS__, Id, &Value_); \
    CheckText_(__LINE__, hr_, &Value_, Expected); \
} while (0)

#define CheckCount(Info, Get, Expected, ...) do { \
    CUSTDATA Data_ = {0}; \
    HRESULT hr_; \
    hr_ = ITypeInfo2_##Get(Info, __VA_ARGS__, &Data_); \
    CheckCount_(__LINE__, hr_, &Data_, Expected); \
} while (0)

static void
CheckInterface(ITypeInfo2 *Info)
{
    CheckText(Info, GetFuncCustData, &FirstId, L"function", 0);
    CheckText(Info, GetFuncCustData, &SecondId, L"function, second", 0);
    CheckText(Info, GetFuncCustData, &MissingId, NULL, 0);
    CheckCount(Info, GetAllFuncCustData, 2, 0);
    CheckText(Info, GetParamCustData, &FirstId, NULL, 0, 0);
    CheckText(Info, GetParamCustData, &FirstId, L"parameter", 0, 1);
    CheckCount(Info, GetAllParamCustData, 0, 0, 0);
    CheckCount(Info, GetAllParamCustData, 1, 0, 1);

    /* Only a parameter of this one has custom data */
    CheckText(Info, GetFuncCustData, &FirstId, NULL, 1);
    CheckText(Info, GetParamCustData, &FirstId, L"first of two", 1, 0);
    CheckText(Info, GetParamCustData, &FirstId, NULL, 1, 1);
    CheckCount(Info, GetAllFuncCustData, 0, 1);
    CheckCount(Info, GetAllParamCustData, 1, 1, 0);

    CheckText(Info, GetFuncCustData, &FirstId, NULL, 2);
    CheckText(Info, GetParamCustData, &FirstId, NULL, 2, 0);
}

static void
CheckEnum(ITypeInfo2 *Info)
{
    CheckText(Info, GetVarCustData, &FirstId, NULL, 0);
    CheckText(Info, GetVarCustData, &FirstId, L"variable", 1);
    CheckCount(Info, GetAllVarCustData, 1, 1);
}

static void
CheckClass(ITypeInfo2 *Info)
{
    CheckText(Info, GetImplTypeCustData, &FirstId, L"implemented", 0);
    CheckText(Info, GetImplTypeCustData, &SecondId, NULL, 0);
    CheckCount(Info, GetAllImplTypeCustData, 1, 0);
}

static ICreateTypeInfo2 *
CreateInfo(ICreateTypeLib2 *Library, PCWSTR Name, TYPEKIND Kind, const GUID *Id, ITypeInfo2 **Info)
{
    ICreateTypeInfo *Old = NULL;
    ICreateTypeInfo2 *Create = NULL;
    HRESULT hr;

    *Info = NULL;
    hr = ICreateTypeLib2_CreateTypeInfo(Library, (LPOLESTR)Name, Kind, &Old);
    ok(hr == S_OK, "CreateTypeInfo returned 0x%lx\n", hr);
    if (hr != S_OK)
        return NULL;
    hr = ICreateTypeInfo_QueryInterface(Old, &IID_ICreateTypeInfo2, (void **)&Create);
    ok(hr == S_OK, "no ICreateTypeInfo2: 0x%lx\n", hr);
    ICreateTypeInfo_Release(Old);
    if (hr != S_OK)
        return NULL;
    hr = ICreateTypeInfo2_QueryInterface(Create, &IID_ITypeInfo2, (void **)Info);
    ok(hr == S_OK, "no ITypeInfo2: 0x%lx\n", hr);
    if (Id)
    {
        hr = ICreateTypeInfo2_SetGuid(Create, Id);
        ok(hr == S_OK, "SetGuid returned 0x%lx\n", hr);
    }
    if (!*Info)
    {
        ICreateTypeInfo2_Release(Create);
        return NULL;
    }
    return Create;
}

static void
AddFunction(ICreateTypeInfo2 *Create, UINT Index)
{
    ELEMDESC Parameters[2];
    FUNCDESC Function;
    HRESULT hr;

    ZeroMemory(&Function, sizeof(Function));
    ZeroMemory(Parameters, sizeof(Parameters));
    Parameters[0].tdesc.vt = VT_I4;
    Parameters[0].paramdesc.wParamFlags = PARAMFLAG_FIN;
    Parameters[1].tdesc.vt = VT_BSTR;
    Parameters[1].paramdesc.wParamFlags = PARAMFLAG_FIN;
    Function.memid = 0x60010000 + Index;
    Function.funckind = FUNC_PUREVIRTUAL;
    Function.invkind = INVOKE_FUNC;
    Function.callconv = CC_STDCALL;
    Function.elemdescFunc.tdesc.vt = VT_HRESULT;
    Function.cParams = RTL_NUMBER_OF(Parameters);
    Function.lprgelemdescParam = Parameters;
    hr = ICreateTypeInfo2_AddFuncDesc(Create, Index, &Function);
    ok(hr == S_OK, "AddFuncDesc %u returned 0x%lx\n", Index, hr);
}

static void
AddConstant(ICreateTypeInfo2 *Create, UINT Index)
{
    VARDESC Variable;
    VARIANT Value;
    HRESULT hr;

    ZeroMemory(&Variable, sizeof(Variable));
    V_VT(&Value) = VT_I4;
    V_I4(&Value) = Index;
    Variable.memid = 0x40000000 + Index;
    Variable.varkind = VAR_CONST;
    Variable.lpvarValue = &Value;
    Variable.elemdescVar.tdesc.vt = VT_I4;
    hr = ICreateTypeInfo2_AddVarDesc(Create, Index, &Variable);
    ok(hr == S_OK, "AddVarDesc %u returned 0x%lx\n", Index, hr);
}

#define Set(Create, Method, Id, Text, Expected, ...) do { \
    VARIANT Value_; \
    HRESULT hr_; \
    V_VT(&Value_) = VT_BSTR; \
    V_BSTR(&Value_) = SysAllocString(Text); \
    hr_ = ICreateTypeInfo2_##Method(Create, __VA_ARGS__, Id, &Value_); \
    ok(hr_ == (Expected), #Method " returned 0x%lx, expected 0x%lx\n", hr_, (HRESULT)(Expected)); \
    VariantClear(&Value_); \
} while (0)

static void
CheckLibrary(ITypeLib *Library)
{
    ITypeLib2 *Library2;
    VARIANT Value;
    HRESULT hr;

    hr = ITypeLib_QueryInterface(Library, &IID_ITypeLib2, (void **)&Library2);
    ok(hr == S_OK, "no ITypeLib2: 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    VariantInit(&Value);
    hr = ITypeLib2_GetCustData(Library2, &FirstId, &Value);
    CheckText_(__LINE__, hr, &Value, L"library");
    hr = ITypeLib2_GetCustData(Library2, &MissingId, &Value);
    CheckText_(__LINE__, hr, &Value, NULL);
    ITypeLib2_Release(Library2);
}

static void
CheckSaved(PCWSTR Path)
{
    static const struct { PCWSTR Name; void (*Check)(ITypeInfo2 *); } Types[] =
    {
        { L"ITest", CheckInterface }, { L"Constants", CheckEnum }, { L"Test", CheckClass },
    };
    ITypeLib *Library = NULL;
    ITypeInfo *Info;
    ITypeInfo2 *Info2;
    UINT Index;
    HRESULT hr;

    hr = LoadTypeLibEx(Path, REGKIND_NONE, &Library);
    ok(hr == S_OK, "LoadTypeLibEx returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    CheckLibrary(Library);
    ok(ITypeLib_GetTypeInfoCount(Library) == RTL_NUMBER_OF(Types), "%u types\n", ITypeLib_GetTypeInfoCount(Library));
    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        BSTR Name = NULL;

        hr = ITypeLib_GetTypeInfo(Library, Index, &Info);
        ok(hr == S_OK, "GetTypeInfo %u returned 0x%lx\n", Index, hr);
        if (hr != S_OK)
            continue;
        hr = ITypeInfo_GetDocumentation(Info, MEMBERID_NIL, &Name, NULL, NULL, NULL);
        ok(hr == S_OK && !lstrcmpW(Name, Types[Index].Name), "type %u is %s\n", Index, wine_dbgstr_w(Name));
        SysFreeString(Name);
        hr = ITypeInfo_QueryInterface(Info, &IID_ITypeInfo2, (void **)&Info2);
        ok(hr == S_OK, "no ITypeInfo2: 0x%lx\n", hr);
        if (hr == S_OK)
        {
            Types[Index].Check(Info2);
            ITypeInfo2_Release(Info2);
        }
        ITypeInfo_Release(Info);
    }
    ITypeLib_Release(Library);
}

static HRESULT
FillLibrary(ICreateTypeLib2 *Library, ICreateTypeInfo2 *Interface, ITypeInfo2 *InterfaceInfo, ICreateTypeInfo2 *Enum,
            ITypeInfo2 *EnumInfo, ICreateTypeInfo2 *Class, ITypeInfo2 *ClassInfo)
{
    HREFTYPE Reference = 0;
    VARIANT Value;
    UINT Index;
    HRESULT hr;

    Set(Interface, SetFuncCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 0);
    Set(Interface, SetParamCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 0, 0);
    Set(Enum, SetVarCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 0);
    Set(Class, SetImplTypeCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 0);

    for (Index = 0; Index < 3; Index++)
        AddFunction(Interface, Index);
    for (Index = 0; Index < 2; Index++)
        AddConstant(Enum, Index);
    hr = ICreateTypeInfo2_AddRefTypeInfo(Class, (ITypeInfo *)InterfaceInfo, &Reference);
    ok(hr == S_OK, "AddRefTypeInfo returned 0x%lx\n", hr);
    hr = ICreateTypeInfo2_AddImplType(Class, 0, Reference);
    ok(hr == S_OK, "AddImplType returned 0x%lx\n", hr);

    hr = ICreateTypeInfo2_SetFuncCustData(Interface, 0, &FirstId, NULL);
    ok(hr == E_INVALIDARG, "no value: 0x%lx\n", hr);

    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"library");
    hr = ICreateTypeLib2_SetCustData(Library, &FirstId, &Value);
    ok(hr == S_OK, "SetCustData returned 0x%lx\n", hr);
    VariantClear(&Value);
    Set(Interface, SetFuncCustData, &FirstId, L"replaced below", S_OK, 0);
    Set(Interface, SetFuncCustData, &FirstId, L"function", S_OK, 0);
    Set(Interface, SetFuncCustData, &SecondId, L"function, second", S_OK, 0);
    Set(Interface, SetFuncCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 3);
    Set(Interface, SetParamCustData, &FirstId, L"parameter", S_OK, 0, 1);
    Set(Interface, SetParamCustData, &FirstId, L"first of two", S_OK, 1, 0);
    Set(Interface, SetParamCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 0, 2);
    Set(Enum, SetVarCustData, &FirstId, L"variable", S_OK, 1);
    Set(Enum, SetVarCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 2);
    Set(Class, SetImplTypeCustData, &FirstId, L"implemented", S_OK, 0);
    Set(Class, SetImplTypeCustData, &FirstId, L"none", TYPE_E_ELEMENTNOTFOUND, 1);

    hr = ICreateTypeInfo2_LayOut(Interface);
    ok(hr == S_OK, "LayOut returned 0x%lx\n", hr);
    CheckInterface(InterfaceInfo);
    CheckEnum(EnumInfo);
    CheckClass(ClassInfo);

    hr = ICreateTypeLib2_SaveAllChanges(Library);
    ok(hr == S_OK, "SaveAllChanges returned 0x%lx\n", hr);
    return hr;
}

static void
ReleaseInfo(ICreateTypeInfo2 *Create, ITypeInfo2 *Info)
{
    if (Info)
        ITypeInfo2_Release(Info);
    if (Create)
        ICreateTypeInfo2_Release(Create);
}

static void
CheckLibraryFile(PCWSTR Path)
{
    ICreateTypeInfo2 *Interface, *Enum, *Class;
    ITypeInfo2 *InterfaceInfo, *EnumInfo, *ClassInfo;
    ICreateTypeLib2 *Library = NULL;
    HRESULT hr;

    hr = CreateTypeLib2(TEST_SYSKIND, Path, &Library);
    ok(hr == S_OK, "CreateTypeLib2 returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;

    Interface = CreateInfo(Library, L"ITest", TKIND_INTERFACE, &InterfaceId, &InterfaceInfo);
    Enum = CreateInfo(Library, L"Constants", TKIND_ENUM, NULL, &EnumInfo);
    Class = CreateInfo(Library, L"Test", TKIND_COCLASS, &ClassId, &ClassInfo);
    if (Interface && Enum && Class)
        hr = FillLibrary(Library, Interface, InterfaceInfo, Enum, EnumInfo, Class, ClassInfo);
    else
        hr = E_FAIL;
    ReleaseInfo(Interface, InterfaceInfo);
    ReleaseInfo(Enum, EnumInfo);
    ReleaseInfo(Class, ClassInfo);
    ICreateTypeLib2_Release(Library);

    if (hr == S_OK)
        CheckSaved(Path);
}

START_TEST(TypeInfoCustData)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    ULONG Length;

    Length = GetTempPathW(RTL_NUMBER_OF(Folder), Folder);
    ok(Length != 0 && Length < RTL_NUMBER_OF(Folder), "no folder for the library: %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= RTL_NUMBER_OF(Folder))
        return;
    Length = GetTempFileNameW(Folder, L"tcd", 0, Path);
    ok(Length != 0, "no name for the library: %lu\n", GetLastError());
    if (Length == 0)
        return;
    CheckLibraryFile(Path);
    ok(DeleteFileW(Path), "the library stays: %lu\n", GetLastError());
}
