/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the AR928X and RT2800 USB receive filter, replay counters, key installation and transmit protection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rsna_ccmp.h"

#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define _In_reads_bytes_(x)
#define _In_reads_bytes_opt_(x)
#define _Inout_updates_bytes_(x)
#define _Out_writes_bytes_(x)
#define NTAPI

typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef char CHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG;
typedef uint64_t ULONGLONG, ULONG64, *PULONGLONG;
typedef void VOID, *PVOID;
typedef int NTSTATUS;
typedef int NDIS_STATUS;
typedef ULONG DOT11_CIPHER_ALGORITHM;
typedef UCHAR DOT11_MAC_ADDRESS[6];
typedef struct { ULONG LowPart; LONG HighPart; } NDIS_PHYSICAL_ADDRESS;

#define TRUE 1
#define FALSE 0
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define min(a, b) ((a) < (b) ? (a) : (b))
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define RtlCopyMemory memcpy
#define RtlMoveMemory memmove
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlSecureZeroMemory(d, n) memset((d), 0, (n))
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
#define DPRINT1(...) do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define InterlockedIncrement(p) (++*(p))
#define C_ASSERT(e) _Static_assert(e, #e)

static int Failures;
#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "ASSERT %s line %d\n", #x, __LINE__); abort(); } } while (0)

#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define NDIS_STATUS_RESOURCES ((NDIS_STATUS)0xC000009A)
#define NDIS_STATUS_NOT_SUPPORTED ((NDIS_STATUS)0xC00000BB)
#define NDIS_STATUS_INVALID_LENGTH ((NDIS_STATUS)0xC0010014)
#define NDIS_STATUS_INVALID_DATA ((NDIS_STATUS)0xC0010015)

#define DOT11_CIPHER_ALGO_NONE 0x00
#define DOT11_CIPHER_ALGO_WEP40 0x01
#define DOT11_CIPHER_ALGO_TKIP 0x02
#define DOT11_CIPHER_ALGO_CCMP 0x04
#define DOT11_CIPHER_ALGO_WEP104 0x05
#define DOT11_CIPHER_ALGO_BIP 0x06
#define DOT11_CIPHER_ALGO_WEP 0x101

#define DOT11_EXEMPT_NO_EXEMPTION 0
#define DOT11_EXEMPT_ALWAYS 1
#define DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE 2
#define DOT11_EXEMPT_UNICAST 1
#define DOT11_EXEMPT_MULTICAST 2
#define DOT11_EXEMPT_BOTH 3
#define NDIS_OBJECT_TYPE_DEFAULT 0x80
#define DOT11_PRIVACY_EXEMPTION_LIST_REVISION_1 1

#ifndef ATHN_NTXBUFS
#define ATHN_NTXBUFS 64
#endif

typedef struct { UCHAR Type; UCHAR Revision; USHORT Size; } NDIS_OBJECT_HEADER;

typedef struct DOT11_PRIVACY_EXEMPTION {
    USHORT usEtherType;
    USHORT usExemptionActionType;
    USHORT usExemptionPacketType;
} DOT11_PRIVACY_EXEMPTION, *PDOT11_PRIVACY_EXEMPTION;

typedef struct DOT11_PRIVACY_EXEMPTION_LIST {
    NDIS_OBJECT_HEADER Header;
    ULONG uNumOfEntries;
    ULONG uTotalNumOfEntries;
    DOT11_PRIVACY_EXEMPTION PrivacyExemptionEntries[1];
} DOT11_PRIVACY_EXEMPTION_LIST, *PDOT11_PRIVACY_EXEMPTION_LIST;

typedef struct DOT11_BYTE_ARRAY {
    NDIS_OBJECT_HEADER Header;
    ULONG uNumOfBytes;
    ULONG uTotalNumOfBytes;
    UCHAR ucBuffer[1];
} DOT11_BYTE_ARRAY, *PDOT11_BYTE_ARRAY;

typedef struct DOT11_CIPHER_DEFAULT_KEY_VALUE {
    NDIS_OBJECT_HEADER Header;
    ULONG uKeyIndex;
    DOT11_CIPHER_ALGORITHM AlgorithmId;
    DOT11_MAC_ADDRESS MacAddr;
    BOOLEAN bDelete;
    BOOLEAN bStatic;
    USHORT usKeyLength;
    UCHAR ucKey[1];
} DOT11_CIPHER_DEFAULT_KEY_VALUE, *PDOT11_CIPHER_DEFAULT_KEY_VALUE;

