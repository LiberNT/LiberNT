/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Lookup of a message in the message table of an image
 * COPYRIGHT:   Copyright 1995 Thomas Sandford
 *              Copyright 1996 Martin von Loewis
 *              Copyright 2003 Alexandre Julliard
 *              Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTL_MESSAGE_TABLE_NAME 1

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlFindMessage(
    _In_ PVOID BaseAddress,
    _In_ ULONG Type,
    _In_ ULONG Language,
    _In_ ULONG MessageId,
    _Out_ PMESSAGE_RESOURCE_ENTRY *MessageResourceEntry)
{
    PIMAGE_RESOURCE_DATA_ENTRY DataEntry;
    PMESSAGE_RESOURCE_DATA Table;
    PMESSAGE_RESOURCE_BLOCK Block;
    PMESSAGE_RESOURCE_ENTRY Entry;
    LDR_RESOURCE_INFO Info;
    NTSTATUS Status;
    ULONG Index;

    Info.Type = Type;
    Info.Name = RTL_MESSAGE_TABLE_NAME;
    Info.Language = Language;

    Status = LdrFindResource_U(BaseAddress, &Info, RESOURCE_DATA_LEVEL, &DataEntry);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = LdrAccessResource(BaseAddress, DataEntry, (PVOID *)&Table, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index < Table->NumberOfBlocks; Index++)
    {
        Block = &Table->Blocks[Index];
        if (MessageId < Block->LowId || MessageId > Block->HighId)
            continue;

        Entry = (PMESSAGE_RESOURCE_ENTRY)((PUCHAR)Table + Block->OffsetToEntries);
        for (Index = MessageId - Block->LowId; Index != 0; Index--)
        {
            ASSERT(Entry->Length >= FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text));
            Entry = (PMESSAGE_RESOURCE_ENTRY)((PUCHAR)Entry + Entry->Length);
        }

        *MessageResourceEntry = Entry;
        return STATUS_SUCCESS;
    }

    return STATUS_MESSAGE_NOT_FOUND;
}
