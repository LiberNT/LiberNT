/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Activation contexts of the calling thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader.h"

#define ACTCTX_VALID_FLAGS 0xFF

static
BOOL
ReportStatus(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* The fields that the flags name have to be there. The result holds nothing that the caller left out */
static
NTSTATUS
CaptureRequest(
    _In_opt_ PCACTCTXW Source,
    _Out_ PACTCTXW Request)
{
    static const struct
    {
        ULONG Flag;
        ULONG Size;
    } Fields[] =
    {
        { 0, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpSource) },
        { ACTCTX_FLAG_PROCESSOR_ARCHITECTURE_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, wProcessorArchitecture) },
        { ACTCTX_FLAG_LANGID_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, wLangId) },
        { ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpAssemblyDirectory) },
        { ACTCTX_FLAG_RESOURCE_NAME_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpResourceName) },
        { ACTCTX_FLAG_APPLICATION_NAME_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpApplicationName) },
        { ACTCTX_FLAG_HMODULE_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, hModule) }
    };
    SYSTEM_INFO System;
    ULONG i;

    if (!Source)
        return STATUS_INVALID_PARAMETER;
    for (i = 0; i < RTL_NUMBER_OF(Fields); i++)
    {
        if (Source->cbSize < Fields[i].Size && (!i || (Source->dwFlags & Fields[i].Flag)))
            return STATUS_INVALID_PARAMETER;
    }
    if (Source->dwFlags & ~ACTCTX_VALID_FLAGS)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Request, sizeof(*Request));
    RtlCopyMemory(Request, Source, min(Source->cbSize, sizeof(*Request)));
    Request->cbSize = sizeof(*Request);

    if (Request->dwFlags & ACTCTX_FLAG_PROCESSOR_ARCHITECTURE_VALID)
    {
        GetSystemInfo(&System);
        if (Request->wProcessorArchitecture != System.wProcessorArchitecture &&
            Request->wProcessorArchitecture != PROCESSOR_ARCHITECTURE_UNKNOWN)
        {
            return STATUS_INVALID_PARAMETER;
        }
    }
    if ((Request->dwFlags & ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID) && (!Request->lpAssemblyDirectory || !*Request->lpAssemblyDirectory))
        return STATUS_INVALID_PARAMETER;
    if ((Request->dwFlags & ACTCTX_FLAG_RESOURCE_NAME_VALID) && !Request->lpResourceName)
        return STATUS_INVALID_PARAMETER;
    if (!Request->lpSource && !(Request->dwFlags & ACTCTX_FLAG_HMODULE_VALID))
        return STATUS_INVALID_PARAMETER;

    if (Request->dwFlags & ACTCTX_FLAG_SOURCE_IS_ASSEMBLYREF)
        return Request->lpSource && *Request->lpSource ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    if (Request->lpSource && !*Request->lpSource)
        return STATUS_NO_MEMORY;

    if ((Request->dwFlags & ACTCTX_FLAG_HMODULE_VALID) && !Request->hModule && !(Request->dwFlags & ACTCTX_FLAG_RESOURCE_NAME_VALID))
    {
        if (!Request->lpSource)
            return STATUS_SXS_CANT_GEN_ACTCTX;
        Request->dwFlags &= ~ACTCTX_FLAG_HMODULE_VALID;
    }
    return STATUS_SUCCESS;
}

HANDLE
WINAPI
CreateActCtxW(
    _In_ PCACTCTXW pActCtx)
{
    static volatile LONG Created;
    PACTIVATION_CONTEXT Context;
    ACTCTXW Request;
    NTSTATUS Status = CaptureRequest(pActCtx, &Request);

    if (NT_SUCCESS(Status))
        Status = RtlCreateActivationContext(0, (PVOID)&Request, 0, NULL, NULL, &Context);
    if (!ReportStatus(Status))
        return INVALID_HANDLE_VALUE;

    /* The first context of a process, a language and a module clear the last error */
    if (!InterlockedExchange(&Created, TRUE) || (Request.dwFlags & (ACTCTX_FLAG_LANGID_VALID | ACTCTX_FLAG_HMODULE_VALID)))
        SetLastError(ERROR_SUCCESS);
    return Context;
}

