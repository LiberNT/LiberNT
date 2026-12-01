/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Locate a firmware record in an SMBIOS 2 or 3 table
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <bl.h>
#include <arc/loaderblk.h>

#define SMBIOS_TYPE_END 127

const UCHAR*
FwFindSmbiosStructure(
    _In_ UCHAR Type,
    _Out_opt_ const UCHAR** RecordEnd)
{
    const SMBIOS3_ENTRY_POINT* Entry3 = FwGetSmbiosEntryPoint();
    const SMBIOS_ENTRY_POINT* Entry2 = (const SMBIOS_ENTRY_POINT*)Entry3;
    const UCHAR* Record;
    ULONGLONG Address;
    ULONG Length, Next;

    if (!Entry3)
        return NULL;

    if (RtlEqualMemory(Entry3->Anchor, "_SM3_", 5) && Entry3->Length >= sizeof(*Entry3))
    {
        Address = Entry3->TableAddress;
        Length = Entry3->MaxStructureSize;
    }
    else if (RtlEqualMemory(Entry2->Anchor, "_SM_", 4) &&
             Entry2->Length >= FIELD_OFFSET(SMBIOS_ENTRY_POINT, BcdRevision))
    {
        Address = Entry2->TableAddress;
        Length = Entry2->TableLength;
    }
    else
    {
        return NULL;
    }

    if (Address == 0 || Address > MAXULONG_PTR - (ULONG_PTR)Length)
        return NULL;

    Record = (const UCHAR*)(ULONG_PTR)Address;
    while (Length >= sizeof(SMBIOS_HEADER) + 2 && Record[0] != SMBIOS_TYPE_END)
    {
        Next = Record[1];
        if (Next < sizeof(SMBIOS_HEADER) || Next > Length - 2)
            return NULL;
        while (Next < Length - 1 && (Record[Next] || Record[Next + 1]))
            Next++;
        if (Next == Length - 1)
            return NULL;
        Next += 2;

        if (Record[0] == Type)
        {
            if (RecordEnd)
                *RecordEnd = Record + Next;
            return Record;
        }

        Record += Next;
        Length -= Next;
    }

    return NULL;
}
