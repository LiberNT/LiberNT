/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that API set contracts resolve to the modules Windows 11 hosts them on
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *IS_API_SET_IMPLEMENTED)(PCSTR);

static void
CheckDownlevelAdvapi32(PCSTR Name, HMODULE KernelBase)
{
    HMODULE Contract = LoadLibraryA(Name);
    FARPROC AllocateId, DisableCache;

    ok(Contract != NULL, "Loading %s failed with %lu\n", Name, GetLastError());
    if (!Contract)
        return;

    ok(Contract == KernelBase, "%s resolved to %p, kernelbase.dll is %p\n", Name, Contract, KernelBase);
    AllocateId = GetProcAddress(Contract, "AllocateLocallyUniqueId");
    ok(AllocateId != NULL, "%s does not export AllocateLocallyUniqueId\n", Name);
    DisableCache = GetProcAddress(Contract, "RegDisablePredefinedCacheEx");
    ok(DisableCache != NULL, "%s does not export RegDisablePredefinedCacheEx\n", Name);
    FreeLibrary(Contract);
}

START_TEST(ApiSetHosts)
{
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    HMODULE Contract;
    IS_API_SET_IMPLEMENTED pIsApiSetImplemented;

    ok(KernelBase != NULL, "kernelbase.dll is not loaded\n");
    CheckDownlevelAdvapi32("api-ms-win-downlevel-advapi32-l1-1-0.dll", KernelBase);
    CheckDownlevelAdvapi32("api-ms-win-downlevel-advapi32-l1-1-1.dll", KernelBase);

    Contract = LoadLibraryW(L"api-ms-win-core-apiquery-l2-1-0.dll");
    ok(Contract != NULL, "Loading api-ms-win-core-apiquery-l2-1-0.dll failed with %lu\n", GetLastError());
    if (!Contract)
        return;
    ok(Contract == KernelBase, "api-ms-win-core-apiquery-l2-1-0 resolved to %p, kernelbase.dll is %p\n", Contract, KernelBase);
    pIsApiSetImplemented = (IS_API_SET_IMPLEMENTED)GetProcAddress(Contract, "IsApiSetImplemented");
    ok(pIsApiSetImplemented != NULL, "IsApiSetImplemented is missing from the contract host\n");
    if (pIsApiSetImplemented)
    {
        ok(pIsApiSetImplemented("api-ms-win-core-processthreads-l1-1-0"), "processthreads-l1-1-0 is not implemented\n");
        ok(pIsApiSetImplemented("api-ms-win-core-apiquery-l2-1-0"), "apiquery-l2-1-0 is not implemented\n");
        ok(!pIsApiSetImplemented("api-ms-win-core-nonexistent-l1-1-0"), "A nonexistent contract is implemented\n");
    }
    FreeLibrary(Contract);
}
