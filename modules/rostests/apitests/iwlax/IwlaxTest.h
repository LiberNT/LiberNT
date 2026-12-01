/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     User-mode NDIS/kernel test harness for the iwlax miniport
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

#include <apitest.h>

#define WIN32_NO_STATUS
#define NDIS_SUPPORT_NDIS6                      1
#include <windot11.h>
#include <ndk/ntndk.h>

#define UNIT_TEST

typedef PVOID NDIS_HANDLE;
typedef INT NDIS_STATUS;
typedef ULONG NDIS_PORT_NUMBER;
typedef PHYSICAL_ADDRESS NDIS_PHYSICAL_ADDRESS, *PNDIS_PHYSICAL_ADDRESS;
typedef CM_PARTIAL_RESOURCE_LIST NDIS_RESOURCE_LIST, *PNDIS_RESOURCE_LIST;

typedef UCHAR KIRQL, *PKIRQL;
typedef ULONG_PTR KSPIN_LOCK, *PKSPIN_LOCK;
typedef PVOID PKTHREAD;

#ifndef PASSIVE_LEVEL
#define PASSIVE_LEVEL                           0
#define DISPATCH_LEVEL                          2
#endif

#ifndef NonPagedPoolNx
#define NonPagedPoolNx                          512
#endif

#ifndef LowPagePriority
#define LowPagePriority                         0
#endif

#ifndef Executive
#define Executive                               0
#endif

typedef struct _KEVENT
{
    struct
    {
        UCHAR Type;
        LONG SignalState;
    } Header;
} KEVENT, *PKEVENT;

typedef struct _MDL
{
    struct _MDL *Next;
    PVOID StartVa;
    ULONG ByteCount;
    ULONG ByteOffset;
} MDL, *PMDL;

#ifndef IO_NO_INCREMENT
#define IO_NO_INCREMENT                         0
#endif
#ifndef IO_NETWORK_INCREMENT
#define IO_NETWORK_INCREMENT                    2
#endif

#define NDIS_STATUS_SUCCESS                     ((NDIS_STATUS)STATUS_SUCCESS)
#define NDIS_STATUS_PENDING                     ((NDIS_STATUS)STATUS_PENDING)
#define NDIS_STATUS_FAILURE                     ((NDIS_STATUS)STATUS_UNSUCCESSFUL)
#define NDIS_STATUS_RESOURCES                   ((NDIS_STATUS)STATUS_INSUFFICIENT_RESOURCES)
#define NDIS_STATUS_NOT_SUPPORTED               ((NDIS_STATUS)STATUS_NOT_SUPPORTED)
#define NDIS_STATUS_REQUEST_ABORTED             ((NDIS_STATUS)0xC001000CL)
#define NDIS_STATUS_INVALID_LENGTH              ((NDIS_STATUS)0xC0010014L)
#define NDIS_STATUS_INVALID_DATA                ((NDIS_STATUS)0xC0010015L)
#define NDIS_STATUS_BUFFER_TOO_SHORT            ((NDIS_STATUS)0xC0010016L)
#define NDIS_STATUS_ADAPTER_REMOVED             ((NDIS_STATUS)0xC0010018L)
#define NDIS_STATUS_INVALID_STATE               ((NDIS_STATUS)STATUS_INVALID_DEVICE_STATE)
#define NDIS_STATUS_MEDIA_DISCONNECTED          ((NDIS_STATUS)STATUS_NDIS_MEDIA_DISCONNECTED)
#define NDIS_STATUS_PAUSED                      ((NDIS_STATUS)STATUS_NDIS_PAUSED)
#define NDIS_STATUS_DOT11_MEDIA_IN_USE          ((NDIS_STATUS)STATUS_NDIS_DOT11_MEDIA_IN_USE)
#define NDIS_STATUS_DOT11_POWER_STATE_INVALID   ((NDIS_STATUS)STATUS_NDIS_DOT11_POWER_STATE_INVALID)
#define NDIS_STATUS_LINK_STATE                  ((NDIS_STATUS)0x40010017L)

