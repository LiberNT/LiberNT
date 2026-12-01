/*
 * PROJECT:     LiberNT Network Kernel Debugger
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Authenticated WinDbg KDNET transport
 */

#include "kdnet.h"
#include "symcrypt.h"

#define KDN_PREFIX 6
#define KDN_SEQUENCE 8
#define KDN_TAG 16
#define KDN_MAX (KDN_PREFIX + KDN_SEQUENCE + sizeof(KD_PACKET) + PACKET_MAX_SIZE + 15 + KDN_TAG)
#define KDN_RETRY (250 * KDNET_MILLISECOND)

static UCHAR KdpNativeControlKey[32], KdpNativeMacKey[32], KdpNativeChallenge[32];
static SYMCRYPT_AES_EXPANDED_KEY KdpNativeControlAes, KdpNativeDataAes;
static UCHAR KdpNativeTx[KDN_MAX], KdpNativeRx[KDN_MAX], KdpNativePending[PACKET_MAX_SIZE], KdpNativeOutgoing[sizeof(KD_PACKET) + PACKET_MAX_SIZE];
static ULONG KdpNativePendingSize, KdpNativeSendId, KdpNativeReceiveId, KdpNativeAckId;
static USHORT KdpNativePendingType;
static ULONG64 KdpNativeOutSeq, KdpNativeInSeq, KdpNativeProbeSeq, KdpNativeNextProbe;
static BOOLEAN KdpNativeAttached, KdpNativeBreak, KdpNativeAck, KdpNativeResend;
static volatile LONG KdpNativeBusy;

extern NTKERNELAPI PKUSER_SHARED_DATA MmWriteableSharedUserData;

NTSTATUS
KdNativeConfigure(VOID)
{
    PCSTR Text = KdNetOptions.Key;
    ULONG i, Digit, Digits;
    ULONG64 Value;

    if (!KdNetOptions.HostIp || KdNetOptions.HostIp == KDNET_IP_BROADCAST || !KdNetOptions.HaveKey)
        return STATUS_INVALID_PARAMETER;
    for (i = 0; i < 4; i++)
    {
        Value = 0;
        for (Digits = 0; *Text && *Text != '.'; Text++, Digits++)
        {
            if (*Text >= '0' && *Text <= '9')
                Digit = *Text - '0';
            else if ((*Text | 32) >= 'a' && (*Text | 32) <= 'z')
                Digit = (*Text | 32) - 'a' + 10;
            else
                return STATUS_INVALID_PARAMETER;
            if (Value > (~(ULONG64)0 - Digit) / 36)
                return STATUS_INVALID_PARAMETER;
            Value = Value * 36 + Digit;
        }
        if (!Digits || (i < 3 ? *Text != '.' : *Text != 0))
            return STATUS_INVALID_PARAMETER;
        KdNetPutLe64(KdpNativeControlKey + 8 * i, Value);
        if (i < 3)
            Text++;
    }

    RtlSecureZeroMemory(KdNetOptions.Key, sizeof(KdNetOptions.Key));
    for (i = 0; i < sizeof(KdpNativeMacKey); i++)
        KdpNativeMacKey[i] = ~KdpNativeControlKey[i];
    return STATUS_SUCCESS;
}

static VOID
KdpNativeDisconnect(VOID)
{
    KdpNativeAttached = FALSE;
    KD_DEBUGGER_NOT_PRESENT = TRUE;
    MmWriteableSharedUserData->KdDebuggerEnabled &= ~2;
    KdpNativeBreak = KdpNativeAck = KdpNativeResend = FALSE;
    KdpNativeSendId = 0;
    KdpNativeReceiveId = 0x80000000;
    KdpNativePendingType = 0;
    KdpNativeOutSeq = KdpNativeInSeq = KdpNativeNextProbe = 0;
    KdCryptoRandom(KdpNativeChallenge, sizeof(KdpNativeChallenge));
    SymCryptWipe(&KdpNativeDataAes, sizeof(KdpNativeDataAes));
}

VOID
KdNativeStart(VOID)
{
    SymCryptAesExpandKey(&KdpNativeControlAes, KdpNativeControlKey, sizeof(KdpNativeControlKey));
    KdpNativeDisconnect();
}

