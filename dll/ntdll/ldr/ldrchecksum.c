/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the checksum of an image file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

static
BOOLEAN
LdrpFileMatchesChecksum(
    _In_ PVOID View,
    _In_ ULONG Length,
    _In_ PIMAGE_NT_HEADERS NtHeaders)
{
    PULONG Field = &NtHeaders->OptionalHeader.CheckSum;
    ULONG FieldOffset = (ULONG)((PUCHAR)Field - (PUCHAR)View);
    PUCHAR Data = View;
    ULONGLONG Sum = 0;
    ULONG Offset;

    C_ASSERT(FIELD_OFFSET(IMAGE_NT_HEADERS32, OptionalHeader.CheckSum) == FIELD_OFFSET(IMAGE_NT_HEADERS64, OptionalHeader.CheckSum));

    if (*Field == 0)
        return TRUE;

    for (Offset = 0; Offset + 1 < Length; Offset += sizeof(USHORT))
    {
        if (Offset - FieldOffset >= sizeof(*Field))
            Sum += *(PUSHORT)(Data + Offset);
    }

    if (Length & 1)
        Sum += Data[Length - 1];

    while (Sum > MAXUSHORT)
        Sum = (Sum & MAXUSHORT) + (Sum >> 16);

    return (ULONG)Sum + Length == *Field;
}

/* Neither the table nor a name of an untrusted file may lead out of the view */
static
NTSTATUS
LdrpReportImports(
    _In_ PVOID View,
    _In_ SIZE_T ViewSize,
    _In_ PIMAGE_NT_HEADERS NtHeaders,
    _In_ PLDR_CALLBACK Callback,
    _In_opt_ PVOID CallbackContext)
{
    const ULONG_PTR End = (ULONG_PTR)View + ViewSize;
    PIMAGE_SECTION_HEADER Section = NULL;
    PIMAGE_IMPORT_DESCRIPTOR Import;
    ULONG Size;
    PSTR Name;

    Import = RtlImageDirectoryEntryToData(View, FALSE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    if (Import == NULL)
        return STATUS_SUCCESS;

    for (; (ULONG_PTR)(Import + 1) <= End; Import++)
    {
        if (Import->Name == 0)
            return STATUS_SUCCESS;

        Name = RtlImageRvaToVa(NtHeaders, View, Import->Name, &Section);
        if ((ULONG_PTR)Name < (ULONG_PTR)View || (ULONG_PTR)Name >= End)
            return STATUS_IMAGE_CHECKSUM_MISMATCH;

        Callback(CallbackContext, Name);
    }

    return STATUS_IMAGE_CHECKSUM_MISMATCH;
}

/* A set low bit of the handle asks for no check, only for the imports and characteristics */
NTSTATUS
NTAPI
LdrVerifyImageMatchesChecksum(
    _In_ HANDLE FileHandle,
    _In_opt_ PLDR_CALLBACK Callback,
    _In_opt_ PVOID CallbackContext,
    _Out_opt_ PUSHORT ImageCharacteristics)
{
    BOOLEAN Verify = !((ULONG_PTR)FileHandle & 1);
    FILE_STANDARD_INFORMATION FileInformation;
    IO_STATUS_BLOCK IoStatusBlock;
    PIMAGE_NT_HEADERS NtHeaders;
    USHORT Characteristics = 0;
    HANDLE SectionHandle;
    PVOID View = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    Status = NtCreateSection(&SectionHandle, SECTION_MAP_EXECUTE, NULL, NULL, PAGE_EXECUTE, SEC_COMMIT, FileHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtMapViewOfSection(SectionHandle, NtCurrentProcess(), &View, 0, 0, NULL, &ViewSize, ViewShare, 0, PAGE_EXECUTE);
    NtClose(SectionHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtQueryInformationFile(FileHandle, &IoStatusBlock, &FileInformation, sizeof(FileInformation), FileStandardInformation);
    if (NT_SUCCESS(Status) && (Verify || Callback != NULL || ImageCharacteristics != NULL))
    {
        _SEH2_TRY
        {
            NtHeaders = RtlImageNtHeader(View);
            if (NtHeaders == NULL)
            {
                Status = STATUS_INVALID_IMAGE_FORMAT;
            }
            else if (Verify && !LdrpFileMatchesChecksum(View, FileInformation.EndOfFile.LowPart, NtHeaders))
            {
                Status = STATUS_IMAGE_CHECKSUM_MISMATCH;
            }
            else
            {
                Characteristics = NtHeaders->FileHeader.Characteristics;
                if (Callback != NULL)
                    Status = LdrpReportImports(View, ViewSize, NtHeaders, Callback, CallbackContext);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = STATUS_IMAGE_CHECKSUM_MISMATCH;
        }
        _SEH2_END;
    }

    NtUnmapViewOfSection(NtCurrentProcess(), View);

    if (NT_SUCCESS(Status) && ImageCharacteristics != NULL)
        *ImageCharacteristics = Characteristics;

    return Status;
}
