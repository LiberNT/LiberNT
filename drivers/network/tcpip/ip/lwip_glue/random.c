/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cryptographically keyed random and TCP ISN generation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "lwip_glue.h"
#include <routines.h>
#include <bcrypt.h>

static UCHAR TcpipIsnKey[16];
static UCHAR TcpipRandomKey[16];
static LONG64 TcpipRandomCounter;
static BOOLEAN TcpipRandomReady;

#define TCPIP_SIPROUND() \
do { \
    v0 += v1; \
    v1 = TcpipRotateLeft64(v1, 13); \
    v1 ^= v0; \
    v0 = TcpipRotateLeft64(v0, 32); \
    v2 += v3; \
    v3 = TcpipRotateLeft64(v3, 16); \
    v3 ^= v2; \
    v0 += v3; \
    v3 = TcpipRotateLeft64(v3, 21); \
    v3 ^= v0; \
    v2 += v1; \
    v1 = TcpipRotateLeft64(v1, 17); \
    v1 ^= v2; \
    v2 = TcpipRotateLeft64(v2, 32); \
} while (0)

static
ULONG64
TcpipRotateLeft64(
    ULONG64 Value,
    UINT Bits)
{
    return (Value << Bits) | (Value >> (64 - Bits));
}

static
ULONG64
TcpipLoad64Le(
    const UCHAR *Bytes)
{
    return ((ULONG64)Bytes[0]) |
           ((ULONG64)Bytes[1] << 8) |
           ((ULONG64)Bytes[2] << 16) |
           ((ULONG64)Bytes[3] << 24) |
           ((ULONG64)Bytes[4] << 32) |
           ((ULONG64)Bytes[5] << 40) |
           ((ULONG64)Bytes[6] << 48) |
           ((ULONG64)Bytes[7] << 56);
}

static
VOID
TcpipStore64Le(
    UCHAR *Bytes,
    ULONG64 Value)
{
    UINT Index;

    for (Index = 0; Index < 8; Index++)
        Bytes[Index] = (UCHAR)(Value >> (Index * 8));
}

static
ULONG64
TcpipSipHash24(
    const UCHAR *Data,
    SIZE_T Length,
    const UCHAR Key[16])
{
    ULONG64 k0 = TcpipLoad64Le(Key);
    ULONG64 k1 = TcpipLoad64Le(Key + 8);
    ULONG64 v0 = 0x736f6d6570736575ULL ^ k0;
    ULONG64 v1 = 0x646f72616e646f6dULL ^ k1;
    ULONG64 v2 = 0x6c7967656e657261ULL ^ k0;
    ULONG64 v3 = 0x7465646279746573ULL ^ k1;
    ULONG64 Block;
    ULONG64 Tail = (ULONG64)Length << 56;
    SIZE_T Offset = 0;
    SIZE_T Index;

    ASSERT(Length <= 0xff);

    while (Offset + 8 <= Length)
    {
        Block = TcpipLoad64Le(Data + Offset);
        v3 ^= Block;
        TCPIP_SIPROUND();
        TCPIP_SIPROUND();
        v0 ^= Block;
        Offset += 8;
    }

    for (Index = 0; Offset + Index < Length; Index++)
        Tail |= (ULONG64)Data[Offset + Index] << (Index * 8);

    v3 ^= Tail;
    TCPIP_SIPROUND();
    TCPIP_SIPROUND();
    v0 ^= Tail;
    v2 ^= 0xff;
    TCPIP_SIPROUND();
    TCPIP_SIPROUND();
    TCPIP_SIPROUND();
    TCPIP_SIPROUND();

    return v0 ^ v1 ^ v2 ^ v3;
}

NTSTATUS
TcpipRandomInitialize(
    VOID)
{
    UCHAR KeyMaterial[32];
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = BCryptGenRandom(NULL,
                             KeyMaterial,
                             sizeof(KeyMaterial),
                             BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (!NT_SUCCESS(Status))
    {
        RtlSecureZeroMemory(KeyMaterial, sizeof(KeyMaterial));
        return Status;
    }

    RtlCopyMemory(TcpipIsnKey, KeyMaterial, sizeof(TcpipIsnKey));
    RtlCopyMemory(TcpipRandomKey, KeyMaterial + sizeof(TcpipIsnKey), sizeof(TcpipRandomKey));
    TcpipRandomCounter = 0;
    TcpipRandomReady = TRUE;
    RtlSecureZeroMemory(KeyMaterial, sizeof(KeyMaterial));
    return STATUS_SUCCESS;
}

VOID
TcpipRandomShutdown(
    VOID)
{
    TcpipRandomReady = FALSE;
    RtlSecureZeroMemory(TcpipIsnKey, sizeof(TcpipIsnKey));
    RtlSecureZeroMemory(TcpipRandomKey, sizeof(TcpipRandomKey));
}

UINT
Random(
    VOID)
{
    UCHAR Input[8];
    ULONG64 Counter;
    ULONG64 Hash;

    ASSERT(TcpipRandomReady);

    Counter = (ULONG64)InterlockedIncrement64(&TcpipRandomCounter);
    TcpipStore64Le(Input, Counter);
    Hash = TcpipSipHash24(Input, sizeof(Input), TcpipRandomKey);
    return (UINT)Hash;
}

static
SIZE_T
TcpipIsnWriteAddress(
    const ip_addr_t *Address,
    UCHAR *Output)
{
    SIZE_T Length = 1;

    Output[0] = IP_GET_TYPE(Address);
    if (IP_IS_V4_VAL(*Address))
    {
        RtlCopyMemory(Output + Length, &ip_2_ip4(Address)->addr, sizeof(ip4_addr_t));
        Length += sizeof(ip4_addr_t);
    }
    else if (IP_IS_V6_VAL(*Address))
    {
        RtlCopyMemory(Output + Length, ip_2_ip6(Address)->addr, sizeof(ip_2_ip6(Address)->addr));
        Length += sizeof(ip_2_ip6(Address)->addr);
#if LWIP_IPV6_SCOPES
        Output[Length++] = ip6_addr_zone(ip_2_ip6(Address));
#endif
    }

    return Length;
}

static
VOID
TcpipIsnWritePort(
    u16_t Port,
    UCHAR *Output)
{
    Output[0] = (UCHAR)(Port >> 8);
    Output[1] = (UCHAR)Port;
}

u32_t
LibTCPIsnHook(
    const ip_addr_t *LocalIp,
    u16_t LocalPort,
    const ip_addr_t *RemoteIp,
    u16_t RemotePort)
{
    UCHAR Tuple[40];
    SIZE_T Offset = 0;
    ULONG64 Hash;
    u32_t Monotonic;

    ASSERT(TcpipRandomReady);
    ASSERT(LocalIp != NULL);
    ASSERT(RemoteIp != NULL);
    ASSERT(!ip_addr_isany(LocalIp));
    ASSERT(!ip_addr_isany(RemoteIp));

    Offset += TcpipIsnWriteAddress(LocalIp, Tuple + Offset);
    Offset += TcpipIsnWriteAddress(RemoteIp, Tuple + Offset);
    TcpipIsnWritePort(LocalPort, Tuple + Offset);
    Offset += sizeof(u16_t);
    TcpipIsnWritePort(RemotePort, Tuple + Offset);
    Offset += sizeof(u16_t);
    ASSERT(Offset <= sizeof(Tuple));

    Hash = TcpipSipHash24(Tuple, Offset, TcpipIsnKey);
    Monotonic = (u32_t)(KeQueryInterruptTime() / 40);
    return Monotonic + (u32_t)Hash;
}