static BOOLEAN
KdpNativeWrite(UCHAR Channel, ULONG64 Seq, const VOID *Data, ULONG Size)
{
    ULONG i, Padding, CipherSize;
    UCHAR Hash[32], Iv[KDN_TAG];
    PUCHAR Body = KdpNativeTx + KDN_PREFIX;

    if (Size > sizeof(KD_PACKET) + PACKET_MAX_SIZE)
        return FALSE;
    Padding = (0U - Size - KDN_SEQUENCE) & 15;
    CipherSize = KDN_SEQUENCE + Size + Padding;
    RtlCopyMemory(KdpNativeTx, "MDBG", 4);
    KdpNativeTx[4] = 4;
    KdpNativeTx[5] = Channel;
    for (i = 0; i < 7; i++)
        Body[6 - i] = (UCHAR)(Seq >> (8 * i));
    Body[7] = (UCHAR)Padding;
    RtlCopyMemory(Body + KDN_SEQUENCE, Data, Size);
    RtlZeroMemory(Body + KDN_SEQUENCE + Size, Padding);
    KdCryptoHmac(KdpNativeMacKey, sizeof(KdpNativeMacKey), KdpNativeTx, KDN_PREFIX + CipherSize, NULL, 0, Hash);
    RtlCopyMemory(Iv, Hash, sizeof(Iv));
    RtlCopyMemory(Body + CipherSize, Iv, sizeof(Iv));
    SymCryptAesCbcEncrypt(Channel ? &KdpNativeControlAes : &KdpNativeDataAes, Iv, Body, Body, CipherSize);
    return KdNativeUdpSend(KdpNativeTx, KDN_PREFIX + CipherSize + KDN_TAG);
}

static VOID
KdpNativeEndpoint(PUCHAR Endpoint, ULONG Ip, USHORT Port)
{
    Endpoint[10] = Endpoint[11] = 0xff;
    KdNetPut32(Endpoint + 12, Ip);
    KdNetPut16(Endpoint + 16, Port);
}

VOID
KdNativeTimer(ULONG64 Now)
{
    UCHAR Poke[344] = {1, 1};

    if (!ReadAcquire(&KdNetReady) || KdpNativeAttached || !KdIpAddress || Now < KdpNativeNextProbe)
        return;
    KdpNativeNextProbe = Now + KDNET_SECOND;
    RtlCopyMemory(Poke + 2, KdpNativeChallenge, sizeof(KdpNativeChallenge));
    KdpNativeEndpoint(Poke + 34, KdIpAddress, KdNetOptions.HostPort);
    KdpNativeEndpoint(Poke + 52, KdNetOptions.HostIp, KdNetOptions.HostPort);
    KdpNativeEndpoint(Poke + 70, 0, 0);
    KdpNativeWrite(1, ++KdpNativeProbeSeq, Poke, sizeof(Poke));
}

static ULONG
KdpNativeChecksum(const UCHAR *Data, ULONG Size)
{
    ULONG Sum = 0;
    while (Size--)
        Sum += *Data++;
    return Sum;
}

static VOID
KdpNativeControl(USHORT Type, ULONG Id)
{
    KD_PACKET Packet = {CONTROL_PACKET_LEADER, Type, 0, Id, 0};
    KdpNativeWrite(0, ++KdpNativeOutSeq, &Packet, sizeof(Packet));
}

static VOID
KdpNativePacket(PUCHAR Data, ULONG Size)
{
    KD_PACKET Packet;

    if (Size == 1 && Data[0] == BREAKIN_PACKET_BYTE)
    {
        KdpNativeBreak = TRUE;
        return;
    }
    if (Size < sizeof(ULONG))
        return;
    if (KdNetGetLe32(Data) == BREAKIN_PACKET)
    {
        KdpNativeBreak = TRUE;
        return;
    }
    if (Size < sizeof(Packet))
        return;
    RtlCopyMemory(&Packet, Data, sizeof(Packet));
    if (Packet.ByteCount != Size - sizeof(Packet))
        return;

    if (Packet.PacketLeader == CONTROL_PACKET_LEADER && !Packet.ByteCount)
    {
        switch (Packet.PacketType)
        {
            case PACKET_TYPE_KD_ACKNOWLEDGE:
                KdpNativeAckId = Packet.PacketId;
                KdpNativeAck = TRUE;
                break;
            case PACKET_TYPE_KD_RESEND:
                KdpNativeResend = TRUE;
                break;
            case PACKET_TYPE_KD_RESET:
                KdpNativePendingType = 0;
                KdpNativeSendId = 0;
                KdpNativeReceiveId = 0x80000000;
                KdpNativeControl(PACKET_TYPE_KD_RESET, 0);
                KdpNativeResend = TRUE;
                break;
        }
        return;
    }
    if (Packet.PacketLeader != PACKET_LEADER || Packet.ByteCount > sizeof(KdpNativePending) ||
        KdpNativeChecksum(Data + sizeof(Packet), Packet.ByteCount) != Packet.Checksum)
        return;
    if (Packet.PacketId == KdpNativeReceiveId - 2)
    {
        KdpNativeControl(PACKET_TYPE_KD_ACKNOWLEDGE, Packet.PacketId);
        return;
    }
    if (Packet.PacketId != KdpNativeReceiveId || KdpNativePendingType || !Packet.PacketType)
    {
        KdpNativeControl(PACKET_TYPE_KD_RESEND, 0);
        return;
    }
    KdpNativePendingType = Packet.PacketType;
    KdpNativePendingSize = Packet.ByteCount;
    RtlCopyMemory(KdpNativePending, Data + sizeof(Packet), Packet.ByteCount);
    KdpNativeReceiveId += 2;
    KdpNativeControl(PACKET_TYPE_KD_ACKNOWLEDGE, Packet.PacketId);
}

