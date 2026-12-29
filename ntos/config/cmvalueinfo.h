/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Format a registry value from a loaded hive or a flat boot hive
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static
USHORT
CmpValueNameSize(
    _In_ PCM_KEY_VALUE Value)
{
    if (Value->Flags & VALUE_COMP_NAME)
    {
        return (USHORT)(Value->NameLength * sizeof(WCHAR));
    }

    return Value->NameLength;
}

static
VOID
CmpCopyValueName(
    _In_ PCM_KEY_VALUE Value,
    _Out_writes_bytes_(Size) PWCHAR Buffer,
    _In_ USHORT Size)
{
    if (Value->Flags & VALUE_COMP_NAME)
    {
        CmpCopyCompressedName(Buffer, Size, Value->Name, Value->NameLength);
        return;
    }

    RtlCopyMemory(Buffer, Value->Name, Size);
}

/*
 * Writes one value out in the shape the information class asks for. A buffer
 * too small for the fixed part gets nothing and STATUS_BUFFER_TOO_SMALL; one
 * that holds the fixed part but not the whole answer is filled as far as it
 * goes and told STATUS_BUFFER_OVERFLOW.
 */
static
NTSTATUS
CmpPrepareValueInformation(
    _In_ PCM_KEY_VALUE ValueKey,
    _In_ KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
    _Out_writes_bytes_opt_(Length) PVOID KeyValueInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength,
    _Out_ PVOID *Destination,
    _Out_ PULONG Bytes)
{
    NTSTATUS Status;
    ULONG DataLength;
    ULONG NameSize;
    ULONG HeaderSize;
    ULONG DataOffset;
    ULONG Required;
    ULONG Copied;
    ULONG Align;

    ASSERT(ValueKey != NULL);
    ASSERT(ValueKey->Signature == CM_KEY_VALUE_SIGNATURE);
    ASSERT(ResultLength != NULL);
    ASSERT(Destination != NULL);
    ASSERT(Bytes != NULL);
    NameSize = CmpValueNameSize(ValueKey);
    CmpIsKeyValueSmall(&DataLength, ValueKey->DataLength);
    *Destination = NULL;
    *Bytes = 0;
    Status = STATUS_SUCCESS;
    *ResultLength = 0;

    switch (KeyValueInformationClass)
    {
        case KeyValueBasicInformation:
        {
            PKEY_VALUE_BASIC_INFORMATION Answer = KeyValueInformation;

            HeaderSize = FIELD_OFFSET(KEY_VALUE_BASIC_INFORMATION, Name);
            Required = HeaderSize + NameSize;
            *ResultLength = Required;

            if (Length < HeaderSize)
                return STATUS_BUFFER_TOO_SMALL;

            Answer->TitleIndex = 0;
            Answer->Type = ValueKey->Type;
            Answer->NameLength = NameSize;

            Copied = min(NameSize, Length - HeaderSize);
            if (Copied != 0) CmpCopyValueName(ValueKey, Answer->Name, (USHORT)Copied);

            if (Length < Required) Status = STATUS_BUFFER_OVERFLOW;
            return Status;
        }

        case KeyValueFullInformation:
        case KeyValueFullInformationAlign64:
        {
            PKEY_VALUE_FULL_INFORMATION Answer = KeyValueInformation;

            Align = (KeyValueInformationClass == KeyValueFullInformationAlign64)
                        ? sizeof(ULONGLONG) : sizeof(ULONG);

            HeaderSize = FIELD_OFFSET(KEY_VALUE_FULL_INFORMATION, Name);
            DataOffset = ALIGN_UP_BY(HeaderSize + NameSize, Align);
            Required = DataOffset + DataLength;
            *ResultLength = Required;

            if (Length < HeaderSize)
                return STATUS_BUFFER_TOO_SMALL;

            Answer->TitleIndex = 0;
            Answer->Type = ValueKey->Type;
            Answer->NameLength = NameSize;
            Answer->DataOffset = DataOffset;
            Answer->DataLength = DataLength;

            Copied = min(NameSize, Length - HeaderSize);
            if (Copied != 0) CmpCopyValueName(ValueKey, Answer->Name, (USHORT)Copied);

            if (Length < Required)
            {
                Status = STATUS_BUFFER_OVERFLOW;
                if (Length <= DataOffset) return Status;
            }

            if (DataLength == 0) return Status;

            *Destination = (PUCHAR)KeyValueInformation + DataOffset;
            *Bytes = min(DataLength, Length - DataOffset);
            return Status;
        }

        case KeyValuePartialInformation:
        {
            PKEY_VALUE_PARTIAL_INFORMATION Answer = KeyValueInformation;

            HeaderSize = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
            Required = HeaderSize + DataLength;
            *ResultLength = Required;

            if (Length < HeaderSize)
                return STATUS_BUFFER_TOO_SMALL;

            Answer->TitleIndex = 0;
            Answer->Type = ValueKey->Type;
            Answer->DataLength = DataLength;

            if (Length < Required) Status = STATUS_BUFFER_OVERFLOW;
            if (DataLength == 0) return Status;

            *Destination = Answer->Data;
            *Bytes = min(DataLength, Length - HeaderSize);
            return Status;
        }

        case KeyValuePartialInformationAlign64:
        {
            PKEY_VALUE_PARTIAL_INFORMATION_ALIGN64 Answer = KeyValueInformation;

            HeaderSize = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION_ALIGN64, Data);
            Required = HeaderSize + DataLength;
            *ResultLength = Required;

            if (Length < HeaderSize)
                return STATUS_BUFFER_TOO_SMALL;

            Answer->Type = ValueKey->Type;
            Answer->DataLength = DataLength;

            if (Length < Required) Status = STATUS_BUFFER_OVERFLOW;
            if (DataLength == 0) return Status;

            *Destination = Answer->Data;
            *Bytes = min(DataLength, Length - HeaderSize);
            return Status;
        }

        default:
            return STATUS_INVALID_PARAMETER;
    }
}
