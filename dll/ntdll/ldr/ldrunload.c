/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Records of the modules a process unloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <winver.h>

#define NDEBUG
#include <debug.h>

static RTL_UNLOAD_EVENT_TRACE LdrpUnloadEvents[RTL_UNLOAD_EVENT_TRACE_NUMBER];
static PRTL_UNLOAD_EVENT_TRACE LdrpUnloadEventsEx;
static ULONG LdrpUnloadEventSize = sizeof(RTL_UNLOAD_EVENT_TRACE);
static ULONG LdrpUnloadEventCount = RTL_UNLOAD_EVENT_TRACE_NUMBER;
static ULONG LdrpUnloadEventSequence;

static
VOID
LdrpQueryFileVersion(
    _In_ PVOID BaseAddress,
    _Out_writes_all_(2) PULONG Version)
{
    typedef struct _VERSION_RESOURCE
    {
        USHORT Length;
        USHORT ValueLength;
        USHORT Type;
        WCHAR Key[RTL_NUMBER_OF("VS_VERSION_INFO")];
        VS_FIXEDFILEINFO Info;
    } *PVERSION_RESOURCE;
    LDR_RESOURCE_INFO Path = { (ULONG_PTR)RT_VERSION, VS_VERSION_INFO, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    PVERSION_RESOURCE Resource;
    ULONG Size;

    Version[0] = 0;
    Version[1] = 0;

    if (!NT_SUCCESS(LdrFindResource_U(BaseAddress, &Path, RESOURCE_DATA_LEVEL, &Entry)) ||
        !NT_SUCCESS(LdrAccessResource(BaseAddress, Entry, (PVOID *)&Resource, &Size)))
    {
        return;
    }

    if (Size < sizeof(*Resource) ||
        Resource->ValueLength < sizeof(Resource->Info) ||
        Resource->Info.dwSignature != VS_FFI_SIGNATURE)
    {
        return;
    }

    Version[0] = Resource->Info.dwFileVersionMS;
    Version[1] = Resource->Info.dwFileVersionLS;
}

VOID
NTAPI
LdrpRecordUnloadEvent(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PRTL_UNLOAD_EVENT_TRACE Event;
    PIMAGE_NT_HEADERS NtHeader;
    ULONG Index = LdrpUnloadEventSequence % RTL_UNLOAD_EVENT_TRACE_NUMBER;

    ASSERT(LdrEntry->DllBase != NULL);

    Event = &LdrpUnloadEvents[Index];
    RtlZeroMemory(Event, sizeof(*Event));
    Event->BaseAddress = LdrEntry->DllBase;
    Event->SizeOfImage = LdrEntry->SizeOfImage;
    Event->Sequence = LdrpUnloadEventSequence++;
    Event->TimeDateStamp = LdrEntry->TimeDateStamp;
    NtHeader = RtlImageNtHeader(LdrEntry->DllBase);
    if (NtHeader != NULL)
        Event->CheckSum = NtHeader->OptionalHeader.CheckSum;
    RtlCopyMemory(Event->ImageName,
                  LdrEntry->BaseDllName.Buffer,
                  min(LdrEntry->BaseDllName.Length, sizeof(Event->ImageName)));
    LdrpQueryFileVersion(LdrEntry->DllBase, Event->Version);

    if (LdrpUnloadEventsEx == NULL)
    {
        LdrpUnloadEventsEx = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(LdrpUnloadEvents));
        if (LdrpUnloadEventsEx == NULL)
            return;
    }
    LdrpUnloadEventsEx[Index] = *Event;
}

PRTL_UNLOAD_EVENT_TRACE
NTAPI
RtlGetUnloadEventTrace(VOID)
{
    return LdrpUnloadEvents;
}

VOID
NTAPI
RtlGetUnloadEventTraceEx(
    _Out_ PULONG *ElementSize,
    _Out_ PULONG *ElementCount,
    _Out_ PVOID *EventTrace)
{
    *ElementSize = &LdrpUnloadEventSize;
    *ElementCount = &LdrpUnloadEventCount;
    *EventTrace = &LdrpUnloadEventsEx;
}
