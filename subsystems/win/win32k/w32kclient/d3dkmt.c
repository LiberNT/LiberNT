/*
 * PROJECT:     LiberNT GDI32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Opens the adapter of a GDI display name in user mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winternl.h"
#include "ntgdi.h"

NTSTATUS
W32kClientOpenAdapterFromGdiDisplayName(
    _Inout_ D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *pData)
{
    WCHAR DeviceName[RTL_NUMBER_OF(pData->DeviceName)];
    D3DKMT_OPENADAPTERFROMHDC Open;
    NTSTATUS Status;
    HDC hDC;

    if (pData == NULL)
        return STATUS_UNSUCCESSFUL;
    RtlCopyMemory(DeviceName, pData->DeviceName, sizeof(DeviceName));
    if (DeviceName[0] == UNICODE_NULL || wcsnlen(DeviceName, RTL_NUMBER_OF(DeviceName)) == RTL_NUMBER_OF(DeviceName))
        return STATUS_UNSUCCESSFUL;
    hDC = CreateDCW(DeviceName, NULL, NULL, NULL);
    if (hDC == NULL)
        return STATUS_UNSUCCESSFUL;
    RtlZeroMemory(&Open, sizeof(Open));
    Open.hDc = hDC;
    Status = NtGdiDdDDIOpenAdapterFromHdc(&Open);
    DeleteDC(hDC);
    if (NT_SUCCESS(Status))
    {
        pData->hAdapter = Open.hAdapter;
        pData->AdapterLuid = Open.AdapterLuid;
        pData->VidPnSourceId = Open.VidPnSourceId;
    }
    return Status;
}
