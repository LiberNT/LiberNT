/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounds and length handling of RtlIpv6AddressToStringExA
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "network/rtl.h"

static unsigned long Checks, Failures;

#define CHECK(c) \
    do \
    { \
        Checks++; \
        if (!(c)) \
        { \
            Failures++; \
            fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
        } \
    } while (0)

static ULONG LastMbSize;
static ULONG LastUnicodeSize;

NTSTATUS
NTAPI
RtlUnicodeToMultiByteN(
    _Out_writes_bytes_to_(MaxBytesInMultiByteString, *BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG MaxBytesInMultiByteString,
    _Out_opt_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    ULONG Count;
    ULONG Index;

    LastMbSize = MaxBytesInMultiByteString;
    LastUnicodeSize = BytesInUnicodeString;

    Count = (BytesInUnicodeString > (MaxBytesInMultiByteString * sizeof(WCHAR)))
                ? MaxBytesInMultiByteString
                : (BytesInUnicodeString / sizeof(WCHAR));

    if (BytesInMultiByteString)
        *BytesInMultiByteString = Count;

    for (Index = 0; Index < Count; Index++)
        MultiByteString[Index] = (CHAR)(UnicodeString[Index] & 0xFF);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlInitAnsiStringEx(
    PANSI_STRING DestinationString,
    PCSTR SourceString)
{
    size_t Len;

    if (!SourceString)
    {
        DestinationString->Length = 0;
        DestinationString->MaximumLength = 0;
        DestinationString->Buffer = NULL;
        return STATUS_SUCCESS;
    }

    Len = strlen(SourceString);
    if (Len >= 0xFFFF)
        return STATUS_INVALID_PARAMETER;

    DestinationString->Length = (USHORT)Len;
    DestinationString->MaximumLength = (USHORT)(Len + 1);
    DestinationString->Buffer = (PCHAR)SourceString;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAnsiStringToUnicodeString(
    PUNICODE_STRING DestinationString,
    const ANSI_STRING *SourceString,
    BOOLEAN AllocateDestinationString)
{
    USHORT Index;

    if (!AllocateDestinationString)
        return STATUS_INVALID_PARAMETER;

    DestinationString->Buffer = malloc(((size_t)SourceString->Length + 1) * sizeof(WCHAR));
    if (!DestinationString->Buffer)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < SourceString->Length; Index++)
        DestinationString->Buffer[Index] = (WCHAR)(UCHAR)SourceString->Buffer[Index];
    DestinationString->Buffer[SourceString->Length] = UNICODE_NULL;
    DestinationString->Length = (USHORT)(SourceString->Length * sizeof(WCHAR));
    DestinationString->MaximumLength = (USHORT)((SourceString->Length + 1) * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlFreeUnicodeString(
    PUNICODE_STRING UnicodeString)
{
    free(UnicodeString->Buffer);
    UnicodeString->Buffer = NULL;
    UnicodeString->Length = 0;
    UnicodeString->MaximumLength = 0;
}

static BOOLEAN
BytesAre(
    const VOID *Buffer,
    UCHAR Value,
    SIZE_T Length)
{
    const UCHAR *Bytes = Buffer;
    SIZE_T Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Bytes[Index] != Value)
            return FALSE;
    }

    return TRUE;
}

static VOID
InitIpv6(
    struct in6_addr *Address,
    const UCHAR Bytes[16])
{
    memcpy(Address->s6_bytes, Bytes, 16);
}

static VOID
CheckExactFit(
    const UCHAR IpBytes[16],
    ULONG ScopeId,
    USHORT Port,
    PCSTR Expected)
{
    UCHAR BufferA[128];
    UCHAR BufferB[128];
    struct in6_addr Address;
    ULONG ExpectedLength;
    ULONG LengthA;
    ULONG LengthB;
    NTSTATUS StatusA;
    NTSTATUS StatusB;

    InitIpv6(&Address, IpBytes);
    ExpectedLength = (ULONG)strlen(Expected) + 1;
    LengthA = ExpectedLength;
    LengthB = ExpectedLength;
    memset(BufferA, 0xAA, sizeof(BufferA));
    memset(BufferB, 0x55, sizeof(BufferB));
    LastMbSize = 0;
    LastUnicodeSize = 0;

    StatusA = RtlIpv6AddressToStringExA(&Address, ScopeId, Port, (PSTR)BufferA, &LengthA);
    StatusB = RtlIpv6AddressToStringExA(&Address, ScopeId, Port, (PSTR)BufferB, &LengthB);
    CHECK(StatusA == STATUS_SUCCESS && StatusB == STATUS_SUCCESS);
    CHECK(LengthA == ExpectedLength && LengthB == ExpectedLength);
    CHECK(strcmp((PCSTR)BufferA, Expected) == 0 && strcmp((PCSTR)BufferB, Expected) == 0);
    CHECK(BytesAre(BufferA + ExpectedLength, 0xAA, sizeof(BufferA) - ExpectedLength) &&
          BytesAre(BufferB + ExpectedLength, 0x55, sizeof(BufferB) - ExpectedLength));
    CHECK(LastMbSize <= ExpectedLength);
    CHECK(LastUnicodeSize == ExpectedLength * sizeof(WCHAR));
}

static VOID
TestExactFitBuffers(VOID)
{
    static const UCHAR Full39[16] = {
        0x11, 0x11, 0x22, 0x22, 0x33, 0x33, 0x44, 0x44,
        0x55, 0x55, 0x66, 0x66, 0x77, 0x77, 0x88, 0x88
    };
    static const UCHAR Full38[16] = {
        0x11, 0x11, 0x22, 0x22, 0x33, 0x33, 0x44, 0x44,
        0x55, 0x55, 0x66, 0x66, 0x77, 0x77, 0x08, 0x88
    };
    static const UCHAR Loopback[16] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1
    };
    static const UCHAR AllOnes[16] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
    };
    static const UCHAR Ipv4Mapped[16] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 255, 255, 255, 255
    };

    CheckExactFit(Full39, 0, 0, "1111:2222:3333:4444:5555:6666:7777:8888");
    CheckExactFit(Full38, 0, 0, "1111:2222:3333:4444:5555:6666:7777:888");
    CheckExactFit(Loopback, 0, 0, "::1");
    CheckExactFit(AllOnes, 4294967295u, 0xFFFF, "[ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff%4294967295]:65535");
    CheckExactFit(Ipv4Mapped, 4294967295u, 0xFFFF, "[::ffff:255.255.255.255%4294967295]:65535");
}

