/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Torture tests for the PSPropertyBag functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE

#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <ocidl.h>
#include <propsys.h>
#include <propvarutil.h>
#include <string.h>
#include <wchar.h>
#include <pseh/pseh2.h>

typedef HRESULT (WINAPI *FN_PSPropertyBag_WriteDWORD)(IPropertyBag *, LPCWSTR, DWORD);

static FN_PSPropertyBag_WriteDWORD pPSPropertyBag_WriteDWORD;

static const GUID TestGuid = { 0x00112233, 0x4455, 0x6677, { 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff } };
static const WCHAR TestGuidText[] = L"{00112233-4455-6677-8899-AABBCCDDEEFF}";

#define PROPERTYBAG_FUNCTIONS(X) \
    X(Delete, (IPropertyBag *, LPCWSTR)) \
    X(ReadBOOL, (IPropertyBag *, LPCWSTR, BOOL *)) \
    X(ReadBSTR, (IPropertyBag *, LPCWSTR, BSTR *)) \
    X(ReadDWORD, (IPropertyBag *, LPCWSTR, DWORD *)) \
    X(ReadGUID, (IPropertyBag *, LPCWSTR, GUID *)) \
    X(ReadInt, (IPropertyBag *, LPCWSTR, INT *)) \
    X(ReadLONG, (IPropertyBag *, LPCWSTR, LONG *)) \
    X(ReadPOINTL, (IPropertyBag *, LPCWSTR, POINTL *)) \
    X(ReadPOINTS, (IPropertyBag *, LPCWSTR, POINTS *)) \
    X(ReadPropertyKey, (IPropertyBag *, LPCWSTR, PROPERTYKEY *)) \
    X(ReadRECTL, (IPropertyBag *, LPCWSTR, RECTL *)) \
    X(ReadSHORT, (IPropertyBag *, LPCWSTR, SHORT *)) \
    X(ReadStr, (IPropertyBag *, LPCWSTR, LPWSTR, int)) \
    X(ReadStrAlloc, (IPropertyBag *, LPCWSTR, PWSTR *)) \
    X(ReadStream, (IPropertyBag *, LPCWSTR, IStream **)) \
    X(ReadType, (IPropertyBag *, LPCWSTR, VARIANT *, VARTYPE)) \
    X(ReadULONGLONG, (IPropertyBag *, LPCWSTR, ULONGLONG *)) \
    X(ReadUnknown, (IPropertyBag *, LPCWSTR, REFIID, void **)) \
    X(WriteBOOL, (IPropertyBag *, LPCWSTR, BOOL)) \
    X(WriteBSTR, (IPropertyBag *, LPCWSTR, BSTR)) \
    X(WriteGUID, (IPropertyBag *, LPCWSTR, const GUID *)) \
    X(WriteInt, (IPropertyBag *, LPCWSTR, INT)) \
    X(WriteLONG, (IPropertyBag *, LPCWSTR, LONG)) \
    X(WritePOINTL, (IPropertyBag *, LPCWSTR, const POINTL *)) \
    X(WritePOINTS, (IPropertyBag *, LPCWSTR, const POINTS *)) \
    X(WritePropertyKey, (IPropertyBag *, LPCWSTR, REFPROPERTYKEY)) \
    X(WriteRECTL, (IPropertyBag *, LPCWSTR, const RECTL *)) \
    X(WriteSHORT, (IPropertyBag *, LPCWSTR, SHORT)) \
    X(WriteStr, (IPropertyBag *, LPCWSTR, LPCWSTR)) \
    X(WriteStream, (IPropertyBag *, LPCWSTR, IStream *)) \
    X(WriteULONGLONG, (IPropertyBag *, LPCWSTR, ULONGLONG)) \
    X(WriteUnknown, (IPropertyBag *, LPCWSTR, IUnknown *))

/* Repeating the prototypes makes the compiler check the calling convention of propsys.h */
#define DECLARE_FUNCTION(Name, Args) \
    HRESULT WINAPI PSPropertyBag_##Name Args; \
    typedef HRESULT (WINAPI *FN_##Name) Args; \
    static FN_##Name p##Name;
PROPERTYBAG_FUNCTIONS(DECLARE_FUNCTION)

typedef struct _TESTBAG
{
    IPropertyBag IPropertyBag_iface;
    LONG cRef;
    LONG cWrites;
    LONG cReads;
    WCHAR szLastName[260];
    VARTYPE vtLast;
    ULONG ulLast;
    HRESULT hrWrite;
    BOOL bClearedByCallee;
} TESTBAG;

static inline TESTBAG *impl_from_IPropertyBag(IPropertyBag *iface)
{
    return CONTAINING_RECORD(iface, TESTBAG, IPropertyBag_iface);
}

static HRESULT STDMETHODCALLTYPE
TestBag_QueryInterface(IPropertyBag *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertyBag))
    {
        *ppv = iface;
        IPropertyBag_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
TestBag_AddRef(IPropertyBag *iface)
{
    return InterlockedIncrement(&impl_from_IPropertyBag(iface)->cRef);
}

static ULONG STDMETHODCALLTYPE
TestBag_Release(IPropertyBag *iface)
{
    return InterlockedDecrement(&impl_from_IPropertyBag(iface)->cRef);
}

static HRESULT STDMETHODCALLTYPE
TestBag_Read(IPropertyBag *iface, LPCOLESTR pszName, VARIANT *pVar, IErrorLog *pLog)
{
    InterlockedIncrement(&impl_from_IPropertyBag(iface)->cReads);
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
TestBag_Write(IPropertyBag *iface, LPCOLESTR pszName, VARIANT *pVar)
{
    TESTBAG *This = impl_from_IPropertyBag(iface);

    InterlockedIncrement(&This->cWrites);
    This->vtLast = V_VT(pVar);
    This->ulLast = V_UI4(pVar);
    lstrcpynW(This->szLastName, pszName, ARRAYSIZE(This->szLastName));
    return This->hrWrite;
}

static const IPropertyBagVtbl TestBagVtbl =
{
    TestBag_QueryInterface,
    TestBag_AddRef,
    TestBag_Release,
    TestBag_Read,
    TestBag_Write
};

static void
InitBag(_Out_ TESTBAG *pBag)
{
    memset(pBag, 0, sizeof(*pBag));
    pBag->IPropertyBag_iface.lpVtbl = &TestBagVtbl;
    pBag->cRef = 1;
    pBag->hrWrite = S_OK;
}

static void
Test_BadArguments(void)
{
    TESTBAG bag;
    HRESULT hr;

    InitBag(&bag);

    hr = pPSPropertyBag_WriteDWORD(NULL, L"Value", 42);
    ok(hr == E_INVALIDARG, "NULL bag: expected E_INVALIDARG, got 0x%08lx\n", hr);

    hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, NULL, 42);
    ok(hr == E_INVALIDARG, "NULL name: expected E_INVALIDARG, got 0x%08lx\n", hr);
    ok(bag.cWrites == 0, "the bag must not be touched on failure, %ld writes\n", bag.cWrites);

    hr = pPSPropertyBag_WriteDWORD(NULL, NULL, 42);
    ok(hr == E_INVALIDARG, "both NULL: expected E_INVALIDARG, got 0x%08lx\n", hr);

    hr = E_NOTIMPL;
    _SEH2_TRY
    {
        hr = pPSPropertyBag_WriteDWORD((IPropertyBag *)InvalidPointer, L"Value", 42);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        trace("bogus bag raised 0x%08lx\n", _SEH2_GetExceptionCode());
        hr = E_FAIL;
    }
    _SEH2_END;
    ok(FAILED(hr), "a bogus bag must not succeed, got 0x%08lx\n", hr);

    InitBag(&bag);
    hr = E_NOTIMPL;
    _SEH2_TRY
    {
        hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, (LPCWSTR)InvalidPointer, 42);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        trace("bogus name raised 0x%08lx\n", _SEH2_GetExceptionCode());
        hr = E_FAIL;
    }
    _SEH2_END;
    ok(bag.cWrites == 1,
       "the name pointer is forwarded verbatim, so the bag must still be called once (%ld)\n",
       bag.cWrites);
}

