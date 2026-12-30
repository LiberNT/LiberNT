/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Factory initialization with a complete read-only delegated proxy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define USE_STUBLESS_PROXY
#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <objbase.h>
#include <rpcproxy.h>

static HRESULT STDMETHODCALLTYPE GetClassID(IPersist *This, CLSID *Class)
{
    return E_NOTIMPL;
}

static int __stdcall Lookup(const IID *Id, int *Index)
{
    if (!IsEqualIID(Id, &IID_IPersist))
        return 0;
    *Index = 0;
    return 1;
}

typedef CINTERFACE_PROXY_VTABLE(4) PROXY_TABLE;

static void TestFactory(ULONG Version, BOOL Delegated, BOOL ReadOnly, BOOL Fill)
{
    static const PROXY_TABLE Complete =
    {
        { NULL, &IID_IPersist },
        { IUnknown_QueryInterface_Proxy, IUnknown_AddRef_Proxy, IUnknown_Release_Proxy, GetClassID }
    };
    static const IID *Bases[] = { &IID_IUnknown, NULL };
    static const PCInterfaceName Names[] = { "IPersist", NULL };
    PROXY_TABLE Empty = { { NULL, &IID_IPersist }, {0} };
    MIDL_STUB_DESC Desc = {0};
    MIDL_SERVER_INFO Server = { &Desc };
    CInterfaceStubVtbl Stub = { { &IID_IPersist, Version ? &Server : NULL, 4, NULL }, {0} };
    PCInterfaceProxyVtblList Proxies[] = { (CInterfaceProxyVtbl *)(ReadOnly ? &Complete : &Empty), NULL };
    PCInterfaceStubVtblList Stubs[] = { &Stub, NULL };
    ProxyFileInfo File = { Proxies, Stubs, Names, Delegated ? Bases : NULL, Lookup, 1, 2 };
    const ProxyFileInfo *Files[] = { &File, NULL };
    CStdPSFactoryBuffer Buffer = {0};
    IPSFactoryBuffer *Factory = NULL;
    HRESULT hr = E_FAIL;

    Desc.Version = Version;
    winetest_push_context("NDR %#lx, delegated %d, read-only %d", Version, Delegated, ReadOnly);
    if (ReadOnly)
    {
        MEMORY_BASIC_INFORMATION Memory;
        SIZE_T Size = VirtualQuery(&Complete, &Memory, sizeof(Memory));
        ok(Size == sizeof(Memory) && Memory.Protect == PAGE_READONLY, "Expected a read-only proxy table\n");
    }
    StartSeh()
    {
        hr = NdrDllGetClassObject(&IID_IPersist, &IID_IPSFactoryBuffer, (void **)&Factory, Files, &IID_IPersist, &Buffer);
    }
    EndSeh(STATUS_SUCCESS);
    ok(hr == S_OK && Factory != NULL, "Factory initialization returned %#lx, %p\n", hr, Factory);
    if (Factory)
    {
        ok(Buffer.pProxyFileList == Files, "Unexpected proxy file list\n");
        ok(Stub.Vtbl.Invoke != NULL, "The stub was not initialized\n");
        if (ReadOnly)
            ok(Proxies[0]->Vtbl[3] == (void *)GetClassID, "Replaced the supplied proxy method\n");
        else
        {
            ok((Empty.Vtbl[3] != NULL) == Fill, "Method slot %p\n", Empty.Vtbl[3]);
            if (Delegated)
            {
                ok((Empty.Vtbl[0] != NULL) == Fill, "QueryInterface slot %p\n", Empty.Vtbl[0]);
                ok((Empty.Vtbl[1] != NULL) == Fill, "AddRef slot %p\n", Empty.Vtbl[1]);
                ok((Empty.Vtbl[2] != NULL) == Fill, "Release slot %p\n", Empty.Vtbl[2]);
            }
        }
        IPSFactoryBuffer_Release(Factory);
        ok(NdrDllCanUnloadNow(&Buffer) == S_OK, "Factory still in use\n");
    }
    winetest_pop_context();
}

START_TEST(ProxyFactory)
{
    TestFactory(0, TRUE, FALSE, TRUE);
    TestFactory(0x60001, TRUE, FALSE, TRUE);
    TestFactory(0x60001, FALSE, FALSE, TRUE);
    TestFactory(0x60002, TRUE, FALSE, FALSE);
    TestFactory(0x60002, FALSE, FALSE, FALSE);
    TestFactory(0x60003, TRUE, FALSE, FALSE);
    TestFactory(0x60002, TRUE, TRUE, FALSE);
}