typedef struct DOT11_CIPHER_KEY_MAPPING_KEY_VALUE {
    DOT11_MAC_ADDRESS PeerMacAddr;
    DOT11_CIPHER_ALGORITHM AlgorithmId;
    ULONG Direction;
    BOOLEAN bDelete;
    BOOLEAN bStatic;
    USHORT usKeyLength;
    UCHAR ucKey[1];
} DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, *PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE;

typedef struct DOT11_KEY_ALGO_TKIP_MIC {
    UCHAR ucIV48Counter[6];
    ULONG ulTKIPKeyLength;
    ULONG ulMICKeyLength;
    UCHAR ucTKIPMICKeys[1];
} DOT11_KEY_ALGO_TKIP_MIC, *PDOT11_KEY_ALGO_TKIP_MIC;

typedef struct DOT11_KEY_ALGO_CCMP {
    UCHAR ucIV48Counter[6];
    ULONG ulCCMPKeyLength;
    UCHAR ucCCMPKey[1];
} DOT11_KEY_ALGO_CCMP, *PDOT11_KEY_ALGO_CCMP;

typedef struct DOT11_KEY_ALGO_BIP {
    UCHAR ucIPN[6];
    ULONG ulBIPKeyLength;
    UCHAR ucBIPKey[1];
} DOT11_KEY_ALGO_BIP, *PDOT11_KEY_ALGO_BIP;

typedef struct { int Held; } NDIS_SPIN_LOCK;

static void NdisAcquireSpinLock(NDIS_SPIN_LOCK* Lock)
{
    ASSERT(!Lock->Held);
    Lock->Held = 1;
}

static void NdisReleaseSpinLock(NDIS_SPIN_LOCK* Lock)
{
    ASSERT(Lock->Held);
    Lock->Held = 0;
}

typedef struct _NET_BUFFER { PUCHAR Data; ULONG Length; } NET_BUFFER, *PNET_BUFFER;
typedef struct _NET_BUFFER_LIST NET_BUFFER_LIST, *PNET_BUFFER_LIST;
#define NET_BUFFER_DATA_LENGTH(n) ((n)->Length)

static PVOID NdisGetDataBuffer(PNET_BUFFER NetBuffer, ULONG Length, PVOID Storage, ULONG Align, ULONG Offset)
{
    (void)Storage; (void)Align; (void)Offset;
    ASSERT(Length <= NetBuffer->Length);
    return NetBuffer->Data;
}

LINK_STATE_TYPE

#ifdef DRIVER_RT2800USB
typedef void* USBD_PIPE_HANDLE;
typedef void* PIO_COMPLETION_ROUTINE;
typedef struct _ATHN_ADAPTER ATHN_ADAPTER, *PATHN_ADAPTER;
typedef struct _ATHN_URB_CONTEXT {
    PATHN_ADAPTER Adapter;
    PUCHAR Buffer;
    PNET_BUFFER_LIST Nbl;
    BOOLEAN InUse;
} ATHN_URB_CONTEXT, *PATHN_URB_CONTEXT;
#else
struct ar_tx_desc { ULONG ds_link; UCHAR pad[124]; };
typedef struct _ATHN_TX_SLOT { PNET_BUFFER_LIST Nbl; BOOLEAN InUse; } ATHN_TX_SLOT;
#endif

#ifdef DRIVER_RT2800USB
struct _ATHN_ADAPTER {
#else
typedef struct _ATHN_ADAPTER {
#endif
    NDIS_SPIN_LOCK Lock;
    NDIS_SPIN_LOCK TxLock;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    ULONG64 RxError;
    ULONG64 TxBytes;
    LONG TxPending;
#ifdef DRIVER_RT2800USB
    ATHN_LINK_STATE LinkState;
    DOT11_CIPHER_ALGORITHM MulticastCipher;
    ULONG CurrentChannel;
    USBD_PIPE_HANDLE BulkOutPipe;
#else
    struct ar_tx_desc* TxDescriptors;
    NDIS_PHYSICAL_ADDRESS TxDescriptorsAddress;
    PUCHAR TxBufferVa[ATHN_NTXBUFS];
    NDIS_PHYSICAL_ADDRESS TxBufferPa[ATHN_NTXBUFS];
    ATHN_TX_SLOT Tx[ATHN_NTXBUFS];
    ULONG TxHead;
    ULONG TxQueued;
    BOOLEAN TxStopped;
#endif
    ADAPTER_KEY_STATE
#ifdef DRIVER_RT2800USB
};
#else
} ATHN_ADAPTER, *PATHN_ADAPTER;
#endif

