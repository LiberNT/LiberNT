@ stdcall -thunk FwpmBfeStateGet0() netio.FwpmBfeStateGet0
@ stdcall -thunk FwpmBfeStateSubscribeChanges0(ptr ptr ptr ptr) netio.FwpmBfeStateSubscribeChanges0
@ stdcall -thunk FwpmBfeStateUnsubscribeChanges0(ptr) netio.FwpmBfeStateUnsubscribeChanges0
@ stdcall -thunk FwpmCalloutAdd0(ptr ptr ptr ptr) netio.FwpmCalloutAdd0
@ stdcall -thunk FwpmCalloutDeleteById0(ptr long) netio.FwpmCalloutDeleteById0
@ stdcall -thunk FwpmCalloutDeleteByKey0(ptr ptr) netio.FwpmCalloutDeleteByKey0
@ stdcall -thunk FwpmCalloutGetById0(ptr long ptr) netio.FwpmCalloutGetById0
@ stdcall -thunk FwpmCalloutGetByKey0(ptr ptr ptr) netio.FwpmCalloutGetByKey0
@ stdcall -thunk FwpmEngineClose0(ptr) netio.FwpmEngineClose0
@ stdcall -thunk FwpmEngineOpen0(ptr long ptr ptr ptr) netio.FwpmEngineOpen0
@ stdcall -thunk FwpmFilterAdd0(ptr ptr ptr ptr) netio.FwpmFilterAdd0
@ stdcall -thunk FwpmFilterDeleteById0(ptr double) netio.FwpmFilterDeleteById0
@ stdcall -thunk FwpmFilterDeleteByKey0(ptr ptr) netio.FwpmFilterDeleteByKey0
@ stdcall -thunk FwpmFilterGetById0(ptr double ptr) netio.FwpmFilterGetById0
@ stdcall -thunk FwpmFilterGetByKey0(ptr ptr ptr) netio.FwpmFilterGetByKey0
@ stdcall -thunk FwpmFreeMemory0(ptr) netio.FwpmFreeMemory0
@ stdcall -thunk FwpmProviderAdd0(ptr ptr ptr) netio.FwpmProviderAdd0
@ stdcall -thunk FwpmProviderContextAdd0(ptr ptr ptr ptr) netio.FwpmProviderContextAdd0
@ stdcall -thunk FwpmProviderContextAdd1(ptr ptr ptr ptr) netio.FwpmProviderContextAdd1
@ stdcall -thunk FwpmProviderContextAdd2(ptr ptr ptr ptr) netio.FwpmProviderContextAdd2
@ stdcall -thunk FwpmProviderContextAdd3(ptr ptr ptr ptr) netio.FwpmProviderContextAdd3
@ stdcall -thunk FwpmProviderContextDeleteById0(ptr int64) netio.FwpmProviderContextDeleteById0
@ stdcall -thunk FwpmProviderContextDeleteByKey0(ptr ptr) netio.FwpmProviderContextDeleteByKey0
@ stdcall -thunk FwpmProviderContextGetById0(ptr int64 ptr) netio.FwpmProviderContextGetById0
@ stdcall -thunk FwpmProviderContextGetById1(ptr int64 ptr) netio.FwpmProviderContextGetById1
@ stdcall -thunk FwpmProviderContextGetById2(ptr int64 ptr) netio.FwpmProviderContextGetById2
@ stdcall -thunk FwpmProviderContextGetById3(ptr int64 ptr) netio.FwpmProviderContextGetById3
@ stdcall -thunk FwpmProviderContextGetByKey0(ptr ptr ptr) netio.FwpmProviderContextGetByKey0
@ stdcall -thunk FwpmProviderContextGetByKey1(ptr ptr ptr) netio.FwpmProviderContextGetByKey1
@ stdcall -thunk FwpmProviderContextGetByKey2(ptr ptr ptr) netio.FwpmProviderContextGetByKey2
@ stdcall -thunk FwpmProviderContextGetByKey3(ptr ptr ptr) netio.FwpmProviderContextGetByKey3
@ stdcall -thunk FwpmProviderDeleteByKey0(ptr ptr) netio.FwpmProviderDeleteByKey0
@ stdcall -thunk FwpmSubLayerAdd0(ptr ptr ptr) netio.FwpmSubLayerAdd0
@ stdcall -thunk FwpmTransactionAbort0(ptr) netio.FwpmTransactionAbort0
@ stdcall -thunk FwpmTransactionBegin0(ptr long) netio.FwpmTransactionBegin0
@ stdcall -thunk FwpmTransactionCommit0(ptr) netio.FwpmTransactionCommit0
@ stdcall -thunk FwpsAllocateCloneNetBufferList0(ptr ptr ptr long ptr) netio.FwpsAllocateCloneNetBufferList0
@ stdcall -thunk FwpsAllocateNetBufferAndNetBufferList0(ptr long long ptr long long ptr) netio.FwpsAllocateNetBufferAndNetBufferList0
@ stdcall -thunk FwpsCalloutRegister0(ptr ptr ptr) netio.FwpsCalloutRegister0
@ stdcall -thunk FwpsCalloutRegister3(ptr ptr ptr) netio.FwpsCalloutRegister3
@ stdcall -thunk FwpsCalloutUnregisterById0(long) netio.FwpsCalloutUnregisterById0
@ stdcall -thunk FwpsCalloutUnregisterByKey0(ptr) netio.FwpsCalloutUnregisterByKey0
@ stdcall -thunk FwpsFreeCloneNetBufferList0(ptr long) netio.FwpsFreeCloneNetBufferList0
@ stdcall -thunk FwpsFreeNetBufferList0(ptr) netio.FwpsFreeNetBufferList0
@ stdcall -thunk FwpsInjectNetworkReceiveAsync0(ptr ptr long long long long ptr ptr ptr) netio.FwpsInjectNetworkReceiveAsync0
@ stdcall -thunk FwpsInjectNetworkSendAsync0(ptr ptr long long ptr ptr ptr) netio.FwpsInjectNetworkSendAsync0
@ stdcall -thunk FwpsInjectionHandleCreate0(long long ptr) netio.FwpsInjectionHandleCreate0
@ stdcall -thunk FwpsInjectionHandleDestroy0(ptr) netio.FwpsInjectionHandleDestroy0
@ stdcall -thunk FwpsGetPacketListSecurityInformation0(ptr long ptr) netio.FwpsGetPacketListSecurityInformation0
@ stdcall -thunk FwpsQueryPacketInjectionState0(ptr ptr ptr) netio.FwpsQueryPacketInjectionState0
@ stdcall -thunk FwpsVirtualIfTunnelInfoSet0(ptr ptr) netio.FwpsVirtualIfTunnelInfoSet0
@ stdcall -thunk IPsecGetStatistics0(ptr ptr) netio.IPsecGetStatistics0
@ stdcall -thunk IPsecSaContextAddInbound1(ptr int64 ptr) netio.IPsecSaContextAddInbound1
@ stdcall -thunk IPsecSaContextAddOutbound1(ptr int64 ptr) netio.IPsecSaContextAddOutbound1
@ stdcall -thunk IPsecSaContextCreate1(ptr ptr ptr ptr ptr) netio.IPsecSaContextCreate1
@ stdcall -thunk IPsecSaContextCreateEnumHandle0(ptr ptr ptr) netio.IPsecSaContextCreateEnumHandle0
@ stdcall -thunk IPsecSaContextDeleteById0(ptr int64) netio.IPsecSaContextDeleteById0
@ stdcall -thunk IPsecSaContextEnum1(ptr ptr long ptr ptr) netio.IPsecSaContextEnum1
@ stdcall -thunk IPsecSaContextGetSpi1(ptr int64 ptr ptr) netio.IPsecSaContextGetSpi1
@ stdcall -thunk IPsecSaContextSetSpi0(ptr int64 ptr long) netio.IPsecSaContextSetSpi0
@ stdcall -thunk IPsecSaCreateEnumHandle0(ptr ptr ptr) netio.IPsecSaCreateEnumHandle0
@ stdcall -thunk IPsecSaDestroyEnumHandle0(ptr ptr) netio.IPsecSaDestroyEnumHandle0
@ stdcall -thunk IPsecSaEnum1(ptr ptr long ptr ptr) netio.IPsecSaEnum1
@ stub DPChannelCreate0
@ stub DPChannelDestroy0
@ stub DPGetProcessIdFromProfileName0
@ stub DPReceiveNetBufferListComplete0
@ stub DPSendNetBufferList0
@ stub FwpiCalloutRegisterAndAddWithoutDevice0
@ stub FwpiCalloutRegisterWithoutDeviceFast0
@ stub FwpiCalloutUnregisterAndDeleteByKey0
@ stub FwpiFlowAssociateContextFast
@ stub FwpiFlowRemoveContextFast
@ stub FwpiGetConnectionLuid0
@ stub FwpiGetEndpointInformationFromClassifyMetavalues
@ stub FwpiGetValueFromClassifyContext
@ stub FwpiIsConnectionEdgeTraversed0
@ stub FwpiIsPreviouslyLocalRedirected
@ stub FwpiNetBufferListAssociateContextWithoutDevice0
@ stub FwpiParseIPv6Protocol0
@ stub FwpiReleaseFlowLocation
@ stub FwpiReserveFlowLocation
@ stub FwpiSetEndpointBindingInterface
@ stub FwpmBfeStateSubscribeChangesWithoutDevice0
@ stdcall -thunk FwpmCalloutCreateEnumHandle0(ptr ptr ptr) netio.FwpmCalloutCreateEnumHandle0
@ stdcall -thunk FwpmCalloutDestroyEnumHandle0(ptr ptr) netio.FwpmCalloutDestroyEnumHandle0
@ stdcall -thunk FwpmCalloutEnum0(ptr ptr long ptr ptr) netio.FwpmCalloutEnum0
@ stub FwpmCalloutGetSecurityInfoByKey0
@ stub FwpmCalloutSetSecurityInfoByKey0
@ stub FwpmConnectionCreateEnumHandle0
@ stub FwpmConnectionDestroyEnumHandle0
@ stub FwpmConnectionEnum0
@ stub FwpmConnectionGetById0
@ stub FwpmConnectionGetSecurityInfo0
@ stub FwpmConnectionPolicyAdd0
@ stub FwpmConnectionPolicyDeleteByKey0
@ stub FwpmConnectionSetSecurityInfo0
@ stub FwpmDiagnoseNetFailure0
@ stub FwpmEngineGetOption0
@ stub FwpmEngineGetSecurityInfo0
@ stub FwpmEngineSetOption0
@ stub FwpmEngineSetSecurityInfo0
@ stdcall -thunk FwpmFilterCreateEnumHandle0(ptr ptr ptr) netio.FwpmFilterCreateEnumHandle0
@ stdcall -thunk FwpmFilterDestroyEnumHandle0(ptr ptr) netio.FwpmFilterDestroyEnumHandle0
@ stdcall -thunk FwpmFilterEnum0(ptr ptr long ptr ptr) netio.FwpmFilterEnum0
@ stub FwpmFilterGetSecurityInfoByKey0
@ stub FwpmFilterSetSecurityInfoByKey0
@ stub FwpmIPsecS2STunnelAddConditions0
@ stub FwpmIPsecS2STunnelRemoveConditions0
@ stub FwpmIPsecTunnelAdd0
@ stub FwpmIPsecTunnelAdd1
@ stub FwpmIPsecTunnelAdd2
@ stub FwpmIPsecTunnelAdd3
@ stub FwpmIPsecTunnelAddConditions0
@ stub FwpmIPsecTunnelDeleteByKey0
@ stub FwpmLayerCreateEnumHandle0
@ stub FwpmLayerDestroyEnumHandle0
@ stub FwpmLayerEnum0
@ stub FwpmLayerGetById0
@ stub FwpmLayerGetByKey0
@ stub FwpmLayerGetSecurityInfoByKey0
@ stub FwpmLayerSetSecurityInfoByKey0
@ stub FwpmProviderContextCreateEnumHandle0
@ stub FwpmProviderContextDestroyEnumHandle0
@ stub FwpmProviderContextEnum0
@ stub FwpmProviderContextEnum1
@ stub FwpmProviderContextEnum2
@ stub FwpmProviderContextEnum3
@ stub FwpmProviderContextGetSecurityInfoByKey0
@ stub FwpmProviderContextSetSecurityInfoByKey0
@ stub FwpmProviderCreateEnumHandle0
@ stub FwpmProviderDestroyEnumHandle0
@ stub FwpmProviderEnum0
@ stub FwpmProviderGetByKey0
@ stub FwpmProviderGetSecurityInfoByKey0
@ stub FwpmProviderSetSecurityInfoByKey0
@ stub FwpmSecureSocketAddAsync0
@ stub FwpmSecureSocketDeleteByKeyAsync0
@ stub FwpmSessionCreateEnumHandle0
@ stub FwpmSessionDestroyEnumHandle0
@ stub FwpmSessionEnum0
@ stdcall -thunk FwpmSubLayerCreateEnumHandle0(ptr ptr ptr) netio.FwpmSubLayerCreateEnumHandle0
@ stdcall -thunk FwpmSubLayerDeleteByKey0(ptr ptr) netio.FwpmSubLayerDeleteByKey0
@ stdcall -thunk FwpmSubLayerDestroyEnumHandle0(ptr ptr) netio.FwpmSubLayerDestroyEnumHandle0
@ stdcall -thunk FwpmSubLayerEnum0(ptr ptr long ptr ptr) netio.FwpmSubLayerEnum0
@ stub FwpmSubLayerGetByKey0
@ stub FwpmSubLayerGetSecurityInfoByKey0
@ stub FwpmSubLayerSetSecurityInfoByKey0
@ stub FwpmvSwitchEventFire0
@ stub FwpmvSwitchEventsGetSecurityInfo0
@ stub FwpmvSwitchEventsSetSecurityInfo0
@ stub FwppAllocateNetioCloneNetBufferList
@ stub FwppBfeStateGetResetCount0
@ stub FwppDPDispatchTableAndGlobalsSet0
@ stub FwppDeepCloneNetBufferList
@ stub FwppDereferencevSwitchNblContext
@ stub FwppDispatchDevCtl0
@ stub FwppEdpDispatchTableAndGlobalsSet0
@ stub FwppFreeDeepCloneNetBufferList
@ stub FwppGetvSwitchNblContext
@ stub FwppNetBufferListAssociateContext
@ stub FwppNetBufferListEventNotify
@ stub FwppProcessorAddHandler
@ stub FwppReferencevSwitchNblContext
@ stub FwppVpnTriggerEventFire0
@ stub FwppvSwitchCopyVmSwitchNblInfo
@ stub FwppvSwitchCreateNotify
@ stub FwppvSwitchDeleteNotify
@ stub FwppvSwitchFreeVmSwitchNblInfo
@ stub FwppvSwitchGetDestinationArray
@ stub FwppvSwitchGetDestinationInterface
@ stub FwppvSwitchLwfReorderEventNotify
@ stub FwppvSwitchNicEventNotify
@ stub FwppvSwitchNotifyCompletionFnSet
@ stub FwppvSwitchPolicyEventNotify
@ stub FwppvSwitchPortEventNotify
@ stub FwppvSwitchRuntimeStateRestoreNotify
@ stub FwppvSwitchRuntimeStateSaveNotify
@ stdcall -thunk FwpsAcquireClassifyHandle0(ptr long ptr) netio.FwpsAcquireClassifyHandle0
@ stdcall -thunk FwpsAcquireWritableLayerDataPointer0(int64 int64 long ptr ptr) netio.FwpsAcquireWritableLayerDataPointer0
@ stub FwpsAleEndpointCreateEnumHandle0
@ stub FwpsAleEndpointDestroyEnumHandle0
@ stub FwpsAleEndpointEnum0
@ stub FwpsAleEndpointGetById0
@ stub FwpsAleEndpointGetSecurityInfo0
@ stub FwpsAleEndpointSetSecurityInfo0
@ stub FwpsAleExplicitCredentialsQuery0
@ stub FwpsAllocateDeepCloneNetBufferList0
@ stdcall -thunk FwpsApplyModifiedLayerData0(int64 ptr long) netio.FwpsApplyModifiedLayerData0
@ stdcall -thunk FwpsCalloutRegister1(ptr ptr ptr) netio.FwpsCalloutRegister1
@ stdcall -thunk FwpsCalloutRegister2(ptr ptr ptr) netio.FwpsCalloutRegister2
@ stub FwpsCalloutRegisterWithoutDevice0
@ stub FwpsCancelEndpointDeleteNotification0
@ stub FwpsClassifyOptionSet0
@ stdcall -thunk FwpsCloneStreamData0(ptr ptr ptr long ptr) netio.FwpsCloneStreamData0
@ stub FwpsCompleteClassify0
@ stub FwpsCompleteOperation0
@ stdcall -thunk FwpsConstructIpHeaderForTransportPacket0(ptr long long ptr ptr long int64 ptr long long ptr long long) netio.FwpsConstructIpHeaderForTransportPacket0
@ stdcall -thunk FwpsCopyStreamDataToBuffer0(ptr ptr ptr ptr) netio.FwpsCopyStreamDataToBuffer0
@ stdcall -thunk FwpsDereferenceNetBufferList0(ptr long) netio.FwpsDereferenceNetBufferList0
@ stub FwpsDereferencevSwitchPacketContext0
@ stdcall -thunk FwpsDiscardClonedStreamData0(ptr long long) netio.FwpsDiscardClonedStreamData0
@ stub FwpsFlowAbort0
@ stdcall -thunk FwpsFlowAssociateContext0(int64 long long int64) netio.FwpsFlowAssociateContext0
@ stdcall -thunk FwpsFlowRemoveContext0(int64 long long) netio.FwpsFlowRemoveContext0
@ stub FwpsForceReclassifyLayer0
@ stub FwpsFreeMemory0
@ stub FwpsIPSecGetPacketListSecurityInformation
@ stub FwpsInjectForwardAsync0
@ stub FwpsInjectMacReceiveAsync0
@ stub FwpsInjectMacSendAsync0
@ stdcall -thunk FwpsInjectTransportReceiveAsync0(ptr ptr ptr long long long long long ptr ptr ptr) netio.FwpsInjectTransportReceiveAsync0
@ stdcall -thunk FwpsInjectTransportSendAsync0(ptr ptr int64 long ptr long long ptr ptr ptr) netio.FwpsInjectTransportSendAsync0
@ stdcall -thunk FwpsInjectTransportSendAsync1(ptr ptr int64 long ptr long long ptr ptr ptr) netio.FwpsInjectTransportSendAsync1
@ stub FwpsInjectvSwitchEthernetIngressAsync0
@ stub FwpsL2DispatchTableAndGlobalsSet0
@ stub FwpsL2DispatchTableClear0
@ stub FwpsNetBufferListAssociateContext0
@ stub FwpsNetBufferListAssociateContext1
@ stub FwpsNetBufferListGetTagForContext0
@ stub FwpsNetBufferListRemoveContext0
@ stub FwpsNetBufferListRetrieveContext0
@ stub FwpsPendClassify0
@ stub FwpsPendOperation0
@ stub FwpsProxiedEndpointClassifiableFieldGet
@ stub FwpsProxiedEndpointDereferenceEndpoint
@ stub FwpsProxiedEndpointMetadataValueGet
@ stub FwpsProxiedEndpointReferenceEndpoint
@ stub FwpsProxiedEndpointRegisterForExitingEndpoint
@ stub FwpsProxiedEndpointUnRegisterForExitingEndpoint
@ stub FwpsProxiedEndpointWasRedirectedToProxy
@ stub FwpsQueryConnectionRedirectState0
@ stub FwpsQueryConnectionSioFormatRedirectRecords0
@ stub FwpsQueryOutstandingNbls0
@ stub FwpsReassembleForwardFragmentGroup0
@ stdcall FwpsRedirectHandleCreate0(ptr long ptr)
@ stdcall FwpsRedirectHandleDestroy0(ptr)
@ stdcall -thunk FwpsReferenceNetBufferList0(ptr long) netio.FwpsReferenceNetBufferList0
@ stub FwpsReferencevSwitchPacketContext0
@ stdcall -thunk FwpsReleaseClassifyHandle0(int64) netio.FwpsReleaseClassifyHandle0
@ stub FwpsRequestEndpointDeleteNotification0
@ stub FwpsSignalIPsecDecryptCompleteIkeV20
@ stub FwpsStreamContinue0
@ stdcall -thunk FwpsStreamInjectAsync0(ptr ptr long int64 long long long ptr ptr ptr ptr) netio.FwpsStreamInjectAsync0
@ stub FwpsTcpIpDispatchTableAndGlobalsSet0
@ stub FwpsTcpIpDispatchTableClear0
@ stub FwpsVirtualIfTunnelInfoGet0
@ stub FwpsvSwitchEventsSubscribe0
@ stub FwpsvSwitchEventsUnsubscribe0
@ stub FwpsvSwitchNotifyComplete0
@ stub GetUnifiedTraceHandle
@ stub IPsecDospGetSecurityInfo0
@ stub IPsecDospGetStatistics0
@ stub IPsecDospSetSecurityInfo0
@ stub IPsecDospStateCreateEnumHandle0
@ stub IPsecDospStateDestroyEnumHandle0
@ stub IPsecDospStateEnum0
@ stub IPsecDriverExpire
@ stub IPsecDriverInitiateAcquire
@ stub IPsecDriverProcessClearTextResponse
@ stub IPsecDriverSaOffloaded
@ stub IPsecGetStatistics1
@ stub IPsecSaContextAddInbound0
@ stub IPsecSaContextAddOutbound0
@ stub IPsecSaContextCreate0
@ stub IPsecSaContextDestroyEnumHandle0
@ stub IPsecSaContextEnum0
@ stub IPsecSaContextExpire0
@ stub IPsecSaContextGetById0
@ stub IPsecSaContextGetById1
@ stub IPsecSaContextGetSpi0
@ stub IPsecSaContextUpdate0
@ stub IPsecSaDbGetSecurityInfo0
@ stub IPsecSaDbSetSecurityInfo0
@ stub IPsecSaEnum0
@ stub IkeextGetStatistics0
@ stub IkeextGetStatistics1
@ stub IkeextSaCreateEnumHandle0
@ stub IkeextSaDbGetSecurityInfo0
@ stub IkeextSaDbSetSecurityInfo0
@ stub IkeextSaDeleteById0
@ stub IkeextSaDestroyEnumHandle0
@ stub IkeextSaEnum0
@ stub IkeextSaEnum1
@ stub IkeextSaEnum2
@ stub IkeextSaGetById0
@ stub IkeextSaGetById1
@ stub IkeextSaGetById2
@ stub NikEdpFreeMemory0
@ stub NikEdpGetEnterpriseId0
@ stub NikEdpGetEnterpriseIdAsync0
@ stub NikEdpGetEnterpriseIdClose0
@ stub NikEdpNotifyProcessTokenChange0