static void
Test_Values(void)
{
    static const DWORD Values[] =
    {
        0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xDEADBEEF, 0x0000FFFF, 0xFFFF0000
    };
    TESTBAG bag;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        InitBag(&bag);
        hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, L"Value", Values[i]);
        ok(hr == S_OK, "value 0x%08lx: expected S_OK, got 0x%08lx\n", Values[i], hr);
        ok(bag.cWrites == 1, "value 0x%08lx: expected one write, got %ld\n",
           Values[i], bag.cWrites);
        ok(bag.vtLast == VT_UI4, "value 0x%08lx: expected VT_UI4, got %u\n",
           Values[i], bag.vtLast);
        ok(bag.ulLast == Values[i], "expected 0x%08lx, got 0x%08lx\n", Values[i], bag.ulLast);
        ok(bag.cRef == 1, "the helper must not keep a reference, cRef %ld\n", bag.cRef);
        ok(bag.cReads == 0, "the helper must not read, %ld reads\n", bag.cReads);
    }
}

static void
Test_Names(void)
{
    static const WCHAR szLong[] =
        L"0123456789012345678901234567890123456789012345678901234567890123"
        L"0123456789012345678901234567890123456789012345678901234567890123";
    static const WCHAR *Names[] = { L"", L"a", L"With Space", L"Uni\x00e9\x4e2d", NULL };
    TESTBAG bag;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        const WCHAR *pszName = Names[i] ? Names[i] : szLong;

        InitBag(&bag);
        hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, pszName, 7);
        ok(hr == S_OK, "name %ls: expected S_OK, got 0x%08lx\n", pszName, hr);
        ok(wcscmp(bag.szLastName, pszName) == 0,
           "name mismatch: wrote %ls, expected %ls\n", bag.szLastName, pszName);
    }
}

static void
Test_FailurePropagation(void)
{
    static const HRESULT Errors[] =
    {
        E_FAIL, E_OUTOFMEMORY, E_NOTIMPL, E_ACCESSDENIED, S_FALSE,
        (HRESULT)0x80070005, (HRESULT)0x8007000E
    };
    TESTBAG bag;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Errors); i++)
    {
        InitBag(&bag);
        bag.hrWrite = Errors[i];
        hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, L"Value", 1);
        ok(hr == Errors[i], "expected the bag's 0x%08lx to propagate, got 0x%08lx\n",
           Errors[i], hr);
        ok(bag.cWrites == 1, "the bag must still be called once, got %ld\n", bag.cWrites);
    }
}

static void
Test_Churn(void)
{
    TESTBAG bag;
    UINT i;
    LONG Bad = 0;

    InitBag(&bag);
    for (i = 0; i < 50000; i++)
    {
        if (pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, L"Value", i) != S_OK)
        {
            Bad++;
            break;
        }
        if (bag.ulLast != i || bag.vtLast != VT_UI4)
        {
            Bad++;
            break;
        }
    }
    ok(Bad == 0, "50000 writes stayed consistent (stopped at %u)\n", i);
    ok(bag.cWrites == (LONG)i, "expected %u writes, got %ld\n", i, bag.cWrites);
    ok(bag.cRef == 1, "no reference may leak, cRef %ld\n", bag.cRef);
}

static DWORD WINAPI
HammerThread(LPVOID pv)
{
    LONG *pFailures = (LONG *)pv;
    TESTBAG bag;
    UINT i;

    InitBag(&bag);
    for (i = 0; i < 20000; i++)
    {
        if (pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, L"Threaded", i) != S_OK)
        {
            InterlockedIncrement(pFailures);
            break;
        }
    }
    if (bag.cRef != 1)
        InterlockedIncrement(pFailures);
    return 0;
}

static void
Test_Threaded(void)
{
    HANDLE hThreads[4];
    LONG Failures = 0;
    UINT i;

    for (i = 0; i < ARRAYSIZE(hThreads); i++)
        hThreads[i] = CreateThread(NULL, 0, HammerThread, &Failures, 0, NULL);

    WaitForMultipleObjects(ARRAYSIZE(hThreads), hThreads, TRUE, 60000);
    for (i = 0; i < ARRAYSIZE(hThreads); i++)
    {
        if (hThreads[i])
            CloseHandle(hThreads[i]);
    }
    ok(Failures == 0, "%ld threaded iterations misbehaved\n", Failures);
}

static void
Test_WithoutCom(void)
{
    TESTBAG bag;
    HRESULT hr;

    InitBag(&bag);
    hr = pPSPropertyBag_WriteDWORD(&bag.IPropertyBag_iface, L"NoCom", 5);
    ok(hr == S_OK, "the helper must not need CoInitialize, got 0x%08lx\n", hr);
    ok(bag.vtLast == VT_UI4, "expected VT_UI4, got %u\n", bag.vtLast);
}

static void
Test_VariantToGUID(void)
{
    VARIANT var;
    GUID guid;
    HRESULT hr;
    UINT i;

    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = SysAllocString(L"{00112233-4455-6677-8899-AABBCCDDEEFF} 7");
    memset(&guid, 0, sizeof(guid));
    hr = VariantToGUID(&var, &guid);
    ok(hr == S_OK && IsEqualGUID(&guid, &TestGuid), "text after the GUID: 0x%08lx\n", hr);
    VariantClear(&var);
    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = SysAllocString(L"{00112233-4455-6677-8899-AABBCCDDEEFF");
    hr = VariantToGUID(&var, &guid);
    ok(hr == E_FAIL, "no closing brace: 0x%08lx\n", hr);
    VariantClear(&var);

    for (i = sizeof(GUID) - 1; i <= sizeof(GUID) + 1; i++)
    {
        V_VT(&var) = VT_ARRAY | VT_UI1;
        V_ARRAY(&var) = SafeArrayCreateVector(VT_UI1, 0, i);
        memcpy(V_ARRAY(&var)->pvData, &TestGuid, min(i, sizeof(GUID)));
        memset(&guid, 0, sizeof(guid));
        hr = VariantToGUID(&var, &guid);
        if (i < sizeof(GUID))
            ok(hr == E_FAIL, "%u bytes: 0x%08lx\n", i, hr);
        else
            ok(hr == S_OK && IsEqualGUID(&guid, &TestGuid), "%u bytes: 0x%08lx\n", i, hr);
        VariantClear(&var);
    }

    hr = VariantToGUID(&var, &guid);
    ok(hr == E_INVALIDARG, "VT_EMPTY: 0x%08lx\n", hr);
    V_VT(&var) = VT_I4;
    hr = VariantToGUID(&var, &guid);
    ok(hr == E_INVALIDARG, "VT_I4: 0x%08lx\n", hr);
}

