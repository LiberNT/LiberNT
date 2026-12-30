/*
 * PROJECT:     LiberNT NTFS driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the path names files are opened by
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/pathname.h"

static
BOOLEAN
NtfsIsInvalidNameCharacter(
    _In_ WCHAR Character)
{
    return Character < 0x20 || Character == L'/' || Character == L'|' || FsRtlIsUnicodeCharacterWild(Character);
}

/* Finds the first component no file can have. ParentLength is the length in characters of the path before it. */
BOOLEAN
NtfsFindInvalidComponent(
    _In_ PUNICODE_STRING Name,
    _Out_ PUSHORT ParentLength)
{
    ULONG CharacterCount = Name->Length / sizeof(WCHAR);
    ULONG ComponentStart = 0;
    ULONG Index;

    *ParentLength = 0;
    for (Index = 0; Index < CharacterCount; Index++)
    {
        if (Name->Buffer[Index] == L':')
            return FALSE;
        if (Name->Buffer[Index] == L'\\')
        {
            ComponentStart = Index + 1;
        }
        else if (NtfsIsInvalidNameCharacter(Name->Buffer[Index]))
        {
            *ParentLength = (USHORT)(ComponentStart > 1 ? ComponentStart - 1 : ComponentStart);
            return TRUE;
        }
    }
    return FALSE;
}

/* With DeferCharacters the caller reports invalid characters itself, once the folders before them are resolved. */
NTSTATUS
NtfsValidateCreateName(
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN DeferCharacters)
{
    ULONG CharacterCount;
    ULONG LeadingSeparators = 0;
    ULONG ComponentStart;
    ULONG Index;
    BOOLEAN InStream;

    if (!Name->Length)
        return STATUS_SUCCESS;
    if (!Name->Buffer || (Name->Length & (sizeof(WCHAR) - 1)) != 0)
        return STATUS_OBJECT_NAME_INVALID;

    CharacterCount = Name->Length / sizeof(WCHAR);
    while (LeadingSeparators < CharacterCount && Name->Buffer[LeadingSeparators] == L'\\')
        LeadingSeparators++;
    if (LeadingSeparators > 2)
        return STATUS_OBJECT_NAME_INVALID;

    ComponentStart = LeadingSeparators;
    InStream = FALSE;
    for (Index = LeadingSeparators; Index < CharacterCount; Index++)
    {
        ULONG ComponentLength;
        WCHAR Character = Name->Buffer[Index];

        if (Character != L'\\')
        {
            if (Character == L':')
                InStream = TRUE;
            else if (!InStream && !DeferCharacters && NtfsIsInvalidNameCharacter(Character))
                return STATUS_OBJECT_NAME_INVALID;
            continue;
        }
        if (InStream)
            return STATUS_OBJECT_NAME_INVALID;
        if (Index == ComponentStart)
            return STATUS_OBJECT_NAME_INVALID;

        ComponentLength = Index - ComponentStart;
        if (ComponentLength == 1 && Name->Buffer[ComponentStart] == L'.')
            return Index + 1 < CharacterCount ? STATUS_OBJECT_PATH_NOT_FOUND : STATUS_OBJECT_NAME_INVALID;
        if (ComponentLength == 2 && Name->Buffer[ComponentStart] == L'.' && Name->Buffer[ComponentStart + 1] == L'.')
            return STATUS_OBJECT_NAME_INVALID;
        ComponentStart = Index + 1;
    }

    if (ComponentStart < CharacterCount)
    {
        ULONG ComponentLength = CharacterCount - ComponentStart;

        if (ComponentLength == 1 && Name->Buffer[ComponentStart] == L'.')
            return STATUS_OBJECT_NAME_INVALID;
        if (ComponentLength == 2 && Name->Buffer[ComponentStart] == L'.' && Name->Buffer[ComponentStart + 1] == L'.')
            return STATUS_OBJECT_NAME_INVALID;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NtfsTranslateNotFoundStatus(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name)
{
    UNICODE_STRING ParentName;
    UNICODE_STRING TrimmedName;
    PNtfsFileRecord ParentFile = NULL;
    PWCHAR LeafName;
    USHORT ParentLength;
    USHORT LeafLength;
    ULONG RemainingNameLength = 0;
    BOOLEAN InvalidComponent;
    NTSTATUS Status;

    /*
     * Trailing separators only constrain the object type, they are not part
     * of the name hierarchy: classify the path by its last real component,
     * so that a missing intermediate directory reports as an object path
     * failure rather than a missing leaf.
     */
    TrimmedName = *Name;
    while (TrimmedName.Length > sizeof(WCHAR) &&
           TrimmedName.Buffer[TrimmedName.Length / sizeof(WCHAR) - 1] == L'\\')
        TrimmedName.Length -= sizeof(WCHAR);

    InvalidComponent = NtfsFindInvalidComponent(&TrimmedName, &ParentLength);
    if (InvalidComponent && ParentLength == 0)
        return STATUS_OBJECT_NAME_INVALID;
    if (!InvalidComponent && !NtfsSplitParentName(&TrimmedName, &ParentLength, &LeafName, &LeafLength))
        return STATUS_OBJECT_NAME_NOT_FOUND;

    ParentName.Buffer = Name->Buffer;
    ParentName.Length = ParentLength * sizeof(WCHAR);
    ParentName.MaximumLength = ParentName.Length;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, ParentName.Buffer, ParentName.Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &ParentFile);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0 && ParentFile && (NtfsFileRecordGetHeader(ParentFile)->Flags & FR_IS_DIRECTORY))
        Status = InvalidComponent ? STATUS_OBJECT_NAME_INVALID : STATUS_OBJECT_NAME_NOT_FOUND;
    else
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    if (ParentFile)
        NtfsFileRecordDestroy(ParentFile);
    return Status;
}