static ULONG Delivered;
static UCHAR DeliveredFrame[4096];
static ULONG DeliveredLength;
static ULONG Transmitted;
static UCHAR TransmittedFrame[4096];
static ULONG TransmittedLength;

static void AthnMlmeReceive(PATHN_ADAPTER Adapter, const UCHAR* Frame, ULONG Length, LONG Rssi, BOOLEAN HwDecrypted)
{
    (void)Adapter; (void)Frame; (void)Length; (void)Rssi; (void)HwDecrypted;
}

static void AthnReceiveData(PATHN_ADAPTER Adapter, const UCHAR* Frame, ULONG Length, LONG Rssi, ULONG Rate)
{
    (void)Adapter; (void)Rssi; (void)Rate;
    ASSERT(Length <= sizeof(DeliveredFrame));
    memcpy(DeliveredFrame, Frame, Length);
    DeliveredLength = Length;
    Delivered++;
}

static ULONG HardwareKeyWrites;

static NTSTATUS AthnInstallKey(PATHN_ADAPTER Adapter, BOOLEAN Pairwise, ULONG KeyIndex, ULONG Cipher,
                               const UCHAR* Key, ULONG KeyLength, const UCHAR* Peer)
{
    (void)KeyIndex; (void)Cipher; (void)Key; (void)KeyLength; (void)Peer;
#ifdef DRIVER_RT2800USB
    HardwareKeyWrites++;
    if (Pairwise)
        Adapter->PairwiseKeyInstalled = TRUE;
    return STATUS_SUCCESS;
#else
    (void)Adapter; (void)Pairwise;
    return STATUS_NOT_SUPPORTED;
#endif
}

static void AthnRemoveKeys(PATHN_ADAPTER Adapter)
{
    Adapter->MgmtKeyValid = FALSE;
    memset(Adapter->GroupKeyValid, 0, sizeof(Adapter->GroupKeyValid));
}

#ifdef DRIVER_RT2800USB
static UCHAR UrbBuffer[4096];
static ATHN_URB_CONTEXT Urb;

static LONG AthnRssiFromRxwi(PATHN_ADAPTER Adapter, ULONG Rxwi2, ULONG Channel)
{
    (void)Adapter; (void)Rxwi2; (void)Channel;
    return -40;
}

static PATHN_URB_CONTEXT AthnAcquireTx(PATHN_ADAPTER Adapter)
{
    ASSERT(!Urb.InUse);
    Urb.Adapter = Adapter;
    Urb.Buffer = UrbBuffer;
    Urb.InUse = TRUE;
    return &Urb;
}

static void AthnReleaseTx(PATHN_ADAPTER Adapter, PATHN_URB_CONTEXT Tx)
{
    (void)Adapter;
    ASSERT(Tx->InUse);
    Tx->InUse = FALSE;
}

static void AthnTransmitRate(PATHN_ADAPTER Adapter, BOOLEAN Management, PULONG PhyMode, PULONG Mcs)
{
    (void)Adapter; (void)Management;
    *PhyMode = 0;
    *Mcs = 0;
}

static void AthnTransmitComplete(void)
{
}

static void AthnSubmitBulk(PATHN_URB_CONTEXT Tx, USBD_PIPE_HANDLE Pipe, ULONG Length, BOOLEAN In, PIO_COMPLETION_ROUTINE Completion)
{
    ULONG Txwi1;

    (void)Pipe; (void)Length; (void)In; (void)Completion;
    memcpy(&Txwi1, Tx->Buffer + ATHN_TXINFO_SIZE + 4, sizeof(Txwi1));
    TransmittedLength = (Txwi1 >> ATHN_TXWI_W1_LENGTH_SHIFT) & 0xfff;
    ASSERT(TransmittedLength <= sizeof(TransmittedFrame));
    memcpy(TransmittedFrame, Tx->Buffer + ATHN_TXINFO_SIZE + ATHN_TXWI_SIZE, TransmittedLength);
    Transmitted++;
    Tx->InUse = FALSE;
}
#else
static void AthnSetupTxDescriptor(PATHN_ADAPTER Adapter, struct ar_tx_desc* Descriptor, ULONG BufferAddress,
                                  const UCHAR* Frame, ULONG Length, BOOLEAN Management)
{
    (void)Adapter; (void)Descriptor; (void)BufferAddress; (void)Management;
    ASSERT(Length <= sizeof(TransmittedFrame));
    memcpy(TransmittedFrame, Frame, Length);
    TransmittedLength = Length;
    Transmitted++;
}

