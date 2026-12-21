/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Render an event as XML or as selected values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include "eventrender.h"
#include <sddl.h>

#define NDEBUG
#include <libernt/debug.h>

#define EVENT_NAMESPACE     L"http://schemas.microsoft.com/win/2004/08/events/event"
#define FIRST_TEXT_LENGTH   1024
#define MAX_TEXT_LENGTH     0x1000000

struct _RENDER_CONTEXT
{
    DWORD Flags;
    DWORD Count;
    PEVENT_FILTER Paths[ANYSIZE_ARRAY];
};

typedef struct _TEXT_WRITER
{
    PWSTR Text;
    SIZE_T Length;
    SIZE_T Capacity;
    DWORD Error;
} TEXT_WRITER, *PTEXT_WRITER;

static VOID
Append(PTEXT_WRITER Writer, PCWSTR Text, SIZE_T Length)
{
    SIZE_T Capacity = Writer->Capacity;
    PWSTR New;

    if (Writer->Error != ERROR_SUCCESS)
        return;
    if (Length >= MAX_TEXT_LENGTH || Writer->Length + Length >= MAX_TEXT_LENGTH)
    {
        Writer->Error = ERROR_ARITHMETIC_OVERFLOW;
        return;
    }
    while (Writer->Length + Length + 1 > Capacity)
        Capacity = Capacity != 0 ? Capacity * 2 : FIRST_TEXT_LENGTH;
    if (Capacity != Writer->Capacity)
    {
        New = HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(WCHAR));
        if (New == NULL)
        {
            Writer->Error = ERROR_OUTOFMEMORY;
            return;
        }
        if (Writer->Text != NULL)
        {
            CopyMemory(New, Writer->Text, Writer->Length * sizeof(WCHAR));
            HeapFree(GetProcessHeap(), 0, Writer->Text);
        }
        Writer->Text = New;
        Writer->Capacity = Capacity;
    }
    CopyMemory(Writer->Text + Writer->Length, Text, Length * sizeof(WCHAR));
    Writer->Length += Length;
    Writer->Text[Writer->Length] = UNICODE_NULL;
    ASSERT(Writer->Length < Writer->Capacity);
}

static VOID
AppendText(PTEXT_WRITER Writer, PCWSTR Text)
{
    Append(Writer, Text, wcslen(Text));
}

static VOID
AppendEscaped(PTEXT_WRITER Writer, PCWSTR Text, BOOL Attribute)
{
    PCWSTR Start = Text, Escape;

    for (; ; Text++)
    {
        if (*Text == L'&')
            Escape = L"&amp;";
        else if (*Text == L'<')
            Escape = L"&lt;";
        else if (*Text == L'>')
            Escape = L"&gt;";
        else if (*Text == L'\'' && Attribute)
            Escape = L"&apos;";
        else if (*Text != UNICODE_NULL && *Text < L' ' && *Text != L'\t' && *Text != L'\r' && *Text != L'\n')
            Escape = L"_";
        else if (*Text == UNICODE_NULL)
            Escape = NULL;
        else
            continue;
        Append(Writer, Start, Text - Start);
        if (Escape == NULL)
            return;
        AppendText(Writer, Escape);
        Start = Text + 1;
    }
}

static VOID
AppendTime(PTEXT_WRITER Writer, ULONGLONG Time)
{
    FILETIME FileTime = { (DWORD)Time, (DWORD)(Time >> 32) };
    SYSTEMTIME Fields;
    WCHAR Text[40];

    if (!FileTimeToSystemTime(&FileTime, &Fields))
    {
        Writer->Error = ERROR_INVALID_DATA;
        return;
    }
    swprintf(Text, ARRAYSIZE(Text), L"%04u-%02u-%02uT%02u:%02u:%02u.%07luZ", Fields.wYear, Fields.wMonth, Fields.wDay,
             Fields.wHour, Fields.wMinute, Fields.wSecond, (ULONG)(Time % 10000000));
    AppendText(Writer, Text);
}

static VOID
AppendBinary(PTEXT_WRITER Writer, const BYTE *Data, DWORD Length)
{
    static const WCHAR Digits[] = L"0123456789ABCDEF";
    WCHAR Text[2];

    for (; Length != 0; Length--, Data++)
    {
        Text[0] = Digits[*Data >> 4];
        Text[1] = Digits[*Data & 15];
        Append(Writer, Text, ARRAYSIZE(Text));
    }
}

