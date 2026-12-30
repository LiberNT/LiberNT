/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host environment for compiling sdk/lib/rtl/sidhash.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uintptr_t SID_HASH_ENTRY;
typedef unsigned char BOOLEAN, UCHAR;
typedef void *PSID;

#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define _In_reads_opt_(Count)
#define _Out_
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlZeroMemory(Destination, Length) memset(Destination, 0, Length)

#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)

#define SID_HASH_SIZE 32

typedef struct _SID
{
    UCHAR Revision;
    UCHAR SubAuthorityCount;
    UCHAR IdentifierAuthority[6];
    ULONG SubAuthority[1];
} SID, *PISID;

typedef struct _SID_AND_ATTRIBUTES
{
    PSID Sid;
    ULONG Attributes;
} SID_AND_ATTRIBUTES, *PSID_AND_ATTRIBUTES;

typedef struct _SID_AND_ATTRIBUTES_HASH
{
    ULONG SidCount;
    PSID_AND_ATTRIBUTES SidAttr;
    SID_HASH_ENTRY Hash[SID_HASH_SIZE];
} SID_AND_ATTRIBUTES_HASH, *PSID_AND_ATTRIBUTES_HASH;

ULONG NTAPI RtlLengthSid(PSID Sid);
BOOLEAN NTAPI RtlEqualSid(PSID First, PSID Second);
