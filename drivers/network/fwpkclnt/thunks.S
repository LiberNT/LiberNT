/* Kernel-client WFP thunks: real code addresses for every exported entry point,
   implemented in netio.sys. Required because kernel-mode consumers resolve
   exports by scanning the export table and expect code, not forwarder strings. */

.text

.global FwpmBfeStateGet0
FwpmBfeStateGet0:
    jmp *__imp_FwpmBfeStateGet0(%rip)

.global FwpmBfeStateSubscribeChanges0
FwpmBfeStateSubscribeChanges0:
    jmp *__imp_FwpmBfeStateSubscribeChanges0(%rip)

.global FwpmBfeStateUnsubscribeChanges0
FwpmBfeStateUnsubscribeChanges0:
    jmp *__imp_FwpmBfeStateUnsubscribeChanges0(%rip)

.global FwpmCalloutAdd0
FwpmCalloutAdd0:
    jmp *__imp_FwpmCalloutAdd0(%rip)

.global FwpmCalloutDeleteById0
FwpmCalloutDeleteById0:
    jmp *__imp_FwpmCalloutDeleteById0(%rip)

.global FwpmCalloutDeleteByKey0
FwpmCalloutDeleteByKey0:
    jmp *__imp_FwpmCalloutDeleteByKey0(%rip)

.global FwpmEngineClose0
FwpmEngineClose0:
    jmp *__imp_FwpmEngineClose0(%rip)

.global FwpmEngineOpen0
FwpmEngineOpen0:
    jmp *__imp_FwpmEngineOpen0(%rip)

.global FwpmFilterAdd0
FwpmFilterAdd0:
    jmp *__imp_FwpmFilterAdd0(%rip)

.global FwpmFilterDeleteById0
FwpmFilterDeleteById0:
    jmp *__imp_FwpmFilterDeleteById0(%rip)

.global FwpmFilterDeleteByKey0
FwpmFilterDeleteByKey0:
    jmp *__imp_FwpmFilterDeleteByKey0(%rip)

.global FwpmFilterGetById0
FwpmFilterGetById0:
    jmp *__imp_FwpmFilterGetById0(%rip)

.global FwpmFilterGetByKey0
FwpmFilterGetByKey0:
    jmp *__imp_FwpmFilterGetByKey0(%rip)

.global FwpmFreeMemory0
FwpmFreeMemory0:
    jmp *__imp_FwpmFreeMemory0(%rip)

.global FwpmProviderAdd0
FwpmProviderAdd0:
    jmp *__imp_FwpmProviderAdd0(%rip)

.global FwpmProviderContextAdd3
FwpmProviderContextAdd3:
    jmp *__imp_FwpmProviderContextAdd3(%rip)

.global FwpmProviderContextDeleteById0
FwpmProviderContextDeleteById0:
    jmp *__imp_FwpmProviderContextDeleteById0(%rip)

.global FwpmProviderDeleteByKey0
FwpmProviderDeleteByKey0:
    jmp *__imp_FwpmProviderDeleteByKey0(%rip)

.global FwpmSubLayerAdd0
FwpmSubLayerAdd0:
    jmp *__imp_FwpmSubLayerAdd0(%rip)

.global FwpmTransactionAbort0
FwpmTransactionAbort0:
    jmp *__imp_FwpmTransactionAbort0(%rip)

.global FwpmTransactionBegin0
FwpmTransactionBegin0:
    jmp *__imp_FwpmTransactionBegin0(%rip)

.global FwpmTransactionCommit0
FwpmTransactionCommit0:
    jmp *__imp_FwpmTransactionCommit0(%rip)

.global FwpsAllocateCloneNetBufferList0
FwpsAllocateCloneNetBufferList0:
    jmp *__imp_FwpsAllocateCloneNetBufferList0(%rip)

.global FwpsAllocateNetBufferAndNetBufferList0
FwpsAllocateNetBufferAndNetBufferList0:
    jmp *__imp_FwpsAllocateNetBufferAndNetBufferList0(%rip)

.global FwpsCalloutRegister0
FwpsCalloutRegister0:
    jmp *__imp_FwpsCalloutRegister0(%rip)

.global FwpsCalloutRegister3
FwpsCalloutRegister3:
    jmp *__imp_FwpsCalloutRegister3(%rip)

.global FwpsCalloutUnregisterById0
FwpsCalloutUnregisterById0:
    jmp *__imp_FwpsCalloutUnregisterById0(%rip)

.global FwpsCalloutUnregisterByKey0
FwpsCalloutUnregisterByKey0:
    jmp *__imp_FwpsCalloutUnregisterByKey0(%rip)

.global FwpsFreeCloneNetBufferList0
FwpsFreeCloneNetBufferList0:
    jmp *__imp_FwpsFreeCloneNetBufferList0(%rip)

.global FwpsFreeNetBufferList0
FwpsFreeNetBufferList0:
    jmp *__imp_FwpsFreeNetBufferList0(%rip)