#ifndef NDIS_STATUS_DOT11_SCAN_CONFIRM
#define NDIS_STATUS_DOT11_SCAN_CONFIRM              ((NDIS_STATUS)0x40030000L)
#define NDIS_STATUS_DOT11_ASSOCIATION_START         ((NDIS_STATUS)0x40030002L)
#define NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION    ((NDIS_STATUS)0x40030003L)
#define NDIS_STATUS_DOT11_CONNECTION_START          ((NDIS_STATUS)0x40030004L)
#define NDIS_STATUS_DOT11_CONNECTION_COMPLETION     ((NDIS_STATUS)0x40030005L)
#define NDIS_STATUS_DOT11_DISASSOCIATION            ((NDIS_STATUS)0x40030008L)
#endif

#ifndef OID_GEN_STATISTICS
#define OID_GEN_STATISTICS                      0x00020106
#endif

#ifndef NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA
#define NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA     0x00000001
#define NDIS_MAC_OPTION_TRANSFERS_NOT_PEND      0x00000004
#define NDIS_MAC_OPTION_NO_LOOPBACK             0x00000008
#endif

#define NDIS_STATISTICS_INFO_REVISION_1                         1
#define NDIS_SIZEOF_STATISTICS_INFO_REVISION_1                  sizeof(NDIS_STATISTICS_INFO)
#define NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_RCV         0x00000001
#define NDIS_STATISTICS_FLAGS_VALID_RCV_ERROR                   0x00000020
#define NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_XMIT        0x00000040
#define NDIS_STATISTICS_FLAGS_VALID_XMIT_ERROR                  0x00000400

#define NDIS_DEFAULT_PORT_NUMBER                0
#define NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL       0x00000001
#define NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL 0x00000001

#define NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION                     0x83
#define NDIS_SG_DMA_DESCRIPTION_REVISION_1                      1
#define NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1               sizeof(NDIS_SG_DMA_DESCRIPTION)
#define NDIS_SG_DMA_64_BIT_ADDRESS                              0x00000001

#define NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT                     0x84
#define NDIS_MINIPORT_INTERRUPT_REVISION_1                      1
#define NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1 sizeof(NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS)
#define NDIS_CONNECT_MESSAGE_BASED                              1

#ifndef PCI_WHICHSPACE_CONFIG
#define PCI_WHICHSPACE_CONFIG                   0
#define PCI_STATUS_CAPABILITIES_LIST            0x0010
#define PCI_CAPABILITY_ID_MSIX                  0x11

typedef struct _PCI_COMMON_HEADER
{
    USHORT VendorID;
    USHORT DeviceID;
    USHORT Command;
    USHORT Status;
    UCHAR RevisionID;
    UCHAR ProgIf;
    UCHAR SubClass;
    UCHAR BaseClass;
    UCHAR CacheLineSize;
    UCHAR LatencyTimer;
    UCHAR HeaderType;
    UCHAR BIST;
    union
    {
        struct
        {
            ULONG BaseAddresses[6];
            ULONG CIS;
            USHORT SubVendorID;
            USHORT SubSystemID;
            ULONG ROMBaseAddress;
            UCHAR CapabilitiesPtr;
            UCHAR Reserved1[3];
            ULONG Reserved2;
            UCHAR InterruptLine;
            UCHAR InterruptPin;
            UCHAR MinimumGrant;
            UCHAR MaximumLatency;
        } type0;
    } u;
} PCI_COMMON_HEADER, *PPCI_COMMON_HEADER;

typedef struct _PCI_COMMON_CONFIG
{
    PCI_COMMON_HEADER;
    UCHAR DeviceSpecific[192];
} PCI_COMMON_CONFIG, *PPCI_COMMON_CONFIG;
#endif

typedef enum _NDIS_NET_BUFFER_LIST_INFO
{
    MediaSpecificInformation = 0,
    MaxNetBufferListInfo
} NDIS_NET_BUFFER_LIST_INFO;