typedef struct _CALL
{
    BOOL bWrite;
    WCHAR szName[300];
    VARTYPE vt;
    LONG lValue;
    void *pvValue;
    WCHAR szText[48];
} CALL;

/* Records every call, returns vRead on reads, and fails the calls from FailFirst to FailLast (from 1) */
typedef struct _LOGBAG
{
    IPropertyBag IPropertyBag_iface;
    LONG cRef;
    VARIANT vRead;
    HRESULT hr;
    UINT FailFirst, FailLast;
    UINT cCalls;
    CALL Calls[8];
} LOGBAG;

typedef struct _TESTOBJECT
{
    IUnknown IUnknown_iface;
    LONG cRef;
    BOOL bStream;
} TESTOBJECT;

typedef HRESULT (WINAPI *FN_ReadAny)(IPropertyBag *, LPCWSTR, void *);

static HRESULT STDMETHODCALLTYPE
LogBag_QueryInterface(IPropertyBag *iface, REFIID riid, void **ppv)
{
    ok(0, "the helpers must not query the bag\n");
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
LogBag_AddRef(IPropertyBag *iface)
{
    return ++CONTAINING_RECORD(iface, LOGBAG, IPropertyBag_iface)->cRef;
}

static ULONG STDMETHODCALLTYPE
LogBag_Release(IPropertyBag *iface)
{
    return --CONTAINING_RECORD(iface, LOGBAG, IPropertyBag_iface)->cRef;
}

static HRESULT
LogCall(IPropertyBag *iface, BOOL bWrite, LPCOLESTR pszName, const VARIANT *pVar)
{
    LOGBAG *This = CONTAINING_RECORD(iface, LOGBAG, IPropertyBag_iface);

    if (This->cCalls < ARRAYSIZE(This->Calls))
    {
        CALL *pCall = &This->Calls[This->cCalls];

        pCall->bWrite = bWrite;
        lstrcpynW(pCall->szName, pszName ? pszName : L"<NULL>", ARRAYSIZE(pCall->szName));
        pCall->vt = V_VT(pVar);
        if (bWrite && V_VT(pVar) == VT_BSTR && V_BSTR(pVar))
            lstrcpynW(pCall->szText, V_BSTR(pVar), ARRAYSIZE(pCall->szText));
        pCall->lValue = V_I4(pVar);
        pCall->pvValue = V_BYREF(pVar);
    }
    This->cCalls++;
    if (This->FailFirst && This->cCalls >= This->FailFirst && This->cCalls <= This->FailLast)
        return MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x1000 + This->cCalls);
    return This->hr;
}

static HRESULT STDMETHODCALLTYPE
LogBag_Read(IPropertyBag *iface, LPCOLESTR pszName, VARIANT *pVar, IErrorLog *pLog)
{
    HRESULT hr = LogCall(iface, FALSE, pszName, pVar);

    ok(pLog == NULL, "unexpected error log %p\n", pLog);
    if (SUCCEEDED(hr))
        VariantCopy(pVar, &CONTAINING_RECORD(iface, LOGBAG, IPropertyBag_iface)->vRead);
    return hr;
}

static HRESULT STDMETHODCALLTYPE
LogBag_Write(IPropertyBag *iface, LPCOLESTR pszName, VARIANT *pVar)
{
    return LogCall(iface, TRUE, pszName, pVar);
}

static const IPropertyBagVtbl LogBagVtbl =
{
    LogBag_QueryInterface,
    LogBag_AddRef,
    LogBag_Release,
    LogBag_Read,
    LogBag_Write
};

static IPropertyBag *
InitLogBag(_Out_ LOGBAG *pBag)
{
    memset(pBag, 0, sizeof(*pBag));
    pBag->IPropertyBag_iface.lpVtbl = &LogBagVtbl;
    pBag->cRef = 1;
    return &pBag->IPropertyBag_iface;
}

static IPropertyBag *
InitLogBagLong(_Out_ LOGBAG *pBag, _In_ LONG lValue)
{
    InitLogBag(pBag);
    V_VT(&pBag->vRead) = VT_I4;
    V_I4(&pBag->vRead) = lValue;
    return &pBag->IPropertyBag_iface;
}

static IPropertyBag *
InitLogBagText(_Out_ LOGBAG *pBag, _In_ LPCWSTR pszText)
{
    InitLogBag(pBag);
    V_VT(&pBag->vRead) = VT_BSTR;
    V_BSTR(&pBag->vRead) = SysAllocString(pszText);
    return &pBag->IPropertyBag_iface;
}

