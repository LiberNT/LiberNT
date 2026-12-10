/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validation of IOCTL_INTERNAL_GRAPHICSPOWER_REGISTER requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _DXGK_SHAREDPOWER_CORE_H_
#define _DXGK_SHAREDPOWER_CORE_H_

#include <ntddk.h>

#define DXGK_SHAREDPOWER_VERSION_1_0     0x1000
#define DXGK_SHAREDPOWER_VERSION_1_2     0x1002
#define DXGK_SHAREDPOWER_INPUT_SIZE_1_0  (4 * sizeof(PVOID))
#define DXGK_SHAREDPOWER_INPUT_SIZE_1_1  (5 * sizeof(PVOID))
#define DXGK_SHAREDPOWER_INPUT_SIZE_1_2  (6 * sizeof(PVOID))
#define DXGK_SHAREDPOWER_OUTPUT_SIZE     (4 * sizeof(PVOID))

typedef struct _DXGK_SHAREDPOWER_REGISTER_REQUEST
{
    ULONG InputLength;
    BOOLEAN InputPresent;
    ULONG Version;
    BOOLEAN PrivateHandlePresent;
    BOOLEAN RemovalCallbackPresent;
    ULONG OutputLength;
    BOOLEAN OutputPresent;
} DXGK_SHAREDPOWER_REGISTER_REQUEST, *PDXGK_SHAREDPOWER_REGISTER_REQUEST;

NTSTATUS
DxgkSharedPowerValidateRegister(
    _In_ const DXGK_SHAREDPOWER_REGISTER_REQUEST *Request);

#endif /* _DXGK_SHAREDPOWER_CORE_H_ */