typedef struct _NET_BUFFER
{
    struct _NET_BUFFER *Next;
    PMDL CurrentMdl;
    ULONG CurrentMdlOffset;
    ULONG DataLength;
} NET_BUFFER, *PNET_BUFFER;

typedef struct _NET_BUFFER_LIST
{
    struct _NET_BUFFER_LIST *Next;
    PNET_BUFFER FirstNetBuffer;
    NDIS_HANDLE SourceHandle;
    NDIS_STATUS Status;
    PVOID MiniportReserved[2];
    PVOID NetBufferListInfo[MaxNetBufferListInfo];
} NET_BUFFER_LIST, *PNET_BUFFER_LIST;

typedef enum _NDIS_REQUEST_TYPE
{
    NdisRequestQueryInformation,
    NdisRequestSetInformation,
    NdisRequestQueryStatistics,
    NdisRequestOpen,
    NdisRequestClose,
    NdisRequestSend,
    NdisRequestTransferData,
    NdisRequestReset,
    NdisRequestGeneric1,
    NdisRequestGeneric2,
    NdisRequestGeneric3,
    NdisRequestGeneric4,
    NdisRequestMethod
} NDIS_REQUEST_TYPE, *PNDIS_REQUEST_TYPE;

typedef struct _NDIS_STATISTICS_INFO
{
    NDIS_OBJECT_HEADER Header;
    ULONG SupportedStatistics;
    ULONG64 ifInDiscards;
    ULONG64 ifInErrors;
    ULONG64 ifHCInOctets;
    ULONG64 ifHCInUcastPkts;
    ULONG64 ifHCInMulticastPkts;
    ULONG64 ifHCInBroadcastPkts;
    ULONG64 ifHCOutOctets;
    ULONG64 ifHCOutUcastPkts;
    ULONG64 ifHCOutMulticastPkts;
    ULONG64 ifHCOutBroadcastPkts;
    ULONG64 ifOutErrors;
    ULONG64 ifOutDiscards;
    ULONG64 ifHCInUcastOctets;
    ULONG64 ifHCInMulticastOctets;
    ULONG64 ifHCInBroadcastOctets;
    ULONG64 ifHCOutUcastOctets;
    ULONG64 ifHCOutMulticastOctets;
    ULONG64 ifHCOutBroadcastOctets;
} NDIS_STATISTICS_INFO, *PNDIS_STATISTICS_INFO;

typedef struct _NDIS_OID_REQUEST
{
    NDIS_OBJECT_HEADER Header;
    NDIS_REQUEST_TYPE RequestType;
    NDIS_PORT_NUMBER PortNumber;
    UINT Timeout;
    PVOID RequestId;
    NDIS_HANDLE RequestHandle;
    union _REQUEST_DATA
    {
        struct _QUERY
        {
            NDIS_OID Oid;
            PVOID InformationBuffer;
            UINT InformationBufferLength;
            UINT BytesWritten;
            UINT BytesNeeded;
        } QUERY_INFORMATION;
        struct _SET
        {
            NDIS_OID Oid;
            PVOID InformationBuffer;
            UINT InformationBufferLength;
            UINT BytesRead;
            UINT BytesNeeded;
        } SET_INFORMATION;
        struct _METHOD
        {
            NDIS_OID Oid;
            PVOID InformationBuffer;
            ULONG InputBufferLength;
            ULONG OutputBufferLength;
            ULONG MethodId;
            UINT BytesWritten;
            UINT BytesRead;
            UINT BytesNeeded;
        } METHOD_INFORMATION;
    } DATA;
} NDIS_OID_REQUEST, *PNDIS_OID_REQUEST;

typedef struct _NDIS_SG_DMA_DESCRIPTION
{
    NDIS_OBJECT_HEADER Header;
    ULONG Flags;
    ULONG MaximumPhysicalMapping;
} NDIS_SG_DMA_DESCRIPTION, *PNDIS_SG_DMA_DESCRIPTION;

