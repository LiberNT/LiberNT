@ stdcall D3D10CoreCreateDevice(ptr ptr long long ptr)
@ stdcall D3D10CoreGetSupportedVersions(ptr ptr)
@ stdcall -ret64 D3D10CoreGetVersion()
@ stdcall D3D10CoreRegisterLayers()
@ stdcall -private D3DKMTCloseAdapter(ptr) d3d11.D3DKMTCloseAdapter
@ stdcall -private D3DKMTCreateAllocation(ptr) d3d11.D3DKMTCreateAllocation
@ stdcall -private D3DKMTCreateContext(ptr) d3d11.D3DKMTCreateContext
@ stdcall -private D3DKMTCreateDevice(ptr) d3d11.D3DKMTCreateDevice
@ stdcall -private D3DKMTCreateSynchronizationObject(ptr) d3d11.D3DKMTCreateSynchronizationObject
@ stdcall -private D3DKMTDestroyAllocation(ptr) d3d11.D3DKMTDestroyAllocation
@ stdcall -private D3DKMTDestroyContext(ptr) d3d11.D3DKMTDestroyContext
@ stdcall -private D3DKMTDestroyDevice(ptr) d3d11.D3DKMTDestroyDevice
@ stdcall -private D3DKMTDestroySynchronizationObject(ptr) d3d11.D3DKMTDestroySynchronizationObject
@ stdcall -private D3DKMTEscape(ptr) d3d11.D3DKMTEscape
@ stdcall -private D3DKMTGetContextSchedulingPriority(ptr) d3d11.D3DKMTGetContextSchedulingPriority
@ stdcall -private D3DKMTGetDeviceState(ptr) d3d11.D3DKMTGetDeviceState
@ stdcall -private D3DKMTGetDisplayModeList(ptr) d3d11.D3DKMTGetDisplayModeList
@ stdcall -private D3DKMTGetMultisampleMethodList(ptr) d3d11.D3DKMTGetMultisampleMethodList
@ stdcall -private D3DKMTGetRuntimeData(ptr) d3d11.D3DKMTGetRuntimeData
@ stdcall -private D3DKMTGetSharedPrimaryHandle(ptr) d3d11.D3DKMTGetSharedPrimaryHandle
@ stdcall -private D3DKMTLock(ptr) d3d11.D3DKMTLock
@ stdcall -private D3DKMTOpenAdapterFromHdc(ptr) d3d11.D3DKMTOpenAdapterFromHdc
@ stdcall -private D3DKMTOpenResource(ptr) d3d11.D3DKMTOpenResource
@ stdcall -private D3DKMTPresent(ptr) d3d11.D3DKMTPresent
@ stdcall -private D3DKMTQueryAdapterInfo(ptr) d3d11.D3DKMTQueryAdapterInfo
@ stdcall -private D3DKMTQueryAllocationResidency(ptr) d3d11.D3DKMTQueryAllocationResidency
@ stdcall -private D3DKMTQueryResourceInfo(ptr) d3d11.D3DKMTQueryResourceInfo
@ stdcall -private D3DKMTRender(ptr) d3d11.D3DKMTRender
@ stdcall -private D3DKMTSetAllocationPriority(ptr) d3d11.D3DKMTSetAllocationPriority
@ stdcall -private D3DKMTSetContextSchedulingPriority(ptr) d3d11.D3DKMTSetContextSchedulingPriority
@ stdcall -private D3DKMTSetDisplayMode(ptr) d3d11.D3DKMTSetDisplayMode
@ stdcall -private D3DKMTSetDisplayPrivateDriverFormat(ptr) d3d11.D3DKMTSetDisplayPrivateDriverFormat
@ stdcall -private D3DKMTSetGammaRamp(ptr) d3d11.D3DKMTSetGammaRamp
@ stdcall -private D3DKMTSetVidPnSourceOwner(ptr) d3d11.D3DKMTSetVidPnSourceOwner
@ stdcall -private D3DKMTSignalSynchronizationObject(ptr) d3d11.D3DKMTSignalSynchronizationObject
@ stdcall -private D3DKMTUnlock(ptr) d3d11.D3DKMTUnlock
@ stdcall -private D3DKMTWaitForSynchronizationObject(ptr) d3d11.D3DKMTWaitForSynchronizationObject
@ stdcall -private D3DKMTWaitForVerticalBlankEvent(ptr) d3d11.D3DKMTWaitForVerticalBlankEvent
@ stub OpenAdapter10
@ stub OpenAdapter10_2
@ stdcall RosD3D10CoreCreateDevice(ptr long long ptr)