static HRESULT STDMETHODCALLTYPE
TestObject_QueryInterface(IUnknown *iface, REFIID riid, void **ppv)
{
    TESTOBJECT *This = CONTAINING_RECORD(iface, TESTOBJECT, IUnknown_iface);

    if (IsEqualIID(riid, &IID_IUnknown) || (This->bStream && IsEqualIID(riid, &IID_IStream)))
    {
        *ppv = iface;
        This->cRef++;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
TestObject_AddRef(IUnknown *iface)
{
    return ++CONTAINING_RECORD(iface, TESTOBJECT, IUnknown_iface)->cRef;
}

static ULONG STDMETHODCALLTYPE
TestObject_Release(IUnknown *iface)
{
    return --CONTAINING_RECORD(iface, TESTOBJECT, IUnknown_iface)->cRef;
}

static const IUnknownVtbl TestObjectVtbl =
{
    TestObject_QueryInterface,
    TestObject_AddRef,
    TestObject_Release
};

static IPropertyBag *
InitLogBagObject(_Out_ LOGBAG *pBag, _Out_ TESTOBJECT *pObject, _In_ BOOL bStream)
{
    pObject->IUnknown_iface.lpVtbl = &TestObjectVtbl;
    pObject->cRef = 1;
    pObject->bStream = bStream;
    InitLogBag(pBag);
    V_VT(&pBag->vRead) = VT_UNKNOWN;
    V_UNKNOWN(&pBag->vRead) = &pObject->IUnknown_iface;
    return &pBag->IPropertyBag_iface;
}

#define ok_call(Bag, Index, Write, Name, Type) do { \
    const CALL *pCall_ = &(Bag).Calls[Index]; \
    ok((Bag).cCalls > (Index) && pCall_->bWrite == (Write) && !wcscmp(pCall_->szName, Name) && pCall_->vt == (Type), \
       "call %u of %u: write %d, name %ls, type %u\n", (UINT)(Index), (Bag).cCalls, pCall_->bWrite, \
       pCall_->szName, pCall_->vt); \
} while (0)

static void
Test_ReadCommon(void)
{
    const struct
    {
        const char *Name;
        FN_ReadAny Read;
        VARTYPE vt;
        LPCWSTR FirstName;
        BOOL bNullOnFailure;
    } Readers[] =
    {
        { "ReadBOOL", (FN_ReadAny)pReadBOOL, VT_BOOL, L"Value" },
        { "ReadBSTR", (FN_ReadAny)pReadBSTR, VT_BSTR, L"Value", TRUE },
        { "ReadDWORD", (FN_ReadAny)pReadDWORD, VT_UI4, L"Value" },
        { "ReadGUID", (FN_ReadAny)pReadGUID, VT_EMPTY, L"Value" },
        { "ReadInt", (FN_ReadAny)pReadInt, VT_I4, L"Value" },
        { "ReadLONG", (FN_ReadAny)pReadLONG, VT_I4, L"Value" },
        { "ReadPOINTL", (FN_ReadAny)pReadPOINTL, VT_I4, L"Value.x" },
        { "ReadPOINTS", (FN_ReadAny)pReadPOINTS, VT_I4, L"Value.x" },
        { "ReadRECTL", (FN_ReadAny)pReadRECTL, VT_I4, L"Value.left" },
        { "ReadSHORT", (FN_ReadAny)pReadSHORT, VT_UI2, L"Value" },
        { "ReadStream", (FN_ReadAny)pReadStream, VT_UNKNOWN, L"Value" },
        { "ReadULONGLONG", (FN_ReadAny)pReadULONGLONG, VT_UI8, L"Value" },
    };
    BYTE Out[32], Untouched[32];
    LOGBAG bag;
    IPropertyBag *pBag;
    void *pNull = NULL;
    HRESULT hr;
    UINT i;

    memset(Untouched, 0xcc, sizeof(Untouched));
    for (i = 0; i < ARRAYSIZE(Readers); i++)
    {
        pBag = InitLogBagLong(&bag, 5);
        memset(Out, 0xcc, sizeof(Out));
        hr = Readers[i].Read(NULL, L"Value", Out);
        ok(hr == E_INVALIDARG, "%s: NULL bag 0x%08lx\n", Readers[i].Name, hr);
        hr = Readers[i].Read(pBag, NULL, Out);
        ok(hr == E_INVALIDARG, "%s: NULL name 0x%08lx\n", Readers[i].Name, hr);
        hr = Readers[i].Read(pBag, L"Value", NULL);
        ok(hr == E_INVALIDARG, "%s: NULL value 0x%08lx\n", Readers[i].Name, hr);
        ok(bag.cCalls == 0, "%s: %u calls\n", Readers[i].Name, bag.cCalls);
        ok(!memcmp(Out, Untouched, sizeof(Out)), "%s: value changed\n", Readers[i].Name);

        bag.hr = E_ACCESSDENIED;
        hr = Readers[i].Read(pBag, L"Value", Out);
        ok(hr == E_ACCESSDENIED, "%s: refused read 0x%08lx\n", Readers[i].Name, hr);
        ok(bag.cCalls == 1, "%s: %u calls\n", Readers[i].Name, bag.cCalls);
        ok_call(bag, 0, FALSE, Readers[i].FirstName, Readers[i].vt);
        if (Readers[i].bNullOnFailure)
            ok(!memcmp(Out, &pNull, sizeof(pNull)), "%s: value not reset\n", Readers[i].Name);
        else
            ok(!memcmp(Out, Untouched, sizeof(Out)), "%s: value changed on failure\n", Readers[i].Name);
        ok(bag.cRef == 1, "%s: bag references %ld\n", Readers[i].Name, bag.cRef);
    }
}

static void
Test_ReadNumbers(void)
{
    LOGBAG bag;
    IPropertyBag *pBag;
    ULONGLONG ullValue;
    SHORT sValue;
    DWORD dwValue;
    LONG lValue;
    BOOL bValue;
    INT iValue;
    HRESULT hr;

    pBag = InitLogBagLong(&bag, 5);
    hr = pReadBOOL(pBag, L"Value", &bValue);
    ok(hr == S_OK && bValue == TRUE, "BOOL 0x%08lx, %d\n", hr, bValue);
    hr = pReadSHORT(pBag, L"Value", &sValue);
    ok(hr == S_OK && sValue == 5, "SHORT 0x%08lx, %d\n", hr, sValue);
    hr = pReadULONGLONG(pBag, L"Value", &ullValue);
    ok(hr == S_OK && ullValue == 5, "ULONGLONG 0x%08lx, %I64u\n", hr, ullValue);
    bag.hr = S_FALSE;
    hr = pReadInt(pBag, L"Value", &iValue);
    ok(hr == S_OK && iValue == 5, "S_FALSE from the bag: 0x%08lx, %d\n", hr, iValue);

    pBag = InitLogBagLong(&bag, -1);
    hr = pReadInt(pBag, L"Value", &iValue);
    ok(hr == S_OK && iValue == -1, "INT 0x%08lx, %d\n", hr, iValue);
    hr = pReadLONG(pBag, L"Value", &lValue);
    ok(hr == S_OK && lValue == -1, "LONG 0x%08lx, %ld\n", hr, lValue);
    hr = pReadDWORD(pBag, L"Value", &dwValue);
    ok(hr == S_OK && dwValue == 0xffffffff, "DWORD 0x%08lx, %lu\n", hr, dwValue);
    sValue = 77;
    hr = pReadSHORT(pBag, L"Value", &sValue);
    ok(hr == DISP_E_OVERFLOW && sValue == 77, "negative SHORT 0x%08lx, %d\n", hr, sValue);
    ullValue = 77;
    hr = pReadULONGLONG(pBag, L"Value", &ullValue);
    ok(hr == DISP_E_OVERFLOW && ullValue == 77, "negative ULONGLONG 0x%08lx, %I64u\n", hr, ullValue);

    V_VT(&bag.vRead) = VT_BOOL;
    V_BOOL(&bag.vRead) = 1;
    bValue = 77;
    hr = pReadBOOL(pBag, L"Value", &bValue);
    ok(hr == S_OK && bValue == FALSE, "BOOL from 1: 0x%08lx, %d\n", hr, bValue);

    V_VT(&bag.vRead) = VT_EMPTY;
    iValue = 77;
    hr = pReadInt(pBag, L"Value", &iValue);
    ok(hr == S_OK && iValue == 0, "INT from VT_EMPTY: 0x%08lx, %d\n", hr, iValue);
    V_VT(&bag.vRead) = VT_NULL;
    iValue = 77;
    hr = pReadInt(pBag, L"Value", &iValue);
    ok(hr == DISP_E_TYPEMISMATCH && iValue == 77, "INT from VT_NULL: 0x%08lx, %d\n", hr, iValue);

    pBag = InitLogBagText(&bag, L"42");
    hr = pReadInt(pBag, L"Value", &iValue);
    ok(hr == S_OK && iValue == 42, "INT from text: 0x%08lx, %d\n", hr, iValue);
    hr = pReadBOOL(pBag, L"Value", &bValue);
    ok(hr == S_OK && bValue == TRUE, "BOOL from text: 0x%08lx, %d\n", hr, bValue);
    VariantClear(&bag.vRead);

    pBag = InitLogBagText(&bag, L"abc");
    dwValue = 77;
    hr = pReadDWORD(pBag, L"Value", &dwValue);
    ok(hr == DISP_E_TYPEMISMATCH && dwValue == 77, "DWORD from text: 0x%08lx, %lu\n", hr, dwValue);
    VariantClear(&bag.vRead);
}

static void
Test_ReadText(void)
{
    static const struct { int cch; LPCWSTR Text; } Sizes[] =
    {
        { -1, L"" }, { 0, L"" }, { 1, L"" }, { 2, L"h" }, { 5, L"hell" }, { 6, L"hello" }, { 20, L"hello" }
    };
    LOGBAG bag;
    IPropertyBag *pBag;
    WCHAR Buffer[32];
    PWSTR pszValue;
    BSTR bstrValue;
    HRESULT hr;
    UINT i;

    pBag = InitLogBagText(&bag, L"hello");
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        memset(Buffer, 0xcc, sizeof(Buffer));
        hr = pReadStr(pBag, L"Value", Buffer, Sizes[i].cch);
        ok(hr == S_OK && !wcscmp(Buffer, Sizes[i].Text), "size %d: 0x%08lx, %ls\n", Sizes[i].cch, hr, Buffer);
        ok(Buffer[wcslen(Sizes[i].Text) + 1] == 0xcccc, "size %d: written past the text\n", Sizes[i].cch);
    }
    ok_call(bag, 0, FALSE, L"Value", VT_BSTR);

    Buffer[0] = L'?';
    ok(pReadStr(NULL, L"Value", Buffer, 20) == E_INVALIDARG && Buffer[0] == L'?', "ReadStr NULL bag\n");
    ok(pReadStr(pBag, NULL, Buffer, 20) == E_INVALIDARG && Buffer[0] == L'?', "ReadStr NULL name\n");
    ok(pReadStr(pBag, L"Value", NULL, 20) == E_INVALIDARG, "ReadStr NULL value\n");

    bstrValue = NULL;
    hr = pReadBSTR(pBag, L"Value", &bstrValue);
    ok(hr == S_OK && bstrValue && bstrValue != V_BSTR(&bag.vRead) && !wcscmp(bstrValue, L"hello"),
       "ReadBSTR 0x%08lx\n", hr);
    SysFreeString(bstrValue);

    pszValue = NULL;
    hr = pReadStrAlloc(pBag, L"Value", &pszValue);
    ok(hr == S_OK && pszValue && !wcscmp(pszValue, L"hello"), "ReadStrAlloc 0x%08lx\n", hr);
    CoTaskMemFree(pszValue);
    pszValue = (PWSTR)InvalidPointer;
    ok(pReadStrAlloc(NULL, L"Value", &pszValue) == E_INVALIDARG && !pszValue, "ReadStrAlloc NULL bag\n");
    pszValue = (PWSTR)InvalidPointer;
    ok(pReadStrAlloc(pBag, NULL, &pszValue) == E_INVALIDARG && !pszValue, "ReadStrAlloc NULL name\n");

    bag.hr = E_ACCESSDENIED;
    Buffer[0] = L'?';
    hr = pReadStr(pBag, L"Value", Buffer, 20);
    ok(hr == E_FAIL && Buffer[0] == UNICODE_NULL, "refused ReadStr 0x%08lx\n", hr);
    pszValue = (PWSTR)InvalidPointer;
    hr = pReadStrAlloc(pBag, L"Value", &pszValue);
    ok(hr == E_ACCESSDENIED && !pszValue, "refused ReadStrAlloc 0x%08lx, %p\n", hr, pszValue);
    VariantClear(&bag.vRead);

    pBag = InitLogBagLong(&bag, 5);
    hr = pReadStr(pBag, L"Value", Buffer, 20);
    ok(hr == S_OK && !wcscmp(Buffer, L"5"), "text from a number: 0x%08lx, %ls\n", hr, Buffer);
}

