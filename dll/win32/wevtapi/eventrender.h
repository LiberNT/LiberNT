/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Render an event as XML or as selected values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "eventdoc.h"

typedef struct _RENDER_CONTEXT RENDER_CONTEXT, *PRENDER_CONTEXT;

typedef struct _RENDERING_INFO
{
    PCWSTR Culture;
    PCWSTR Message;
    PCWSTR Level;
    PCWSTR Task;
    PCWSTR Opcode;
    PCWSTR Keywords;
} RENDERING_INFO, *PRENDERING_INFO;

DWORD
RenderEventXml(
    _In_ const EVENT_DOCUMENT *Document,
    _In_opt_ const RENDERING_INFO *Info,
    _Outptr_ PWSTR *Text);

DWORD
CreateRenderContext(
    _In_ DWORD Count,
    _In_reads_opt_(Count) PCWSTR *Paths,
    _In_ DWORD Flags,
    _Outptr_ PRENDER_CONTEXT *Context);

BOOL
IsSystemRenderContext(
    _In_ const RENDER_CONTEXT *Context);

DWORD
RenderEventValues(
    _In_ const RENDER_CONTEXT *Context,
    _In_ const EVENT_DOCUMENT *Document,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PVOID Buffer,
    _Out_ PDWORD Used,
    _Out_opt_ PDWORD Count);

VOID
FreeRenderContext(
    _In_opt_ PRENDER_CONTEXT Context);
