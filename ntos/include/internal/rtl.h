/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel run-time library internals
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef _WIN64
VOID
NTAPI
RtlInitializeSListHead(IN PSLIST_HEADER ListHead);
#define InitializeSListHead RtlInitializeSListHead
#endif

#define RTL_FIND_CHAR_IN_UNICODE_STRING_START_AT_END        1

#define RTL_FIND_CHAR_IN_UNICODE_STRING_COMPLEMENT_CHAR_SET 2

#define RTL_FIND_CHAR_IN_UNICODE_STRING_CASE_INSENSITIVE    4

_IRQL_requires_max_(APC_LEVEL)
ULONG
NTAPI
RtlRosGetAppcompatVersion(VOID);

#define INVERTED_FUNCTION_TABLE_KERNEL_SIZE 256

typedef struct _INVERTED_FUNCTION_TABLE_ENTRY
{
    union
    {
        PVOID FunctionTable;
        PVOID DynamicTable;
    };
    PVOID ImageBase;
    ULONG SizeOfImage;
    ULONG SizeOfTable;
} INVERTED_FUNCTION_TABLE_ENTRY, *PINVERTED_FUNCTION_TABLE_ENTRY;

typedef struct _INVERTED_FUNCTION_TABLE_KERNEL_MODE
{
    ULONG CurrentSize;
    ULONG MaximumSize;
    volatile ULONG Epoch;
    UCHAR Overflow;
    INVERTED_FUNCTION_TABLE_ENTRY TableEntry[INVERTED_FUNCTION_TABLE_KERNEL_SIZE];
} INVERTED_FUNCTION_TABLE_KERNEL_MODE, *PINVERTED_FUNCTION_TABLE_KERNEL_MODE;

extern INVERTED_FUNCTION_TABLE_KERNEL_MODE PsInvertedFunctionTable;

PVOID
NTAPI
RtlPcToFileHeader(
    _In_ PVOID PcValue,
    _Out_ PVOID *BaseOfImage);

VOID
NTAPI
RtlQueryImageFunctionTable(
    _In_ PVOID ImageBase,
    _In_ ULONG SizeOfImage,
    _Out_ PVOID *FunctionTable,
    _Out_ PULONG SizeOfTable);

VOID
NTAPI
RtlInsertInvertedFunctionTableEntry(
    _In_ PVOID ImageBase,
    _In_ ULONG SizeOfImage,
    _In_opt_ PVOID FunctionTable,
    _In_ ULONG SizeOfTable);

VOID
NTAPI
RtlInsertInvertedFunctionTable(
    _In_ PVOID ImageBase,
    _In_ ULONG SizeOfImage);

VOID
NTAPI
RtlRemoveInvertedFunctionTable(
    _In_ PVOID ImageBase);

BOOLEAN
NTAPI
RtlLookupInvertedFunctionTable(
    _In_ PVOID PcValue,
    _Out_ PVOID *ImageBase,
    _Out_opt_ PVOID *FunctionTable,
    _Out_opt_ PULONG SizeOfTable,
    _Out_ PBOOLEAN Complete);

NTSTATUS
NTAPI
RtlQueryAtomListInAtomTable(
    _In_ PRTL_ATOM_TABLE AtomTable,
    _In_ ULONG MaxAtomCount,
    _Out_ ULONG *AtomCount,
    _Out_ RTL_ATOM *AtomList);

NTSTATUS
NTAPI
RtlFindCharInUnicodeString(
    _In_ ULONG Flags,
    _In_ PCUNICODE_STRING SearchString,
    _In_ PCUNICODE_STRING MatchString,
    _Out_ PUSHORT Position);
