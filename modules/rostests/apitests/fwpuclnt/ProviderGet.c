/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WFP provider lookup and ownership of the returned data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <rpc.h>
#include <fwpmu.h>
#include <pseh/pseh2.h>

typedef DWORD (WINAPI *GET_PROVIDER)(HANDLE, const GUID *, FWPM_PROVIDER0 **);

START_TEST(ProviderGet)
{
    static const GUID Key = { 0x94463252, 0x1333, 0x4432, { 0xb5, 0x06, 0x94, 0xc3, 0xef, 0x14, 0x53, 0xa2 } };
    BYTE Data[2049] = { 0x42 };
    WCHAR Name[] = L"Provider lookup";
    FWPM_SESSION0 Session = { 0 };
    FWPM_PROVIDER0 Provider = { 0 }, *Copy;
    GET_PROVIDER Get;
    HANDLE Engine, Reader;
    DWORD Error, Exception = 0;

    Get = (GET_PROVIDER)GetProcAddress(GetModuleHandleW(L"fwpuclnt.dll"), "FwpmProviderGetByKey0");
    ok(Get != NULL, "missing FwpmProviderGetByKey0\n");
    if (!Get)
        return;
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok(!Error, "open owner: %lx\n", Error);
    if (Error)
        return;
    Provider.providerKey = Key;
    Error = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok(Error == FWP_E_NULL_DISPLAY_NAME, "missing name: %lx\n", Error);
    if (!Error)
        FwpmProviderDeleteByKey0(Engine, &Key);
    Provider.displayData.name = Name;
    Provider.flags = FWPM_PROVIDER_FLAG_PERSISTENT;
    Error = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok(!Error, "persistent in dynamic session: %lx\n", Error);
    if (!Error)
        ok(!FwpmProviderDeleteByKey0(Engine, &Key), "delete persistent provider\n");
    Provider.flags = 0;
    ok(!FwpmTransactionBegin0(Engine, FWPM_TXN_READ_ONLY), "begin read-only add\n");
    Error = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok(Error == FWP_E_INCOMPATIBLE_TXN, "read-only add: %lx\n", Error);
    ok(!FwpmTransactionAbort0(Engine), "abort read-only add\n");
    Copy = (void *)1;
    _SEH2_TRY
    {
        Error = Get(Engine, &Key, &Copy);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(!Exception, "FwpmProviderGetByKey0 raised %lx\n", Exception);
    if (Exception)
    {
        FwpmEngineClose0(Engine);
        return;
    }
    ok(Error == FWP_E_PROVIDER_NOT_FOUND && Copy == NULL, "missing: %lx %p\n", Error, Copy);
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Reader);
    ok(!Error, "open reader: %lx\n", Error);
    if (Error)
    {
        FwpmEngineClose0(Engine);
        return;
    }
    Provider.displayData.description = L"Test metadata";
    Provider.serviceName = L"BFE";
    Data[sizeof(Data) - 1] = 0x76;
    Provider.providerData.size = sizeof(Data);
    Provider.providerData.data = Data;
    Error = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok(!Error, "add: %lx\n", Error);
    if (Error)
        goto cleanup;
    Name[0] = L'X';
    Data[0] = 0;
    ok(!FwpmTransactionBegin0(Engine, FWPM_TXN_READ_ONLY), "begin read-only\n");
    Copy = NULL;
    Error = Get(Engine, &Key, &Copy);
    ok(!Error && Copy != NULL, "get: %lx\n", Error);
    Error = FwpmProviderDeleteByKey0(Engine, &Key);
    ok(Error == FWP_E_INCOMPATIBLE_TXN, "read-only delete: %lx\n", Error);
    ok(!FwpmTransactionCommit0(Engine), "commit read-only\n");
    if (Copy)
    {
        ok(IsEqualGUID(&Copy->providerKey, &Key), "wrong provider key\n");
        ok(!Copy->flags, "flags: %x\n", Copy->flags);
        ok(Copy->displayData.name && !wcscmp(Copy->displayData.name, L"Provider lookup"), "name\n");
        ok(Copy->displayData.description && !wcscmp(Copy->displayData.description, L"Test metadata"), "description\n");
        ok(Copy->serviceName && !wcscmp(Copy->serviceName, L"BFE"), "service name\n");
        Data[0] = 0x42;
        ok(Copy->providerData.size == sizeof(Data) && Copy->providerData.data &&
           !memcmp(Copy->providerData.data, Data, sizeof(Data)), "provider data\n");
        FwpmFreeMemory0((void **)&Copy);
        ok(Copy == NULL, "free left %p\n", Copy);
    }
    ok(!FwpmTransactionBegin0(Engine, 0), "begin deletion\n");
    ok(!FwpmProviderDeleteByKey0(Engine, &Key), "delete\n");
    Copy = NULL;
    Error = Get(Engine, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_NOT_FOUND, "pending deletion: %lx\n", Error);
    ok(!FwpmTransactionAbort0(Engine), "rollback\n");
    Copy = NULL;
    Error = Get(Reader, &Key, &Copy);
    ok(!Error && Copy != NULL, "get after rollback: %lx\n", Error);
    ok(!FwpmProviderDeleteByKey0(Engine, &Key), "delete after rollback\n");
    if (!Error && Copy)
    {
        ok(Copy->serviceName && !wcscmp(Copy->serviceName, L"BFE"), "copy after deletion\n");
        FwpmFreeMemory0((void **)&Copy);
    }
    Provider.displayData.description = NULL;
    Provider.serviceName = NULL;
    Provider.providerData.data = NULL;
    Provider.providerData.size = 0;
    ok(!FwpmProviderAdd0(Engine, &Provider, NULL), "add without optional fields\n");
    Copy = NULL;
    Error = Get(Reader, &Key, &Copy);
    ok(!Error && Copy != NULL, "query minimal provider: %lx\n", Error);
    if (!Error && Copy)
    {
        ok(!Copy->displayData.description && !Copy->serviceName, "optional strings\n");
        ok(!Copy->providerData.size && !Copy->providerData.data, "empty data\n");
        FwpmFreeMemory0((void **)&Copy);
    }

cleanup:
    ok(!FwpmEngineClose0(Engine), "close owner\n");
    Copy = NULL;
    Error = Get(Reader, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_NOT_FOUND, "after close: %lx\n", Error);
    ok(!FwpmEngineClose0(Reader), "close reader\n");
}
