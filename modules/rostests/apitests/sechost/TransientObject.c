/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the transient object security descriptor queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <ndk/ntndk.h>
#include <securityruntime.h>

START_TEST(TransientObject)
{
    static const PCWSTR Names[] = { L"Foo", OBJPATH_INTEROP_RPC_INTERFACE, OBJPATH_INTEROP_RPC_SERVER, L"",
                                    L"\\BaseNamedObjects\\Foo", L"Global\\Foo" };
    NTSTATUS (WINAPI *pQuery)(TransientObject_Type, LPCWSTR, PSECURITY_DESCRIPTOR *);
    void (WINAPI *pFree)(PSECURITY_DESCRIPTOR);
    PSECURITY_DESCRIPTOR Descriptor;
    HMODULE Module;
    NTSTATUS Status, Expected;
    ULONG Type, Index;

    Module = LoadLibraryW(L"sechost.dll");
    ok(Module != NULL, "sechost: %lu\n", GetLastError());
    if (!Module)
        return;
    pQuery = (PVOID)GetProcAddress(Module, "QueryTransientObjectSecurityDescriptor");
    pFree = (PVOID)GetProcAddress(Module, "FreeTransientObjectSecurityDescriptor");
    ok(pQuery && pFree, "exports %p %p\n", pQuery, pFree);
    if (!pQuery || !pFree)
        return;

    for (Type = 0; Type <= TransientObject_Type_Private + 1; Type++)
    {
        Expected = (Type == TransientObject_Type_MailSlot || Type > TransientObject_Type_Private) ?
                   STATUS_INVALID_PARAMETER : STATUS_OBJECT_NAME_NOT_FOUND;
        for (Index = 0; Index < ARRAYSIZE(Names); Index++)
        {
            Descriptor = (PSECURITY_DESCRIPTOR)0x77;
            Status = pQuery((TransientObject_Type)Type, Names[Index], &Descriptor);
            ok(Status == Expected && Descriptor == (PSECURITY_DESCRIPTOR)0x77, "type %lu %ls: %lx %p\n", Type,
               Names[Index], Status, Descriptor);
        }
    }
    Descriptor = (PSECURITY_DESCRIPTOR)0x77;
    ok(pQuery(TransientObject_Type_Mutex, NULL, &Descriptor) == STATUS_INVALID_PARAMETER &&
       Descriptor == (PSECURITY_DESCRIPTOR)0x77, "no name\n");
    ok(pQuery(TransientObject_Type_Mutex, L"Foo", NULL) == STATUS_INVALID_PARAMETER, "no output\n");
    pFree(NULL);
    FreeLibrary(Module);
}