static VOID
TestBufferTooSmallAndQuery(VOID)
{
    static const UCHAR Full39[16] = {
        0x11, 0x11, 0x22, 0x22, 0x33, 0x33, 0x44, 0x44,
        0x55, 0x55, 0x66, 0x66, 0x77, 0x77, 0x88, 0x88
    };
    static const UCHAR AllOnes[16] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
    };
    UCHAR Buffer[128];
    struct in6_addr Address;
    ULONG Length;
    NTSTATUS Status;

    InitIpv6(&Address, Full39);
    memset(Buffer, 0xAA, sizeof(Buffer));
    Length = 39;
    Status = RtlIpv6AddressToStringExA(&Address, 0, 0, (PSTR)Buffer, &Length);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(Length == 40);
    CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));

    memset(Buffer, 0xAA, sizeof(Buffer));
    Length = 0;
    Status = RtlIpv6AddressToStringExA(&Address, 0, 0, (PSTR)Buffer, &Length);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(Length == 40);
    CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));

    InitIpv6(&Address, AllOnes);
    memset(Buffer, 0xAA, sizeof(Buffer));
    Length = 58;
    Status = RtlIpv6AddressToStringExA(&Address, 4294967295u, 0xFFFF, (PSTR)Buffer, &Length);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(Length == 59);
    CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));
}

static VOID
TestOversizedCallerLength(VOID)
{
    static const UCHAR Full39[16] = {
        0x11, 0x11, 0x22, 0x22, 0x33, 0x33, 0x44, 0x44,
        0x55, 0x55, 0x66, 0x66, 0x77, 0x77, 0x88, 0x88
    };
    UCHAR BufferA[128];
    UCHAR BufferB[128];
    struct in6_addr Address;
    ULONG LengthA;
    ULONG LengthB;
    NTSTATUS StatusA;
    NTSTATUS StatusB;

    InitIpv6(&Address, Full39);
    memset(BufferA, 0xAA, sizeof(BufferA));
    memset(BufferB, 0x55, sizeof(BufferB));
    LengthA = 1000;
    LengthB = 1000;
    StatusA = RtlIpv6AddressToStringExA(&Address, 0, 0, (PSTR)BufferA, &LengthA);
    StatusB = RtlIpv6AddressToStringExA(&Address, 0, 0, (PSTR)BufferB, &LengthB);
    CHECK(StatusA == STATUS_SUCCESS && StatusB == STATUS_SUCCESS);
    CHECK(LengthA == 40 && LengthB == 40);
    CHECK(strcmp((PCSTR)BufferA, "1111:2222:3333:4444:5555:6666:7777:8888") == 0 &&
          strcmp((PCSTR)BufferB, "1111:2222:3333:4444:5555:6666:7777:8888") == 0);
    CHECK(BytesAre(BufferA + 40, 0xAA, sizeof(BufferA) - 40) &&
          BytesAre(BufferB + 40, 0x55, sizeof(BufferB) - 40));
}

static VOID
TestInvalidPointers(VOID)
{
    UCHAR Buffer[64];
    struct in6_addr Address;
    ULONG Length;
    NTSTATUS Status;

    memset(&Address, 0, sizeof(Address));
    memset(Buffer, 0xAA, sizeof(Buffer));

    Length = sizeof(Buffer);
    Status = RtlIpv6AddressToStringExA(NULL, 0, 0, (PSTR)Buffer, &Length);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));

    Length = sizeof(Buffer);
    Status = RtlIpv6AddressToStringExA(&Address, 0, 0, NULL, &Length);
    CHECK(Status == STATUS_INVALID_PARAMETER);

    Status = RtlIpv6AddressToStringExA(&Address, 0, 0, (PSTR)Buffer, NULL);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));
}

int
main(void)
{
    TestExactFitBuffers();
    TestBufferTooSmallAndQuery();
    TestOversizedCallerLength();
    TestInvalidPointers();
    printf("rtl_network: %lu checks, %lu failures\n", Checks, Failures);
    return Failures != 0;
}