static VOID
AppendValue(PTEXT_WRITER Writer, const EVT_VARIANT *Value, BOOL Attribute)
{
    WCHAR Text[24];
    PWSTR Sid;

    Text[0] = UNICODE_NULL;
    switch (Value->Type)
    {
        case EvtVarTypeNull:
            return;
        case EvtVarTypeString:
            AppendEscaped(Writer, Value->StringVal, Attribute);
            return;
        case EvtVarTypeBinary:
            AppendBinary(Writer, Value->BinaryVal, Value->Count);
            return;
        case EvtVarTypeFileTime:
            AppendTime(Writer, Value->FileTimeVal);
            return;
        case EvtVarTypeSid:
            if (!ConvertSidToStringSidW(Value->SidVal, &Sid))
            {
                Writer->Error = GetLastError();
                return;
            }
            AppendText(Writer, Sid);
            LocalFree(Sid);
            return;
        case EvtVarTypeByte:
            swprintf(Text, ARRAYSIZE(Text), L"%u", Value->ByteVal);
            break;
        case EvtVarTypeUInt16:
            swprintf(Text, ARRAYSIZE(Text), L"%u", Value->UInt16Val);
            break;
        case EvtVarTypeUInt32:
            swprintf(Text, ARRAYSIZE(Text), L"%u", Value->UInt32Val);
            break;
        case EvtVarTypeUInt64:
            swprintf(Text, ARRAYSIZE(Text), L"%I64u", Value->UInt64Val);
            break;
        case EvtVarTypeHexInt64:
            swprintf(Text, ARRAYSIZE(Text), L"0x%I64x", Value->UInt64Val);
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    AppendText(Writer, Text);
}

static VOID
AppendNode(PTEXT_WRITER Writer, const EVENT_NODE *Node, const RENDERING_INFO *Info);

static VOID
AppendElement(PTEXT_WRITER Writer, PCWSTR Name, PCWSTR Text)
{
    if (Text == NULL)
        return;
    AppendText(Writer, L"<");
    AppendText(Writer, Name);
    AppendText(Writer, L">");
    AppendEscaped(Writer, Text, FALSE);
    AppendText(Writer, L"</");
    AppendText(Writer, Name);
    AppendText(Writer, L">");
}

static VOID
AppendInfo(PTEXT_WRITER Writer, const RENDERING_INFO *Info)
{
    PCWSTR Keyword;

    AppendText(Writer, L"<RenderingInfo Culture='");
    AppendEscaped(Writer, Info->Culture, TRUE);
    AppendText(Writer, L"'>");
    AppendElement(Writer, L"Message", Info->Message);
    AppendElement(Writer, L"Level", Info->Level);
    AppendElement(Writer, L"Task", Info->Task);
    AppendElement(Writer, L"Opcode", Info->Opcode);
    AppendText(Writer, L"<Keywords>");
    for (Keyword = Info->Keywords; Keyword != NULL && *Keyword != UNICODE_NULL; Keyword += wcslen(Keyword) + 1)
        AppendElement(Writer, L"Keyword", Keyword);
    AppendText(Writer, L"</Keywords></RenderingInfo>");
}

static VOID
AppendNode(PTEXT_WRITER Writer, const EVENT_NODE *Node, const RENDERING_INFO *Info)
{
    const EVENT_NODE *Child;
    BOOL HasElements = FALSE;

    ASSERT(!Node->Attribute);

    AppendText(Writer, L"<");
    AppendText(Writer, Node->Name);
    if (wcscmp(Node->Name, L"Event") == 0)
        AppendText(Writer, L" xmlns='" EVENT_NAMESPACE L"'");
    for (Child = Node->Child; Child != NULL; Child = Child->Next)
    {
        if (!Child->Attribute)
        {
            HasElements = TRUE;
            continue;
        }
        ASSERT(!HasElements);
        AppendText(Writer, L" ");
        AppendText(Writer, Child->Name);
        AppendText(Writer, L"='");
        AppendValue(Writer, &Child->Value, TRUE);
        AppendText(Writer, L"'");
    }
    if (Node->Value.Type == EvtVarTypeNull && !HasElements && wcscmp(Node->Name, L"EventData") != 0)
    {
        AppendText(Writer, L"/>");
        return;
    }
    AppendText(Writer, L">");
    AppendValue(Writer, &Node->Value, FALSE);
    for (Child = Node->Child; Child != NULL; Child = Child->Next)
    {
        if (!Child->Attribute)
            AppendNode(Writer, Child, NULL);
    }
    if (Info != NULL)
        AppendInfo(Writer, Info);
    AppendText(Writer, L"</");
    AppendText(Writer, Node->Name);
    AppendText(Writer, L">");
}

DWORD
RenderEventXml(
    _In_ const EVENT_DOCUMENT *Document,
    _In_opt_ const RENDERING_INFO *Info,
    _Outptr_ PWSTR *Text)
{
    TEXT_WRITER Writer = { 0 };

    *Text = NULL;
    AppendNode(&Writer, Document->Root, Info);
    if (Writer.Error != ERROR_SUCCESS)
    {
        if (Writer.Text != NULL)
            HeapFree(GetProcessHeap(), 0, Writer.Text);
        return Writer.Error;
    }
    ASSERT(Writer.Text != NULL);
    *Text = Writer.Text;
    return ERROR_SUCCESS;
}

VOID
FreeRenderContext(
    _In_opt_ PRENDER_CONTEXT Context)
{
    DWORD i;

    if (Context == NULL)
        return;
    for (i = 0; i < Context->Count; i++)
        FreeEventFilter(Context->Paths[i]);
    HeapFree(GetProcessHeap(), 0, Context);
}

DWORD
CreateRenderContext(
    _In_ DWORD Count,
    _In_reads_opt_(Count) PCWSTR *Paths,
    _In_ DWORD Flags,
    _Outptr_ PRENDER_CONTEXT *Context)
{
    const BOOL Values = Flags == EvtRenderContextValues;
    PRENDER_CONTEXT New;
    DWORD Error;

    *Context = NULL;
    if (Flags > EvtRenderContextUser || Values != (Count != 0) || Values != (Paths != NULL))
        return ERROR_INVALID_PARAMETER;
    if (Count > MAXDWORD / sizeof(EVT_VARIANT))
        return ERROR_INVALID_PARAMETER;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(RENDER_CONTEXT, Paths) + (SIZE_T)Count * sizeof(PEVENT_FILTER));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    New->Flags = Flags;
    for (; New->Count < Count; New->Count++)
    {
        Error = Paths[New->Count] != NULL ? CompileEventPath(Paths[New->Count], &New->Paths[New->Count]) : ERROR_INVALID_PARAMETER;
        if (Error != ERROR_SUCCESS)
        {
            FreeRenderContext(New);
            return Error;
        }
    }
    *Context = New;
    return ERROR_SUCCESS;
}

