# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Marvell Native 802.11 miniport host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_fwdl_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/fwdl.c
    FUNCTIONS MrvlFwPollCard MrvlSdioReadIoPort MrvlFwReadStatus MrvlFwWaitReady MrvlFwDownload)
add_executable(mrvlwifi_fwdl t_fwdl.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_fwdl_code.h)
target_compile_options(mrvlwifi_fwdl PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_fwdl PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.fwdl COMMAND mrvlwifi_fwdl)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_cmd_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/cmd.c
    FUNCTIONS MrvlPutLe16 MrvlGetLe16 MrvlCmdBuild MrvlCmdParseResponse)
add_executable(mrvlwifi_cmd t_cmd.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_cmd_code.h)
target_compile_options(mrvlwifi_cmd PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_cmd PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.cmd COMMAND mrvlwifi_cmd)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_port_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/port.c
    FUNCTIONS MrvlPortsInit MrvlPortsSetEndPort MrvlPortsLoadRdBitmap MrvlPortsLoadWrBitmap MrvlPortsGetRdPort MrvlPortsGetWrPort MrvlPortsReleaseWrPort MrvlPortsRdLength)
add_executable(mrvlwifi_port t_port.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_port_code.h)
target_compile_options(mrvlwifi_port PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_port PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.port COMMAND mrvlwifi_port)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_scan_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/scan.c
    BLOCKS "const MRVL_SCAN_CHANNEL MrvlScanChannels" "};"
    FUNCTIONS MrvlScanPutLe16 MrvlScanGetLe16 MrvlScanBuild MrvlScanCopyIes MrvlScanParse)
add_executable(mrvlwifi_scan t_scan.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_scan_code.h)
target_compile_options(mrvlwifi_scan PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_scan PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.scan COMMAND mrvlwifi_scan)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/assoc.c
    BLOCKS "static const USHORT MrvlAssocHtRate20" "static const USHORT MrvlAssocHtRate40"
    FUNCTIONS MrvlAssocPutLe16 MrvlAssocGetLe16 MrvlAssocBuildRsnIe MrvlAssocCardHasRate MrvlAssocBuildHtCap MrvlAssocBssHasIe
    MrvlAssocBssIe MrvlAssocUseHt MrvlAssocHasChannel MrvlAssocSecondaryChannel MrvlAssocCommonRates MrvlAssocSpectrumManagement
    MrvlAssocSubbands MrvlAssocBuild MrvlAssocLinkSpeed MrvlAssocParse MrvlAssocHtTxConfig)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_conn.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/conn.c
    FUNCTIONS MrvlConnectBuildAssoc)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_chan.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/scan.c
    BLOCKS "const MRVL_SCAN_CHANNEL MrvlScanChannels" "};")
add_executable(mrvlwifi_assoc t_assoc.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_code.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_conn.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_assoc_chan.h)
target_compile_options(mrvlwifi_assoc PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_assoc PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.assoc COMMAND mrvlwifi_assoc)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_key_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/key.c
    FUNCTIONS MrvlKeyPutLe16 MrvlKeyBuild)
add_executable(mrvlwifi_key t_key.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_key_code.h)
target_compile_options(mrvlwifi_key PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_key PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.key COMMAND mrvlwifi_key)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_frame_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/frame.c
    FUNCTIONS MrvlFramePutLe16 MrvlFrameGetLe16 MrvlFrameBuildTx MrvlFrameRxBody MrvlFrameParseRx MrvlFrameRxPd MrvlEventParse)
add_executable(mrvlwifi_frame t_frame.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_frame_code.h)
target_compile_options(mrvlwifi_frame PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_frame PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.frame COMMAND mrvlwifi_frame)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_io_send_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoCompleteSend MrvlIoDequeueSend MrvlIoQueueSend MrvlIoSendPending MrvlIoFailQueuedSends MrvlIoServiceOnce)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_pause_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/mrvlwifi.c
    FUNCTIONS MrvlMiniportPauseEx MrvlMiniportHaltEx)
