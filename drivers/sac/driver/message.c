/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Texts of the console, read from the message table of the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

#include <ndk/rtlfuncs.h>

PSAC_MESSAGE_ENTRY GlobalMessageTable;
static ULONG GlobalMessageTableCount;

static
PMESSAGE_RESOURCE_ENTRY
FindMessage(
    _In_ PVOID ImageBase,
    _In_ ULONG MessageId,
    _Out_ PULONG Length)
{
    PMESSAGE_RESOURCE_ENTRY Message;
    NTSTATUS Status;

    Status = RtlFindMessage(ImageBase,
                            RT_MESSAGETABLE,
                            MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                            MessageId,
                            &Message);
    if (!NT_SUCCESS(Status))
        return NULL;

    ASSERT(Message->Flags & MESSAGE_RESOURCE_UNICODE);
    *Length = (Message->Length - FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text)) / sizeof(WCHAR);
    return Message;
}

static
VOID
CopyMessageText(
    _Out_writes_z_(Length + 1) PWCHAR Destination,
    _In_reads_(Length) PCWCH Source,
    _In_ ULONG Length)
{
    BOOLEAN Escaped = FALSE;

    for (; Length != 0 && *Source != UNICODE_NULL; Length--, Source++)
    {
        WCHAR Character = *Source;

        if (Character == L'%' && !Escaped)
        {
            Escaped = TRUE;
            continue;
        }

        if (Escaped)
        {
            Escaped = FALSE;

            if (Character == L'0')
                break;

            if (Character == L'\\')
            {
                *Destination++ = L'\r';
                Character = L'\n';
            }
            else if (Character == L'r')
            {
                Character = L'\r';
            }
            else if (Character == L'b')
            {
                Character = L' ';
            }
        }

        *Destination++ = Character;
    }

    *Destination = UNICODE_NULL;
}

NTSTATUS
NTAPI
PreloadGlobalMessageTable(
    _In_ PVOID ImageBase)
{
    PMESSAGE_RESOURCE_ENTRY Message;
    PSAC_MESSAGE_ENTRY Entry;
    PWCHAR Text;
    ULONG MessageId, Length;
    ULONG Count = 0, Characters = 0;

    PAGED_CODE();

    if (GlobalMessageTable)
        return STATUS_SUCCESS;

    for (MessageId = 1; MessageId <= SAC_MAX_MESSAGES; MessageId++)
    {
        if (FindMessage(ImageBase, MessageId, &Length))
        {
            Count++;
            Characters += Length + 1;
        }
    }

    if (Count == 0)
        return STATUS_INVALID_PARAMETER;

    GlobalMessageTable = SacAllocatePool(Count * sizeof(*Entry) + Characters * sizeof(WCHAR), GLOBAL_BLOCK_TAG);
    if (!GlobalMessageTable)
        return STATUS_NO_MEMORY;

    Entry = GlobalMessageTable;
    Text = (PWCHAR)&GlobalMessageTable[Count];

    for (MessageId = 1; MessageId <= SAC_MAX_MESSAGES; MessageId++)
    {
        Message = FindMessage(ImageBase, MessageId, &Length);
        if (Message)
        {
            Entry->Index = MessageId;
            Entry->Buffer = Text;
            CopyMessageText(Text, (PCWCH)Message->Text, Length);
            Text += Length + 1;
            Entry++;
        }
    }

    GlobalMessageTableCount = Count;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
TearDownGlobalMessageTable(VOID)
{
    GlobalMessageTableCount = 0;
    if (GlobalMessageTable)
        SacFreePool(GlobalMessageTable);

    return STATUS_SUCCESS;
}

PWCHAR
NTAPI
GetMessage(
    _In_ ULONG MessageIndex)
{
    ULONG i;

    for (i = 0; i < GlobalMessageTableCount; i++)
    {
        if (GlobalMessageTable[i].Index == MessageIndex)
            return GlobalMessageTable[i].Buffer;
    }

    return NULL;
}

ULONG
NTAPI
GetMessageLineCount(
    _In_ ULONG MessageIndex)
{
    PCWSTR Text = GetMessage(MessageIndex);
    ULONG Lines = 0;

    for (; Text && *Text; Text++)
    {
        if (*Text == L'\n')
            Lines++;
    }

    return Lines;
}
