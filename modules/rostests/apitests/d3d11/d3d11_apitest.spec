#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the test program when it is used as a software adapter
# COPYRIGHT:   Copyright 2026 LiberNT
#

@ stdcall OpenAdapter10_2(ptr)
@ stdcall D3DKMTCloseAdapter(ptr) MockKmtCloseAdapter
@ stdcall D3DKMTCreateAllocation(ptr) MockKmtCreateAllocation
@ stdcall D3DKMTCreateAllocation2(ptr) MockKmtCreateAllocation2
@ stdcall D3DKMTCreateContext(ptr) MockKmtCreateContext
@ stdcall D3DKMTCreateDevice(ptr) MockKmtCreateDevice
@ stdcall D3DKMTCreateSynchronizationObject(ptr) MockKmtCreateSynchronizationObject
@ stdcall D3DKMTDestroyAllocation(ptr) MockKmtDestroyAllocation
@ stdcall D3DKMTDestroyContext(ptr) MockKmtDestroyContext
@ stdcall D3DKMTDestroyDevice(ptr) MockKmtDestroyDevice
@ stdcall D3DKMTDestroySynchronizationObject(ptr) MockKmtDestroySynchronizationObject
@ stdcall D3DKMTEscape(ptr) MockKmtEscape
@ stdcall D3DKMTGetContextSchedulingPriority(ptr) MockKmtGetContextSchedulingPriority
@ stdcall D3DKMTGetDeviceSchedulingPriority(ptr) MockKmtGetDeviceSchedulingPriority
@ stdcall D3DKMTGetDeviceState(ptr) MockKmtGetDeviceState
@ stdcall D3DKMTGetDisplayModeList(ptr) MockKmtGetDisplayModeList
@ stdcall D3DKMTGetMultisampleMethodList(ptr) MockKmtGetMultisampleMethodList
@ stdcall D3DKMTGetRuntimeData(ptr) MockKmtGetRuntimeData
@ stdcall D3DKMTGetSharedPrimaryHandle(ptr) MockKmtGetSharedPrimaryHandle
@ stdcall D3DKMTLock(ptr) MockKmtLock
@ stdcall D3DKMTOpenAdapterFromDeviceName(ptr) MockKmtOpenAdapterFromDeviceName
@ stdcall D3DKMTOpenAdapterFromGdiDisplayName(ptr) MockKmtOpenAdapterFromGdiDisplayName
@ stdcall D3DKMTOpenResource(ptr) MockKmtOpenResource
@ stdcall D3DKMTOpenResource2(ptr) MockKmtOpenResource2
@ stdcall D3DKMTPresent(ptr) MockKmtPresent
@ stdcall D3DKMTQueryAdapterInfo(ptr) MockKmtQueryAdapterInfo
@ stdcall D3DKMTQueryAllocationResidency(ptr) MockKmtQueryAllocationResidency
@ stdcall D3DKMTQueryResourceInfo(ptr) MockKmtQueryResourceInfo
@ stdcall D3DKMTRender(ptr) MockKmtRender
@ stdcall D3DKMTSetAllocationPriority(ptr) MockKmtSetAllocationPriority
@ stdcall D3DKMTSetContextSchedulingPriority(ptr) MockKmtSetContextSchedulingPriority
@ stdcall D3DKMTSetDeviceSchedulingPriority(ptr) MockKmtSetDeviceSchedulingPriority
@ stdcall D3DKMTSetDisplayMode(ptr) MockKmtSetDisplayMode
@ stdcall D3DKMTSetDisplayPrivateDriverFormat(ptr) MockKmtSetDisplayPrivateDriverFormat
@ stdcall D3DKMTSetGammaRamp(ptr) MockKmtSetGammaRamp
@ stdcall D3DKMTSetVidPnSourceOwner(ptr) MockKmtSetVidPnSourceOwner
@ stdcall D3DKMTSignalSynchronizationObject(ptr) MockKmtSignalSynchronizationObject
@ stdcall D3DKMTUnlock(ptr) MockKmtUnlock
@ stdcall D3DKMTWaitForSynchronizationObject(ptr) MockKmtWaitForSynchronizationObject
@ stdcall D3DKMTWaitForVerticalBlankEvent(ptr) MockKmtWaitForVerticalBlankEvent