typedef struct _VALUE_WRITER
{
    PBYTE Buffer;
    SIZE_T Size;
    SIZE_T Used;
} VALUE_WRITER, *PVALUE_WRITER;

static PVOID
Reserve(PVALUE_WRITER Writer, SIZE_T Bytes)
{
    const SIZE_T Offset = Writer->Used;

    Writer->Used += (Bytes + 7) & ~(SIZE_T)7;
    if (Writer->Used > Writer->Size)
        return NULL;
    return Writer->Buffer + Offset;
}

static SIZE_T
GetPayloadSize(const EVT_VARIANT *Value)
{
    if (Value->Type == EvtVarTypeString)
        return ((SIZE_T)Value->Count + 1) * sizeof(WCHAR);
    if (Value->Type == EvtVarTypeBinary || Value->Type == EvtVarTypeSid)
        return Value->Count;
    return 0;
}

static VOID
WriteValue(PVALUE_WRITER Writer, DWORD Index, const EVT_VARIANT *Value, BOOL CountTerminator)
{
    const SIZE_T Bytes = GetPayloadSize(Value);
    PEVT_VARIANT Out = (PEVT_VARIANT)Writer->Buffer + Index;
    PVOID Payload = NULL;

    if (Bytes != 0)
    {
        Payload = Reserve(Writer, Bytes);
        if (Payload == NULL)
            return;
        CopyMemory(Payload, Value->BinaryVal, Bytes);
    }
    if (Writer->Used > Writer->Size)
        return;
    *Out = *Value;
    if (Bytes != 0)
        Out->BinaryVal = Payload;
    if (CountTerminator && Out->Type == EvtVarTypeString)
        Out->Count++;
}

