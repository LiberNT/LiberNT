/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loader entry points that hold a setting or pass the call on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

extern PLDR_MANIFEST_PROBER_ROUTINE LdrpManifestProberRoutine;
extern PLDR_CREATE_ACTCTX_LANGUAGE_ROUTINE LdrpCreateActCtxLanguageW;
extern PLDR_RELEASE_ACTCTX_ROUTINE LdrpReleaseActCtxW;

VOID
NTAPI
LdrSetDllManifestProber(
    _In_opt_ PLDR_MANIFEST_PROBER_ROUTINE ManifestProberRoutine,
    _In_opt_ PLDR_CREATE_ACTCTX_LANGUAGE_ROUTINE CreateActCtxLanguageRoutine,
    _In_opt_ PLDR_RELEASE_ACTCTX_ROUTINE ReleaseActCtxRoutine)
{
    LdrpManifestProberRoutine = ManifestProberRoutine;
    LdrpCreateActCtxLanguageW = CreateActCtxLanguageRoutine;
    LdrpReleaseActCtxW = ReleaseActCtxRoutine;
}

/* The callback is never called */
NTSTATUS
NTAPI
LdrSetAppCompatDllRedirectionCallback(
    _In_ ULONG Flags,
    _In_ PLDR_APP_COMPAT_DLL_REDIRECTION_CALLBACK_FUNCTION CallbackFunction,
    _In_opt_ PVOID CallbackData)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(CallbackFunction);
    UNREFERENCED_PARAMETER(CallbackData);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrLoadAlternateResourceModule(
    _In_ PVOID Module,
    _In_ PWSTR Buffer)
{
    /* FIXME: the resource module is not loaded here, only when a resource is looked for */
    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(Buffer);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
LdrUnloadAlternateResourceModule(
    _In_ PVOID BaseAddress)
{
    if (BaseAddress == NULL)
        return FALSE;
    LdrpUnloadAlternateResourceModule(BaseAddress);
    return TRUE;
}

BOOLEAN
NTAPI
LdrFlushAlternateResourceModules(VOID)
{
    return LdrpFlushAlternateResourceModules();
}

PIMAGE_BASE_RELOCATION
NTAPI
LdrProcessRelocationBlock(
    _In_ ULONG_PTR Page,
    _In_ ULONG Count,
    _In_ PUSHORT Entries,
    _In_ LONG_PTR Delta)
{
    return LdrProcessRelocationBlockLongLong(Page, Count, Entries, Delta);
}