typedef struct _NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS
{
    NDIS_OBJECT_HEADER Header;
    PVOID InterruptHandler;
    PVOID InterruptDpcHandler;
    PVOID DisableInterruptHandler;
    PVOID EnableInterruptHandler;
    BOOLEAN MsiSupported;
    PVOID MessageInterruptHandler;
    PVOID MessageInterruptDpcHandler;
    PVOID DisableMessageInterruptHandler;
    PVOID EnableMessageInterruptHandler;
    ULONG InterruptType;
} NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS, *PNDIS_MINIPORT_INTERRUPT_CHARACTERISTICS;

#define NET_BUFFER_NEXT_NB(Nb)                  ((Nb)->Next)
#define NET_BUFFER_CURRENT_MDL(Nb)              ((Nb)->CurrentMdl)
#define NET_BUFFER_CURRENT_MDL_OFFSET(Nb)       ((Nb)->CurrentMdlOffset)
#define NET_BUFFER_DATA_LENGTH(Nb)              ((Nb)->DataLength)
#define NET_BUFFER_LIST_NEXT_NBL(Nbl)           ((Nbl)->Next)
#define NET_BUFFER_LIST_FIRST_NB(Nbl)           ((Nbl)->FirstNetBuffer)
#define NET_BUFFER_LIST_STATUS(Nbl)             ((Nbl)->Status)
#define NET_BUFFER_LIST_INFO(Nbl, Id)           ((Nbl)->NetBufferListInfo[(Id)])

#define MmGetSystemAddressForMdlSafe(Mdl, Prio) ((PVOID)((PUCHAR)(Mdl)->StartVa + (Mdl)->ByteOffset))
#define MmGetMdlByteCount(Mdl)                  ((Mdl)->ByteCount)

#define KeMemoryBarrier()                       MemoryBarrier()
#define READ_REGISTER_ULONG(Reg)                (*(Reg))
#define WRITE_REGISTER_ULONG(Reg, Val)          (*(Reg) = (Val))
#define WRITE_REGISTER_UCHAR(Reg, Val)          (*(Reg) = (Val))

KIRQL TestGetCurrentIrql(VOID);
VOID TestSetCurrentIrql(_In_ KIRQL Irql);
VOID TestInitializeSpinLock(_Out_ PKSPIN_LOCK SpinLock);
VOID TestAcquireSpinLock(_Inout_ PKSPIN_LOCK SpinLock, _Out_ PKIRQL OldIrql);
VOID TestReleaseSpinLock(_Inout_ PKSPIN_LOCK SpinLock, _In_ KIRQL NewIrql);
VOID TestAcquireSpinLockAtDpcLevel(_Inout_ PKSPIN_LOCK SpinLock);
VOID TestReleaseSpinLockFromDpcLevel(_Inout_ PKSPIN_LOCK SpinLock);
VOID TestInitializeEvent(_Out_ PKEVENT Event, _In_ EVENT_TYPE Type, _In_ BOOLEAN State);
LONG TestSetEvent(_Inout_ PKEVENT Event, _In_ KPRIORITY Increment, _In_ BOOLEAN Wait);
VOID TestClearEvent(_Inout_ PKEVENT Event);
NTSTATUS TestWaitForSingleObject(_In_ PVOID Object, _In_ ULONG Reason, _In_ KPROCESSOR_MODE Mode, _In_ BOOLEAN Alertable, _In_opt_ PLARGE_INTEGER Timeout);
ULONGLONG TestQueryInterruptTime(VOID);
VOID TestStallExecutionProcessor(_In_ ULONG MicroSeconds);

PVOID TestExAllocatePoolZero(_In_ ULONG PoolType, _In_ SIZE_T NumberOfBytes, _In_ ULONG Tag);
VOID TestExFreePoolWithTag(_In_ PVOID P, _In_ ULONG Tag);

