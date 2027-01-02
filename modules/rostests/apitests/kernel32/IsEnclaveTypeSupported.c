/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IsEnclaveTypeSupported
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef ENCLAVE_TYPE_SGX
#define ENCLAVE_TYPE_SGX 0x00000001
#endif
#ifndef ENCLAVE_TYPE_SGX2
#define ENCLAVE_TYPE_SGX2 0x00000002
#endif
#ifndef ENCLAVE_TYPE_VBS
#define ENCLAVE_TYPE_VBS 0x00000010
#endif

typedef BOOL (WINAPI *PFN_IS_ENCLAVE_TYPE_SUPPORTED)(DWORD);

START_TEST(IsEnclaveTypeSupported)
{
    static const char * const Modules[] =
        { "kernel32.dll", "kernelbase.dll", "api-ms-win-core-enclave-l1-1-0.dll" };
    static const DWORD KnownTypes[] = { ENCLAVE_TYPE_SGX, ENCLAVE_TYPE_SGX2, ENCLAVE_TYPE_VBS };
    static const DWORD InvalidTypes[] =
    {
        0, ENCLAVE_TYPE_SGX | ENCLAVE_TYPE_SGX2, 4, 8, ENCLAVE_TYPE_VBS | ENCLAVE_TYPE_SGX,
        ENCLAVE_TYPE_VBS | ENCLAVE_TYPE_SGX2, 0x20, 0x100, 0x10000 | ENCLAVE_TYPE_SGX, 0x80000000,
        0x80000000 | ENCLAVE_TYPE_VBS, 0xFFFFFFFF
    };
    PFN_IS_ENCLAVE_TYPE_SUPPORTED pIsEnclaveTypeSupported;
    HMODULE Module;
    DWORD Error;
    BOOL Result;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Modules); i++)
    {
        Module = LoadLibraryA(Modules[i]);
        ok(Module != NULL, "%s: cannot be loaded, error %lu\n", Modules[i], GetLastError());
        if (!Module)
            continue;

        pIsEnclaveTypeSupported = (PFN_IS_ENCLAVE_TYPE_SUPPORTED)GetProcAddress(Module, "IsEnclaveTypeSupported");
        ok(pIsEnclaveTypeSupported != NULL, "%s: IsEnclaveTypeSupported is missing\n", Modules[i]);
        if (!pIsEnclaveTypeSupported)
        {
            FreeLibrary(Module);
            continue;
        }

        for (j = 0; j < RTL_NUMBER_OF(KnownTypes); j++)
        {
            SetLastError(0xdeadbeef);
            Result = pIsEnclaveTypeSupported(KnownTypes[j]);
            Error = GetLastError();
            ok(Result == TRUE || Result == FALSE, "%s: type 0x%lx returned %d\n", Modules[i], KnownTypes[j], Result);
            ok(Error == 0xdeadbeef, "%s: type 0x%lx set error %lu\n", Modules[i], KnownTypes[j], Error);
            trace("%s: type 0x%lx is %ssupported\n", Modules[i], KnownTypes[j], Result ? "" : "not ");
        }

        for (j = 0; j < RTL_NUMBER_OF(InvalidTypes); j++)
        {
            SetLastError(0xdeadbeef);
            Result = pIsEnclaveTypeSupported(InvalidTypes[j]);
            Error = GetLastError();
            ok(Result == FALSE, "%s: type 0x%lx returned %d\n", Modules[i], InvalidTypes[j], Result);
            ok(Error == 0xdeadbeef, "%s: type 0x%lx set error %lu\n", Modules[i], InvalidTypes[j], Error);
        }
        FreeLibrary(Module);
    }
}
