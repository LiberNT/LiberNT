/*
 * PROJECT:     LiberNT Direct3D 11
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Legacy D3DKMT entry points of d3d11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3dkmthk.h>

#define D3D11_KMT_ADAPTER_HANDLE 0xf0f

NTSYSAPI NTSTATUS NTAPI NtAllocateLocallyUniqueId(PLUID Luid);

NTSTATUS APIENTRY d3d11_kmt_inert(void *args)
{
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY d3d11_kmt_invalid(void *args)
{
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS APIENTRY d3d11_kmt_escape(const D3DKMT_ESCAPE *args)
{
    if (args->Type == D3DKMT_ESCAPE_HISTORY_BUFFER_STATUS)
        *(BYTE *)args->pPrivateDriverData = 1;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY d3d11_kmt_get_device_state(D3DKMT_GETDEVICESTATE *args)
{
    switch (args->StateType)
    {
    case D3DKMT_DEVICESTATE_EXECUTION:
        args->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
        return STATUS_SUCCESS;
    case D3DKMT_DEVICESTATE_PRESENT:
        memset(&args->PresentState, 0, 0x28);
        return STATUS_SUCCESS;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

NTSTATUS APIENTRY d3d11_kmt_open_adapter_from_hdc(D3DKMT_OPENADAPTERFROMHDC *args)
{
    args->hAdapter = D3D11_KMT_ADAPTER_HANDLE;
    NtAllocateLocallyUniqueId(&args->AdapterLuid);
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY d3d11_kmt_query_adapter_info(const D3DKMT_QUERYADAPTERINFO *args)
{
    D3DKMT_UMDFILENAMEINFO *umd;
    HMODULE module;
    UINT *caps;

    switch (args->Type)
    {
    case KMTQAITYPE_UMDRIVERNAME:
        umd = args->pPrivateDriverData;
        if (umd->Version == KMTUMDVERSION_DX9 ||
            !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCWSTR)d3d11_kmt_query_adapter_info, &module) ||
            !GetModuleFileNameW(module, umd->UmdFileName, MAX_PATH))
            return STATUS_UNSUCCESSFUL;
        return STATUS_SUCCESS;
    case KMTQAITYPE_CHECKDRIVERUPDATESTATUS:
        *(UINT *)args->pPrivateDriverData = 0;
        return STATUS_SUCCESS;
    case KMTQAITYPE_WDDM_2_0_CAPS:
        if (args->PrivateDriverDataSize != sizeof(UINT))
            return STATUS_INVALID_PARAMETER;
        caps = args->pPrivateDriverData;
        *caps = (*caps & ~7u) | 5;
        return STATUS_SUCCESS;
    default:
        return STATUS_SUCCESS;
    }
}