add_executable(mrvlwifi_pause t_pause.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_io_send_code.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_pause_code.h)
target_compile_options(mrvlwifi_pause PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_pause PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(mrvlwifi_pause PRIVATE pthread)
add_test(NAME mrvlwifi.pause COMMAND mrvlwifi_pause)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_defs.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/mrvlwifi.h
    BLOCKS "#define MRVL_EVENT_LINK_LOST" "#define MRVL_REASON_LEAVING")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_frame.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/frame.c
    FUNCTIONS MrvlFrameGetLe16 MrvlEventParse MrvlEventReason)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_key.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/key.c
    FUNCTIONS MrvlKeyPutLe16 MrvlKeyBuild)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_conn.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/conn.c
    FUNCTIONS MrvlIndicateLinkState MrvlIndicateDisassociation MrvlConnectSet11h MrvlConnectRequest MrvlDeauthenticate
    MrvlDisconnectRequest MrvlConnectionLost MrvlSetKey)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_io.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoReorderUpdated MrvlIoResetReorderLocked MrvlIoResetReorder MrvlIoStartTxBa MrvlIoHandleBlockAckEvent
    MrvlIoHandleEvent MrvlIoCountTx MrvlIoProcessBlockAck MrvlIoProcessEvents)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_reorder.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/reorder.c
    BLOCKS "#define MRVL_BA_DELBA_PARAM_END" "#define MRVL_BA_DELBA_PARAM_END"
    FUNCTIONS MrvlBaGetLe16 MrvlBaPutLe16 MrvlReorderInit MrvlReorderTake MrvlReorderAdvance MrvlReorderReleaseInOrder MrvlReorderEnd
    MrvlReorderStart MrvlReorderStop MrvlReorderReset MrvlReorderRx MrvlReorderBar MrvlReorderExpire
    MrvlBaParseAddba MrvlBaBuildAddbaRsp MrvlBaParseAddbaRsp MrvlBaParseDelba MrvlBaParseTimeout MrvlBaBuildDelba
    MrvlTxBaReset MrvlTxBaStreams MrvlTxBaCount MrvlTxBaNextRequest MrvlTxBaRequestDone MrvlTxBaStop MrvlTxBaTimeout MrvlTxBaNextTeardown)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_ps.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/ps.c
    FUNCTIONS MrvlPsPutLe16 MrvlPsValidLevel MrvlPsBuildMode MrvlPsHandleEvent MrvlPsSetLevel)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_oid.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/oid.c
    FUNCTIONS MrvlOidResetRequest MrvlMiniportOidRequest)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_bss.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/bss.c
    FUNCTIONS MrvlScanComplete MrvlScanWorker MrvlOidScanRequest)
add_executable(mrvlwifi_conn t_conn.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_defs.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_frame.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_key.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_conn.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_io.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_oid.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_reorder.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_ps.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_conn_bss.h)
target_compile_options(mrvlwifi_conn PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_conn PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
target_link_libraries(mrvlwifi_conn PRIVATE pthread)
add_test(NAME mrvlwifi.conn COMMAND mrvlwifi_conn)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_defs.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/mrvlwifi.h
    BLOCKS "#define MRVL_CMD_POLL_TRIES" "#define MRVL_CMD_TIMEOUT_MS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/chip.c
    BLOCKS "#define MRVL_HW_SPEC_ADDRESS_OFFSET" "#define MRVL_HW_SPEC_BODY_LENGTH"
    FUNCTIONS MrvlCmdExchangeTimeout MrvlCmdExchange MrvlGetHardwareSpec)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_cmd.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/cmd.c
    FUNCTIONS MrvlPutLe16 MrvlGetLe16 MrvlCmdBuild MrvlCmdParseResponse)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_port.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/port.c
    FUNCTIONS MrvlPortsInit MrvlPortsSetEndPort)
add_executable(mrvlwifi_chip t_chip.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_defs.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_cmd.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_chip_port.h)
target_compile_options(mrvlwifi_chip PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-but-set-variable)
target_include_directories(mrvlwifi_chip PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.chip COMMAND mrvlwifi_chip)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_defs.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/mrvlwifi.h
    BLOCKS "#define MRVL_REG_HOST_INT_RSR" "#define MRVL_MISC_CFG_AUTO_REENABLE")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_io.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoCardInterrupt MrvlIoCompleteSend MrvlIoDequeueSend MrvlIoSendPending MrvlIoFailQueuedSends MrvlIoServiceOnce)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_chip.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/chip.c
    FUNCTIONS MrvlChipDisableInterrupts MrvlChipEnableInterrupts)