static void
Test_ReadType(void)
{
    LOGBAG bag;
    TESTOBJECT object;
    IPropertyBag *pBag;
    VARIANT var;
    HRESULT hr;

    pBag = InitLogBagLong(&bag, 5);
    memset(&var, 0xcc, sizeof(var));
    hr = pReadType(pBag, L"Value", &var, VT_EMPTY);
    ok(hr == S_OK && V_VT(&var) == VT_I4 && V_I4(&var) == 5, "as stored: 0x%08lx, %u\n", hr, V_VT(&var));
    memset(&var, 0xcc, sizeof(var));
    hr = pReadType(pBag, L"Value", &var, VT_BSTR);
    ok(hr == S_OK && V_VT(&var) == VT_BSTR && !wcscmp(V_BSTR(&var), L"5"), "as text: 0x%08lx, %u\n", hr, V_VT(&var));
    VariantClear(&var);
    memset(&var, 0xcc, sizeof(var));
    hr = pReadType(pBag, NULL, &var, VT_I4);
    ok(hr == S_OK && V_VT(&var) == VT_I4, "NULL name: 0x%08lx, %u\n", hr, V_VT(&var));
    ok_call(bag, 0, FALSE, L"Value", VT_EMPTY);
    ok_call(bag, 1, FALSE, L"Value", VT_BSTR);
    ok_call(bag, 2, FALSE, L"<NULL>", VT_I4);

    bag.hr = E_ACCESSDENIED;
    memset(&var, 0xcc, sizeof(var));
    hr = pReadType(pBag, L"Value", &var, VT_I4);
    ok(hr == E_ACCESSDENIED && V_VT(&var) == VT_EMPTY, "refused: 0x%08lx, %u\n", hr, V_VT(&var));

    pBag = InitLogBagObject(&bag, &object, FALSE);
    memset(&var, 0xcc, sizeof(var));
    hr = pReadType(pBag, L"Value", &var, VT_I4);
    ok(hr == DISP_E_TYPEMISMATCH && V_VT(&var) == VT_EMPTY, "object as a number: 0x%08lx, %u\n", hr, V_VT(&var));
    ok(object.cRef == 1, "object references %ld\n", object.cRef);
}

static void
Test_ReadObjects(void)
{
    LOGBAG bag;
    TESTOBJECT object;
    IPropertyBag *pBag;
    IStream *pStream;
    void *pv;
    HRESULT hr;

    pBag = InitLogBagObject(&bag, &object, TRUE);
    pStream = NULL;
    hr = pReadStream(pBag, L"Value", &pStream);
    ok(hr == S_OK && pStream == (IStream *)&object, "ReadStream 0x%08lx, %p\n", hr, pStream);
    ok(object.cRef == 2, "object references %ld\n", object.cRef);
    object.cRef = 1;
    pv = NULL;
    hr = pReadUnknown(pBag, L"Value", &IID_IUnknown, &pv);
    ok(hr == S_OK && pv == &object, "ReadUnknown 0x%08lx, %p\n", hr, pv);
    ok(object.cRef == 2, "object references %ld\n", object.cRef);
    ok_call(bag, 1, FALSE, L"Value", VT_UNKNOWN);

    pBag = InitLogBagObject(&bag, &object, FALSE);
    pStream = InvalidPointer;
    hr = pReadStream(pBag, L"Value", &pStream);
    ok(hr == E_NOINTERFACE && !pStream, "not a stream: 0x%08lx, %p\n", hr, pStream);
    ok(object.cRef == 1, "object references %ld\n", object.cRef);
    ok(pReadUnknown(NULL, L"Value", &IID_IUnknown, &pv) == E_INVALIDARG, "ReadUnknown NULL bag\n");
    ok(pReadUnknown(pBag, NULL, &IID_IUnknown, &pv) == E_INVALIDARG, "ReadUnknown NULL name\n");
    ok(pReadUnknown(pBag, L"Value", &IID_IUnknown, NULL) == E_INVALIDARG, "ReadUnknown NULL value\n");

    pBag = InitLogBagLong(&bag, 5);
    pv = InvalidPointer;
    hr = pReadUnknown(pBag, L"Value", &IID_IUnknown, &pv);
    ok(hr == DISP_E_TYPEMISMATCH && pv == InvalidPointer, "number as an object: 0x%08lx, %p\n", hr, pv);

    V_VT(&bag.vRead) = VT_UNKNOWN;
    V_UNKNOWN(&bag.vRead) = NULL;
    hr = S_OK;
    _SEH2_TRY
    {
        hr = pReadUnknown(pBag, L"Value", &IID_IUnknown, &pv);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        trace("a NULL object raised 0x%08lx\n", _SEH2_GetExceptionCode());
        hr = E_FAIL;
    }
    _SEH2_END;
    ok(FAILED(hr), "a NULL object must not succeed, got 0x%08lx\n", hr);
}

