@ stdcall CreateDirect3D11DeviceFromDXGIDevice(ptr ptr)
@ stdcall CreateDirect3D11SurfaceFromDXGISurface(ptr ptr)
@ stdcall D3D11CoreCreateDevice(ptr ptr long ptr long ptr)
@ stub D3D11CoreCreateLayeredDevice
@ stub D3D11CoreGetLayeredDeviceSize
@ stdcall D3D11CoreRegisterLayers()
@ stdcall D3D11CreateDevice(ptr long ptr long ptr long long ptr ptr ptr)
@ stdcall D3D11CreateDeviceAndSwapChain(ptr long ptr long ptr long long ptr ptr ptr ptr ptr)
@ stdcall D3D11On12CreateDevice(ptr long ptr long ptr long long ptr ptr ptr)
@ stdcall D3DKMTCheckVidPnExclusiveOwnership(ptr) gdi32.D3DKMTCheckVidPnExclusiveOwnership
@ stdcall D3DKMTCloseAdapter(ptr) gdi32.D3DKMTCloseAdapter
@ stdcall D3DKMTCreateAllocation(ptr) gdi32.D3DKMTCreateAllocation
@ stdcall D3DKMTCreateContext(ptr) gdi32.D3DKMTCreateContext
@ stdcall D3DKMTCreateDevice(ptr) gdi32.D3DKMTCreateDevice
@ stdcall D3DKMTCreateSynchronizationObject(ptr) gdi32.D3DKMTCreateSynchronizationObject
@ stdcall D3DKMTDestroyAllocation(ptr) gdi32.D3DKMTDestroyAllocation
@ stdcall D3DKMTDestroyContext(ptr) gdi32.D3DKMTDestroyContext
@ stdcall D3DKMTDestroyDevice(ptr) gdi32.D3DKMTDestroyDevice
@ stdcall D3DKMTDestroySynchronizationObject(ptr) gdi32.D3DKMTDestroySynchronizationObject
@ stdcall D3DKMTEscape(ptr) gdi32.D3DKMTEscape
@ stdcall D3DKMTGetContextSchedulingPriority(ptr) gdi32.D3DKMTGetContextSchedulingPriority
@ stdcall D3DKMTGetDeviceState(ptr) gdi32.D3DKMTGetDeviceState
@ stdcall D3DKMTGetDisplayModeList(ptr) gdi32.D3DKMTGetDisplayModeList
@ stdcall D3DKMTGetMultisampleMethodList(ptr) gdi32.D3DKMTGetMultisampleMethodList
@ stdcall D3DKMTGetRuntimeData(ptr) gdi32.D3DKMTGetRuntimeData
@ stdcall D3DKMTGetSharedPrimaryHandle(ptr) gdi32.D3DKMTGetSharedPrimaryHandle
@ stdcall D3DKMTLock(ptr) gdi32.D3DKMTLock
@ stdcall D3DKMTOpenAdapterFromGdiDisplayName(ptr) gdi32.D3DKMTOpenAdapterFromGdiDisplayName
@ stdcall D3DKMTOpenAdapterFromHdc(ptr) gdi32.D3DKMTOpenAdapterFromHdc
@ stdcall D3DKMTOpenResource(ptr) gdi32.D3DKMTOpenResource
@ stdcall D3DKMTPresent(ptr) gdi32.D3DKMTPresent
@ stdcall D3DKMTQueryAdapterInfo(ptr) gdi32.D3DKMTQueryAdapterInfo
@ stdcall D3DKMTQueryAllocationResidency(ptr) gdi32.D3DKMTQueryAllocationResidency
@ stdcall D3DKMTQueryResourceInfo(ptr) gdi32.D3DKMTQueryResourceInfo
@ stdcall D3DKMTRender(ptr) gdi32.D3DKMTRender
@ stdcall D3DKMTSetAllocationPriority(ptr) gdi32.D3DKMTSetAllocationPriority
@ stdcall D3DKMTSetContextSchedulingPriority(ptr) gdi32.D3DKMTSetContextSchedulingPriority
@ stdcall D3DKMTSetDisplayMode(ptr) gdi32.D3DKMTSetDisplayMode
@ stdcall D3DKMTSetDisplayPrivateDriverFormat(ptr) gdi32.D3DKMTSetDisplayPrivateDriverFormat
@ stdcall D3DKMTSetGammaRamp(ptr) gdi32.D3DKMTSetGammaRamp
@ stdcall D3DKMTSetVidPnSourceOwner(ptr) gdi32.D3DKMTSetVidPnSourceOwner
@ stdcall D3DKMTSignalSynchronizationObject(ptr) gdi32.D3DKMTSignalSynchronizationObject
@ stdcall D3DKMTUnlock(ptr) gdi32.D3DKMTUnlock
@ stdcall D3DKMTWaitForSynchronizationObject(ptr) gdi32.D3DKMTWaitForSynchronizationObject
@ stdcall D3DKMTWaitForVerticalBlankEvent(ptr) gdi32.D3DKMTWaitForVerticalBlankEvent
@ stub OpenAdapter10
@ stub OpenAdapter10_2
@ stdcall -private RosD3D11CreateDeviceForAdapterLuid(ptr long ptr)
@ stdcall -private RosD3D11CreateD3D10Device(ptr long long ptr)