static void AthnStartTxQueue(PATHN_ADAPTER Adapter, struct ar_tx_desc* Previous, ULONG DescriptorAddress)
{
    (void)Adapter; (void)Previous; (void)DescriptorAddress;
}
#endif

#define PRODUCTION_UNDER_TEST 1

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)

static const UCHAR Bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Station[6] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee };
static const UCHAR Broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const UCHAR PairwiseKey[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const UCHAR OtherPairwiseKey[16] = { 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
static const UCHAR GroupKey[16] = { 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f };

static ATHN_ADAPTER Adapter;
#ifndef DRIVER_RT2800USB
static struct ar_tx_desc Descriptors[ATHN_NTXBUFS];
static UCHAR TxBuffers[ATHN_NTXBUFS][4096];
#endif

typedef struct
{
    const UCHAR* Destination;
    BOOLEAN Qos;
    UCHAR Tid;
    BOOLEAN Amsdu;
    BOOLEAN MoreFragments;
    UCHAR Fragment;
    USHORT EtherType;
} FRAME_SHAPE;

static ULONG BuildPlain(UCHAR* Frame, const FRAME_SHAPE* Shape)
{
    ULONG Length = 24;

    memset(Frame, 0, 64);
    Frame[0] = Shape->Qos ? 0x88 : 0x08;
    Frame[1] = 0x02 | (Shape->MoreFragments ? 0x04 : 0);
    memcpy(Frame + 4, Shape->Destination, 6);
    memcpy(Frame + 10, Bssid, 6);
    memcpy(Frame + 16, Bssid, 6);
    Frame[22] = (UCHAR)(0x10 | (Shape->Fragment & 0x0f));
    if (Shape->Qos)
    {
        Frame[24] = (UCHAR)((Shape->Tid & 0x0f) | (Shape->Amsdu ? 0x80 : 0));
        Frame[25] = 0;
        Length += 2;
    }
    Frame[Length + 0] = 0xaa;
    Frame[Length + 1] = 0xaa;
    Frame[Length + 2] = 0x03;
    Frame[Length + 3] = 0;
    Frame[Length + 4] = 0;
    Frame[Length + 5] = 0;
    Frame[Length + 6] = (UCHAR)(Shape->EtherType >> 8);
    Frame[Length + 7] = (UCHAR)Shape->EtherType;
    memset(Frame + Length + 8, 0x5a, 32);
    return Length + 40;
}

static ULONG BuildProtected(UCHAR* Frame, const FRAME_SHAPE* Shape, const UCHAR* Key, UCHAR KeyId, ULONGLONG Pn)
{
    UCHAR Plain[256];
    ULONG Length = BuildPlain(Plain, Shape);
    ULONG HeaderLength = Shape->Qos ? 26 : 24;

    memcpy(Frame, Plain, HeaderLength);
    Frame[1] |= 0x40;
    ASSERT(RsnaCcmpEncrypt(Key, Frame, HeaderLength, Pn, KeyId,
                           Plain + HeaderLength, Length - HeaderLength, Frame + HeaderLength) == 0);
    return Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
}

static BOOLEAN ReceiveWith(UCHAR* Frame, ULONG Length, ULONG Rxd)
{
    ULONG Before = Delivered;

#ifdef DRIVER_RT2800USB
    UCHAR Buffer[512];
    ULONG Word;

    ASSERT(ATHN_RXINFO_SIZE + ATHN_RXWI_SIZE + Length + ATHN_RXD_SIZE <= sizeof(Buffer));
    memset(Buffer, 0, sizeof(Buffer));
    Word = ATHN_RXWI_SIZE + Length;
    memcpy(Buffer, &Word, sizeof(Word));
    Word = Length << ATHN_RXWI_W0_LENGTH_SHIFT;
    memcpy(Buffer + ATHN_RXINFO_SIZE, &Word, sizeof(Word));
    memcpy(Buffer + ATHN_RXINFO_SIZE + ATHN_RXWI_SIZE, Frame, Length);
    memcpy(Buffer + ATHN_RXINFO_SIZE + ATHN_RXWI_SIZE + Length, &Rxd, sizeof(Rxd));
    AthnProcessReceiveBuffer(&Adapter, Buffer, ATHN_RXINFO_SIZE + ATHN_RXWI_SIZE + Length + ATHN_RXD_SIZE);
#else
    ASSERT(Rxd == 0);
    AthnProcessFrame(&Adapter, Frame, Length, -40);
#endif
    ASSERT(!Adapter.Lock.Held);
    ASSERT(!Adapter.TxLock.Held);
    return Delivered != Before;
}

static BOOLEAN Receive(UCHAR* Frame, ULONG Length)
{
    return ReceiveWith(Frame, Length, 0);
}

static BOOLEAN ReceivePlain(const FRAME_SHAPE* Shape)
{
    UCHAR Frame[256];
    return Receive(Frame, BuildPlain(Frame, Shape));
}

static BOOLEAN ReceiveProtected(const FRAME_SHAPE* Shape, const UCHAR* Key, UCHAR KeyId, ULONGLONG Pn)
{
    UCHAR Frame[256];
    return Receive(Frame, BuildProtected(Frame, Shape, Key, KeyId, Pn));
}

static NDIS_STATUS SetPairwiseKey(const UCHAR* Key)
{
    UCHAR Buffer[256];
    PDOT11_BYTE_ARRAY Array = (PDOT11_BYTE_ARRAY)Buffer;
    PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE Value;
    PDOT11_KEY_ALGO_CCMP Ccmp;
    ULONG KeyLength = FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + 16;

    memset(Buffer, 0, sizeof(Buffer));
    Value = (PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE)Array->ucBuffer;
    Array->uNumOfBytes = FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey) + KeyLength;
    Array->uTotalNumOfBytes = Array->uNumOfBytes;
    memcpy(Value->PeerMacAddr, Bssid, 6);
    Value->AlgorithmId = DOT11_CIPHER_ALGO_CCMP;
    Value->usKeyLength = (USHORT)KeyLength;
    Ccmp = (PDOT11_KEY_ALGO_CCMP)Value->ucKey;
    Ccmp->ulCCMPKeyLength = 16;
    memcpy(Ccmp->ucCCMPKey, Key, 16);
    return AthnSetKeyMappingKey(&Adapter, Buffer, FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) + Array->uNumOfBytes);
}