BOOL
WINAPI
ActivateActCtx(
    _In_opt_ HANDLE hActCtx,
    _Out_ ULONG_PTR *lpCookie)
{
    if (!lpCookie || hActCtx == INVALID_HANDLE_VALUE)
        return ReportStatus(STATUS_INVALID_PARAMETER);
    return ReportStatus(RtlActivateActivationContext(0, hActCtx, lpCookie));
}

BOOL
WINAPI
DeactivateActCtx(
    _In_ DWORD dwFlags,
    _In_ ULONG_PTR ulCookie)
{
    if (dwFlags & ~DEACTIVATE_ACTCTX_FLAG_FORCE_EARLY_DEACTIVATION)
        return ReportStatus(STATUS_INVALID_PARAMETER);
    /* An activation that failed left no cookie */
    if (ulCookie)
        RtlDeactivateActivationContext(dwFlags, ulCookie);
    return TRUE;
}

VOID
WINAPI
AddRefActCtx(
    _In_ HANDLE hActCtx)
{
    RtlAddRefActivationContext(hActCtx);
}

VOID
WINAPI
ReleaseActCtx(
    _In_ HANDLE hActCtx)
{
    RtlReleaseActivationContext(hActCtx);
}

BOOL
WINAPI
ZombifyActCtx(
    _In_ HANDLE hActCtx)
{
    return ReportStatus(RtlZombifyActivationContext(hActCtx));
}

BOOL
WINAPI
GetCurrentActCtx(
    _Outptr_ HANDLE *lphActCtx)
{
    if (!lphActCtx)
        return ReportStatus(STATUS_INVALID_PARAMETER);
    return ReportStatus(RtlGetActiveActivationContext((PVOID)lphActCtx));
}

BOOL
WINAPI
QueryActCtxW(
    _In_ DWORD dwFlags,
    _In_opt_ HANDLE hActCtx,
    _In_opt_ PVOID pvSubInstance,
    _In_ ULONG ulInfoClass,
    _Out_writes_bytes_to_opt_(cbBuffer, *pcbWrittenOrRequired) PVOID pvBuffer,
    _In_ SIZE_T cbBuffer,
    _Out_opt_ SIZE_T *pcbWrittenOrRequired)
{
    /* The two lowest bits name the way to find the context too, and must agree with the documented flag */
    static const ULONG RtlFlags[] =
    {
        0,
        RTL_QUERY_ACTIVATION_CONTEXT_FLAG_USE_ACTIVE_ACTIVATION_CONTEXT,
        RTL_QUERY_ACTIVATION_CONTEXT_FLAG_IS_HMODULE,
        RTL_QUERY_ACTIVATION_CONTEXT_FLAG_IS_ADDRESS
    };
    ULONG KeepCount = dwFlags & QUERY_ACTCTX_FLAG_NO_ADDREF, Lookup = dwFlags & 3;
    BOOL Valid = ulInfoClass >= ActivationContextBasicInformation && ulInfoClass <= CompatibilityInformationInActivationContext;

    if (KeepCount && ulInfoClass >= ActivationContextDetailedInformation &&
        ulInfoClass <= FileInformationInAssemblyOfAssemblyInActivationContext)
    {
        Valid = FALSE;
    }
    if (pvSubInstance && ulInfoClass >= RunlevelInformationInActivationContext)
        Valid = FALSE;
    switch (dwFlags & ~(QUERY_ACTCTX_FLAG_NO_ADDREF | 3))
    {
        case 0:
            break;
        case QUERY_ACTCTX_FLAG_USE_ACTIVE_ACTCTX:
            Valid = Valid && (Lookup == 0 || Lookup == 1);
            Lookup = 1;
            break;
        case QUERY_ACTCTX_FLAG_ACTCTX_IS_HMODULE:
            Valid = Valid && (Lookup == 0 || Lookup == 2);
            Lookup = 2;
            break;
        case QUERY_ACTCTX_FLAG_ACTCTX_IS_ADDRESS:
            Valid = Valid && (Lookup == 0 || Lookup == 3);
            Lookup = 3;
            break;
        default:
            Valid = FALSE;
            break;
    }
    if (!Valid)
    {
        if (pcbWrittenOrRequired)
            *pcbWrittenOrRequired = 0;
        return ReportStatus(STATUS_INVALID_PARAMETER);
    }
    return ReportStatus(RtlQueryInformationActivationContext(KeepCount | RtlFlags[Lookup], hActCtx, pvSubInstance, ulInfoClass, pvBuffer, cbBuffer,
                                                             pcbWrittenOrRequired));
}