add_executable(mrvlwifi_irq t_irq.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_defs.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_io.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_irq_chip.h)
target_compile_options(mrvlwifi_irq PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_irq PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.irq COMMAND mrvlwifi_irq)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_reorder_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/reorder.c
    BLOCKS "#define MRVL_BA_DELBA_PARAM_END" "#define MRVL_BA_DELBA_PARAM_END"
    FUNCTIONS MrvlBaGetLe16 MrvlBaPutLe16 MrvlReorderInit MrvlReorderTake MrvlReorderAdvance MrvlReorderReleaseInOrder MrvlReorderEnd
    MrvlReorderStart MrvlReorderStop MrvlReorderReset MrvlReorderRx MrvlReorderBar MrvlReorderExpire
    MrvlBaParseAddba MrvlBaBuildAddbaRsp MrvlBaParseAddbaRsp MrvlBaParseDelba MrvlBaParseTimeout MrvlBaBuildDelba
    MrvlTxBaReset MrvlTxBaStreams MrvlTxBaCount MrvlTxBaNextRequest MrvlTxBaRequestDone MrvlTxBaStop MrvlTxBaTimeout MrvlTxBaNextTeardown)
add_executable(mrvlwifi_reorder t_reorder.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_reorder_code.h)
target_compile_options(mrvlwifi_reorder PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_reorder PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.reorder COMMAND mrvlwifi_reorder)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rx_port.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/port.c
    FUNCTIONS MrvlPortsInit MrvlPortsLoadRdBitmap MrvlPortsGetRdPort MrvlPortsRdLength MrvlRxAggrReset MrvlRxAggrAdd MrvlRxAggrAddress)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rx_io.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoPortLength MrvlIoReadPacket MrvlIoReadAggr MrvlIoHandleControl MrvlIoDrain)
add_executable(mrvlwifi_rx t_rx.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rx_port.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rx_io.h)
target_compile_options(mrvlwifi_rx PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_rx PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.rx COMMAND mrvlwifi_rx)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rxdata_frame.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/frame.c
    FUNCTIONS MrvlFrameGetLe16 MrvlFrameRxBody MrvlFrameParseRx MrvlFrameAmsduNext MrvlFrameRxPd)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rxdata_io.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoDeliverRx MrvlIoRxNbl MrvlIoHandleAmsdu MrvlIoHandleData)
add_executable(mrvlwifi_rxdata t_rxdata.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rxdata_frame.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_rxdata_io.h)
target_compile_options(mrvlwifi_rxdata PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(mrvlwifi_rxdata PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.rxdata COMMAND mrvlwifi_rxdata)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_defs.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/mrvlwifi.h
    BLOCKS "#define MRVL_CMD_POLL_TRIES" "#define MRVL_CMD_TIMEOUT_MS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_cmd.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/cmd.c
    FUNCTIONS MrvlPutLe16 MrvlGetLe16 MrvlCmdBuild MrvlCmdParseResponse)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/ps.c
    FUNCTIONS MrvlPsPutLe16 MrvlPsGetLe16 MrvlPsValidLevel MrvlPsBuildMode MrvlPsCardAwake MrvlPsInterrupted MrvlPsHandleEvent
    MrvlPsHandleResponse MrvlPsSendSleepConfirmLocked MrvlPsRequestWakeLocked MrvlPsServiceLocked MrvlPsWakeLocked MrvlPsSetLevel)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_io.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/io.c
    FUNCTIONS MrvlIoCardInterrupt MrvlIoHandleControl MrvlIoCompleteSend MrvlIoDequeueSend MrvlIoSendPending MrvlIoFailQueuedSends
    MrvlIoServiceOnce MrvlIoNeedsPoll)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_chip.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi/chip.c
    FUNCTIONS MrvlCmdExchangeTimeout MrvlCmdExchange)
add_executable(mrvlwifi_ps t_ps.c ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_defs.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_cmd.h
    ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_code.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_io.h ${CMAKE_CURRENT_BINARY_DIR}/mrvlwifi_ps_chip.h)
target_compile_options(mrvlwifi_ps PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-but-set-variable)
target_include_directories(mrvlwifi_ps PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/mrvlwifi)
add_test(NAME mrvlwifi.ps COMMAND mrvlwifi_ps)
