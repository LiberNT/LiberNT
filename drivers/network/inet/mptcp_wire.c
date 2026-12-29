/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parse MPTCP options across TCP input buffers and handle unmatched joins
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mptcp.h"
#include <string.h>

#define MP_TCP_KIND 30
#define MP_JOIN_SUBTYPE 1
#define MP_TCPRST_SUBTYPE 8
#define MP_TCPRST_MPTCP_ERROR 1

int
MpFindOption(const uint8_t *First, uint16_t FirstSize, const uint8_t *Second, uint16_t Size,
             uint8_t Subtype, MP_OPTION *Output)
{
    uint8_t Scratch[sizeof(Output->Bytes)];
    const uint8_t *Bytes = First;
    unsigned Offset = 0;

    if (!Output)
        return 0;
    Output->Size = 0;
    if (Size > sizeof(Scratch) || FirstSize > Size || (FirstSize && !First) || (FirstSize != Size && !Second))
        return 0;
    if (FirstSize < Size)
    {
        if (FirstSize)
            memcpy(Scratch, First, FirstSize);
        memcpy(Scratch + FirstSize, Second, Size - FirstSize);
        Bytes = Scratch;
    }
    while (Offset < Size)
    {
        const uint8_t *Option = Bytes + Offset;
        unsigned Remaining = Size - Offset;
        uint8_t Length;

        if (!Option[0])
            break;
        if (Option[0] == 1)
        {
            Offset++;
            continue;
        }
        if (Remaining < 2)
            break;
        Length = Option[1];
        if (Length < 2 || Length > Remaining)
            break;
        if (Option[0] == MP_TCP_KIND && Length >= 3 && (Option[2] >> 4) == Subtype)
        {
            memcpy(Output->Bytes, Option, Length);
            Output->Size = Length;
            return 1;
        }
        Offset += Length;
    }
    return 0;
}

uint32_t
MpUnmatchedSyn(const uint8_t *First, uint16_t FirstSize, const uint8_t *Second, uint16_t Size)
{
    MP_OPTION Join;

    if (!MpFindOption(First, FirstSize, Second, Size, MP_JOIN_SUBTYPE, &Join))
        return 0;
    return (MP_TCP_KIND << 24) | (4U << 16) | (MP_TCPRST_SUBTYPE << 12) | MP_TCPRST_MPTCP_ERROR;
}
