@ stdcall CreateDirect3D11DeviceFromDXGIDevice(ptr ptr)
@ stdcall CreateDirect3D11SurfaceFromDXGISurface(ptr ptr)
@ stdcall D3D11CoreCreateDevice(ptr ptr long ptr long ptr)
@ stub D3D11CoreCreateLayeredDevice
@ stub D3D11CoreGetLayeredDeviceSize
@ stdcall D3D11CoreRegisterLayers()
@ stdcall D3D11CreateDevice(ptr long ptr long ptr long long ptr ptr ptr)
@ stdcall D3D11CreateDeviceAndSwapChain(ptr long ptr long ptr long long ptr ptr ptr ptr ptr)
@ stdcall D3D11On12CreateDevice(ptr long ptr long ptr long long ptr ptr ptr)
@ stdcall -private D3DKMTCloseAdapter(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTCreateAllocation(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTCreateContext(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTCreateDevice(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTCreateSynchronizationObject(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTDestroyAllocation(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTDestroyContext(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTDestroyDevice(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTDestroySynchronizationObject(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTEscape(ptr) d3d11_kmt_escape
@ stdcall -private D3DKMTGetContextSchedulingPriority(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTGetDeviceState(ptr) d3d11_kmt_get_device_state
@ stdcall -private D3DKMTGetDisplayModeList(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTGetMultisampleMethodList(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTGetRuntimeData(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTGetSharedPrimaryHandle(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTLock(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTOpenAdapterFromHdc(ptr) d3d11_kmt_open_adapter_from_hdc
@ stdcall -private D3DKMTOpenResource(ptr) d3d11_kmt_invalid
@ stdcall -private D3DKMTPresent(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTQueryAdapterInfo(ptr) d3d11_kmt_query_adapter_info
@ stdcall -private D3DKMTQueryAllocationResidency(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTQueryResourceInfo(ptr) d3d11_kmt_invalid
@ stdcall -private D3DKMTRender(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetAllocationPriority(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetContextSchedulingPriority(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetDisplayMode(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetDisplayPrivateDriverFormat(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetGammaRamp(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSetVidPnSourceOwner(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTSignalSynchronizationObject(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTUnlock(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTWaitForSynchronizationObject(ptr) d3d11_kmt_inert
@ stdcall -private D3DKMTWaitForVerticalBlankEvent(ptr) d3d11_kmt_inert
@ stub OpenAdapter10
@ stub OpenAdapter10_2
@ stdcall -private RosD3D11CreateDeviceForAdapterLuid(ptr long ptr)
@ stdcall -private RosD3D11CreateD3D10Device(ptr long long ptr)
@ stdcall -private RosD3D11CreateCompositionDevice(ptr ptr)