PMDL TestNdisAllocateMdl(_In_ NDIS_HANDLE Handle, _In_ PVOID VirtualAddress, _In_ ULONG Length);
VOID TestNdisFreeMdl(_In_ PMDL Mdl);
PNET_BUFFER_LIST TestNdisAllocateNetBufferAndNetBufferList(_In_ NDIS_HANDLE Pool, _In_ USHORT ContextSize, _In_ USHORT ContextBackFill, _In_opt_ PMDL MdlChain, _In_ ULONG DataOffset, _In_ SIZE_T DataLength);
VOID TestNdisFreeNetBufferList(_In_ PNET_BUFFER_LIST Nbl);
VOID TestNdisMIndicateReceiveNetBufferLists(_In_ NDIS_HANDLE Handle, _In_ PNET_BUFFER_LIST Nbls, _In_ ULONG PortNumber, _In_ ULONG Count, _In_ ULONG Flags);
VOID TestNdisMSendNetBufferListsComplete(_In_ NDIS_HANDLE Handle, _In_ PNET_BUFFER_LIST Nbls, _In_ ULONG Flags);
VOID TestNdisMPauseComplete(_In_ NDIS_HANDLE Handle);
VOID TestNdisMOidRequestComplete(_In_ NDIS_HANDLE Handle, _In_ PNDIS_OID_REQUEST Request, _In_ NDIS_STATUS Status);

VOID TestNdisMAllocateSharedMemory(_In_ NDIS_HANDLE Handle, _In_ ULONG Length, _In_ BOOLEAN Cached, _Out_ PVOID *Va, _Out_ PNDIS_PHYSICAL_ADDRESS Pa);
VOID TestNdisMFreeSharedMemory(_In_ NDIS_HANDLE Handle, _In_ ULONG Length, _In_ BOOLEAN Cached, _In_ PVOID Va, _In_ NDIS_PHYSICAL_ADDRESS Pa);
NDIS_STATUS TestNdisMMapIoSpace(_Out_ PVOID *Va, _In_ NDIS_HANDLE Handle, _In_ NDIS_PHYSICAL_ADDRESS Pa, _In_ ULONG Length);
VOID TestNdisMUnmapIoSpace(_In_ NDIS_HANDLE Handle, _In_ PVOID Va, _In_ ULONG Length);
ULONG TestNdisMGetBusData(_In_ NDIS_HANDLE Handle, _In_ ULONG WhichSpace, _In_ ULONG Offset, _Out_writes_bytes_(Length) PVOID Buffer, _In_ ULONG Length);
NDIS_STATUS TestNdisMRegisterScatterGatherDma(_In_ NDIS_HANDLE Handle, _In_ PNDIS_SG_DMA_DESCRIPTION Desc, _Out_ NDIS_HANDLE *DmaHandle);
VOID TestNdisMDeregisterScatterGatherDma(_In_ NDIS_HANDLE DmaHandle);
NDIS_STATUS TestNdisMRegisterInterruptEx(_In_ NDIS_HANDLE Handle, _In_ NDIS_HANDLE Context, _In_ PNDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Chars, _Out_ NDIS_HANDLE *IntHandle);
VOID TestNdisMDeregisterInterruptEx(_In_ NDIS_HANDLE IntHandle);