static NDIS_STATUS SetGroupKey(ULONG Index, const UCHAR* Key, ULONGLONG Rsc)
{
    UCHAR Buffer[256];
    PDOT11_CIPHER_DEFAULT_KEY_VALUE Value = (PDOT11_CIPHER_DEFAULT_KEY_VALUE)Buffer;
    PDOT11_KEY_ALGO_CCMP Ccmp = (PDOT11_KEY_ALGO_CCMP)Value->ucKey;
    ULONG KeyLength = FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + 16;
    ULONG i;

    memset(Buffer, 0, sizeof(Buffer));
    Value->uKeyIndex = Index;
    Value->AlgorithmId = DOT11_CIPHER_ALGO_CCMP;
    Value->usKeyLength = (USHORT)KeyLength;
    for (i = 0; i < 6; i++)
        Ccmp->ucIV48Counter[i] = (UCHAR)(Rsc >> (8 * i));
    Ccmp->ulCCMPKeyLength = 16;
    memcpy(Ccmp->ucCCMPKey, Key, 16);
    return AthnSetDefaultKey(&Adapter, Buffer, FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey) + KeyLength);
}

static NDIS_STATUS SetExemption(USHORT EtherType, USHORT Action, USHORT PacketType)
{
    DOT11_PRIVACY_EXEMPTION_LIST List;

    memset(&List, 0, sizeof(List));
    List.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    List.Header.Revision = DOT11_PRIVACY_EXEMPTION_LIST_REVISION_1;
    List.Header.Size = sizeof(List);
    List.uNumOfEntries = 1;
    List.uTotalNumOfEntries = 1;
    List.PrivacyExemptionEntries[0].usEtherType = (USHORT)(((EtherType & 0xff) << 8) | (EtherType >> 8));
    List.PrivacyExemptionEntries[0].usExemptionActionType = Action;
    List.PrivacyExemptionEntries[0].usExemptionPacketType = PacketType;
    return AthnSetPrivacyExemptionList(&Adapter, &List, sizeof(List));
}

static NDIS_STATUS SetExclude(BOOLEAN Exclude)
{
    return AthnSetExcludeUnencrypted(&Adapter, &Exclude, sizeof(Exclude));
}