VOID
KdNativeInput(PUCHAR Datagram, ULONG Length)
{
    UCHAR Channel, Padding, Hash[32], Iv[KDN_TAG];
    ULONG CipherSize, Size, i;
    ULONG64 Seq = 0;
    PUCHAR Body = KdpNativeRx + KDN_PREFIX;
    PUCHAR Data = Body + KDN_SEQUENCE;

    if (!ReadAcquire(&KdNetReady) || Length < KDN_PREFIX + 16 + KDN_TAG || Length > sizeof(KdpNativeRx) ||
        memcmp(Datagram, "MDBG", 4) || Datagram[4] != 4)
        return;
    Channel = Datagram[5];
    if (Channel > 1 || (!Channel && !KdpNativeAttached))
        return;
    CipherSize = Length - KDN_PREFIX - KDN_TAG;
    if (CipherSize & 15)
        return;
    RtlCopyMemory(KdpNativeRx, Datagram, KDN_PREFIX);
    RtlCopyMemory(Iv, Datagram + Length - KDN_TAG, KDN_TAG);
    SymCryptAesCbcDecrypt(Channel ? &KdpNativeControlAes : &KdpNativeDataAes, Iv,
                          Datagram + KDN_PREFIX, Body, CipherSize);
    KdCryptoHmac(KdpNativeMacKey, sizeof(KdpNativeMacKey), KdpNativeRx, KDN_PREFIX + CipherSize, NULL, 0, Hash);
    if (!KdCryptoEqual(Hash, Datagram + Length - KDN_TAG, KDN_TAG) || (Body[7] & 0xf0) != 0x80)
        return;
    Padding = Body[7] & 15;
    if (Padding > CipherSize - KDN_SEQUENCE)
        return;
    Size = CipherSize - KDN_SEQUENCE - Padding;
    for (i = 0; i < 7; i++)
        Seq = (Seq << 8) | Body[i];

    if (Channel)
    {
        ULONG Address[3] = {0, 0, KdNetOptions.HostIp};
        if (KdpNativeAttached || Size != 322 || Data[0] != 1 || Data[1] != 2 ||
            !KdCryptoEqual(Data + 2, KdpNativeChallenge, sizeof(KdpNativeChallenge)))
            return;
        KdCryptoHash(KdpNativeControlKey, sizeof(KdpNativeControlKey), Data, Size, Hash);
        SymCryptAesExpandKey(&KdpNativeDataAes, Hash, sizeof(Hash));
        SymCryptWipe(Hash, sizeof(Hash));
        KdpNativeAttached = TRUE;
        KD_DEBUGGER_NOT_PRESENT = FALSE;
        MmWriteableSharedUserData->KdDebuggerEnabled |= 2;
        KdpNativeBreak = TRUE;
        KdpNativeWrite(0, ++KdpNativeOutSeq, Address, sizeof(Address));
        return;
    }
    if (Seq <= KdpNativeInSeq)
        return;
    KdpNativeInSeq = Seq;
    KdpNativePacket(Data, Size);
}