#define KeGetCurrentIrql                        TestGetCurrentIrql
#define KeInitializeSpinLock                    TestInitializeSpinLock
#define KeAcquireSpinLock                       TestAcquireSpinLock
#define KeReleaseSpinLock                       TestReleaseSpinLock
#define KeAcquireSpinLockAtDpcLevel             TestAcquireSpinLockAtDpcLevel
#define KeReleaseSpinLockFromDpcLevel           TestReleaseSpinLockFromDpcLevel
#define KeInitializeEvent                       TestInitializeEvent
#define KeSetEvent                              TestSetEvent
#define KeClearEvent                            TestClearEvent
#define KeWaitForSingleObject                   TestWaitForSingleObject
#define KeQueryInterruptTime                    TestQueryInterruptTime
#define KeStallExecutionProcessor               TestStallExecutionProcessor
#define KeFlushQueuedDpcs()                     ((VOID)0)
#define ExAllocatePoolZero                      TestExAllocatePoolZero
#define ExFreePoolWithTag                       TestExFreePoolWithTag
#define NdisAllocateMdl                         TestNdisAllocateMdl
#define NdisFreeMdl                             TestNdisFreeMdl
#define NdisAllocateNetBufferAndNetBufferList   TestNdisAllocateNetBufferAndNetBufferList
#define NdisFreeNetBufferList                   TestNdisFreeNetBufferList
#define NdisMIndicateReceiveNetBufferLists      TestNdisMIndicateReceiveNetBufferLists
#define NdisMSendNetBufferListsComplete         TestNdisMSendNetBufferListsComplete
#define NdisMPauseComplete                      TestNdisMPauseComplete
#define NdisMOidRequestComplete                 TestNdisMOidRequestComplete
#define NdisMAllocateSharedMemory               TestNdisMAllocateSharedMemory
#define NdisMFreeSharedMemory                   TestNdisMFreeSharedMemory
#define NdisMMapIoSpace                         TestNdisMMapIoSpace
#define NdisMUnmapIoSpace                       TestNdisMUnmapIoSpace
#define NdisMGetBusData                         TestNdisMGetBusData
#define NdisMRegisterScatterGatherDma           TestNdisMRegisterScatterGatherDma
#define NdisMDeregisterScatterGatherDma         TestNdisMDeregisterScatterGatherDma
#define NdisMRegisterInterruptEx                TestNdisMRegisterInterruptEx
#define NdisMDeregisterInterruptEx              TestNdisMDeregisterInterruptEx

#include "iwlax.h"

#define TEST_MAX_CAPTURED_CMDS                  32
#define TEST_MAX_CMD_BYTES                      512

typedef struct _TEST_CMD_RECORD
{
    UCHAR Group;
    UCHAR Command;
    UCHAR Version;
    USHORT Length;
    UCHAR Data[TEST_MAX_CMD_BYTES];
} TEST_CMD_RECORD, *PTEST_CMD_RECORD;

typedef NTSTATUS (*PTEST_CMD_HANDLER)(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ UCHAR Version,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ USHORT Length,
    _Out_writes_bytes_opt_(ResponseLength) PVOID Response,
    _In_ ULONG ResponseLength,
    _Out_opt_ PULONG ReturnedLength);

typedef ULONG (*PTEST_REG_READ_HANDLER)(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset);

typedef struct _TEST_HARNESS
{
    KIRQL Irql;
    ULONGLONG InterruptTime;
    ULONG CmdCount;
    TEST_CMD_RECORD Cmds[TEST_MAX_CAPTURED_CMDS];
    PTEST_CMD_HANDLER CmdHandler;
    PTEST_REG_READ_HANDLER RegReadHandler;

    ULONG LastRegOffset;
    ULONG LastRegValue;
    ULONG RegWriteCount;

    ULONG RxNotifCount;
    UCHAR LastNotifGroup;
    UCHAR LastNotifCommand;
    USHORT LastNotifSequence;
    ULONG LastNotifLength;

    PNET_BUFFER_LIST IndicatedRxHead;
    ULONG IndicatedRxCount;
    PNET_BUFFER_LIST CompletedTxHead;
    ULONG CompletedTxCount;
    ULONG PauseCompleteCount;

    ULONG OidCompleteCount;
    PNDIS_OID_REQUEST LastCompletedOid;
    NDIS_STATUS LastOidCompleteStatus;

    ULONG StatusCount;
    NDIS_STATUS LastStatusCode;
    ULONG LastStatusSize;
    UCHAR LastStatusBuffer[256];
    BOOLEAN ConnectedState;

    BOOLEAN SessionArmed;
    NTSTATUS SessionWaitResult;
} TEST_HARNESS;

extern TEST_HARNESS g_Test;

VOID TestResetHarness(_Out_ PIWL_ADAPTER Adapter);
VOID TestPopulateQuFirmwareVersions(_Out_ PIWL_FIRMWARE Firmware);
