/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyed mutex objects (D3DKMTCreate/Open/Acquire/Release/DestroyKeyedMutex)
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

NTSTATUS DxgkKeyedMutexInitialize(VOID);
VOID DxgkKeyedMutexUninitialize(VOID);

NTSTATUS DxgkCreateKeyedMutex(_Inout_ D3DKMT_CREATEKEYEDMUTEX *pData);
NTSTATUS DxgkCreateKeyedMutex2(_Inout_ D3DKMT_CREATEKEYEDMUTEX2 *pData, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS DxgkOpenKeyedMutex(_Inout_ D3DKMT_OPENKEYEDMUTEX *pData);
NTSTATUS DxgkOpenKeyedMutex2(_Inout_ D3DKMT_OPENKEYEDMUTEX2 *pData, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS DxgkDestroyKeyedMutex(_In_ CONST D3DKMT_DESTROYKEYEDMUTEX *pData);
NTSTATUS DxgkAcquireKeyedMutex(_Inout_ D3DKMT_ACQUIREKEYEDMUTEX *pData);
NTSTATUS DxgkAcquireKeyedMutex2(_Inout_ D3DKMT_ACQUIREKEYEDMUTEX2 *pData, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS DxgkReleaseKeyedMutex(_Inout_ D3DKMT_RELEASEKEYEDMUTEX *pData);
NTSTATUS DxgkReleaseKeyedMutex2(_Inout_ D3DKMT_RELEASEKEYEDMUTEX2 *pData, _In_ KPROCESSOR_MODE AccessMode);

typedef struct _DXGKRNL_KEYED_MUTEX *PDXGKRNL_KEYED_MUTEX;

NTSTATUS DxgkKeyedMutexReferenceNtShared(_In_ D3DKMT_HANDLE Handle, _Out_ PDXGKRNL_KEYED_MUTEX *OutMutex);
VOID DxgkKeyedMutexDereference(_In_ PDXGKRNL_KEYED_MUTEX Mutex);
NTSTATUS DxgkKeyedMutexOpenNtShared(_In_ PDXGKRNL_KEYED_MUTEX Mutex, _In_opt_ PVOID UserPrivateData, _In_ ULONG PrivateDataSize,
                                    _In_ KPROCESSOR_MODE AccessMode, _Out_ D3DKMT_HANDLE *OutHandle);

VOID DxgkKeyedMutexProcessCleanup(_In_ PEPROCESS Process);
