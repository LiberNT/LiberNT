/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build the text of an XML document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

typedef struct _TEXT_WRITER
{
    PWSTR Text;
    SIZE_T Length;
    SIZE_T Capacity;
    DWORD Error;
} TEXT_WRITER, *PTEXT_WRITER;

VOID
AppendCharacters(
    _Inout_ PTEXT_WRITER Writer,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length);

VOID
AppendText(
    _Inout_ PTEXT_WRITER Writer,
    _In_ PCWSTR Text);

VOID
AppendEscaped(
    _Inout_ PTEXT_WRITER Writer,
    _In_ PCWSTR Text,
    _In_ BOOL Attribute);
