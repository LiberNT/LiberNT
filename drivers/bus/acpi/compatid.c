/*
 * PROJECT:     LiberNT ACPI Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compatible identifiers reported for one _CID entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>

static
BOOLEAN
AcpiAppendCompatibleId(
    _Inout_updates_(Count) PWCHAR Buffer,
    _In_ ULONG Count,
    _Inout_ PULONG Length,
    _In_ PCSTR Prefix,
    _In_ PCSTR Id)
{
    ULONG Index = *Length;

    ASSERT(Index <= Count);

    while (*Prefix != '\0')
    {
        if (Index >= Count)
            return FALSE;
        Buffer[Index++] = (WCHAR)(UCHAR)*Prefix++;
    }
    while (*Id != '\0')
    {
        if (Index >= Count)
            return FALSE;
        Buffer[Index++] = (WCHAR)(UCHAR)*Id++;
    }
    if (Index >= Count)
        return FALSE;
    Buffer[Index++] = UNICODE_NULL;

    ASSERT(Index > *Length);
    ASSERT(Index <= Count);
    *Length = Index;
    return TRUE;
}

ULONG
AcpiFormatCompatibleId(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Cid)
{
    ULONG Length = 0;

    ASSERT(Buffer != NULL);
    ASSERT(Cid != NULL);

    if (Cid[0] == '\0')
        return 0;

    if (strchr(Cid, '\\') != NULL)
    {
        if (!AcpiAppendCompatibleId(Buffer, Count, &Length, "", Cid))
            return 0;
        ASSERT(Length <= Count);
        return Length;
    }

    if (!AcpiAppendCompatibleId(Buffer, Count, &Length, "ACPI\\", Cid) ||
        !AcpiAppendCompatibleId(Buffer, Count, &Length, "*", Cid))
    {
        return 0;
    }

    ASSERT(Length <= Count);
    return Length;
}
