#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exports of the mock D3D10/10.1 DDI software adapter DLL
# COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
#

@ cdecl MockUmdGetState()
@ stdcall OpenAdapter10(ptr)
@ stdcall OpenAdapter10_2(ptr)
@ stdcall D3DKMTAcquireKeyedMutex(ptr) MockKmtAcquireKeyedMutex
@ stdcall D3DKMTCloseAdapter(ptr) MockKmtCloseAdapter
@ stdcall D3DKMTConfigureSharedResource(ptr) MockKmtConfigureSharedResource
@ stdcall D3DKMTCreateAllocation(ptr) MockKmtCreateAllocation
@ stdcall D3DKMTCreateAllocation2(ptr) MockKmtCreateAllocation2
@ stdcall D3DKMTCreateContext(ptr) MockKmtCreateContext
@ stdcall D3DKMTCreateDevice(ptr) MockKmtCreateDevice
@ stdcall D3DKMTCreateKeyedMutex(ptr) MockKmtCreateKeyedMutex
@ stdcall D3DKMTCreateSynchronizationObject(ptr) MockKmtCreateSynchronizationObject
@ stdcall D3DKMTCreateSynchronizationObject2(ptr) MockKmtCreateSynchronizationObject2
@ stdcall D3DKMTDestroyAllocation(ptr) MockKmtDestroyAllocation
@ stdcall D3DKMTDestroyContext(ptr) MockKmtDestroyContext
@ stdcall D3DKMTDestroyDevice(ptr) MockKmtDestroyDevice
@ stdcall D3DKMTDestroyKeyedMutex(ptr) MockKmtDestroyKeyedMutex
@ stdcall D3DKMTDestroySynchronizationObject(ptr) MockKmtDestroySynchronizationObject
@ stdcall D3DKMTEscape(ptr) MockKmtEscape
@ stdcall D3DKMTGetContextSchedulingPriority(ptr) MockKmtGetContextSchedulingPriority
@ stdcall D3DKMTGetDeviceState(ptr) MockKmtGetDeviceState
@ stdcall D3DKMTGetDisplayModeList(ptr) MockKmtGetDisplayModeList
@ stdcall D3DKMTGetMultisampleMethodList(ptr) MockKmtGetMultisampleMethodList
@ stdcall D3DKMTGetRuntimeData(ptr) MockKmtGetRuntimeData
@ stdcall D3DKMTGetSharedPrimaryHandle(ptr) MockKmtGetSharedPrimaryHandle
@ stdcall D3DKMTLock(ptr) MockKmtLock
@ stdcall D3DKMTOpenAdapterFromDeviceName(ptr) MockKmtOpenAdapterFromDeviceName
@ stdcall D3DKMTOpenAdapterFromGdiDisplayName(ptr) MockKmtOpenAdapterFromGdiDisplayName
@ stdcall D3DKMTOpenAdapterFromHdc(ptr) MockKmtOpenAdapterFromHdc
@ stdcall D3DKMTOpenKeyedMutex(ptr) MockKmtOpenKeyedMutex
@ stdcall D3DKMTOpenResource(ptr) MockKmtOpenResource
@ stdcall D3DKMTOpenResource2(ptr) MockKmtOpenResource2
@ stdcall D3DKMTOpenSynchronizationObject(ptr) MockKmtOpenSynchronizationObject
@ stdcall D3DKMTPresent(ptr) MockKmtPresent
@ stdcall D3DKMTQueryAdapterInfo(ptr) MockKmtQueryAdapterInfo
@ stdcall D3DKMTQueryAllocationResidency(ptr) MockKmtQueryAllocationResidency
@ stdcall D3DKMTQueryResourceInfo(ptr) MockKmtQueryResourceInfo
@ stdcall D3DKMTReleaseKeyedMutex(ptr) MockKmtReleaseKeyedMutex
@ stdcall D3DKMTRender(ptr) MockKmtRender
@ stdcall D3DKMTSetAllocationPriority(ptr) MockKmtSetAllocationPriority
@ stdcall D3DKMTSetContextSchedulingPriority(ptr) MockKmtSetContextSchedulingPriority
@ stdcall D3DKMTSetDisplayMode(ptr) MockKmtSetDisplayMode
@ stdcall D3DKMTSetDisplayPrivateDriverFormat(ptr) MockKmtSetDisplayPrivateDriverFormat
@ stdcall D3DKMTSetGammaRamp(ptr) MockKmtSetGammaRamp
@ stdcall D3DKMTSetVidPnSourceOwner(ptr) MockKmtSetVidPnSourceOwner
@ stdcall D3DKMTSignalSynchronizationObject(ptr) MockKmtSignalSynchronizationObject
@ stdcall D3DKMTSignalSynchronizationObject2(ptr) MockKmtSignalSynchronizationObject2
@ stdcall D3DKMTUnlock(ptr) MockKmtUnlock
@ stdcall D3DKMTWaitForSynchronizationObject(ptr) MockKmtWaitForSynchronizationObject
@ stdcall D3DKMTWaitForSynchronizationObject2(ptr) MockKmtWaitForSynchronizationObject2
@ stdcall D3DKMTWaitForVerticalBlankEvent(ptr) MockKmtWaitForVerticalBlankEvent