static VOID
WriteArray(PVALUE_WRITER Writer, DWORD Index, const EVENT_NODE **Nodes, DWORD Count)
{
    PEVT_VARIANT Out = (PEVT_VARIANT)Writer->Buffer + Index;
    PWSTR *Array = Reserve(Writer, Count * sizeof(PWSTR)), String;
    DWORD i;

    for (i = 0; i < Count; i++)
    {
        ASSERT(Nodes[i]->Value.Type == EvtVarTypeString);
        String = Reserve(Writer, GetPayloadSize(&Nodes[i]->Value));
        if (String == NULL)
            continue;
        CopyMemory(String, Nodes[i]->Value.StringVal, GetPayloadSize(&Nodes[i]->Value));
        Array[i] = String;
    }
    if (Writer->Used > Writer->Size)
        return;
    Out->Type = EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY;
    Out->Count = Count;
    Out->StringArr = Array;
}

static DWORD
FinishValues(const VALUE_WRITER *Writer, DWORD Total, PDWORD Used, PDWORD Count)
{
    if (Writer->Used > MAXDWORD)
        return ERROR_ARITHMETIC_OVERFLOW;
    *Used = (DWORD)Writer->Used;
    if (Count != NULL)
        *Count = Total;
    return Writer->Used > Writer->Size ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS;
}

static DWORD
RenderUserValues(const EVENT_DOCUMENT *Document, PVALUE_WRITER Writer, PDWORD Used, PDWORD Count)
{
    const EVENT_NODE *EventData = Document->Root->Child->Next, *Node;
    DWORD Total = 0, Index = 0;

    ASSERT(wcscmp(EventData->Name, L"EventData") == 0);

    for (Node = EventData->Child; Node != NULL; Node = Node->Next)
        Total++;
    if (Total != 0)
        Reserve(Writer, Total * sizeof(EVT_VARIANT));
    for (Node = EventData->Child; Node != NULL; Node = Node->Next)
        WriteValue(Writer, Index++, &Node->Value, TRUE);
    ASSERT(Index == Total);
    return FinishValues(Writer, Total, Used, Count);
}

static DWORD
RenderPathValues(const RENDER_CONTEXT *Context, const EVENT_DOCUMENT *Document, PVALUE_WRITER Writer, PDWORD Used, PDWORD Count)
{
    static const EVT_VARIANT Null;
    const EVENT_NODE **Nodes;
    DWORD i, Found;

    Nodes = HeapAlloc(GetProcessHeap(), 0, Document->Count * sizeof(*Nodes));
    if (Nodes == NULL)
        return ERROR_OUTOFMEMORY;
    Reserve(Writer, Context->Count * sizeof(EVT_VARIANT));
    for (i = 0; i < Context->Count; i++)
    {
        Found = SelectEventNodes(Context->Paths[i], Document, Nodes);
        ASSERT(Found <= Document->Count);
        if (Found != 0 && Nodes[0]->Value.Type == EvtVarTypeString && wcscmp(Nodes[0]->Name, L"Data") == 0)
            WriteArray(Writer, i, Nodes, Found);
        else
            WriteValue(Writer, i, Found != 0 ? &Nodes[0]->Value : &Null, FALSE);
    }
    HeapFree(GetProcessHeap(), 0, Nodes);
    return FinishValues(Writer, Context->Count, Used, Count);
}

DWORD
RenderEventValues(
    _In_ const RENDER_CONTEXT *Context,
    _In_ const EVENT_DOCUMENT *Document,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PVOID Buffer,
    _Out_ PDWORD Used,
    _Out_opt_ PDWORD Count)
{
    VALUE_WRITER Writer = { Buffer, Size, 0 };

    ASSERT(Context->Flags != EvtRenderContextSystem);

    if (Context->Flags == EvtRenderContextUser)
        return RenderUserValues(Document, &Writer, Used, Count);
    return RenderPathValues(Context, Document, &Writer, Used, Count);
}

BOOL
IsSystemRenderContext(
    _In_ const RENDER_CONTEXT *Context)
{
    return Context->Flags == EvtRenderContextSystem;
}
