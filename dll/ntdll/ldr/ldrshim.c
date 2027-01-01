/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loading the shim engine and finding its entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

BOOLEAN g_ShimsEnabled;
PVOID g_pShimEngineModule;
PVOID g_pfnSE_DllLoaded;
PVOID g_pfnSE_DllUnloaded;
PVOID g_pfnSE_InstallBeforeInit;
PVOID g_pfnSE_InstallAfterInit;
PVOID g_pfnSE_ProcessDying;

typedef VOID (NTAPI *PSE_INSTALL_BEFORE_INIT)(PUNICODE_STRING ProcessImage, PVOID ShimData);

static const struct
{
    PCSZ Name;
    PVOID *Pointer;
} LdrpShimEntryPoints[] =
{
    { "SE_DllLoaded", &g_pfnSE_DllLoaded },
    { "SE_DllUnloaded", &g_pfnSE_DllUnloaded },
    { "SE_InstallBeforeInit", &g_pfnSE_InstallBeforeInit },
    { "SE_InstallAfterInit", &g_pfnSE_InstallAfterInit },
    { "SE_ProcessDying", &g_pfnSE_ProcessDying },
};

static
PVOID
LdrpGetShimEngineFunction(
    _In_ PCSZ FunctionName)
{
    ANSI_STRING Name;
    PVOID Address;
#if defined(_M_ARM64)
    ULONG_PTR NativeAddress;
#endif

    /* The other modules are not ready to be initialized yet */
    RtlInitAnsiString(&Name, FunctionName);
    if (!NT_SUCCESS(LdrpGetProcedureAddress(g_pShimEngineModule, &Name, 0, &Address, FALSE, NULL, NULL, g_pShimEngineModule)))
        return NULL;
#if defined(_M_ARM64)
    if (ChpeGetImageMachine(g_pShimEngineModule) == IMAGE_FILE_MACHINE_ARM64EC)
    {
        if (!ChpeGetArm64EcNativeFunction(g_pShimEngineModule, (ULONG_PTR)Address, &NativeAddress))
            return NULL;
        Address = (PVOID)NativeAddress;
    }
#endif
    return Address;
}

static
VOID
LdrpSetShimEngine(
    _In_opt_ PVOID Engine,
    _In_ BOOLEAN IsReady)
{
    g_pShimEngineModule = Engine;
    g_ShimsEnabled = IsReady;
}

/* An engine without one of its entry points is not used */
static
VOID
LdrpConnectShimEngine(VOID)
{
    PVOID Addresses[RTL_NUMBER_OF(LdrpShimEntryPoints)];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(LdrpShimEntryPoints); i++)
    {
        Addresses[i] = LdrpGetShimEngineFunction(LdrpShimEntryPoints[i].Name);
        if (Addresses[i] == NULL)
        {
            LdrpUnloadShimEngine();
            return;
        }
    }

    for (i = 0; i < RTL_NUMBER_OF(LdrpShimEntryPoints); i++)
        *LdrpShimEntryPoints[i].Pointer = RtlEncodeSystemPointer(Addresses[i]);
    LdrpSetShimEngine(g_pShimEngineModule, TRUE);
}

static
VOID
LdrpCallShimEngine(
    _In_ ULONG Reason)
{
    PLDR_DATA_TABLE_ENTRY Engine;

    if (!LdrpCheckForLoadedDllHandle(g_pShimEngineModule, &Engine) || Engine->EntryPoint == NULL)
        return;

    _SEH2_TRY
    {
        LdrpCallInitRoutine(Engine->EntryPoint, Engine->DllBase, Reason, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        DPRINT1("WARNING: Exception 0x%x during %s(%u)\n", _SEH2_GetExceptionCode(), __FUNCTION__, Reason);
    }
    _SEH2_END;
}

VOID
NTAPI
LdrpLoadShimEngine(
    _In_ PWSTR ImageName,
    _In_ PUNICODE_STRING ProcessImage,
    _In_ PVOID pShimData)
{
    UNICODE_STRING Name;
    PVOID Module;

    /* The engine is initialized alone: it has to be there before any other module runs */
    RtlInitUnicodeString(&Name, ImageName);
    if (!NT_SUCCESS(LdrpLoadDll(FALSE, NULL, NULL, &Name, &Module, FALSE, LoadReasonDynamicLoad, NULL)))
        return;

    LdrpSetShimEngine(Module, FALSE);
    LdrpCallShimEngine(DLL_PROCESS_ATTACH);
    LdrpConnectShimEngine();
    if (g_ShimsEnabled)
        ((PSE_INSTALL_BEFORE_INIT)RtlDecodeSystemPointer(g_pfnSE_InstallBeforeInit))(ProcessImage, pShimData);
}

VOID
NTAPI
LdrpUnloadShimEngine(VOID)
{
    PVOID Engine = g_pShimEngineModule;

    /* Unloading a module calls the engine, so it is switched off before */
    LdrpSetShimEngine(Engine, FALSE);
    LdrpCallShimEngine(DLL_PROCESS_DETACH);
    LdrUnloadDll(Engine);
    LdrpSetShimEngine(NULL, FALSE);
}

BOOLEAN
NTAPI
LdrInitShimEngineDynamic(
    _In_ PVOID BaseAddress)
{
    ULONG_PTR LockCookie;

    if (!NT_SUCCESS(LdrLockLoaderLock(0, NULL, &LockCookie)))
        return FALSE;
    if (g_pShimEngineModule == NULL)
    {
        LdrpSetShimEngine(BaseAddress, FALSE);
        LdrpConnectShimEngine();
    }
    LdrUnlockLoaderLock(0, LockCookie);
    return TRUE;
}
