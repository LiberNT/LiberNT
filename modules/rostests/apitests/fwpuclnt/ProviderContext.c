/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     General filtering platform provider contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <rpc.h>
#include <fwpmu.h>

typedef DWORD (WINAPI *ADD_CONTEXT)(HANDLE, const FWPM_PROVIDER_CONTEXT2 *, PSECURITY_DESCRIPTOR, UINT64 *);
typedef DWORD (WINAPI *GET_CONTEXT)(HANDLE, const GUID *, FWPM_PROVIDER_CONTEXT2 **);
typedef DWORD (WINAPI *DELETE_CONTEXT)(HANDLE, const GUID *);

START_TEST(ProviderContext)
{
    static const GUID Key = { 0x732ea0bd, 0x1956, 0x4ca9, { 0x8e, 0x44, 0x31, 0xb8, 0xbc, 0xee, 0x36, 0x04 } };
    static GUID ProviderKey = { 0x44244535, 0xe739, 0x4567, { 0x96, 0x31, 0x8d, 0xa2, 0x68, 0x43, 0x8e, 0xd7 } };
    BYTE Data[] = { 1, 0, 3, 5, 7 };
    BYTE Metadata[] = { 0, 2, 0 };
    FWP_BYTE_BLOB Blob = { sizeof(Data), Data };
    FWPM_SESSION0 Session = { 0 };
    FWPM_PROVIDER_CONTEXT2 Context = { 0 }, *Copy;
    FWPM_PROVIDER0 Provider = { 0 };
    HMODULE Client = GetModuleHandleW(L"fwpuclnt.dll");
    ADD_CONTEXT Add = (ADD_CONTEXT)GetProcAddress(Client, "FwpmProviderContextAdd2");
    GET_CONTEXT Get = (GET_CONTEXT)GetProcAddress(Client, "FwpmProviderContextGetByKey2");
    DELETE_CONTEXT Delete = (DELETE_CONTEXT)GetProcAddress(Client, "FwpmProviderContextDeleteByKey0");
    HANDLE Engine, Other;
    UINT64 Id = 0;
    DWORD Error;

    ok(Add != NULL, "missing FwpmProviderContextAdd2\n");
    ok(Get != NULL, "missing FwpmProviderContextGetByKey2\n");
    ok(Delete != NULL, "missing FwpmProviderContextDeleteByKey0\n");
    if (!Add || !Get || !Delete)
        return;

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok(Error == ERROR_SUCCESS, "open: %lx\n", Error);
    if (Error)
        return;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Other);
    ok(Error == ERROR_SUCCESS, "second open: %lx\n", Error);
    if (Error)
    {
        FwpmEngineClose0(Engine);
        return;
    }

    Copy = (void *)1;
    Error = Get(Engine, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND && Copy == (void *)1, "missing: %lx %p\n", Error, Copy);
    Context.providerContextKey = Key;
    Context.displayData.name = L"General context";
    Context.displayData.description = L"Binary data";
    Context.providerKey = &ProviderKey;
    Context.providerData.size = sizeof(Metadata);
    Context.providerData.data = Metadata;
    Context.type = FWPM_GENERAL_CONTEXT;
    Context.dataBuffer = &Blob;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_PROVIDER_NOT_FOUND, "missing provider: %lx\n", Error);
    Provider.providerKey = ProviderKey;
    Provider.displayData.name = L"Context provider";
    Error = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok(!Error, "provider: %lx\n", Error);
    if (Error)
        goto cleanup;

    Context.displayData.name = NULL;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_NULL_DISPLAY_NAME, "unnamed: %lx\n", Error);
    Context.displayData.name = L"General context";
    Context.flags = FWPM_PROVIDER_CONTEXT_FLAG_PERSISTENT;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_LIFETIME_MISMATCH, "persistent in dynamic session: %lx\n", Error);
    Context.flags = 0;
    Context.dataBuffer = NULL;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_NULL_POINTER, "null data buffer: %lx\n", Error);
    Blob.size = 0;
    Blob.data = NULL;
    Context.dataBuffer = &Blob;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(!Error, "empty data: %lx\n", Error);
    if (!Error)
        ok(!Delete(Engine, &Key), "delete empty context\n");
    Blob.size = sizeof(Data);
    Blob.data = Data;
    {
        FWPM_PROVIDER_CONTEXT2 Zero = Context;

        ZeroMemory(&Zero.providerContextKey, sizeof(GUID));
        Error = Add(Engine, &Zero, NULL, NULL);
        ok(!Error, "generated key: %lx\n", Error);
        if (!Error)
        {
            Error = Delete(Engine, &Zero.providerContextKey);
            ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND, "delete zero key: %lx\n", Error);
        }
    }

    ok(!FwpmTransactionBegin0(Engine, FWPM_TXN_READ_ONLY), "begin read-only\n");
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_INCOMPATIBLE_TXN, "add in read-only transaction: %lx\n", Error);
    ok(!FwpmTransactionAbort0(Engine), "abort read-only\n");

    ok(!FwpmTransactionBegin0(Engine, 0), "begin\n");
    Error = Add(Engine, &Context, NULL, &Id);
    ok(!Error && Id != 0, "add: %lx id %I64u\n", Error, Id);
    Copy = NULL;
    Error = Get(Engine, &Key, &Copy);
    ok(!Error && Copy != NULL, "read in transaction: %lx\n", Error);
    if (!Error && Copy)
        FwpmFreeMemory0((void **)&Copy);
    ok(!FwpmTransactionAbort0(Engine), "abort\n");
    Copy = NULL;
    Error = Get(Engine, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND, "after abort: %lx\n", Error);

    ok(!FwpmTransactionBegin0(Engine, 0), "begin\n");
    Error = Add(Engine, &Context, NULL, &Id);
    ok(!Error && Id != 0, "add again: %lx id %I64u\n", Error, Id);
    ok(!FwpmTransactionCommit0(Engine), "commit\n");
    if (Error)
        goto cleanup;
    Error = Add(Engine, &Context, NULL, NULL);
    ok(Error == FWP_E_ALREADY_EXISTS, "duplicate: %lx\n", Error);
    Error = FwpmProviderDeleteByKey0(Engine, &ProviderKey);
    ok(Error == FWP_E_IN_USE, "provider in use: %lx\n", Error);
    Error = Delete(Other, &Key);
    ok(Error == FWP_E_WRONG_SESSION, "wrong session: %lx\n", Error);

    Data[0] = 9;
    Metadata[1] = 0;
    Copy = NULL;
    Error = Get(Other, &Key, &Copy);
    ok(!Error && Copy != NULL, "query: %lx %p\n", Error, Copy);
    if (!Error && Copy)
    {
        ok(Copy->providerContextId == Id && IsEqualGUID(&Copy->providerContextKey, &Key), "identity\n");
        ok(Copy->providerKey && IsEqualGUID(Copy->providerKey, &ProviderKey), "provider\n");
        ok(Copy->displayData.name && !lstrcmpW(Copy->displayData.name, Context.displayData.name), "name\n");
        ok(Copy->displayData.description && !lstrcmpW(Copy->displayData.description, Context.displayData.description), "description\n");
        ok(Copy->providerData.size == sizeof(Metadata) && Copy->providerData.data &&
           Copy->providerData.data[1] == 2, "provider data\n");
        ok(Copy->type == FWPM_GENERAL_CONTEXT && Copy->dataBuffer && Copy->dataBuffer->size == sizeof(Data) &&
           Copy->dataBuffer->data && !memcmp(Copy->dataBuffer->data, "\x01\x00\x03\x05\x07", sizeof(Data)), "data\n");
        FwpmFreeMemory0((void **)&Copy);
    }

    ok(!FwpmTransactionBegin0(Engine, 0), "begin delete\n");
    ok(!Delete(Engine, &Key), "delete in transaction\n");
    Copy = NULL;
    Error = Get(Engine, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND, "read after delete: %lx\n", Error);
    ok(!FwpmTransactionAbort0(Engine), "abort delete\n");
    ok(!Delete(Engine, &Key), "delete\n");
    Error = Delete(Engine, &Key);
    ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND, "delete missing: %lx\n", Error);
    {
        BYTE Large[2049] = { 0 };

        Large[sizeof(Large) - 1] = 0x55;
        Context.displayData.description = NULL;
        Context.providerKey = NULL;
        Context.providerData.size = 0;
        Context.providerData.data = NULL;
        Blob.size = sizeof(Large);
        Blob.data = Large;
        ok(!Add(Engine, &Context, NULL, NULL), "add without id\n");
        Copy = NULL;
        Error = Get(Other, &Key, &Copy);
        ok(!Error && Copy != NULL, "query large context: %lx\n", Error);
        if (!Error && Copy)
        {
            ok(!Copy->providerKey && !Copy->displayData.description && !Copy->providerData.size, "optional fields\n");
            ok(Copy->dataBuffer && Copy->dataBuffer->size == sizeof(Large) && Copy->dataBuffer->data &&
               !memcmp(Copy->dataBuffer->data, Large, sizeof(Large)), "large context data\n");
            FwpmFreeMemory0((void **)&Copy);
        }
    }

cleanup:
    ok(!FwpmEngineClose0(Engine), "close owner\n");
    Copy = NULL;
    Error = Get(Other, &Key, &Copy);
    ok(Error == FWP_E_PROVIDER_CONTEXT_NOT_FOUND, "after close: %lx\n", Error);
    ok(!FwpmEngineClose0(Other), "close reader\n");
}