static void
Test_ReadGuids(void)
{
    static const PROPERTYKEY ZeroKey;
    LOGBAG bag;
    IPropertyBag *pBag;
    PROPERTYKEY key;
    GUID guid;
    HRESULT hr;

    pBag = InitLogBagText(&bag, TestGuidText);
    memset(&guid, 0, sizeof(guid));
    hr = pReadGUID(pBag, L"Value", &guid);
    ok(hr == S_OK && IsEqualGUID(&guid, &TestGuid), "ReadGUID 0x%08lx\n", hr);

    memset(&key, 0xcc, sizeof(key));
    hr = pReadPropertyKey(pBag, L"Value", &key);
    ok(hr == DISP_E_TYPEMISMATCH && !memcmp(&key, &ZeroKey, sizeof(key)), "ReadPropertyKey 0x%08lx\n", hr);
    ok_call(bag, 1, FALSE, L"Value:FMTID", VT_EMPTY);
    ok_call(bag, 2, FALSE, L"Value:PID", VT_UI4);
    ok(bag.cCalls == 3, "%u calls\n", bag.cCalls);

    memset(&key, 0xcc, sizeof(key));
    hr = pReadPropertyKey(NULL, L"Value", &key);
    ok(hr == E_INVALIDARG && !memcmp(&key, &ZeroKey, sizeof(key)), "ReadPropertyKey NULL bag 0x%08lx\n", hr);
    VariantClear(&bag.vRead);

    pBag = InitLogBagText(&bag, L"abc");
    memset(&guid, 0xcc, sizeof(guid));
    hr = pReadGUID(pBag, L"Value", &guid);
    ok(hr == E_FAIL && guid.Data1 == 0xcccccccc, "ReadGUID from text 0x%08lx, %08lx\n", hr, guid.Data1);
    VariantClear(&bag.vRead);

    pBag = InitLogBagLong(&bag, 5);
    hr = pReadGUID(pBag, L"Value", &guid);
    ok(hr == E_INVALIDARG, "ReadGUID from a number 0x%08lx\n", hr);

    InitLogBag(&bag);
    V_VT(&bag.vRead) = VT_ARRAY | VT_UI1;
    V_ARRAY(&bag.vRead) = SafeArrayCreateVector(VT_UI1, 0, sizeof(GUID));
    memcpy(V_ARRAY(&bag.vRead)->pvData, &TestGuid, sizeof(GUID));
    memset(&guid, 0, sizeof(guid));
    hr = pReadGUID(pBag, L"Value", &guid);
    ok(hr == S_OK && IsEqualGUID(&guid, &TestGuid), "ReadGUID from bytes 0x%08lx\n", hr);
    VariantClear(&bag.vRead);
}

static void
Test_ReadMembers(void)
{
    static const LPCWSTR Names[] = { L"Value.left", L"Value.top", L"Value.right", L"Value.bottom" };
    LOGBAG bag;
    IPropertyBag *pBag;
    POINTL ptl;
    POINTS pts;
    RECTL rcl;
    HRESULT hr;
    UINT i;

    pBag = InitLogBagLong(&bag, 70000);
    hr = pReadPOINTL(pBag, L"Value", &ptl);
    ok(hr == S_OK && ptl.x == 70000 && ptl.y == 70000, "POINTL 0x%08lx, %ld %ld\n", hr, ptl.x, ptl.y);
    hr = pReadPOINTS(pBag, L"Value", &pts);
    ok(hr == S_OK && pts.x == (SHORT)70000 && pts.y == (SHORT)70000, "POINTS 0x%08lx, %d %d\n", hr, pts.x, pts.y);
    ok(bag.cCalls == 4, "%u calls\n", bag.cCalls);
    for (i = 0; i < 4; i++)
        ok_call(bag, i, FALSE, (i & 1) ? L"Value.y" : L"Value.x", VT_I4);

    pBag = InitLogBagLong(&bag, 5);
    hr = pReadRECTL(pBag, L"Value", &rcl);
    ok(hr == S_OK && rcl.left == 5 && rcl.top == 5 && rcl.right == 5 && rcl.bottom == 5, "RECTL 0x%08lx\n", hr);
    ok(bag.cCalls == 4, "%u calls\n", bag.cCalls);
    for (i = 0; i < 4; i++)
        ok_call(bag, i, FALSE, Names[i], VT_I4);

    pBag = InitLogBagLong(&bag, 5);
    bag.FailFirst = bag.FailLast = 2;
    ptl.x = ptl.y = 77;
    hr = pReadPOINTL(pBag, L"Value", &ptl);
    ok(hr == (HRESULT)0x80041002 && ptl.x == 5 && ptl.y == 77, "half POINTL 0x%08lx, %ld %ld\n", hr, ptl.x, ptl.y);
    bag.cCalls = 0;
    pts.x = pts.y = 77;
    hr = pReadPOINTS(pBag, L"Value", &pts);
    ok(hr == (HRESULT)0x80041002 && pts.x == 77 && pts.y == 77, "half POINTS 0x%08lx, %d %d\n", hr, pts.x, pts.y);
    bag.cCalls = 0;
    rcl.left = rcl.top = rcl.right = rcl.bottom = 77;
    hr = pReadRECTL(pBag, L"Value", &rcl);
    ok(hr == (HRESULT)0x80041002 && rcl.left == 5 && rcl.top == 77 && rcl.bottom == 77, "part of RECTL 0x%08lx\n", hr);
}

