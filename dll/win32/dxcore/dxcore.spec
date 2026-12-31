1 stdcall -noname -private DxcD3DKMTCreateAllocation(ptr)
2 stdcall -noname -private D3DKMTCreateAllocation2(ptr) win32u.NtGdiDdDDICreateAllocation
3 stdcall -noname -private D3DKMTQueryResourceInfo(ptr) win32u.NtGdiDdDDIQueryResourceInfo
4 stdcall -noname -private D3DKMTQueryResourceInfoFromNtHandle(ptr) win32u.NtGdiDdDDIQueryResourceInfoFromNtHandle
5 stdcall -noname -private D3DKMTShareObjects(long ptr ptr long ptr) win32u.NtGdiDdDDIShareObjects
6 stdcall -noname -private D3DKMTOpenNtHandleFromName(ptr) win32u.NtGdiDdDDIOpenNtHandleFromName
7 stdcall -noname -private D3DKMTOpenResourceFromNtHandle(ptr) win32u.NtGdiDdDDIOpenResourceFromNtHandle
8 stdcall -noname -private D3DKMTOpenSyncObjectFromNtHandle(ptr) win32u.NtGdiDdDDIOpenSyncObjectFromNtHandle
9 stdcall -noname -private DxcD3DKMTOpenResource(ptr)
10 stdcall -noname -private D3DKMTOpenResource2(ptr) win32u.NtGdiDdDDIOpenResource
11 stdcall -noname -private D3DKMTDestroyAllocation(ptr) win32u.NtGdiDdDDIDestroyAllocation
12 stdcall -noname -private D3DKMTSetAllocationPriority(ptr) win32u.NtGdiDdDDISetAllocationPriority
13 stdcall -noname -private D3DKMTQueryAllocationResidency(ptr) win32u.NtGdiDdDDIQueryAllocationResidency
14 stdcall -noname -private D3DKMTCreateDevice(ptr) win32u.NtGdiDdDDICreateDevice
15 stdcall -noname -private D3DKMTDestroyDevice(ptr) win32u.NtGdiDdDDIDestroyDevice
16 stdcall -noname -private D3DKMTCreateContext(ptr) win32u.NtGdiDdDDICreateContext
17 stdcall -noname -private D3DKMTDestroyContext(ptr) win32u.NtGdiDdDDIDestroyContext
18 stdcall -noname -private DxcD3DKMTCreateSynchronizationObject(ptr)
19 stdcall -noname -private D3DKMTCreateSynchronizationObject2(ptr) win32u.NtGdiDdDDICreateSynchronizationObject
20 stdcall -noname -private D3DKMTOpenSynchronizationObject(ptr) win32u.NtGdiDdDDIOpenSynchronizationObject
21 stdcall -noname -private D3DKMTDestroySynchronizationObject(ptr) win32u.NtGdiDdDDIDestroySynchronizationObject
22 stdcall -noname -private DxcD3DKMTWaitForSynchronizationObject(ptr)
23 stdcall -noname -private D3DKMTWaitForSynchronizationObject2(ptr) win32u.NtGdiDdDDIWaitForSynchronizationObject
24 stdcall -noname -private DxcD3DKMTSignalSynchronizationObject(ptr)
25 stdcall -noname -private D3DKMTSignalSynchronizationObject2(ptr) win32u.NtGdiDdDDISignalSynchronizationObject
26 stdcall -noname -private D3DKMTLock(ptr) win32u.NtGdiDdDDILock
27 stdcall -noname -private D3DKMTUnlock(ptr) win32u.NtGdiDdDDIUnlock
28 stdcall -noname -private D3DKMTGetDisplayModeList(ptr) win32u.NtGdiDdDDIGetDisplayModeList
29 stdcall -noname -private D3DKMTSetDisplayMode(ptr) win32u.NtGdiDdDDISetDisplayMode
30 stdcall -noname -private D3DKMTGetMultisampleMethodList(ptr) win32u.NtGdiDdDDIGetMultisampleMethodList
31 stdcall -noname -private D3DKMTPresent(ptr) win32u.NtGdiDdDDIPresent
32 stdcall -noname -private D3DKMTRender(ptr) win32u.NtGdiDdDDIRender
33 stdcall -noname -private D3DKMTGetRuntimeData(ptr) win32u.NtGdiDdDDIGetRuntimeData
34 stdcall -noname -private D3DKMTQueryAdapterInfo(ptr) win32u.NtGdiDdDDIQueryAdapterInfo
35 stdcall -noname -private D3DKMTOpenAdapterFromDeviceName(ptr) win32u.NtGdiDdDDIOpenAdapterFromDeviceName
36 stdcall -noname -private D3DKMTCloseAdapter(ptr) win32u.NtGdiDdDDICloseAdapter
37 stdcall -noname -private D3DKMTGetSharedPrimaryHandle(ptr) win32u.NtGdiDdDDIGetSharedPrimaryHandle
38 stdcall -noname -private D3DKMTEscape(ptr) win32u.NtGdiDdDDIEscape
39 stdcall -noname -private D3DKMTQueryStatistics(ptr) win32u.NtGdiDdDDIQueryStatistics
40 stdcall -noname -private DxcD3DKMTSetVidPnSourceOwner(ptr)
41 stdcall -noname -private D3DKMTGetPresentHistory(ptr) win32u.NtGdiDdDDIGetPresentHistory
42 stdcall -noname -private D3DKMTGetPresentQueueEvent(long ptr) win32u.NtGdiDdDDIGetPresentQueueEvent
43 stdcall -noname -private D3DKMTCreateOverlay(ptr) win32u.NtGdiDdDDICreateOverlay
44 stdcall -noname -private D3DKMTUpdateOverlay(ptr) win32u.NtGdiDdDDIUpdateOverlay
45 stdcall -noname -private D3DKMTFlipOverlay(ptr) win32u.NtGdiDdDDIFlipOverlay
46 stdcall -noname -private D3DKMTDestroyOverlay(ptr) win32u.NtGdiDdDDIDestroyOverlay
47 stdcall -noname -private D3DKMTWaitForVerticalBlankEvent(ptr) win32u.NtGdiDdDDIWaitForVerticalBlankEvent
48 stdcall -noname -private D3DKMTSetGammaRamp(ptr) win32u.NtGdiDdDDISetGammaRamp
49 stdcall -noname -private D3DKMTGetDeviceState(ptr) win32u.NtGdiDdDDIGetDeviceState
50 stdcall -noname -private D3DKMTGetContextInProcessSchedulingPriority(ptr) win32u.NtGdiDdDDIGetContextInProcessSchedulingPriority
51 stdcall -noname -private D3DKMTSetContextSchedulingPriority(ptr) win32u.NtGdiDdDDISetContextSchedulingPriority
52 stdcall -noname -private D3DKMTGetContextSchedulingPriority(ptr) win32u.NtGdiDdDDIGetContextSchedulingPriority
53 stdcall -noname -private D3DKMTSetProcessSchedulingPriorityClass(ptr long) win32u.NtGdiDdDDISetProcessSchedulingPriorityClass
54 stdcall -noname -private D3DKMTGetProcessSchedulingPriorityClass(ptr ptr) win32u.NtGdiDdDDIGetProcessSchedulingPriorityClass
55 stdcall -noname -private D3DKMTReleaseProcessVidPnSourceOwners(ptr) win32u.NtGdiDdDDIReleaseProcessVidPnSourceOwners
56 stdcall -noname -private D3DKMTGetScanLine(ptr) win32u.NtGdiDdDDIGetScanLine
57 stdcall -noname -private D3DKMTSetQueuedLimit(ptr) win32u.NtGdiDdDDISetQueuedLimit
58 stdcall -noname -private D3DKMTPollDisplayChildren(ptr) win32u.NtGdiDdDDIPollDisplayChildren
59 stdcall -noname -private D3DKMTInvalidateActiveVidPn(ptr) win32u.NtGdiDdDDIInvalidateActiveVidPn
60 stdcall -noname -private D3DKMTCheckOcclusion(ptr) win32u.NtGdiDdDDICheckOcclusion
61 stdcall -noname -private D3DKMTWaitForIdle(ptr) win32u.NtGdiDdDDIWaitForIdle
62 stdcall -noname -private D3DKMTCheckMonitorPowerState(ptr) win32u.NtGdiDdDDICheckMonitorPowerState
63 stdcall -noname -private D3DKMTCheckExclusiveOwnership() win32u.NtGdiDdDDICheckExclusiveOwnership
64 stdcall -noname -private D3DKMTCheckVidPnExclusiveOwnership(ptr) win32u.NtGdiDdDDICheckVidPnExclusiveOwnership
65 stdcall -noname -private DxcD3DKMTSetDisplayPrivateDriverFormat(ptr)
66 stdcall -noname -private D3DKMTSharedPrimaryLockNotification(ptr) win32u.NtGdiDdDDISharedPrimaryLockNotification
67 stdcall -noname -private D3DKMTSharedPrimaryUnLockNotification(ptr) win32u.NtGdiDdDDISharedPrimaryUnLockNotification
68 stdcall -noname -private D3DKMTCreateKeyedMutex(ptr) win32u.NtGdiDdDDICreateKeyedMutex
69 stdcall -noname -private D3DKMTCreateKeyedMutex2(ptr) win32u.NtGdiDdDDICreateKeyedMutex2
70 stdcall -noname -private D3DKMTOpenKeyedMutex(ptr) win32u.NtGdiDdDDIOpenKeyedMutex
71 stdcall -noname -private D3DKMTOpenKeyedMutex2(ptr) win32u.NtGdiDdDDIOpenKeyedMutex2
72 stdcall -noname -private D3DKMTDestroyKeyedMutex(ptr) win32u.NtGdiDdDDIDestroyKeyedMutex
73 stdcall -noname -private D3DKMTAcquireKeyedMutex(ptr) win32u.NtGdiDdDDIAcquireKeyedMutex
74 stdcall -noname -private D3DKMTAcquireKeyedMutex2(ptr) win32u.NtGdiDdDDIAcquireKeyedMutex2
75 stdcall -noname -private D3DKMTReleaseKeyedMutex(ptr) win32u.NtGdiDdDDIReleaseKeyedMutex
76 stdcall -noname -private D3DKMTReleaseKeyedMutex2(ptr) win32u.NtGdiDdDDIReleaseKeyedMutex2
77 stdcall -noname -private D3DKMTConfigureSharedResource(ptr) win32u.NtGdiDdDDIConfigureSharedResource
78 stdcall -noname -private D3DKMTGetOverlayState(ptr) win32u.NtGdiDdDDIGetOverlayState
79 stdcall -noname -private D3DKMTCheckSharedResourceAccess(ptr) win32u.NtGdiDdDDICheckSharedResourceAccess
80 stdcall -noname -private D3DKMTOfferAllocations(ptr) win32u.NtGdiDdDDIOfferAllocations
81 stdcall -noname -private D3DKMTReclaimAllocations(ptr) win32u.NtGdiDdDDIReclaimAllocations
82 stdcall -noname -private D3DKMTCreateOutputDupl(ptr) win32u.NtGdiDdDDICreateOutputDupl
83 stdcall -noname -private D3DKMTDestroyOutputDupl(ptr) win32u.NtGdiDdDDIDestroyOutputDupl
84 stdcall -noname -private D3DKMTOutputDuplGetFrameInfo(ptr) win32u.NtGdiDdDDIOutputDuplGetFrameInfo
85 stdcall -noname -private D3DKMTOutputDuplGetMetaData(ptr) win32u.NtGdiDdDDIOutputDuplGetMetaData
86 stdcall -noname -private D3DKMTOutputDuplGetPointerShapeData(ptr) win32u.NtGdiDdDDIOutputDuplGetPointerShapeData
87 stdcall -noname -private D3DKMTOutputDuplReleaseFrame(ptr) win32u.NtGdiDdDDIOutputDuplReleaseFrame
88 stdcall -noname -private D3DKMTOutputDuplPresent(ptr) win32u.NtGdiDdDDIOutputDuplPresent
89 stdcall -noname -private D3DKMTGetSharedResourceAdapterLuid(ptr) win32u.NtGdiDdDDIGetSharedResourceAdapterLuid
90 stdcall -noname -private D3DKMTSetStereoEnabled(ptr) win32u.NtGdiDdDDISetStereoEnabled
91 stdcall -noname -private D3DKMTGetCachedHybridQueryValue(ptr) win32u.NtGdiDdDDIGetCachedHybridQueryValue
92 stdcall -noname -private D3DKMTCacheHybridQueryValue(ptr) win32u.NtGdiDdDDICacheHybridQueryValue
93 stdcall -noname -private D3DKMTNetDispGetNextChunkInfo(ptr ptr ptr ptr ptr ptr ptr) win32u.NtGdiDdDDINetDispGetNextChunkInfo
94 stdcall -noname -private D3DKMTNetDispQueryMiracastDisplayDeviceSupport(ptr) win32u.NtGdiDdDDINetDispQueryMiracastDisplayDeviceSupport
95 stdcall -noname -private DxcD3DKMTNetDispStartMiracastDisplayDevice(ptr)
96 stdcall -noname -private DxcD3DKMTNetDispStartMiracastDisplayDevice2(ptr)
97 stdcall -noname -private D3DKMTNetDispStartMiracastDisplayDevice(ptr) win32u.NtGdiDdDDINetDispStartMiracastDisplayDevice
98 stdcall -noname -private D3DKMTNetDispStopMiracastDisplayDevice(ptr ptr) win32u.NtGdiDdDDINetDispStopMiracastDisplayDevice
99 stdcall -noname -private D3DKMTNetDispQueryMiracastDisplayDeviceStatus(ptr ptr) win32u.NtGdiDdDDINetDispQueryMiracastDisplayDeviceStatus
100 stdcall -noname -private D3DKMTDestroyAllocation2(ptr) win32u.NtGdiDdDDIDestroyAllocation2
101 stdcall -noname -private D3DKMTMakeResident(ptr) win32u.NtGdiDdDDIMakeResident
102 stdcall -noname -private D3DKMTEvict(ptr) win32u.NtGdiDdDDIEvict
103 stdcall -noname -private D3DKMTUpdateAllocationProperty(ptr) win32u.NtGdiDdDDIUpdateAllocationProperty
104 stdcall -noname -private D3DKMTWaitForSynchronizationObjectFromCpu(ptr) win32u.NtGdiDdDDIWaitForSynchronizationObjectFromCpu
105 stdcall -noname -private D3DKMTSignalSynchronizationObjectFromCpu(ptr) win32u.NtGdiDdDDISignalSynchronizationObjectFromCpu
106 stdcall -noname -private D3DKMTWaitForSynchronizationObjectFromGpu(ptr) win32u.NtGdiDdDDIWaitForSynchronizationObjectFromGpu
107 stdcall -noname -private D3DKMTSignalSynchronizationObjectFromGpu(ptr) win32u.NtGdiDdDDISignalSynchronizationObjectFromGpu
108 stdcall -noname -private D3DKMTSignalSynchronizationObjectFromGpu2(ptr) win32u.NtGdiDdDDISignalSynchronizationObjectFromGpu2
109 stdcall -noname -private D3DKMTCreatePagingQueue(ptr) win32u.NtGdiDdDDICreatePagingQueue
110 stdcall -noname -private D3DKMTDestroyPagingQueue(ptr) win32u.NtGdiDdDDIDestroyPagingQueue
111 stdcall -noname -private D3DKMTLock2(ptr) win32u.NtGdiDdDDILock2
112 stdcall -noname -private D3DKMTUnlock2(ptr) win32u.NtGdiDdDDIUnlock2
113 stdcall -noname -private D3DKMTInvalidateCache(ptr) win32u.NtGdiDdDDIInvalidateCache
114 stdcall -noname -private D3DKMTMapGpuVirtualAddress(ptr) win32u.NtGdiDdDDIMapGpuVirtualAddress
115 stdcall -noname -private D3DKMTReserveGpuVirtualAddress(ptr) win32u.NtGdiDdDDIReserveGpuVirtualAddress
116 stdcall -noname -private D3DKMTFreeGpuVirtualAddress(ptr) win32u.NtGdiDdDDIFreeGpuVirtualAddress
117 stdcall -noname -private D3DKMTUpdateGpuVirtualAddress(ptr) win32u.NtGdiDdDDIUpdateGpuVirtualAddress
118 stdcall -noname -private D3DKMTGetResourcePresentPrivateDriverData(ptr) win32u.NtGdiDdDDIGetResourcePresentPrivateDriverData
119 stdcall -noname -private D3DKMTCreateContextVirtual(ptr) win32u.NtGdiDdDDICreateContextVirtual
120 stdcall -noname -private D3DKMTSubmitCommand(ptr) win32u.NtGdiDdDDISubmitCommand
121 stdcall -noname -private D3DKMTReclaimAllocations2(ptr) win32u.NtGdiDdDDIReclaimAllocations2
122 stdcall -noname -private D3DKMTQueryVidPnExclusiveOwnership(ptr) win32u.NtGdiDdDDIQueryVidPnExclusiveOwnership
123 stdcall -noname -private D3DKMTAdjustFullscreenGamma(ptr) win32u.NtGdiDdDDIAdjustFullscreenGamma
124 stdcall -noname -private D3DKMTOpenAdapterFromLuid(ptr) win32u.NtGdiDdDDIOpenAdapterFromLuid
125 stdcall -noname -private D3DKMTSetVidPnSourceHwProtection(ptr) win32u.NtGdiDdDDISetVidPnSourceHwProtection
126 stdcall -noname -private D3DKMTMarkDeviceAsError(ptr) win32u.NtGdiDdDDIMarkDeviceAsError
127 stdcall -noname -private D3DKMTFlushHeapTransitions(ptr) win32u.NtGdiDdDDIFlushHeapTransitions
128 stdcall -noname -private D3DKMTSetHwProtectionTeardownRecovery(ptr) win32u.NtGdiDdDDISetHwProtectionTeardownRecovery
129 stdcall -noname -private D3DKMTOpenSyncObjectFromNtHandle2(ptr) win32u.NtGdiDdDDIOpenSyncObjectFromNtHandle2
130 stdcall -noname -private D3DKMTOpenSyncObjectNtHandleFromName(ptr) win32u.NtGdiDdDDIOpenSyncObjectNtHandleFromName
131 stdcall -noname -private D3DKMTQueryVideoMemoryInfo(ptr) win32u.NtGdiDdDDIQueryVideoMemoryInfo
132 stdcall -noname -private D3DKMTChangeVideoMemoryReservation(ptr) win32u.NtGdiDdDDIChangeVideoMemoryReservation
133 stdcall -noname -private DxcD3DKMTRegisterTrimNotification(ptr)
134 stdcall -noname -private DxcD3DKMTUnregisterTrimNotification(ptr)
135 stdcall -noname -private DxcD3DKMTPinDirectFlipResources(ptr)
136 stdcall -noname -private DxcD3DKMTUnpinDirectFlipResources(ptr)
137 stdcall -noname -private D3DKMTCheckMultiPlaneOverlaySupport(ptr) win32u.NtGdiDdDDICheckMultiPlaneOverlaySupport
138 stdcall -noname -private D3DKMTPresentMultiPlaneOverlay(ptr) win32u.NtGdiDdDDIPresentMultiPlaneOverlay
139 stdcall -noname -private D3DKMTCheckMultiPlaneOverlaySupport2(ptr) win32u.NtGdiDdDDICheckMultiPlaneOverlaySupport2
140 stdcall -noname -private D3DKMTPresentMultiPlaneOverlay2(ptr) win32u.NtGdiDdDDIPresentMultiPlaneOverlay2
141 stdcall -noname -private D3DKMTSetStablePowerState(ptr) win32u.NtGdiDdDDISetStablePowerState
142 stdcall -noname -private D3DKMTQueryClockCalibration(ptr) win32u.NtGdiDdDDIQueryClockCalibration
143 stdcall -noname -private D3DKMTEnumAdapters(ptr) win32u.NtGdiDdDDIEnumAdapters
144 stdcall -noname -private D3DKMTEnumAdapters2(ptr) win32u.NtGdiDdDDIEnumAdapters2
145 stdcall -noname -private D3DKMTQueryProcessOfferInfo(ptr) win32u.NtGdiDdDDIQueryProcessOfferInfo
146 stdcall -noname -private D3DKMTTrimProcessCommitment(ptr) win32u.NtGdiDdDDITrimProcessCommitment
147 stdcall -noname -private D3DKMTCheckMultiPlaneOverlaySupport3(ptr) win32u.NtGdiDdDDICheckMultiPlaneOverlaySupport3
148 stdcall -noname -private D3DKMTPresentMultiPlaneOverlay3(ptr) win32u.NtGdiDdDDIPresentMultiPlaneOverlay3
149 stdcall -noname -private D3DKMTCreateSwapChain(ptr) win32u.NtGdiDdDDICreateSwapChain
150 stdcall -noname -private D3DKMTOpenSwapChain(ptr) win32u.NtGdiDdDDIOpenSwapChain
151 stdcall -noname -private D3DKMTAcquireSwapChain(ptr) win32u.NtGdiDdDDIAcquireSwapChain
152 stdcall -noname -private D3DKMTReleaseSwapChain(ptr) win32u.NtGdiDdDDIReleaseSwapChain
153 stdcall -noname -private D3DKMTGetSetSwapChainMetadata(ptr) win32u.NtGdiDdDDIGetSetSwapChainMetadata
154 stdcall -noname -private D3DKMTAbandonSwapChain(ptr) win32u.NtGdiDdDDIAbandonSwapChain
155 stdcall -noname -private D3DKMTSetDodIndirectSwapchain(ptr) win32u.NtGdiDdDDISetDodIndirectSwapchain
156 stdcall -noname -private D3DKMTSetFSEBlock(ptr) win32u.NtGdiDdDDISetFSEBlock
157 stdcall -noname -private D3DKMTQueryFSEBlock(ptr) win32u.NtGdiDdDDIQueryFSEBlock
158 stdcall -noname -private D3DKMTCreateHwContext(ptr) win32u.NtGdiDdDDICreateHwContext
159 stdcall -noname -private D3DKMTDestroyHwContext(ptr) win32u.NtGdiDdDDIDestroyHwContext
160 stdcall -noname -private D3DKMTCreateHwQueue(ptr) win32u.NtGdiDdDDICreateHwQueue
161 stdcall -noname -private D3DKMTDestroyHwQueue(ptr) win32u.NtGdiDdDDIDestroyHwQueue
162 stdcall -noname -private D3DKMTSubmitCommandToHwQueue(ptr) win32u.NtGdiDdDDISubmitCommandToHwQueue
163 stdcall -noname -private D3DKMTSubmitWaitForSyncObjectsToHwQueue(ptr) win32u.NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue
164 stdcall -noname -private D3DKMTSubmitSignalSyncObjectsToHwQueue(ptr) win32u.NtGdiDdDDISubmitSignalSyncObjectsToHwQueue
165 stdcall -noname -private DxcD3DKMTSetVidPnSourceOwner1(ptr)
166 stdcall -noname -private D3DKMTWaitForVerticalBlankEvent2(ptr) win32u.NtGdiDdDDIWaitForVerticalBlankEvent2
167 stdcall -noname -private D3DKMTSetSyncRefreshCountWaitTarget(ptr) win32u.NtGdiDdDDISetSyncRefreshCountWaitTarget
168 stdcall -noname -private D3DKMTGetDWMVerticalBlankEvent(ptr) win32u.NtGdiDdDDIGetDWMVerticalBlankEvent
169 stdcall -noname -private D3DKMTGetAllocationPriority(ptr) win32u.NtGdiDdDDIGetAllocationPriority
170 stdcall -noname -private D3DKMTGetMultiPlaneOverlayCaps(ptr) win32u.NtGdiDdDDIGetMultiPlaneOverlayCaps
171 stdcall -noname -private D3DKMTGetPostCompositionCaps(ptr) win32u.NtGdiDdDDIGetPostCompositionCaps
172 stdcall -noname -private D3DKMTSetYieldPercentage(ptr) win32u.NtGdiDdDDISetYieldPercentage
173 stdcall -noname -private D3DKMTSetProcessSchedulingPriorityBand(ptr) win32u.NtGdiDdDDISetProcessSchedulingPriorityBand
174 stdcall -noname -private D3DKMTSetMemoryBudgetTarget(ptr) win32u.NtGdiDdDDISetMemoryBudgetTarget
175 stdcall -noname -private D3DKMTGetYieldPercentage(ptr) win32u.NtGdiDdDDIGetYieldPercentage
176 stdcall -noname -private D3DKMTGetProcessSchedulingPriorityBand(ptr) win32u.NtGdiDdDDIGetProcessSchedulingPriorityBand
177 stdcall -noname -private D3DKMTGetMemoryBudgetTarget(ptr) win32u.NtGdiDdDDIGetMemoryBudgetTarget
178 stdcall -noname -private D3DKMTDDisplayEnum(ptr) win32u.NtGdiDdDDIDDisplayEnum
179 stdcall -noname -private D3DKMTDispMgrCreate(ptr) win32u.NtGdiDdDDIDispMgrCreate
180 stdcall -noname -private D3DKMTDispMgrTargetOperation(ptr) win32u.NtGdiDdDDIDispMgrTargetOperation
181 stdcall -noname -private D3DKMTDispMgrSourceOperation(ptr) win32u.NtGdiDdDDIDispMgrSourceOperation
182 stdcall -noname -private D3DKMTSetVidPnSourceOwner2(ptr) win32u.NtGdiDdDDISetVidPnSourceOwner
183 stdcall -noname -private D3DKMTSetMonitorColorSpaceTransform(ptr) win32u.NtGdiDdDDISetMonitorColorSpaceTransform
184 stdcall -noname -private D3DKMTCreateProtectedSession(ptr) win32u.NtGdiDdDDICreateProtectedSession
185 stdcall -noname -private D3DKMTDestroyProtectedSession(ptr) win32u.NtGdiDdDDIDestroyProtectedSession
186 stdcall -noname -private D3DKMTQueryProtectedSessionStatus(ptr) win32u.NtGdiDdDDIQueryProtectedSessionStatus
187 stdcall -noname -private D3DKMTQueryProtectedSessionInfoFromNtHandle(ptr) win32u.NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle
188 stdcall -noname -private D3DKMTOpenProtectedSessionFromNtHandle(ptr) win32u.NtGdiDdDDIOpenProtectedSessionFromNtHandle
189 stdcall -noname -private D3DKMTCreateBundleObject(ptr) win32u.NtGdiDdDDICreateBundleObject
190 stdcall -noname -private D3DKMTExtractBundleObject(ptr) win32u.NtGdiDdDDIExtractBundleObject
191 stdcall -noname -private D3DKMTSetProcessDeviceRemovalSupport(ptr) win32u.NtGdiDdDDISetProcessDeviceRemovalSupport
192 stdcall -noname -private D3DKMTGetProcessDeviceRemovalSupport(ptr) win32u.NtGdiDdDDIGetProcessDeviceRemovalSupport
193 stdcall -noname -private D3DKMTPresentRedirected(ptr) win32u.NtGdiDdDDIPresentRedirected
194 stdcall -noname -private D3DKMTAddSurfaceToSwapChain(ptr) win32u.NtGdiDdDDIAddSurfaceToSwapChain
195 stdcall -noname -private D3DKMTRemoveSurfaceFromSwapChain(ptr) win32u.NtGdiDdDDIRemoveSurfaceFromSwapChain
196 stdcall -noname -private D3DKMTUnOrderedPresentSwapChain(ptr) win32u.NtGdiDdDDIUnOrderedPresentSwapChain
197 stdcall -noname -private D3DKMTOpenKeyedMutexFromNtHandle(ptr) win32u.NtGdiDdDDIOpenKeyedMutexFromNtHandle
198 stdcall -noname -private D3DKMTRegisterVailProcess(ptr) win32u.NtDxgkRegisterVailProcess
199 stdcall -noname -private D3DKMTVailConnect() win32u.NtDxgkVailConnect
200 stdcall -noname -private D3DKMTVailDisconnect() win32u.NtDxgkVailDisconnect
201 stdcall -noname -private D3DKMTVailPromoteCompositionSurface(ptr ptr) win32u.NtDxgkVailPromoteCompositionSurface
202 stdcall -noname -private D3DKMTSubmitPresentBltToHwQueue(ptr) win32u.NtDxgkSubmitPresentBltToHwQueue
203 stdcall -noname -private D3DKMTGetProcessList(ptr) win32u.NtDxgkGetProcessList
204 stdcall -noname -private D3DKMTOpenBundleObjectNtHandleFromName(ptr) win32u.NtGdiDdDDIOpenBundleObjectNtHandleFromName
205 stdcall -noname -private D3DKMTSetContextInProcessSchedulingPriority(ptr) win32u.NtGdiDdDDISetContextInProcessSchedulingPriority
206 stdcall -noname -private D3DKMTSubmitPresentToHwQueue(ptr) win32u.NtDxgkSubmitPresentToHwQueue
207 stdcall -noname -private D3DKMTCreateTrackedWorkload(ptr) win32u.NtDxgkCreateTrackedWorkload
208 stdcall -noname -private D3DKMTDestroyTrackedWorkload(ptr) win32u.NtDxgkDestroyTrackedWorkload
209 stdcall -noname -private D3DKMTGetAvailableTrackedWorkloadIndex(ptr) win32u.NtDxgkGetAvailableTrackedWorkloadIndex
210 stdcall -noname -private D3DKMTUpdateTrackedWorkload(ptr) win32u.NtDxgkUpdateTrackedWorkload
211 stdcall DXCoreCreateAdapterFactory(ptr ptr)
212 stdcall -noname -private D3DKMTGetTrackedWorkloadStatistics(ptr) win32u.NtDxgkGetTrackedWorkloadStatistics
213 stdcall -noname -private D3DKMTResetTrackedWorkloadStatistics(ptr) win32u.NtDxgkResetTrackedWorkloadStatistics
214 stdcall -noname -private D3DKMTOutputDuplPresentToHwQueue(ptr) win32u.NtDxgkOutputDuplPresentToHwQueue
215 stdcall -noname -private D3DKMTDispMgrOperation(ptr) win32u.NtDxgkDispMgrOperation
216 stdcall -noname -private D3DKMTDuplicateHandle(ptr) win32u.NtDxgkDuplicateHandle
217 stdcall -noname -private D3DKMTEnumAdapters3(ptr) win32u.NtDxgkEnumAdapters3
218 stdcall -noname -private DxcCreateOrdinal218Object(ptr ptr)
220 stdcall -noname -private D3DKMTPinResources(ptr) win32u.NtDxgkPinResources
221 stdcall -noname -private D3DKMTUnpinResources(ptr) win32u.NtDxgkUnpinResources
222 stdcall -noname -private D3DKMTDisplayPortOperation(ptr) win32u.NtDxgkDisplayPortOperation
223 stdcall -noname -private D3DKMTSetProperties(ptr) win32u.NtDxgkSetProperties
224 stdcall -noname -private D3DKMTGetProperties(ptr) win32u.NtDxgkGetProperties
225 stdcall -noname -private D3DKMTGetSwapChainSurfacePhysicalAddress(ptr) win32u.NtGdiDdDDIGetSwapChainSurfacePhysicalAddress
226 stdcall -noname -private D3DKMTCheckSinglePlaneForMultiPlaneOverlaySupport(ptr) win32u.NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport
227 stdcall -noname -private D3DKMTCancelPresents(ptr) win32u.NtDxgkCancelPresents
228 stdcall -noname -private D3DKMTEnumProcesses(ptr) win32u.NtDxgkEnumProcesses
229 stdcall -noname -private D3DKMTCreateNativeFence(ptr) win32u.NtDxgkCreateNativeFence
230 stdcall -noname -private D3DKMTOpenNativeFenceFromNtHandle(ptr) win32u.NtDxgkOpenNativeFenceFromNtHandle
231 stdcall -noname -private D3DKMTCreateDoorbell(ptr) win32u.NtDxgkCreateDoorbell
232 stdcall -noname -private D3DKMTConnectDoorbell(ptr) win32u.NtDxgkConnectDoorbell
233 stdcall -noname -private D3DKMTDestroyDoorbell(ptr) win32u.NtDxgkDestroyDoorbell
234 stdcall -noname -private D3DKMTNotifyWorkSubmission(ptr) win32u.NtDxgkNotifyWorkSubmission