static void Reset(void)
{
    ULONG i;

    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.SoftwareCrypto = TRUE;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
#ifdef DRIVER_RT2800USB
    (void)i;
    Adapter.LinkState = AthnLinkAssociated;
    Adapter.CurrentChannel = 6;
#else
    Adapter.TxDescriptors = Descriptors;
    Adapter.TxDescriptorsAddress.LowPart = 0x10000;
    for (i = 0; i < ATHN_NTXBUFS; i++)
    {
        Adapter.TxBufferVa[i] = TxBuffers[i];
        Adapter.TxBufferPa[i].LowPart = 0x20000 + i * 4096;
    }
#endif
}

static NTSTATUS Send(USHORT Exemption)
{
    FRAME_SHAPE Shape = { Bssid, FALSE, 0, FALSE, FALSE, 0, 0x0800 };
    UCHAR Frame[256];
    NET_BUFFER NetBuffer;
    NTSTATUS Status;

    Frame[0] = 0;
    NetBuffer.Data = Frame;
    NetBuffer.Length = BuildPlain(Frame, &Shape);
    Frame[1] = 0x01;
    Status = AthnSendNetBuffer(&Adapter, &NetBuffer, Exemption, NULL);
    ASSERT(!Adapter.Lock.Held);
    ASSERT(!Adapter.TxLock.Held);
#ifdef DRIVER_RT2800USB
    ASSERT(!Urb.InUse);
#else
    Adapter.TxHead = 0;
    Adapter.TxQueued = 0;
    memset(Adapter.Tx, 0, sizeof(Adapter.Tx));
#endif
    return Status;
}

static ULONGLONG TransmittedPn(void)
{
    const UCHAR* Ccmp = TransmittedFrame + 24;
    return (ULONGLONG)Ccmp[0] | ((ULONGLONG)Ccmp[1] << 8) | ((ULONGLONG)Ccmp[4] << 16) |
           ((ULONGLONG)Ccmp[5] << 24) | ((ULONGLONG)Ccmp[6] << 32) | ((ULONGLONG)Ccmp[7] << 40);
}

static void TestExcludeUnencrypted(void)
{
    FRAME_SHAPE Unicast = { Station, FALSE, 0, FALSE, FALSE, 0, 0x0800 };
    FRAME_SHAPE Group = { Broadcast, FALSE, 0, FALSE, FALSE, 0, 0x0806 };

    Reset();
    CHECK(ReceivePlain(&Unicast));
    CHECK(SetExclude(TRUE) == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.ExcludeUnencrypted);
    CHECK(!ReceivePlain(&Unicast));
    CHECK(!ReceivePlain(&Group));
    CHECK(SetExclude(FALSE) == NDIS_STATUS_SUCCESS);
    CHECK(ReceivePlain(&Unicast));

    Reset();
    Adapter.ExcludeUnencrypted = TRUE;
    CHECK(!ReceivePlain(&Unicast));
    CHECK(!ReceivePlain(&Group));
}

static void TestExemptions(void)
{
    FRAME_SHAPE Eapol = { Station, FALSE, 0, FALSE, FALSE, 0, 0x888e };
    FRAME_SHAPE Ip = { Station, FALSE, 0, FALSE, FALSE, 0, 0x0800 };

    Reset();
    Adapter.ExcludeUnencrypted = TRUE;
    CHECK(SetExemption(0x888e, DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE, DOT11_EXEMPT_BOTH) == NDIS_STATUS_SUCCESS);
    CHECK(ReceivePlain(&Eapol));
    CHECK(!ReceivePlain(&Ip));
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(!ReceivePlain(&Eapol));
    CHECK(ReceiveProtected(&Eapol, PairwiseKey, 0, 1));

    Reset();
    Adapter.ExcludeUnencrypted = TRUE;
    CHECK(SetExemption(0x88b4, DOT11_EXEMPT_ALWAYS, DOT11_EXEMPT_UNICAST) == NDIS_STATUS_SUCCESS);
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    Ip.EtherType = 0x88b4;
    CHECK(ReceivePlain(&Ip));
    CHECK(!ReceiveProtected(&Ip, PairwiseKey, 0, 1));
    Ip.Destination = Broadcast;
    CHECK(!ReceivePlain(&Ip));
}