static void
Test_Writes(void)
{
    PROPERTYKEY key = { TestGuid, 7 };
    static const POINTL ptl = { 1, -2 };
    static const POINTS pts = { 3, -4 };
    static const RECTL rcl = { 1, -2, 3, 0x40000000 };
    LOGBAG bag;
    TESTOBJECT object;
    IPropertyBag *pBag;
    BSTR bstrValue;

#define ok_write(Call, Type, Value) do { \
    HRESULT hr_; \
    pBag = InitLogBag(&bag); \
    hr_ = Call; \
    ok(hr_ == S_OK && bag.cCalls == 1, #Call ": 0x%08lx, %u calls\n", hr_, bag.cCalls); \
    ok_call(bag, 0, TRUE, L"Value", Type); \
    ok(Value, #Call ": wrong value 0x%lx, %ls\n", bag.Calls[0].lValue, bag.Calls[0].szText); \
} while (0)

    ok_write(pWriteBOOL(pBag, L"Value", 2), VT_BOOL, (SHORT)bag.Calls[0].lValue == VARIANT_TRUE);
    ok_write(pWriteBOOL(pBag, L"Value", FALSE), VT_BOOL, (SHORT)bag.Calls[0].lValue == VARIANT_FALSE);
    ok_write(pWriteSHORT(pBag, L"Value", -2), VT_UI2, (SHORT)bag.Calls[0].lValue == -2);
    ok_write(pWriteInt(pBag, L"Value", -2), VT_I4, bag.Calls[0].lValue == -2);
    ok_write(pWriteLONG(pBag, L"Value", -2), VT_I4, bag.Calls[0].lValue == -2);
    ok_write(pWriteULONGLONG(pBag, L"Value", 0x8123456789abcdef), VT_UI8, bag.Calls[0].lValue == (LONG)0x89abcdef);
    ok_write(pWriteStr(pBag, L"Value", L"hello"), VT_BSTR, !wcscmp(bag.Calls[0].szText, L"hello"));
    ok_write(pWriteGUID(pBag, L"Value", &TestGuid), VT_BSTR, !wcscmp(bag.Calls[0].szText, TestGuidText));
    ok_write(pWriteBSTR(pBag, L"Value", NULL), VT_BSTR, bag.Calls[0].pvValue == NULL);
    ok_write(pDelete(pBag, L"Value"), VT_EMPTY, TRUE);
    bstrValue = SysAllocString(L"hello");
    ok_write(pWriteBSTR(pBag, L"Value", bstrValue), VT_BSTR, bag.Calls[0].pvValue == bstrValue);
    SysFreeString(bstrValue);
    InitLogBagObject(&bag, &object, TRUE);
    ok_write(pWriteStream(pBag, L"Value", (IStream *)&object), VT_UNKNOWN, bag.Calls[0].pvValue == &object);
    ok_write(pWriteUnknown(pBag, L"Value", &object.IUnknown_iface), VT_UNKNOWN, bag.Calls[0].pvValue == &object);
    ok(object.cRef == 1, "object references %ld\n", object.cRef);
#undef ok_write

    pBag = InitLogBag(&bag);
    ok(pWritePropertyKey(pBag, L"Value", &key) == S_OK && bag.cCalls == 2, "WritePropertyKey %u calls\n", bag.cCalls);
    ok_call(bag, 0, TRUE, L"Value:FMTID", VT_BSTR);
    ok_call(bag, 1, TRUE, L"Value:PID", VT_UI4);
    ok(!wcscmp(bag.Calls[0].szText, TestGuidText) && bag.Calls[1].lValue == 7, "wrong key\n");

    pBag = InitLogBag(&bag);
    ok(pWritePOINTL(pBag, L"Value", &ptl) == S_OK && bag.cCalls == 2, "WritePOINTL %u calls\n", bag.cCalls);
    ok_call(bag, 0, TRUE, L"Value.x", VT_I4);
    ok_call(bag, 1, TRUE, L"Value.y", VT_I4);
    ok(bag.Calls[0].lValue == 1 && bag.Calls[1].lValue == -2, "wrong POINTL\n");

    pBag = InitLogBag(&bag);
    ok(pWritePOINTS(pBag, L"Value", &pts) == S_OK && bag.cCalls == 2, "WritePOINTS %u calls\n", bag.cCalls);
    ok_call(bag, 0, TRUE, L"Value.x", VT_I4);
    ok_call(bag, 1, TRUE, L"Value.y", VT_I4);
    ok(bag.Calls[0].lValue == 3 && bag.Calls[1].lValue == -4, "wrong POINTS\n");

    pBag = InitLogBag(&bag);
    ok(pWriteRECTL(pBag, L"Value", &rcl) == S_OK && bag.cCalls == 4, "WriteRECTL %u calls\n", bag.cCalls);
    ok_call(bag, 0, TRUE, L"Value.left", VT_I4);
    ok_call(bag, 1, TRUE, L"Value.top", VT_I4);
    ok_call(bag, 2, TRUE, L"Value.right", VT_I4);
    ok_call(bag, 3, TRUE, L"Value.bottom", VT_I4);
    ok(bag.Calls[0].lValue == 1 && bag.Calls[1].lValue == -2 && bag.Calls[2].lValue == 3 &&
       bag.Calls[3].lValue == 0x40000000, "wrong RECTL\n");
}

static void
Test_WriteFailures(void)
{
    static const PROPERTYKEY key;
    static const POINTL ptl;
    static const POINTS pts;
    static const RECTL rcl;
    LOGBAG bag;
    IPropertyBag *pBag = InitLogBag(&bag);
    BSTR bstrValue = SysAllocString(L"hello");
    TESTOBJECT object;
    HRESULT hr;

    InitLogBagObject(&bag, &object, TRUE);

#define ok_arguments(Function, Value) \
    ok(p##Function(NULL, L"Value", Value) == E_INVALIDARG, #Function " NULL bag\n"); \
    ok(p##Function(pBag, NULL, Value) == E_INVALIDARG, #Function " NULL name\n")

    ok_arguments(WriteBOOL, TRUE);
    ok_arguments(WriteSHORT, 1);
    ok_arguments(WriteInt, 1);
    ok_arguments(WriteLONG, 1);
    ok_arguments(WriteULONGLONG, 1);
    ok_arguments(WriteStr, L"hello");
    ok_arguments(WriteBSTR, bstrValue);
    ok_arguments(WriteGUID, &TestGuid);
    ok_arguments(WriteStream, (IStream *)&object);
    ok_arguments(WriteUnknown, &object.IUnknown_iface);
    ok_arguments(WritePOINTL, &ptl);
    ok_arguments(WritePOINTS, &pts);
    ok_arguments(WriteRECTL, &rcl);
#undef ok_arguments
    ok(pDelete(NULL, L"Value") == E_INVALIDARG, "Delete NULL bag\n");
    ok(pDelete(pBag, NULL) == E_INVALIDARG, "Delete NULL name\n");
    ok(pWritePropertyKey(NULL, L"Value", &key) == E_INVALIDARG, "WritePropertyKey NULL bag\n");
    ok(pWriteStr(pBag, L"Value", NULL) == E_INVALIDARG, "WriteStr NULL value\n");
    ok(pWriteGUID(pBag, L"Value", NULL) == E_INVALIDARG, "WriteGUID NULL value\n");
    ok(pWriteStream(pBag, L"Value", NULL) == E_INVALIDARG, "WriteStream NULL value\n");
    ok(pWriteUnknown(pBag, L"Value", NULL) == E_INVALIDARG, "WriteUnknown NULL value\n");
    ok(pWritePropertyKey(pBag, L"Value", NULL) == E_INVALIDARG, "WritePropertyKey NULL value\n");
    ok(pWritePOINTL(pBag, L"Value", NULL) == E_INVALIDARG, "WritePOINTL NULL value\n");
    ok(pWritePOINTS(pBag, L"Value", NULL) == E_INVALIDARG, "WritePOINTS NULL value\n");
    ok(pWriteRECTL(pBag, L"Value", NULL) == E_INVALIDARG, "WriteRECTL NULL value\n");
    ok(bag.cCalls == 0, "%u calls\n", bag.cCalls);
    SysFreeString(bstrValue);

    bag.hr = S_FALSE;
    ok(pWriteStr(pBag, L"Value", L"hello") == S_FALSE, "WriteStr hides S_FALSE\n");
    ok(pWriteRECTL(pBag, L"Value", &rcl) == S_FALSE, "WriteRECTL hides S_FALSE\n");
    bag.hr = E_ACCESSDENIED;
    ok(pWriteStr(pBag, L"Value", L"hello") == E_ACCESSDENIED, "WriteStr hides the error\n");
    ok(pDelete(pBag, L"Value") == E_ACCESSDENIED, "Delete hides the error\n");

    pBag = InitLogBag(&bag);
    bag.FailFirst = bag.FailLast = 2;
    hr = pWritePropertyKey(pBag, L"Value", &key);
    ok(hr == (HRESULT)0x80041002 && bag.cCalls == 2, "half key 0x%08lx, %u calls\n", hr, bag.cCalls);

    pBag = InitLogBag(&bag);
    bag.FailFirst = bag.FailLast = 1;
    hr = pWritePOINTL(pBag, L"Value", &ptl);
    ok(hr == (HRESULT)0x80041001 && bag.cCalls == 1, "no POINTL 0x%08lx, %u calls\n", hr, bag.cCalls);
    pBag = InitLogBag(&bag);
    bag.FailFirst = bag.FailLast = 2;
    hr = pWritePOINTS(pBag, L"Value", &pts);
    ok(hr == S_OK && bag.cCalls == 3, "half POINTS 0x%08lx, %u calls\n", hr, bag.cCalls);
    ok_call(bag, 2, TRUE, L"Value.x", VT_EMPTY);
    pBag = InitLogBag(&bag);
    bag.FailFirst = bag.FailLast = 4;
    hr = pWriteRECTL(pBag, L"Value", &rcl);
    ok(hr == S_OK && bag.cCalls == 5, "part of RECTL 0x%08lx, %u calls\n", hr, bag.cCalls);
    ok_call(bag, 4, TRUE, L"Value.right", VT_EMPTY);
    pBag = InitLogBag(&bag);
    bag.FailFirst = 4;
    bag.FailLast = 100;
    hr = pWriteRECTL(pBag, L"Value", &rcl);
    ok(hr == (HRESULT)0x80041007 && bag.cCalls == 7, "stuck RECTL 0x%08lx, %u calls\n", hr, bag.cCalls);
    ok_call(bag, 4, TRUE, L"Value.right", VT_EMPTY);
    ok_call(bag, 5, TRUE, L"Value.top", VT_EMPTY);
    ok_call(bag, 6, TRUE, L"Value.left", VT_EMPTY);
}

static void
Test_LongNames(void)
{
    static const PROPERTYKEY key;
    static const POINTL ptl;
    static const RECTL rcl;
    LOGBAG bag;
    IPropertyBag *pBag;
    PROPERTYKEY ReadKey;
    WCHAR Name[300];
    RECTL ReadRect;
    HRESULT hr;
    UINT i;

    /* The name and its suffix share a MAX_PATH buffer */
    for (i = 0; i < ARRAYSIZE(Name); i++)
        Name[i] = L'a';

#define ok_length(Call, Longest, Calls, Error) do { \
    Name[Longest] = UNICODE_NULL; \
    pBag = InitLogBagLong(&bag, 5); \
    hr = Call; \
    ok(hr == S_OK && bag.cCalls == (Calls), #Call ": 0x%08lx, %u calls\n", hr, bag.cCalls); \
    Name[Longest] = L'a'; \
    Name[(Longest) + 1] = UNICODE_NULL; \
    pBag = InitLogBagLong(&bag, 5); \
    hr = Call; \
    ok(hr == (Error) && bag.cCalls == 0, #Call " too long: 0x%08lx, %u calls\n", hr, bag.cCalls); \
    Name[(Longest) + 1] = L'a'; \
} while (0)

    ok_length(pWritePOINTL(pBag, Name, &ptl), 257, 2, E_FAIL);
    ok_length(pWriteRECTL(pBag, Name, &rcl), 252, 4, E_FAIL);
    ok_length(pReadRECTL(pBag, Name, &ReadRect), 252, 4, E_FAIL);
    ok_length(pWritePropertyKey(pBag, Name, &key), 253, 2, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
#undef ok_length

    Name[254] = UNICODE_NULL;
    pBag = InitLogBag(&bag);
    hr = pReadPropertyKey(pBag, Name, &ReadKey);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && bag.cCalls == 0, "ReadPropertyKey 0x%08lx\n", hr);

    hr = pWritePropertyKey(pBag, NULL, &key);
    ok(hr == S_OK && bag.cCalls == 2, "NULL name 0x%08lx, %u calls\n", hr, bag.cCalls);
    ok_call(bag, 0, TRUE, L"(null):FMTID", VT_BSTR);
}

static BOOL
LoadFunctions(HMODULE hPropsys)
{
    BOOL bAll = TRUE;

#define LOAD_FUNCTION(Name, Args) \
    p##Name = (FN_##Name)GetProcAddress(hPropsys, "PSPropertyBag_" #Name); \
    ok(p##Name != NULL, "propsys!PSPropertyBag_" #Name " is missing\n"); \
    bAll = bAll && p##Name;
    PROPERTYBAG_FUNCTIONS(LOAD_FUNCTION)
#undef LOAD_FUNCTION
    return bAll;
}

START_TEST(PSPropertyBag)
{
    HMODULE hPropsys;

    hPropsys = LoadLibraryW(L"propsys.dll");
    ok(hPropsys != NULL, "propsys.dll failed to load, error %lu\n", GetLastError());
    if (!hPropsys)
        return;

    pPSPropertyBag_WriteDWORD =
        (FN_PSPropertyBag_WriteDWORD)GetProcAddress(hPropsys, "PSPropertyBag_WriteDWORD");
    ok(pPSPropertyBag_WriteDWORD != NULL, "propsys!PSPropertyBag_WriteDWORD is missing\n");
    if (!pPSPropertyBag_WriteDWORD)
    {
        FreeLibrary(hPropsys);
        return;
    }

    Test_WithoutCom();

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Test_BadArguments();
    Test_Values();
    Test_Names();
    Test_FailurePropagation();
    Test_Churn();
    Test_Threaded();
    Test_VariantToGUID();
    if (LoadFunctions(hPropsys))
    {
        Test_ReadCommon();
        Test_ReadNumbers();
        Test_ReadText();
        Test_ReadType();
        Test_ReadObjects();
        Test_ReadGuids();
        Test_ReadMembers();
        Test_Writes();
        Test_WriteFailures();
        Test_LongNames();
    }
    CoUninitialize();

    FreeLibrary(hPropsys);
}