VOID
NTAPI
KdSendPacket(ULONG Type, PSTRING Header, PSTRING Data, PKD_CONTEXT Context)
{
    KD_PACKET Packet;
    ULONG Length, DataSize = Data ? Data->Length : 0;
    ULONG Attempt;
    ULONG64 Deadline;

    if (!ReadAcquire(&KdNetReady) || !Header || !Header->Buffer || (DataSize && !Data->Buffer) ||
        Header->Length + DataSize > PACKET_MAX_SIZE || InterlockedCompareExchange(&KdpNativeBusy, TRUE, FALSE))
        return;

    KdNetService();
    if (KdpNativeAttached)
    {
        Length = Header->Length + DataSize;
        RtlCopyMemory(KdpNativeOutgoing + sizeof(Packet), Header->Buffer, Header->Length);
        if (DataSize)
            RtlCopyMemory(KdpNativeOutgoing + sizeof(Packet) + Header->Length, Data->Buffer, DataSize);
        Packet.PacketLeader = PACKET_LEADER;
        Packet.PacketType = (USHORT)Type;
        Packet.ByteCount = (USHORT)Length;
        Packet.Checksum = KdpNativeChecksum(KdpNativeOutgoing + sizeof(Packet), Length);

        for (Attempt = 0; Attempt < 4; Attempt++)
        {
            Packet.PacketId = KdpNativeSendId;
            RtlCopyMemory(KdpNativeOutgoing, &Packet, sizeof(Packet));
            KdpNativeAck = KdpNativeResend = FALSE;
            KdpNativeWrite(0, ++KdpNativeOutSeq, KdpNativeOutgoing, Length + sizeof(Packet));
            Deadline = KdNetTime() + KDN_RETRY;
            do
            {
                KdNetService();
                if (KdpNativeAck && KdpNativeAckId == Packet.PacketId)
                {
                    KdpNativeSendId += 2;
                    break;
                }
                if (KdpNativeResend)
                    break;
                KeStallExecutionProcessor(10);
            } while (KdNetTime() < Deadline);
            if (KdpNativeAck && KdpNativeAckId == Packet.PacketId)
                break;
        }
        if (Attempt == 4)
            KdpNativeDisconnect();
    }
    if (KdpNativeBreak && Context)
    {
        Context->KdpControlCPending = TRUE;
        KdpNativeBreak = FALSE;
    }
    InterlockedExchange(&KdpNativeBusy, FALSE);
}

static KDSTATUS
KdpNativeReceive(ULONG Type, PSTRING Header, PSTRING Data, PULONG DataLength)
{
    ULONG Length;
    ULONG64 Deadline;
    KdNetService();
    if (Type == PACKET_TYPE_KD_POLL_BREAKIN)
    {
        if (!KdpNativeBreak)
            return KdPacketTimedOut;
        KdpNativeBreak = FALSE;
        return KdPacketReceived;
    }
    if (!KdpNativeAttached || !Header || !Header->Buffer)
        return KdPacketTimedOut;
    Deadline = KdNetTime() + KDN_RETRY;
    while (!KdpNativePendingType)
    {
        if (KdpNativeResend)
        {
            KdpNativeResend = FALSE;
            return KdPacketNeedsResend;
        }
        if (KdNetTime() >= Deadline)
            return KdPacketTimedOut;
        KdNetService();
        KeStallExecutionProcessor(10);
    }

    if (KdpNativePendingType != Type || KdpNativePendingSize < Header->MaximumLength)
    {
        KdpNativePendingType = 0;
        return KdPacketNeedsResend;
    }
    Length = KdpNativePendingSize - Header->MaximumLength;
    if (Length && (!Data || !Data->Buffer || Length > Data->MaximumLength))
    {
        KdpNativePendingType = 0;
        return KdPacketNeedsResend;
    }
    RtlCopyMemory(Header->Buffer, KdpNativePending, Header->MaximumLength);
    Header->Length = Header->MaximumLength;
    if (Length)
        RtlCopyMemory(Data->Buffer, KdpNativePending + Header->Length, Length);
    if (Data)
        Data->Length = (USHORT)Length;
    if (DataLength)
        *DataLength = Length;
    KdpNativePendingType = 0;
    return KdPacketReceived;
}

KDSTATUS
NTAPI
KdReceivePacket(ULONG Type, PSTRING Header, PSTRING Data, PULONG DataLength, PKD_CONTEXT Context)
{
    KDSTATUS Status;
    UNREFERENCED_PARAMETER(Context);
    if (!ReadAcquire(&KdNetReady) || InterlockedCompareExchange(&KdpNativeBusy, TRUE, FALSE))
        return KdPacketTimedOut;
    Status = KdpNativeReceive(Type, Header, Data, DataLength);
    InterlockedExchange(&KdpNativeBusy, FALSE);
    return Status;
}