static void TestPairwiseReplayAndReinstall(void)
{
    FRAME_SHAPE Ip = { Station, FALSE, 0, FALSE, FALSE, 0, 0x0800 };
    ULONGLONG Pn;

    Reset();
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(ReceiveProtected(&Ip, PairwiseKey, 0, 5));
    CHECK(DeliveredLength == 64 && !(DeliveredFrame[1] & 0x40) && DeliveredFrame[24] == 0xaa);
    CHECK(!ReceiveProtected(&Ip, PairwiseKey, 0, 5));
    CHECK(!ReceiveProtected(&Ip, PairwiseKey, 0, 4));
    CHECK(!ReceiveProtected(&Ip, OtherPairwiseKey, 0, 9));

    CHECK(Send(DOT11_EXEMPT_NO_EXEMPTION) == STATUS_PENDING);
    Pn = TransmittedPn();
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(!ReceiveProtected(&Ip, PairwiseKey, 0, 5));
    CHECK(Send(DOT11_EXEMPT_NO_EXEMPTION) == STATUS_PENDING);
    CHECK(TransmittedPn() > Pn);

    CHECK(SetPairwiseKey(OtherPairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(ReceiveProtected(&Ip, OtherPairwiseKey, 0, 1));
    CHECK(!ReceiveProtected(&Ip, PairwiseKey, 0, 6));
}

static void TestPerTidReplay(void)
{
    FRAME_SHAPE Voice = { Station, TRUE, 6, FALSE, FALSE, 0, 0x0800 };
    FRAME_SHAPE BestEffort = { Station, TRUE, 0, FALSE, FALSE, 0, 0x0800 };

    Reset();
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(ReceiveProtected(&Voice, PairwiseKey, 0, 20));
    CHECK(ReceiveProtected(&BestEffort, PairwiseKey, 0, 10));
    CHECK(!ReceiveProtected(&BestEffort, PairwiseKey, 0, 10));
    CHECK(!ReceiveProtected(&Voice, PairwiseKey, 0, 20));
}

static void TestGroupRsc(void)
{
    FRAME_SHAPE Group = { Broadcast, FALSE, 0, FALSE, FALSE, 0, 0x0806 };

    Reset();
    CHECK(SetGroupKey(1, GroupKey, 100) == NDIS_STATUS_SUCCESS);
    CHECK(!ReceiveProtected(&Group, GroupKey, 1, 50));
    CHECK(!ReceiveProtected(&Group, GroupKey, 1, 100));
    CHECK(ReceiveProtected(&Group, GroupKey, 1, 101));
    CHECK(SetGroupKey(1, GroupKey, 0) == NDIS_STATUS_SUCCESS);
    CHECK(!ReceiveProtected(&Group, GroupKey, 1, 101));
    CHECK(ReceiveProtected(&Group, GroupKey, 1, 102));
    CHECK(!ReceiveProtected(&Group, GroupKey, 2, 500));
}

static void TestFragmentsAndAmsdu(void)
{
    FRAME_SHAPE More = { Station, FALSE, 0, FALSE, TRUE, 0, 0x0800 };
    FRAME_SHAPE Second = { Station, FALSE, 0, FALSE, FALSE, 1, 0x0800 };
    FRAME_SHAPE Amsdu = { Station, TRUE, 0, TRUE, FALSE, 0, 0x0800 };

    Reset();
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(!ReceiveProtected(&More, PairwiseKey, 0, 1));
    CHECK(!ReceiveProtected(&Second, PairwiseKey, 0, 2));
    CHECK(!ReceiveProtected(&Amsdu, PairwiseKey, 0, 3));
    CHECK(!ReceivePlain(&More));
    CHECK(!ReceivePlain(&Second));
    CHECK(!ReceivePlain(&Amsdu));
}

static void TestTransmitProtection(void)
{
    UCHAR Plain[256];
    ULONG Before;

    Reset();
    Before = Transmitted;
    CHECK(!NT_SUCCESS(Send(DOT11_EXEMPT_NO_EXEMPTION)));
    CHECK(Transmitted == Before);
#ifndef DRIVER_RT2800USB
    CHECK(Adapter.TxQueued == 0);
#endif

    CHECK(Send(DOT11_EXEMPT_ALWAYS) == STATUS_PENDING);
    CHECK(Transmitted == Before + 1 && !(TransmittedFrame[1] & 0x40));
    CHECK(Send(DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE) == STATUS_PENDING);
    CHECK(Transmitted == Before + 2 && !(TransmittedFrame[1] & 0x40));

    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(Send(DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE) == STATUS_PENDING);
    CHECK(Transmitted == Before + 3 && (TransmittedFrame[1] & 0x40));
    CHECK(Send(DOT11_EXEMPT_NO_EXEMPTION) == STATUS_PENDING);
    CHECK(Transmitted == Before + 4 && (TransmittedFrame[1] & 0x40));
    CHECK(TransmittedLength == 64 + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN);
    CHECK(RsnaCcmpDecrypt(PairwiseKey, TransmittedFrame, 24, TransmittedFrame + 24, TransmittedLength - 24, Plain, NULL) == 0);
    CHECK(Plain[0] == 0xaa && Plain[6] == 0x08 && Plain[7] == 0x00);
    CHECK(Send(DOT11_EXEMPT_ALWAYS) == STATUS_PENDING);
    CHECK(Transmitted == Before + 5 && !(TransmittedFrame[1] & 0x40));

    Reset();
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_NONE;
    CHECK(Send(DOT11_EXEMPT_NO_EXEMPTION) == STATUS_PENDING);
    CHECK(Transmitted == Before + 6 && !(TransmittedFrame[1] & 0x40));
}

#ifdef DRIVER_RT2800USB
static void TestHardwareCrypto(void)
{
    FRAME_SHAPE Ip = { Station, FALSE, 0, FALSE, FALSE, 0, 0x0800 };
    FRAME_SHAPE More = { Station, FALSE, 0, FALSE, TRUE, 0, 0x0800 };
    UCHAR Frame[256];
    ULONG Length, Before;

    Reset();
    Adapter.SoftwareCrypto = FALSE;
    Adapter.ExcludeUnencrypted = TRUE;
    Length = BuildPlain(Frame, &Ip);
    Frame[1] |= 0x40;
    CHECK(ReceiveWith(Frame, Length, ATHN_RXD_DECRYPTED));
    Length = BuildPlain(Frame, &Ip);
    CHECK(!ReceiveWith(Frame, Length, 0));
    CHECK(!ReceiveWith(Frame, Length, 0x200));
    Length = BuildPlain(Frame, &More);
    Frame[1] |= 0x40;
    CHECK(!ReceiveWith(Frame, Length, ATHN_RXD_DECRYPTED));

    Before = Transmitted;
    CHECK(!NT_SUCCESS(Send(DOT11_EXEMPT_NO_EXEMPTION)));
    CHECK(Transmitted == Before);
    Adapter.PairwiseKeyInstalled = TRUE;
    CHECK(Send(DOT11_EXEMPT_NO_EXEMPTION) == STATUS_PENDING);
    CHECK(Transmitted == Before + 1 && (TransmittedFrame[1] & 0x40));
    CHECK(Send(DOT11_EXEMPT_ALWAYS) == STATUS_PENDING);
    CHECK(Transmitted == Before + 2 && !(TransmittedFrame[1] & 0x40));

    Reset();
    Adapter.SoftwareCrypto = FALSE;
    HardwareKeyWrites = 0;
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(HardwareKeyWrites == 1);
    CHECK(SetPairwiseKey(PairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(HardwareKeyWrites == 1);
    CHECK(SetPairwiseKey(OtherPairwiseKey) == NDIS_STATUS_SUCCESS);
    CHECK(HardwareKeyWrites == 2);
}
#endif

#ifdef DRIVER_RT2800USB
static void TestAssociationCrypto(void)
{
    Reset();
    Adapter.PmfActive = FALSE;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_CCMP;
    CHECK(AthnAssociationSoftwareCrypto(&Adapter));
    Adapter.PmfActive = TRUE;
    CHECK(AthnAssociationSoftwareCrypto(&Adapter));
    Adapter.PmfActive = FALSE;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_TKIP;
    CHECK(!AthnAssociationSoftwareCrypto(&Adapter));
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_TKIP;
    CHECK(!AthnAssociationSoftwareCrypto(&Adapter));
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_WEP104;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_WEP104;
    CHECK(!AthnAssociationSoftwareCrypto(&Adapter));
}
#endif

int main(void)
{
    TestExcludeUnencrypted();
    TestExemptions();
    TestPairwiseReplayAndReinstall();
    TestPerTidReplay();
    TestGroupRsc();
    TestFragmentsAndAmsdu();
    TestTransmitProtection();
#ifdef DRIVER_RT2800USB
    TestHardwareCrypto();
    TestAssociationCrypto();
#endif
    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    return 0;
}