.global FwpsInjectNetworkReceiveAsync0
FwpsInjectNetworkReceiveAsync0:
    jmp *__imp_FwpsInjectNetworkReceiveAsync0(%rip)

.global FwpsInjectNetworkSendAsync0
FwpsInjectNetworkSendAsync0:
    jmp *__imp_FwpsInjectNetworkSendAsync0(%rip)

.global FwpsInjectionHandleCreate0
FwpsInjectionHandleCreate0:
    jmp *__imp_FwpsInjectionHandleCreate0(%rip)

.global FwpsInjectionHandleDestroy0
FwpsInjectionHandleDestroy0:
    jmp *__imp_FwpsInjectionHandleDestroy0(%rip)

.global FwpsQueryPacketInjectionState0
FwpsQueryPacketInjectionState0:
    jmp *__imp_FwpsQueryPacketInjectionState0(%rip)

.global FwpsVirtualIfTunnelInfoSet0
FwpsVirtualIfTunnelInfoSet0:
    jmp *__imp_FwpsVirtualIfTunnelInfoSet0(%rip)

.global IPsecGetStatistics0
IPsecGetStatistics0:
    jmp *__imp_IPsecGetStatistics0(%rip)

.global IPsecSaContextAddInbound1
IPsecSaContextAddInbound1:
    jmp *__imp_IPsecSaContextAddInbound1(%rip)

.global IPsecSaContextAddOutbound1
IPsecSaContextAddOutbound1:
    jmp *__imp_IPsecSaContextAddOutbound1(%rip)

.global IPsecSaContextCreate1
IPsecSaContextCreate1:
    jmp *__imp_IPsecSaContextCreate1(%rip)

.global IPsecSaContextCreateEnumHandle0
IPsecSaContextCreateEnumHandle0:
    jmp *__imp_IPsecSaContextCreateEnumHandle0(%rip)

.global IPsecSaContextDeleteById0
IPsecSaContextDeleteById0:
    jmp *__imp_IPsecSaContextDeleteById0(%rip)

.global IPsecSaContextEnum1
IPsecSaContextEnum1:
    jmp *__imp_IPsecSaContextEnum1(%rip)

.global IPsecSaContextGetSpi1
IPsecSaContextGetSpi1:
    jmp *__imp_IPsecSaContextGetSpi1(%rip)

.global IPsecSaContextSetSpi0
IPsecSaContextSetSpi0:
    jmp *__imp_IPsecSaContextSetSpi0(%rip)

.global IPsecSaCreateEnumHandle0
IPsecSaCreateEnumHandle0:
    jmp *__imp_IPsecSaCreateEnumHandle0(%rip)

.global IPsecSaDestroyEnumHandle0
IPsecSaDestroyEnumHandle0:
    jmp *__imp_IPsecSaDestroyEnumHandle0(%rip)

.global IPsecSaEnum1
IPsecSaEnum1:
    jmp *__imp_IPsecSaEnum1(%rip)

.global FwpmSubLayerDeleteByKey0
FwpmSubLayerDeleteByKey0:
    jmp *__imp_FwpmSubLayerDeleteByKey0(%rip)

.global FwpsCalloutRegister1
FwpsCalloutRegister1:
    jmp *__imp_FwpsCalloutRegister1(%rip)

.global FwpsCalloutRegister2
FwpsCalloutRegister2:
    jmp *__imp_FwpsCalloutRegister2(%rip)

.global FwpsConstructIpHeaderForTransportPacket0
FwpsConstructIpHeaderForTransportPacket0:
    jmp *__imp_FwpsConstructIpHeaderForTransportPacket0(%rip)

.global FwpsCopyStreamDataToBuffer0
FwpsCopyStreamDataToBuffer0:
    jmp *__imp_FwpsCopyStreamDataToBuffer0(%rip)

.global FwpsDereferenceNetBufferList0
FwpsDereferenceNetBufferList0:
    jmp *__imp_FwpsDereferenceNetBufferList0(%rip)

.global FwpsFlowAssociateContext0
FwpsFlowAssociateContext0:
    jmp *__imp_FwpsFlowAssociateContext0(%rip)

.global FwpsFlowRemoveContext0
FwpsFlowRemoveContext0:
    jmp *__imp_FwpsFlowRemoveContext0(%rip)

.global FwpsInjectTransportReceiveAsync0
FwpsInjectTransportReceiveAsync0:
    jmp *__imp_FwpsInjectTransportReceiveAsync0(%rip)

.global FwpsInjectTransportSendAsync0
FwpsInjectTransportSendAsync0:
    jmp *__imp_FwpsInjectTransportSendAsync0(%rip)

.global FwpsInjectTransportSendAsync1
FwpsInjectTransportSendAsync1:
    jmp *__imp_FwpsInjectTransportSendAsync1(%rip)

.global FwpsReferenceNetBufferList0
FwpsReferenceNetBufferList0:
    jmp *__imp_FwpsReferenceNetBufferList0(%rip)