BOOL
WINAPI
QueryActCtxSettingsW(
    _In_opt_ DWORD dwFlags,
    _In_opt_ HANDLE hActCtx,
    _In_opt_ PCWSTR settingsNameSpace,
    _In_ PCWSTR settingName,
    _Out_writes_bytes_to_opt_(dwBuffer, *pdwWrittenOrRequired) PWSTR pvBuffer,
    _In_ SIZE_T dwBuffer,
    _Out_opt_ SIZE_T *pdwWrittenOrRequired)
{
    static const PCWSTR Spaces[] = { L"2005", L"2011", L"2016", L"2017", L"2019", L"2020" };
    static const WCHAR Start[] = L"http://schemas.microsoft.com/SMI/", End[] = L"/WindowsSettings";
    ULONG i = 0, Year = RTL_NUMBER_OF(Start) - 1;

    if (settingsNameSpace)
    {
        for (i = 0; i < RTL_NUMBER_OF(Spaces); i++)
        {
            if (!wcsncmp(settingsNameSpace, Start, Year) && !wcsncmp(settingsNameSpace + Year, Spaces[i], 4) &&
                !wcscmp(settingsNameSpace + Year + 4, End))
            {
                break;
            }
        }
    }
    if (pdwWrittenOrRequired)
        *pdwWrittenOrRequired = 0;
    if (dwFlags || !settingName || i == RTL_NUMBER_OF(Spaces))
        return ReportStatus(STATUS_INVALID_PARAMETER);
    return ReportStatus(RtlQueryActivationContextApplicationSettings(dwFlags, hActCtx, settingsNameSpace, settingName, pvBuffer,
                                                                     dwBuffer, pdwWrittenOrRequired));
}

BOOL
WINAPI
FindActCtxSectionStringW(
    _In_ DWORD dwFlags,
    _Reserved_ const GUID *lpExtensionGuid,
    _In_ ULONG ulSectionId,
    _In_ LPCWSTR lpStringToFind,
    _Out_ PACTCTX_SECTION_KEYED_DATA ReturnedData)
{
    UNICODE_STRING String;

    if (!lpStringToFind || !ReturnedData)
        return ReportStatus(STATUS_INVALID_PARAMETER);
    RtlInitUnicodeString(&String, lpStringToFind);
    return ReportStatus(RtlFindActivationContextSectionString(dwFlags, lpExtensionGuid, ulSectionId, &String, ReturnedData));
}

BOOL
WINAPI
FindActCtxSectionGuid(
    _In_ DWORD dwFlags,
    _Reserved_ const GUID *lpExtensionGuid,
    _In_ ULONG ulSectionId,
    _In_opt_ const GUID *lpGuidToFind,
    _Out_ PACTCTX_SECTION_KEYED_DATA ReturnedData)
{
    if (!ReturnedData)
        return ReportStatus(STATUS_INVALID_PARAMETER);
    return ReportStatus(RtlFindActivationContextSectionGuid(dwFlags, lpExtensionGuid, ulSectionId, lpGuidToFind, ReturnedData));
}
