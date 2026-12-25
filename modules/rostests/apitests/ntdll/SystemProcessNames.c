/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the process records of SystemProcessInformation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
BOOLEAN
IsTerminatedProcessName(
    _In_ PCUNICODE_STRING Name)
{
    ULONG Minimum = Name->Length + sizeof(WCHAR);

    if (Name->Buffer == NULL)
        return FALSE;
    if ((Name->MaximumLength < Minimum) || (Name->MaximumLength > ALIGN_UP_BY(Minimum, 8)))
        return FALSE;
    return (Name->Buffer[Name->Length / sizeof(WCHAR)] == UNICODE_NULL);
}

static
BOOLEAN
IsNameInRecord(
    _In_ const UCHAR *Record,
    _In_ PCUNICODE_STRING ImageName,
    _In_ ULONG RecordLength)
{
    ULONG_PTR Start = (ULONG_PTR)Record;
    ULONG_PTR Name = (ULONG_PTR)ImageName->Buffer;

    if (Name % sizeof(WCHAR) || ImageName->Length % sizeof(WCHAR) ||
        ImageName->MaximumLength % sizeof(WCHAR))
        return FALSE;
    if ((Name < Start + sizeof(SYSTEM_PROCESS_INFORMATION)) || (Name - Start > RecordLength))
        return FALSE;
    RecordLength -= (ULONG)(Name - Start);
    return ImageName->MaximumLength <= RecordLength &&
           ImageName->Length + sizeof(WCHAR) <= RecordLength;
}

static
VOID
TestProcessImageName(VOID)
{
    PUNICODE_STRING ImagePath = &NtCurrentPeb()->ProcessParameters->ImagePathName;
    SYSTEM_PROCESS_INFORMATION Info, Current = { 0 };
    PUCHAR Buffer;
    UNICODE_STRING BaseName;
    const ULONG Size = 0x100000;
    ULONG Length = 0;
    USHORT Index;
    NTSTATUS Status;

    Index = ImagePath->Length / sizeof(WCHAR);
    while (Index != 0 && ImagePath->Buffer[Index - 1] != L'\\')
        Index--;
    BaseName.Buffer = &ImagePath->Buffer[Index];
    BaseName.Length = BaseName.MaximumLength = ImagePath->Length - Index * sizeof(WCHAR);

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!Buffer)
    {
        skip("Could not allocate process information\n");
        return;
    }
    RtlFillMemory(Buffer, Size, 0xCC);
    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Length <= Size, "Returned length %lu for a %lu-byte buffer\n", Length, Size);
    if (NT_SUCCESS(Status))
    {
        BOOLEAN CurrentFound = FALSE, CurrentNamed = FALSE;
        ULONG Offset = 0, Record, Named = 0, Unterminated = 0, Malformed = 0;

        Length = min(Length, Size);
        for (;;)
        {
            if (Length - Offset < sizeof(Info))
            {
                Malformed++;
                trace("Record at offset %lu ends past the %lu returned bytes\n", Offset, Length);
                break;
            }
            /* Records are pointer aligned, which can be less than the structure's alignment */
            RtlCopyMemory(&Info, Buffer + Offset, sizeof(Info));
            Record = (Info.NextEntryOffset != 0) ? Info.NextEntryOffset : Length - Offset;
            if (Info.NextEntryOffset &&
                (Record < sizeof(Info) || Record % sizeof(PVOID) ||
                 Record > Length - Offset - sizeof(Info)))
            {
                Malformed++;
                trace("Record at offset %lu has next entry offset %lu in %lu returned bytes\n",
                      Offset, Info.NextEntryOffset, Length);
                break;
            }
            if (Info.ImageName.Buffer || Info.ImageName.Length || Info.ImageName.MaximumLength)
            {
                Named++;
                if (!IsNameInRecord(Buffer + Offset, &Info.ImageName, Record))
                {
                    Malformed++;
                    trace("pid %p: name at %p with length %u lies outside its %lu-byte record\n",
                          Info.UniqueProcessId, Info.ImageName.Buffer, Info.ImageName.Length, Record);
                }
                else
                {
                    if (Info.UniqueProcessId == NtCurrentTeb()->ClientId.UniqueProcess)
                        CurrentNamed = TRUE;
                    if (!IsTerminatedProcessName(&Info.ImageName))
                    {
                        Unterminated++;
                        trace("pid %p %.*ls: length %u, maximum %u\n",
                              Info.UniqueProcessId,
                              Info.ImageName.Length / (int)sizeof(WCHAR), Info.ImageName.Buffer,
                              Info.ImageName.Length, Info.ImageName.MaximumLength);
                    }
                }
            }
            if (Info.UniqueProcessId == NtCurrentTeb()->ClientId.UniqueProcess)
            {
                CurrentFound = TRUE;
                Current = Info;
            }
            if (Info.NextEntryOffset == 0)
                break;
            Offset += Info.NextEntryOffset;
        }
        ok(Malformed == 0, "%lu process records are malformed\n", Malformed);
        ok(Named != 0, "No process has a name\n");
        ok(Unterminated == 0, "%lu of %lu process names are not terminated inside their maximum length\n",
           Unterminated, Named);

        ok(CurrentFound, "Current process not listed\n");
        ok(CurrentNamed, "Current process has no name inside its record\n");
        if (CurrentNamed)
        {
            ok(RtlEqualUnicodeString(&Current.ImageName, &BaseName, TRUE),
               "Image name %.*ls, expected %.*ls\n",
               Current.ImageName.Length / (int)sizeof(WCHAR), Current.ImageName.Buffer,
               BaseName.Length / (int)sizeof(WCHAR), BaseName.Buffer);
            ok(IsTerminatedProcessName(&Current.ImageName),
               "Image name length %u, maximum length %u\n",
               Current.ImageName.Length, Current.ImageName.MaximumLength);
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

START_TEST(SystemProcessNames)
{
    TestProcessImageName();
}
