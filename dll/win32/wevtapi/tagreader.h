/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the tags of a small XML document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <winevt.h>

typedef enum _TAG_KIND
{
    TagOpen,
    TagEmpty,
    TagClose
} TAG_KIND;

typedef struct _TAG
{
    TAG_KIND Kind;
    PCWSTR Name;
    ULONG Length;
} TAG, *PTAG;

typedef DWORD
(*PTAG_ATTRIBUTE_ROUTINE)(
    _In_ const TAG *Tag,
    _Inout_opt_ PVOID Context,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ ULONG NameLength,
    _In_reads_(ValueLength) PCWSTR Value,
    _In_ ULONG ValueLength);

typedef struct _TAG_READER
{
    PCWSTR Text;
    DWORD Unexpected;
    PTAG_ATTRIBUTE_ROUTINE SetAttribute;
} TAG_READER, *PTAG_READER;

BOOL
IsTagSpace(
    _In_ WCHAR Char);

BOOL
IsTagName(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length,
    _In_ PCWSTR Expected);

PWSTR
CopyTagText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length);

DWORD
DecodeTagText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _Outptr_ PWSTR *Decoded);

DWORD
ReadTag(
    _Inout_ PTAG_READER Reader,
    _Out_ PTAG Tag,
    _Inout_opt_ PVOID Context);

DWORD
ReadFirstTag(
    _Inout_ PTAG_READER Reader,
    _Out_ PTAG Tag,
    _Inout_opt_ PVOID Context);

DWORD
CheckCloseTag(
    _In_ const TAG *Tag,
    _In_ PCWSTR Name);

DWORD
CheckLastTag(
    _Inout_ PTAG_READER Reader);
