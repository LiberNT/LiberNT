/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validation of IOCTL_INTERNAL_GRAPHICSPOWER_REGISTER requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "sharedpower_core.h"

static ULONG
DxgkSharedPowerInputSize(
    _In_ ULONG Version)
{
    switch (Version)
    {
        case DXGK_SHAREDPOWER_VERSION_1_0:
            return DXGK_SHAREDPOWER_INPUT_SIZE_1_0;
        case DXGK_SHAREDPOWER_VERSION_1_0 + 1:
            return DXGK_SHAREDPOWER_INPUT_SIZE_1_1;
        case DXGK_SHAREDPOWER_VERSION_1_2:
            return DXGK_SHAREDPOWER_INPUT_SIZE_1_2;
        default:
            return 0;
    }
}

NTSTATUS
DxgkSharedPowerValidateRegister(
    _In_ const DXGK_SHAREDPOWER_REGISTER_REQUEST *Request)
{
    ULONG Expected;

    ASSERT(Request != NULL);

    if (!Request->InputPresent || Request->InputLength < DXGK_SHAREDPOWER_INPUT_SIZE_1_0)
        return STATUS_BUFFER_TOO_SMALL;

    Expected = DxgkSharedPowerInputSize(Request->Version);
    if (Expected == 0)
        return STATUS_NOINTERFACE;
    if (Request->InputLength != Expected)
        return STATUS_BUFFER_TOO_SMALL;

    if (!Request->PrivateHandlePresent || !Request->RemovalCallbackPresent)
        return STATUS_INVALID_PARAMETER;

    if (!Request->OutputPresent || Request->OutputLength != DXGK_SHAREDPOWER_OUTPUT_SIZE)
        return STATUS_BUFFER_TOO_SMALL;

    return STATUS_SUCCESS;
}
