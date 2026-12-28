/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SID lookup hash over an array of SIDs and attributes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_SID_HASH_BITS (sizeof(SID_HASH_ENTRY) * 8)

static
UCHAR
RtlpSidHashKey(
    _In_ PISID Sid)
{
    return (UCHAR)Sid->SubAuthority[Sid->SubAuthorityCount - 1];
}

NTSTATUS
NTAPI
RtlSidHashInitialize(
    _In_reads_opt_(SidCount) PSID_AND_ATTRIBUTES SidAttr,
    _In_ ULONG SidCount,
    _Out_ PSID_AND_ATTRIBUTES_HASH SidAttrHash)
{
    ULONG Hashed;
    UCHAR Key;
    ULONG i;

    if (SidAttrHash == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(SidAttrHash, sizeof(*SidAttrHash));

    if (SidAttr == NULL || SidCount == 0)
        return STATUS_SUCCESS;

    SidAttrHash->SidCount = SidCount;
    SidAttrHash->SidAttr = SidAttr;

    Hashed = min(SidCount, (ULONG)RTLP_SID_HASH_BITS);
    for (i = 0; i < Hashed; i++)
    {
        Key = RtlpSidHashKey(SidAttr[i].Sid);
        SidAttrHash->Hash[Key & 0xF] |= (SID_HASH_ENTRY)1 << i;
        SidAttrHash->Hash[(SID_HASH_SIZE / 2) + (Key >> 4)] |= (SID_HASH_ENTRY)1 << i;
    }

    return STATUS_SUCCESS;
}

PSID_AND_ATTRIBUTES
NTAPI
RtlSidHashLookup(
    _In_opt_ PSID_AND_ATTRIBUTES_HASH SidAttrHash,
    _In_opt_ PSID Sid)
{
    PISID Wanted = Sid;
    SID_HASH_ENTRY Candidates;
    ULONG Length;
    UCHAR Key;
    ULONG i;

    if (SidAttrHash == NULL || Sid == NULL)
        return NULL;

    Length = RtlLengthSid(Sid);
    Key = RtlpSidHashKey(Wanted);
    Candidates = SidAttrHash->Hash[Key & 0xF] & SidAttrHash->Hash[(SID_HASH_SIZE / 2) + (Key >> 4)];

    for (i = 0; Candidates != 0; i++, Candidates >>= 1)
    {
        if ((Candidates & 1) && RtlEqualMemory(SidAttrHash->SidAttr[i].Sid, Sid, Length))
            return &SidAttrHash->SidAttr[i];
    }

    for (i = RTLP_SID_HASH_BITS; i < SidAttrHash->SidCount; i++)
    {
        if (RtlEqualMemory(SidAttrHash->SidAttr[i].Sid, Sid, Length))
            return &SidAttrHash->SidAttr[i];
    }

    return NULL;
}
