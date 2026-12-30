/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     advapi32.dll event tracing consumer functions
 * COPYRIGHT:   Copyright 2017 Mark Jansen (mark.jansen@reactos.org)
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>
#include <wmistr.h>
#include <evntrace.h>
#include <evntcons.h>
#include <ntwmi.h>
#include <ndk/exfuncs.h>

WINE_DEFAULT_DEBUG_CHANNEL(advapi);

#define ETWP_MAX_PROCESS_HANDLES 64

C_ASSERT(FIELD_OFFSET(EVENT_TRACE_LOGFILEA, CurrentTime) == FIELD_OFFSET(EVENT_TRACE_LOGFILEW, CurrentTime));
C_ASSERT(FIELD_OFFSET(EVENT_TRACE_LOGFILEA, LogfileHeader) == FIELD_OFFSET(EVENT_TRACE_LOGFILEW, LogfileHeader));
C_ASSERT(FIELD_OFFSET(EVENT_TRACE_LOGFILEA, BufferCallback) == FIELD_OFFSET(EVENT_TRACE_LOGFILEW, BufferCallback));
C_ASSERT(FIELD_OFFSET(EVENT_TRACE_LOGFILEA, EventCallback) == FIELD_OFFSET(EVENT_TRACE_LOGFILEW, EventCallback));
C_ASSERT(FIELD_OFFSET(EVENT_TRACE_LOGFILEA, Context) == FIELD_OFFSET(EVENT_TRACE_LOGFILEW, Context));
C_ASSERT(sizeof(EVENT_TRACE_LOGFILEA) == sizeof(EVENT_TRACE_LOGFILEW));

typedef struct _ETWP_STREAM
{
    ULONG BufferIndex;
    PUCHAR Buffer;
    ULONG Used;
    ULONG Offset;
    BOOL Pending;
    PUCHAR Record;
    ULONG RecordSize;
    UCHAR HeaderType;
    LONGLONG RawTime;
} ETWP_STREAM, *PETWP_STREAM;

typedef struct _ETWP_TRACE
{
    LIST_ENTRY Entry;
    TRACEHANDLE Handle;
    EVENT_TRACE_LOGFILEW Logfile;
    ULONG ProcessTraceMode;
    BOOL RealTime;
    BOOL Closing;
    LONG Busy;
    HANDLE File;
    ULONG BufferSize;
    ULONG BufferCount;
    PUSHORT BufferStreams;
    ULONG StreamCount;
    PETWP_STREAM Streams;
    PETWP_STREAM Current;
    HANDLE Consumer;
    ULONG ClockType;
    ULONG CpuSpeedInMHz;
    LONGLONG BaseRaw;
    LONGLONG BaseTime;
    LONGLONG Frequency;
    ULONG EventsLost;
} ETWP_TRACE, *PETWP_TRACE;

#define ETWP_MAX_STREAMS 1024

static RTL_SRWLOCK EtwpTraceLock = RTL_SRWLOCK_INIT;
static LIST_ENTRY EtwpTraces = { &EtwpTraces, &EtwpTraces };
static TRACEHANDLE EtwpNextHandle = 0x100;

static const GUID EtwpEventTraceGuid =
    { 0x68fdd900, 0x4a3e, 0x11d1, { 0x84, 0xf4, 0x00, 0x00, 0xf8, 0x04, 0x64, 0xe3 } };

static PETWP_TRACE
EtwpFindTrace(TRACEHANDLE Handle)
{
    PLIST_ENTRY Entry;
    PETWP_TRACE Trace;

    for (Entry = EtwpTraces.Flink; Entry != &EtwpTraces; Entry = Entry->Flink)
    {
        Trace = CONTAINING_RECORD(Entry, ETWP_TRACE, Entry);
        if (Trace->Handle == Handle && !Trace->Closing)
            return Trace;
    }
    return NULL;
}

static VOID
EtwpFreeTrace(PETWP_TRACE Trace)
{
    ULONG Stream;

    if (Trace->File && Trace->File != INVALID_HANDLE_VALUE)
        CloseHandle(Trace->File);
    if (Trace->Consumer)
        NtClose(Trace->Consumer);
    for (Stream = 0; Trace->Streams && Stream < Trace->StreamCount; Stream++)
        HeapFree(GetProcessHeap(), 0, Trace->Streams[Stream].Buffer);
    HeapFree(GetProcessHeap(), 0, Trace->Streams);
    HeapFree(GetProcessHeap(), 0, Trace->BufferStreams);
    HeapFree(GetProcessHeap(), 0, Trace->Logfile.LogFileName);
    HeapFree(GetProcessHeap(), 0, Trace->Logfile.LoggerName);
    HeapFree(GetProcessHeap(), 0, Trace);
}

static BOOL
EtwpReadBuffer(PETWP_TRACE Trace, PETWP_STREAM Stream, ULONG Index)
{
    PWMI_BUFFER_HEADER Header;
    LARGE_INTEGER Offset;
    DWORD Read;

    ASSERT(Stream->Buffer != NULL);
    Offset.QuadPart = (LONGLONG)Index * Trace->BufferSize;
    if (!SetFilePointerEx(Trace->File, Offset, NULL, FILE_BEGIN) ||
        !ReadFile(Trace->File, Stream->Buffer, Trace->BufferSize, &Read, NULL) ||
        Read != Trace->BufferSize)
    {
        return FALSE;
    }

    Header = (PWMI_BUFFER_HEADER)Stream->Buffer;
    if (Header->SavedOffset < sizeof(WMI_BUFFER_HEADER) || Header->SavedOffset > Trace->BufferSize)
        return FALSE;

    Stream->BufferIndex = Index;
    Stream->Used = Header->SavedOffset;
    Stream->Offset = sizeof(WMI_BUFFER_HEADER);
    return TRUE;
}

static USHORT
EtwpBufferStream(PETWP_TRACE Trace, const WMI_BUFFER_HEADER *Header)
{
    ULONG Processor;

    ASSERT(Trace->StreamCount != 0 && Trace->StreamCount <= ETWP_MAX_STREAMS);
    Processor = (Header->BufferFlag & ETW_BUFFER_FLAG_PROC_INDEX) ? Header->ClientContext.ProcessorIndex :
                                                                   Header->ClientContext.ProcessorNumber;
    return (USHORT)(Processor % Trace->StreamCount);
}

static BOOL
EtwpNextBuffer(PETWP_TRACE Trace, PETWP_STREAM Stream, ULONG First, PBOOL Failed)
{
    ULONG Index, Number = (ULONG)(Stream - Trace->Streams);

    ASSERT(Number < Trace->StreamCount);
    *Failed = FALSE;
    for (Index = First; Index < Trace->BufferCount; Index++)
    {
        if (Trace->BufferStreams[Index] != Number)
            continue;
        if (EtwpReadBuffer(Trace, Stream, Index))
            return TRUE;
        *Failed = TRUE;
        return FALSE;
    }
    return FALSE;
}

static BOOL
EtwpParseRecord(PETWP_STREAM Stream)
{
    ULONG Marker, Size;
    UCHAR HeaderType;

    while (Stream->Offset + sizeof(ULONG) <= Stream->Used)
    {
        Marker = *(PULONG)(Stream->Buffer + Stream->Offset);
        if (Marker == MAXULONG)
            break;
        if ((Marker & (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE)) != (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE))
            break;

        HeaderType = (UCHAR)((Marker & TRACE_HEADER_ENUM_MASK) >> 16);
        if (HeaderType == TRACE_HEADER_TYPE_SYSTEM32 || HeaderType == TRACE_HEADER_TYPE_SYSTEM64)
        {
            PSYSTEM_TRACE_HEADER System = (PSYSTEM_TRACE_HEADER)(Stream->Buffer + Stream->Offset);

            if (Stream->Offset + sizeof(SYSTEM_TRACE_HEADER) > Stream->Used)
                break;
            Size = System->Packet.Size;
            if (Size < sizeof(SYSTEM_TRACE_HEADER) || Stream->Offset + Size > Stream->Used)
                break;
            Stream->RawTime = System->SystemTime.QuadPart;
        }
        else if (HeaderType == TRACE_HEADER_TYPE_EVENT_HEADER32 || HeaderType == TRACE_HEADER_TYPE_EVENT_HEADER64)
        {
            PETW_EVENT_HEADER_RECORD Event = (PETW_EVENT_HEADER_RECORD)(Stream->Buffer + Stream->Offset);

            if (Stream->Offset + sizeof(ETW_EVENT_HEADER_RECORD) > Stream->Used)
                break;
            Size = Event->Size;
            if (Size < sizeof(ETW_EVENT_HEADER_RECORD) || Stream->Offset + Size > Stream->Used)
                break;
            Stream->RawTime = Event->TimeStamp.QuadPart;
        }
        else if (HeaderType == TRACE_HEADER_TYPE_FULL_HEADER32 || HeaderType == TRACE_HEADER_TYPE_FULL_HEADER64)
        {
            PEVENT_TRACE_HEADER Event = (PEVENT_TRACE_HEADER)(Stream->Buffer + Stream->Offset);

            if (Stream->Offset + sizeof(EVENT_TRACE_HEADER) > Stream->Used)
                break;
            Size = Event->Size;
            if (Size < sizeof(EVENT_TRACE_HEADER) || Stream->Offset + Size > Stream->Used)
                break;
            Stream->RawTime = Event->TimeStamp.QuadPart;
        }
        else
        {
            FIXME("Unsupported trace header type %u\n", HeaderType);
            break;
        }

        Stream->Record = Stream->Buffer + Stream->Offset;
        Stream->RecordSize = Size;
        Stream->HeaderType = HeaderType;
        Stream->Offset += ALIGN_UP_BY(Size, sizeof(ULONG64));
        Stream->Pending = TRUE;
        return TRUE;
    }

    Stream->Offset = Stream->Used;
    Stream->Pending = FALSE;
    return FALSE;
}

static LONGLONG
EtwpConvertTime(PETWP_TRACE Trace, LONGLONG Raw)
{
    LONGLONG Delta;

    if (Trace->ProcessTraceMode & PROCESS_TRACE_MODE_RAW_TIMESTAMP)
        return Raw;

    switch (Trace->ClockType)
    {
        case EVENT_TRACE_CLOCK_SYSTEMTIME:
            return Raw;

        case EVENT_TRACE_CLOCK_CPUCYCLE:
            if (!Trace->CpuSpeedInMHz)
                return Raw;
            Delta = Raw - Trace->BaseRaw;
            return Trace->BaseTime + (Delta / Trace->CpuSpeedInMHz) * 10 + ((Delta % Trace->CpuSpeedInMHz) * 10) / Trace->CpuSpeedInMHz;

        default:
            if (!Trace->Frequency)
                return Raw;
            Delta = Raw - Trace->BaseRaw;
            return Trace->BaseTime + (Delta / Trace->Frequency) * 10000000 +
                   ((Delta % Trace->Frequency) * 10000000) / Trace->Frequency;
    }
}

static VOID
EtwpDeliverEventRecord(PETWP_TRACE Trace)
{
    PETWP_STREAM Stream = Trace->Current;
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    PWMI_BUFFER_HEADER Buffer = (PWMI_BUFFER_HEADER)Stream->Buffer;
    PETW_EVENT_HEADER_RECORD Source = (PETW_EVENT_HEADER_RECORD)Stream->Record;
    EVENT_HEADER_EXTENDED_DATA_ITEM Items[8];
    PETW_EVENT_EXTENDED_ITEM Item;
    EVENT_RECORD Record;
    EVENT_TRACE Event;
    ULONG ItemCount = 0, Offset = sizeof(ETW_EVENT_HEADER_RECORD);
    LONGLONG Time;

    ASSERT(Stream->RecordSize >= sizeof(ETW_EVENT_HEADER_RECORD));
    Time = EtwpConvertTime(Trace, Stream->RawTime);
    Logfile->CurrentTime = Time;

    if (Source->Flags & ETW_EVENT_FLAG_EXTENDED_INFO)
    {
        while (Offset + sizeof(ETW_EVENT_EXTENDED_ITEM) <= Stream->RecordSize && ItemCount < ARRAYSIZE(Items))
        {
            Item = (PETW_EVENT_EXTENDED_ITEM)(Stream->Record + Offset);
            if (Item->Size < sizeof(*Item) + Item->DataSize || Offset + Item->Size > Stream->RecordSize)
                break;
            RtlZeroMemory(&Items[ItemCount], sizeof(Items[ItemCount]));
            Items[ItemCount].ExtType = Item->ExtType;
            Items[ItemCount].Linkage = Item->Linkage & 1;
            Items[ItemCount].DataSize = Item->DataSize;
            Items[ItemCount].DataPtr = (ULONG_PTR)(Item + 1);
            ItemCount++;
            Offset += Item->Size;
            if (!(Item->Linkage & 1))
                break;
        }
    }

    if (Trace->ProcessTraceMode & PROCESS_TRACE_MODE_EVENT_RECORD)
    {
        if (!Logfile->EventRecordCallback)
            return;

        RtlZeroMemory(&Record, sizeof(Record));
        Record.EventHeader.Size = Source->Size;
        Record.EventHeader.HeaderType = 0;
        Record.EventHeader.Flags = Source->Flags |
            ((Stream->HeaderType == TRACE_HEADER_TYPE_EVENT_HEADER32) ? EVENT_HEADER_FLAG_32_BIT_HEADER : EVENT_HEADER_FLAG_64_BIT_HEADER);
        if (Buffer->BufferFlag & ETW_BUFFER_FLAG_PROC_INDEX)
            Record.EventHeader.Flags |= EVENT_HEADER_FLAG_PROCESSOR_INDEX;
        Record.EventHeader.EventProperty = Source->EventProperty;
        Record.EventHeader.ThreadId = Source->ThreadId;
        Record.EventHeader.ProcessId = Source->ProcessId;
        Record.EventHeader.TimeStamp.QuadPart = Time;
        Record.EventHeader.ProviderId = Source->ProviderId;
        RtlCopyMemory(&Record.EventHeader.EventDescriptor, &Source->Descriptor, sizeof(Record.EventHeader.EventDescriptor));
        Record.EventHeader.ActivityId = Source->ActivityId;
        Record.BufferContext = Buffer->ClientContext;
        Record.ExtendedDataCount = (USHORT)ItemCount;
        Record.ExtendedData = ItemCount ? Items : NULL;
        Record.UserDataLength = (USHORT)(Stream->RecordSize - Offset);
        Record.UserData = Record.UserDataLength ? Stream->Record + Offset : NULL;
        Record.UserContext = Logfile->Context;
        Logfile->EventRecordCallback(&Record);
        return;
    }

    RtlZeroMemory(&Event, sizeof(Event));
    Event.Header.Size = (USHORT)Stream->RecordSize;
    Event.Header.HeaderType = Stream->HeaderType;
    Event.Header.MarkerFlags = (UCHAR)((TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) >> 24);
    Event.Header.Class.Type = Source->Descriptor.Opcode;
    Event.Header.Class.Level = Source->Descriptor.Level;
    Event.Header.Class.Version = Source->Descriptor.Version;
    Event.Header.ThreadId = Source->ThreadId;
    Event.Header.ProcessId = Source->ProcessId;
    Event.Header.TimeStamp.QuadPart = Time;
    Event.Header.Guid = Source->ProviderId;
    Event.MofLength = Stream->RecordSize - Offset;
    Event.MofData = Event.MofLength ? Stream->Record + Offset : NULL;
    Event.BufferContext = Buffer->ClientContext;
    Logfile->CurrentEvent = Event;
    if (Logfile->EventCallback)
        Logfile->EventCallback(&Event);
    EtwpDispatchClassCallback(&Event);
}

static VOID
EtwpDeliverRecord(PETWP_TRACE Trace)
{
    PETWP_STREAM Stream = Trace->Current;
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    PWMI_BUFFER_HEADER Buffer = (PWMI_BUFFER_HEADER)Stream->Buffer;
    EVENT_RECORD Record;
    EVENT_TRACE Event;
    GUID Guid;
    UCHAR Type, Level;
    USHORT Version;
    ULONG ThreadId, ProcessId, KernelTime, UserTime, HeaderSize;
    LONGLONG Time;

    if (Stream->HeaderType == TRACE_HEADER_TYPE_EVENT_HEADER32 || Stream->HeaderType == TRACE_HEADER_TYPE_EVENT_HEADER64)
    {
        EtwpDeliverEventRecord(Trace);
        return;
    }

    if (Stream->HeaderType == TRACE_HEADER_TYPE_SYSTEM32 || Stream->HeaderType == TRACE_HEADER_TYPE_SYSTEM64)
    {
        PSYSTEM_TRACE_HEADER System = (PSYSTEM_TRACE_HEADER)Stream->Record;

        if (System->Packet.Group != EVENT_TRACE_GROUP_HEADER)
            return;
        Guid = EtwpEventTraceGuid;
        Type = System->Packet.Type;
        Level = 0;
        Version = System->Version;
        ThreadId = System->ThreadId;
        ProcessId = System->ProcessId;
        KernelTime = System->KernelTime;
        UserTime = System->UserTime;
        HeaderSize = sizeof(SYSTEM_TRACE_HEADER);
    }
    else
    {
        PEVENT_TRACE_HEADER Header = (PEVENT_TRACE_HEADER)Stream->Record;

        Guid = Header->Guid;
        Type = Header->Class.Type;
        Level = Header->Class.Level;
        Version = Header->Class.Version;
        ThreadId = Header->ThreadId;
        ProcessId = Header->ProcessId;
        KernelTime = Header->KernelTime;
        UserTime = Header->UserTime;
        HeaderSize = sizeof(EVENT_TRACE_HEADER);
    }

    Time = EtwpConvertTime(Trace, Stream->RawTime);
    Logfile->CurrentTime = Time;

    if (Trace->ProcessTraceMode & PROCESS_TRACE_MODE_EVENT_RECORD)
    {
        if (!Logfile->EventRecordCallback)
            return;

        RtlZeroMemory(&Record, sizeof(Record));
        Record.EventHeader.Size = sizeof(EVENT_HEADER);
        Record.EventHeader.HeaderType = Stream->HeaderType;
        Record.EventHeader.Flags = EVENT_HEADER_FLAG_CLASSIC_HEADER |
            ((Stream->HeaderType == TRACE_HEADER_TYPE_SYSTEM32 || Stream->HeaderType == TRACE_HEADER_TYPE_FULL_HEADER32) ?
             EVENT_HEADER_FLAG_32_BIT_HEADER : EVENT_HEADER_FLAG_64_BIT_HEADER);
        if (Buffer->BufferFlag & ETW_BUFFER_FLAG_PROC_INDEX)
            Record.EventHeader.Flags |= EVENT_HEADER_FLAG_PROCESSOR_INDEX;
        Record.EventHeader.ThreadId = ThreadId;
        Record.EventHeader.ProcessId = ProcessId;
        Record.EventHeader.TimeStamp.QuadPart = Time;
        Record.EventHeader.ProviderId = Guid;
        Record.EventHeader.EventDescriptor.Opcode = Type;
        Record.EventHeader.EventDescriptor.Level = Level;
        Record.EventHeader.EventDescriptor.Version = (UCHAR)Version;
        Record.EventHeader.KernelTime = KernelTime;
        Record.EventHeader.UserTime = UserTime;
        Record.BufferContext = Buffer->ClientContext;
        Record.UserDataLength = (USHORT)(Stream->RecordSize - HeaderSize);
        Record.UserData = Record.UserDataLength ? Stream->Record + HeaderSize : NULL;
        Record.UserContext = Logfile->Context;
        Logfile->EventRecordCallback(&Record);
        return;
    }

    RtlZeroMemory(&Event, sizeof(Event));
    Event.Header.Size = (USHORT)Stream->RecordSize;
    Event.Header.HeaderType = Stream->HeaderType;
    Event.Header.MarkerFlags = (UCHAR)((TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) >> 24);
    Event.Header.Class.Type = Type;
    Event.Header.Class.Level = Level;
    Event.Header.Class.Version = Version;
    Event.Header.ThreadId = ThreadId;
    Event.Header.ProcessId = ProcessId;
    Event.Header.TimeStamp.QuadPart = Time;
    Event.Header.Guid = Guid;
    Event.Header.KernelTime = KernelTime;
    Event.Header.UserTime = UserTime;
    Event.MofLength = Stream->RecordSize - HeaderSize;
    Event.MofData = Event.MofLength ? Stream->Record + HeaderSize : NULL;
    Event.BufferContext = Buffer->ClientContext;
    Logfile->CurrentEvent = Event;
    if (Logfile->EventCallback)
        Logfile->EventCallback(&Event);
    EtwpDispatchClassCallback(&Event);
}

static BOOL
EtwpAdvance(PETWP_TRACE Trace, PETWP_STREAM Stream, PULONG Error)
{
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    BOOL Failed;

    while (!EtwpParseRecord(Stream))
    {
        Logfile->BuffersRead++;
        Logfile->Filled = Stream->Used;
        Logfile->EventsLost = Trace->EventsLost;
        if (Logfile->BufferCallback && !Logfile->BufferCallback(Logfile))
        {
            *Error = ERROR_CANCELLED;
            return FALSE;
        }

        if (!EtwpNextBuffer(Trace, Stream, Stream->BufferIndex + 1, &Failed))
            return TRUE;
    }
    return TRUE;
}

static ULONG
EtwpIndexStreams(PETWP_TRACE Trace, PUCHAR FirstBuffer)
{
    WMI_BUFFER_HEADER Header;
    LARGE_INTEGER Offset;
    ULONG Index, Count;
    DWORD Read;

    Count = Trace->Logfile.LogfileHeader.NumberOfProcessors;
    Trace->StreamCount = Count == 0 ? 1 : min(Count, ETWP_MAX_STREAMS);
    Trace->Streams = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Trace->StreamCount * sizeof(*Trace->Streams));
    Trace->BufferStreams = HeapAlloc(GetProcessHeap(), 0, Trace->BufferCount * sizeof(*Trace->BufferStreams));
    if (!Trace->Streams || !Trace->BufferStreams)
    {
        HeapFree(GetProcessHeap(), 0, FirstBuffer);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    for (Index = 0; Index < Trace->BufferCount; Index++)
    {
        if (Index == 0)
        {
            RtlCopyMemory(&Header, FirstBuffer, sizeof(Header));
        }
        else
        {
            Offset.QuadPart = (LONGLONG)Index * Trace->BufferSize;
            if (!SetFilePointerEx(Trace->File, Offset, NULL, FILE_BEGIN) ||
                !ReadFile(Trace->File, &Header, sizeof(Header), &Read, NULL) || Read != sizeof(Header))
            {
                HeapFree(GetProcessHeap(), 0, FirstBuffer);
                return ERROR_BAD_FORMAT;
            }
        }
        Trace->BufferStreams[Index] = EtwpBufferStream(Trace, &Header);
        ASSERT(Trace->BufferStreams[Index] < Trace->StreamCount);
    }

    Trace->Streams[Trace->BufferStreams[0]].Buffer = FirstBuffer;
    for (Index = 0; Index < Trace->BufferCount; Index++)
    {
        PETWP_STREAM Stream = &Trace->Streams[Trace->BufferStreams[Index]];

        if (Stream->Buffer)
            continue;
        Stream->Buffer = HeapAlloc(GetProcessHeap(), 0, Trace->BufferSize);
        if (!Stream->Buffer)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    return ERROR_SUCCESS;
}

static ULONG
EtwpParseLogfileHeader(PETWP_TRACE Trace, PETWP_STREAM First)
{
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    PSYSTEM_TRACE_HEADER System;
    PUCHAR Data;
    ULONG PointerSize, Available, Zone, Boot;

    System = (PSYSTEM_TRACE_HEADER)(First->Buffer + sizeof(WMI_BUFFER_HEADER));
    if ((System->Marker & (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE)) != (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) ||
        System->Packet.Group != EVENT_TRACE_GROUP_HEADER ||
        System->Packet.Size < sizeof(SYSTEM_TRACE_HEADER) + FIELD_OFFSET(TRACE_LOGFILE_HEADER, LoggerName) ||
        sizeof(WMI_BUFFER_HEADER) + System->Packet.Size > First->Used)
    {
        return ERROR_BAD_FORMAT;
    }

    Data = (PUCHAR)(System + 1);
    Available = System->Packet.Size - sizeof(SYSTEM_TRACE_HEADER);
    RtlZeroMemory(&Logfile->LogfileHeader, sizeof(Logfile->LogfileHeader));
    RtlCopyMemory(&Logfile->LogfileHeader, Data, FIELD_OFFSET(TRACE_LOGFILE_HEADER, LoggerName));

    PointerSize = Logfile->LogfileHeader.PointerSize;
    if (PointerSize != sizeof(ULONG) && PointerSize != sizeof(ULONG64))
        return ERROR_BAD_FORMAT;
    Zone = FIELD_OFFSET(TRACE_LOGFILE_HEADER, LoggerName) + 2 * PointerSize;
    Boot = ALIGN_UP_BY(Zone + sizeof(TIME_ZONE_INFORMATION), sizeof(LARGE_INTEGER));
    if (Boot + 4 * sizeof(LARGE_INTEGER) > Available)
        return ERROR_BAD_FORMAT;
    RtlCopyMemory(&Logfile->LogfileHeader.TimeZone, Data + Zone, sizeof(TIME_ZONE_INFORMATION));
    RtlCopyMemory(&Logfile->LogfileHeader.BootTime, Data + Boot,
                  sizeof(TRACE_LOGFILE_HEADER) - FIELD_OFFSET(TRACE_LOGFILE_HEADER, BootTime));

    Trace->ClockType = Logfile->LogfileHeader.ReservedFlags;
    Trace->CpuSpeedInMHz = Logfile->LogfileHeader.CpuSpeedInMHz;
    Trace->Frequency = Logfile->LogfileHeader.PerfFreq.QuadPart;
    Trace->BaseTime = Logfile->LogfileHeader.StartTime.QuadPart;
    Trace->BaseRaw = System->SystemTime.QuadPart;
    Trace->EventsLost = Logfile->LogfileHeader.EventsLost;
    return ERROR_SUCCESS;
}

static ULONG
EtwpOpenFile(PETWP_TRACE Trace, LPCWSTR FileName)
{
    ETWP_STREAM First;
    WMI_BUFFER_HEADER Header;
    LARGE_INTEGER FileSize;
    ULONG Error;
    DWORD Read;

    Trace->File = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Trace->File == INVALID_HANDLE_VALUE)
        return GetLastError();

    if (!ReadFile(Trace->File, &Header, sizeof(Header), &Read, NULL) || Read != sizeof(Header) ||
        Header.BufferSize < sizeof(WMI_BUFFER_HEADER) + sizeof(SYSTEM_TRACE_HEADER) ||
        !GetFileSizeEx(Trace->File, &FileSize) || FileSize.QuadPart < Header.BufferSize)
    {
        return ERROR_BAD_FORMAT;
    }

    Trace->BufferSize = Header.BufferSize;
    Trace->BufferCount = (ULONG)(FileSize.QuadPart / Header.BufferSize);
    RtlZeroMemory(&First, sizeof(First));
    First.Buffer = HeapAlloc(GetProcessHeap(), 0, Trace->BufferSize);
    if (!First.Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!EtwpReadBuffer(Trace, &First, 0))
    {
        HeapFree(GetProcessHeap(), 0, First.Buffer);
        return ERROR_BAD_FORMAT;
    }
    Error = EtwpParseLogfileHeader(Trace, &First);
    if (Error != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, First.Buffer);
        return Error;
    }
    return EtwpIndexStreams(Trace, First.Buffer);
}

static BOOL
EtwpQuerySession(PCWSTR LoggerName, PEVENT_TRACE_PROPERTIES Properties, ULONG Size)
{
    RtlZeroMemory(Properties, Size);
    Properties->Wnode.BufferSize = Size;
    Properties->LoggerNameOffset = sizeof(*Properties);
    Properties->LogFileNameOffset = sizeof(*Properties) + 1024 * sizeof(WCHAR);
    return ControlTraceW(0, LoggerName, Properties, EVENT_TRACE_CONTROL_QUERY) == ERROR_SUCCESS;
}

static ULONG
EtwpCopyName(PWSTR *Copy, LPCWSTR Name)
{
    SIZE_T Length;

    *Copy = NULL;
    if (!Name)
        return ERROR_SUCCESS;
    Length = (wcslen(Name) + 1) * sizeof(WCHAR);
    *Copy = HeapAlloc(GetProcessHeap(), 0, Length);
    if (!*Copy)
        return ERROR_NOT_ENOUGH_MEMORY;
    RtlCopyMemory(*Copy, Name, Length);
    return ERROR_SUCCESS;
}

static ULONG
EtwpConnectRealTime(PETWP_TRACE Trace)
{
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    ETW_REALTIME_CONNECTION Connection;
    PEVENT_TRACE_PROPERTIES Properties;
    ULONG Size, LoggerId, Length;
    NTSTATUS Status;

    RtlZeroMemory(&Logfile->LogfileHeader, sizeof(Logfile->LogfileHeader));
    Size = sizeof(*Properties) + 2 * 1024 * sizeof(WCHAR);
    Properties = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Properties)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!EtwpQuerySession(Trace->Logfile.LoggerName, Properties, Size))
    {
        HeapFree(GetProcessHeap(), 0, Properties);
        return ERROR_SUCCESS;
    }

    Logfile->LogfileHeader.BufferSize = Properties->BufferSize * 1024;
    Logfile->LogfileHeader.LogFileMode = Properties->LogFileMode;
    LoggerId = (ULONG)(Properties->Wnode.HistoricalContext & 0xFFFF);
    HeapFree(GetProcessHeap(), 0, Properties);
    if (!(Logfile->LogfileHeader.LogFileMode & EVENT_TRACE_REAL_TIME_MODE))
        return ERROR_SUCCESS;

    Status = NtTraceControl(EtwRealtimeConnectCode, &LoggerId, sizeof(LoggerId), &Connection, sizeof(Connection), &Length);
    if (!NT_SUCCESS(Status))
        return Status == STATUS_WMI_INSTANCE_NOT_FOUND ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
    ASSERT(Length == sizeof(Connection));
    ASSERT(Connection.StreamCount != 0 && Connection.BufferSize >= sizeof(WMI_BUFFER_HEADER));

    Trace->Consumer = (HANDLE)(ULONG_PTR)Connection.ConsumerHandle;
    Trace->BufferSize = Connection.BufferSize;
    Trace->ClockType = Connection.ClockType;
    Trace->CpuSpeedInMHz = Connection.CpuSpeedInMHz;
    Trace->Frequency = Connection.PerfFreq.QuadPart;
    Trace->BaseTime = Connection.StartTime.QuadPart;
    Trace->BaseRaw = Connection.StartClock.QuadPart;
    Logfile->LogfileHeader.BufferSize = Connection.BufferSize;
    Logfile->LogfileHeader.LogFileMode = Connection.LogFileMode;
    Logfile->LogfileHeader.NumberOfProcessors = Connection.StreamCount;

    Trace->StreamCount = 1;
    Trace->Streams = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Trace->Streams));
    if (!Trace->Streams)
        return ERROR_NOT_ENOUGH_MEMORY;
    Trace->Streams[0].Buffer = HeapAlloc(GetProcessHeap(), 0, Trace->BufferSize);
    if (!Trace->Streams[0].Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    return ERROR_SUCCESS;
}

static TRACEHANDLE
EtwpOpenTrace(PEVENT_TRACE_LOGFILEW Logfile, LPCWSTR LogFileName, LPCWSTR LoggerName)
{
    PETWP_TRACE Trace;
    ULONG Error;

    Trace = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Trace));
    if (!Trace)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_PROCESSTRACE_HANDLE;
    }
    Trace->File = INVALID_HANDLE_VALUE;

    Logfile->CurrentTime = 0;
    Logfile->BuffersRead = 0;
    Logfile->BufferSize = 0;
    Logfile->Filled = 0;
    Logfile->EventsLost = 0;

    Trace->Logfile = *Logfile;
    Trace->ProcessTraceMode = Logfile->ProcessTraceMode;
    Trace->Logfile.LoggerName = NULL;
    Error = EtwpCopyName(&Trace->Logfile.LogFileName, LogFileName);
    if (Error == ERROR_SUCCESS)
        Error = EtwpCopyName(&Trace->Logfile.LoggerName, LoggerName);

    if (Error == ERROR_SUCCESS)
    {
        if (Trace->ProcessTraceMode & PROCESS_TRACE_MODE_REAL_TIME)
        {
            if (!LoggerName || !*LoggerName)
            {
                Error = ERROR_INVALID_PARAMETER;
            }
            else
            {
                Trace->RealTime = TRUE;
                Error = EtwpConnectRealTime(Trace);
            }
        }
        else if (!LogFileName)
        {
            Error = ERROR_PATH_NOT_FOUND;
        }
        else
        {
            Error = EtwpOpenFile(Trace, LogFileName);
            Trace->Logfile.LogFileMode = Trace->Logfile.LogfileHeader.LogFileMode;
        }
    }

    if (Error != ERROR_SUCCESS)
    {
        EtwpFreeTrace(Trace);
        SetLastError(Error);
        return INVALID_PROCESSTRACE_HANDLE;
    }

    Logfile->LogfileHeader = Trace->Logfile.LogfileHeader;

    RtlAcquireSRWLockExclusive(&EtwpTraceLock);
    Trace->Handle = EtwpNextHandle++;
    InsertTailList(&EtwpTraces, &Trace->Entry);
    RtlReleaseSRWLockExclusive(&EtwpTraceLock);

    SetLastError(ERROR_SUCCESS);
    return Trace->Handle;
}

TRACEHANDLE
WINAPI
OpenTraceA(IN PEVENT_TRACE_LOGFILEA Logfile)
{
    UNICODE_STRING LogFileName, LoggerName;
    TRACEHANDLE Handle;

    if (!Logfile)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_PROCESSTRACE_HANDLE;
    }

    RtlInitUnicodeString(&LogFileName, NULL);
    RtlInitUnicodeString(&LoggerName, NULL);
    if ((Logfile->LogFileName && !RtlCreateUnicodeStringFromAsciiz(&LogFileName, Logfile->LogFileName)) ||
        (Logfile->LoggerName && !RtlCreateUnicodeStringFromAsciiz(&LoggerName, Logfile->LoggerName)))
    {
        RtlFreeUnicodeString(&LogFileName);
        RtlFreeUnicodeString(&LoggerName);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_PROCESSTRACE_HANDLE;
    }

    Handle = EtwpOpenTrace((PEVENT_TRACE_LOGFILEW)Logfile, LogFileName.Buffer, LoggerName.Buffer);

    RtlFreeUnicodeString(&LogFileName);
    RtlFreeUnicodeString(&LoggerName);
    return Handle;
}

TRACEHANDLE
WINAPI
OpenTraceW(IN PEVENT_TRACE_LOGFILEW Logfile)
{
    if (!Logfile)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_PROCESSTRACE_HANDLE;
    }

    return EtwpOpenTrace(Logfile, Logfile->LogFileName, Logfile->LoggerName);
}

static ULONG
EtwpDrainRealTime(PETWP_TRACE Trace, LONGLONG Start, LONGLONG End, PBOOL Ended)
{
    PEVENT_TRACE_LOGFILEW Logfile = &Trace->Logfile;
    PETWP_STREAM Stream = &Trace->Streams[0];
    ULONG64 Handle = (ULONG64)(ULONG_PTR)Trace->Consumer;
    PWMI_BUFFER_HEADER Header;
    ULONG Length;
    LONGLONG Time;
    NTSTATUS Status;

    *Ended = FALSE;
    for (;;)
    {
        if (*(volatile BOOL *)&Trace->Closing)
        {
            *Ended = TRUE;
            return ERROR_SUCCESS;
        }

        Length = 0;
        Status = NtTraceControl(EtwRealtimeReceiveCode, &Handle, sizeof(Handle), Stream->Buffer, Trace->BufferSize, &Length);
        if (Status == STATUS_NO_MORE_ENTRIES)
            return ERROR_SUCCESS;
        if (Status == STATUS_END_OF_FILE)
        {
            *Ended = TRUE;
            return ERROR_SUCCESS;
        }
        if (!NT_SUCCESS(Status))
        {
            *Ended = TRUE;
            return RtlNtStatusToDosError(Status);
        }

        Header = (PWMI_BUFFER_HEADER)Stream->Buffer;
        if (Length < sizeof(WMI_BUFFER_HEADER) || Length > Trace->BufferSize ||
            Header->SavedOffset < sizeof(WMI_BUFFER_HEADER) || Header->SavedOffset > Length)
        {
            continue;
        }
        Stream->Used = Header->SavedOffset;
        Stream->Offset = sizeof(WMI_BUFFER_HEADER);
        while (EtwpParseRecord(Stream))
        {
            Time = EtwpConvertTime(Trace, Stream->RawTime);
            Trace->Current = Stream;
            if (Time >= Start && Time <= End)
                EtwpDeliverRecord(Trace);
            Trace->Current = NULL;
            Stream->Pending = FALSE;
        }

        Logfile->Filled = Stream->Used;
        Logfile->EventsLost = Trace->EventsLost;
        if (Logfile->BufferCallback && !Logfile->BufferCallback(Logfile))
        {
            *Ended = TRUE;
            return ERROR_CANCELLED;
        }
    }
}

static ULONG
EtwpProcessRealTime(PETWP_TRACE *Traces, ULONG Count, LONGLONG Start, LONGLONG End)
{
    HANDLE Handles[ETWP_MAX_PROCESS_HANDLES];
    PETWP_TRACE Active[ETWP_MAX_PROCESS_HANDLES];
    PEVENT_TRACE_PROPERTIES Properties;
    ULONG Size, Error = ERROR_SUCCESS, Error2, i, ActiveCount = 0;
    BOOL Ended;

    Size = sizeof(*Properties) + 2 * 1024 * sizeof(WCHAR);
    Properties = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Properties)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (i = 0; i < Count; i++)
    {
        if (!Traces[i]->RealTime)
            continue;
        if (!Traces[i]->Consumer || !EtwpQuerySession(Traces[i]->Logfile.LoggerName, Properties, Size))
        {
            Error = ERROR_WMI_INSTANCE_NOT_FOUND;
            continue;
        }
        Active[ActiveCount++] = Traces[i];
    }
    HeapFree(GetProcessHeap(), 0, Properties);
    if (Error != ERROR_SUCCESS)
        return Error;

    while (ActiveCount != 0)
    {
        for (i = 0; i < ActiveCount; )
        {
            Error2 = EtwpDrainRealTime(Active[i], Start, End, &Ended);
            if (Error2 != ERROR_SUCCESS && Error == ERROR_SUCCESS)
                Error = Error2;
            if (Error2 == ERROR_CANCELLED)
                return Error;
            if (Ended)
            {
                Active[i] = Active[--ActiveCount];
                continue;
            }
            Handles[i] = Active[i]->Consumer;
            i++;
        }
        if (ActiveCount != 0 && WaitForMultipleObjects(ActiveCount, Handles, FALSE, INFINITE) == WAIT_FAILED)
            return GetLastError();
    }
    return Error;
}

static VOID
EtwpFormatEmptyPartition(PWSTR Text)
{
    static const WCHAR Empty[] = L"00000000-0000-0000-0000-000000000000";

    RtlCopyMemory(Text, Empty, sizeof(Empty));
}

ULONG
WINAPI
QueryTraceProcessingHandle(IN PROCESSTRACE_HANDLE ProcessingHandle,
                           IN ETW_PROCESS_HANDLE_INFO_TYPE InformationClass,
                           IN PVOID InBuffer OPTIONAL,
                           IN ULONG InBufferSize,
                           OUT PVOID OutBuffer OPTIONAL,
                           IN ULONG OutBufferSize,
                           IN OUT PULONG ReturnLength)
{
    static const ULONG PartitionTextSize = sizeof(L"00000000-0000-0000-0000-000000000000");
    PETW_TRACE_PARTITION_INFORMATION_V2 PartitionV2;
    PETWP_TRACE Trace;
    ULONG Error = ERROR_SUCCESS;
    ULONG Size = 0;

    UNREFERENCED_PARAMETER(InBuffer);
    UNREFERENCED_PARAMETER(InBufferSize);

    if (!ReturnLength)
        return ERROR_INVALID_PARAMETER;
    *ReturnLength = 0;

    RtlAcquireSRWLockShared(&EtwpTraceLock);
    Trace = EtwpFindTrace(ProcessingHandle);
    if (!Trace)
    {
        RtlReleaseSRWLockShared(&EtwpTraceLock);
        return ERROR_INVALID_HANDLE;
    }

    switch (InformationClass)
    {
        case EtwQueryPartitionInformation:
            Size = sizeof(ETW_TRACE_PARTITION_INFORMATION);
            if (!OutBuffer || OutBufferSize < Size)
            {
                Error = ERROR_INSUFFICIENT_BUFFER;
                break;
            }
            RtlZeroMemory(OutBuffer, Size);
            *ReturnLength = Size;
            break;

        case EtwQueryPartitionInformationV2:
            Size = sizeof(ETW_TRACE_PARTITION_INFORMATION_V2) + 2 * PartitionTextSize;
            if (!OutBuffer || OutBufferSize < Size)
            {
                *ReturnLength = Size;
                Error = ERROR_INSUFFICIENT_BUFFER;
                break;
            }
            PartitionV2 = OutBuffer;
            PartitionV2->QpcOffsetFromRoot = 0;
            PartitionV2->PartitionType = 0;
            PartitionV2->PartitionId = (PWSTR)(PartitionV2 + 1);
            PartitionV2->ParentId = (PWSTR)((PUCHAR)PartitionV2->PartitionId + PartitionTextSize);
            EtwpFormatEmptyPartition(PartitionV2->PartitionId);
            EtwpFormatEmptyPartition(PartitionV2->ParentId);
            *ReturnLength = Size;
            break;

        case EtwQueryLastDroppedTimes:
            /* TODO: the kernel logger records no real-time drop times */
            Error = ERROR_NOT_FOUND;
            break;

        case EtwQueryLogFileHeader:
            Size = sizeof(TRACE_LOGFILE_HEADER);
            if (!OutBuffer || OutBufferSize < Size)
            {
                Error = ERROR_INSUFFICIENT_BUFFER;
                break;
            }
            RtlCopyMemory(OutBuffer, &Trace->Logfile.LogfileHeader, Size);
            *ReturnLength = Size;
            if (Trace->Logfile.LogfileHeader.BufferSize == 0)
                Error = ERROR_NOT_READY;
            break;

        default:
            Error = ERROR_NOT_SUPPORTED;
            break;
    }

    RtlReleaseSRWLockShared(&EtwpTraceLock);
    ASSERT(Error == ERROR_SUCCESS || Error == ERROR_INSUFFICIENT_BUFFER || Error == ERROR_NOT_READY || *ReturnLength == 0);
    return Error;
}

ULONG
WINAPI
ProcessTrace(IN PTRACEHANDLE HandleArray,
             IN ULONG HandleCount,
             IN LPFILETIME StartTime,
             IN LPFILETIME EndTime)
{
    PETWP_TRACE Traces[ETWP_MAX_PROCESS_HANDLES];
    PETWP_TRACE Best;
    PETWP_STREAM Stream, BestStream;
    LONGLONG Start = 0, End = MAXLONGLONG, Time, BestTime = 0;
    ULONG Error = ERROR_SUCCESS, i, s;
    BOOL Failed;

    if (!HandleArray)
        return ERROR_INVALID_PARAMETER;
    if (!HandleCount || HandleCount > ETWP_MAX_PROCESS_HANDLES)
        return ERROR_BAD_LENGTH;

    if (StartTime)
        Start = ((LONGLONG)StartTime->dwHighDateTime << 32) | StartTime->dwLowDateTime;
    if (EndTime)
        End = ((LONGLONG)EndTime->dwHighDateTime << 32) | EndTime->dwLowDateTime;

    RtlAcquireSRWLockExclusive(&EtwpTraceLock);
    for (i = 0; i < HandleCount; i++)
    {
        Traces[i] = EtwpFindTrace(HandleArray[i]);
        if (!Traces[i] || Traces[i]->Busy)
        {
            Error = ERROR_INVALID_HANDLE;
            break;
        }
    }
    if (Error == ERROR_SUCCESS)
    {
        for (i = 0; i < HandleCount; i++)
            Traces[i]->Busy = TRUE;
    }
    RtlReleaseSRWLockExclusive(&EtwpTraceLock);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (i = 0; i < HandleCount && Error == ERROR_SUCCESS; i++)
    {
        if (Traces[i]->RealTime)
            continue;
        Traces[i]->Logfile.BuffersRead = 0;
        for (s = 0; s < Traces[i]->StreamCount && Error == ERROR_SUCCESS; s++)
        {
            Stream = &Traces[i]->Streams[s];
            Stream->Pending = FALSE;
            if (!EtwpNextBuffer(Traces[i], Stream, 0, &Failed))
            {
                if (Failed)
                    Error = ERROR_BAD_FORMAT;
                continue;
            }
            if (!EtwpAdvance(Traces[i], Stream, &Error))
                break;
        }
    }

    while (Error == ERROR_SUCCESS)
    {
        Best = NULL;
        BestStream = NULL;
        for (i = 0; i < HandleCount; i++)
        {
            if (Traces[i]->RealTime)
                continue;
            for (s = 0; s < Traces[i]->StreamCount; s++)
            {
                Stream = &Traces[i]->Streams[s];
                if (!Stream->Pending)
                    continue;
                Time = EtwpConvertTime(Traces[i], Stream->RawTime);
                if (!Best || Time < BestTime)
                {
                    Best = Traces[i];
                    BestStream = Stream;
                    BestTime = Time;
                }
            }
        }
        if (!Best)
            break;

        ASSERT(BestStream->Pending && BestStream->Record != NULL);
        Best->Current = BestStream;
        if (BestTime >= Start && BestTime <= End)
            EtwpDeliverRecord(Best);
        Best->Current = NULL;

        BestStream->Pending = FALSE;
        if (!EtwpAdvance(Best, BestStream, &Error))
            break;
    }

    if (Error == ERROR_SUCCESS)
        Error = EtwpProcessRealTime(Traces, HandleCount, Start, End);

    RtlAcquireSRWLockExclusive(&EtwpTraceLock);
    for (i = 0; i < HandleCount; i++)
    {
        Traces[i]->Busy = FALSE;
        if (Traces[i]->Closing)
        {
            RemoveEntryList(&Traces[i]->Entry);
            EtwpFreeTrace(Traces[i]);
        }
    }
    RtlReleaseSRWLockExclusive(&EtwpTraceLock);

    return Error;
}

ULONG
WINAPI
CloseTrace(IN TRACEHANDLE TraceHandle)
{
    PETWP_TRACE Trace;

    RtlAcquireSRWLockExclusive(&EtwpTraceLock);
    Trace = EtwpFindTrace(TraceHandle);
    if (!Trace)
    {
        RtlReleaseSRWLockExclusive(&EtwpTraceLock);
        return ERROR_INVALID_HANDLE;
    }

    if (Trace->Busy)
    {
        Trace->Closing = TRUE;
        if (Trace->Consumer)
        {
            ULONG64 Handle = (ULONG64)(ULONG_PTR)Trace->Consumer;
            ULONG Length;

            NtTraceControl(EtwRealtimeCancelCode, &Handle, sizeof(Handle), NULL, 0, &Length);
        }
        RtlReleaseSRWLockExclusive(&EtwpTraceLock);
        return ERROR_CTX_CLOSE_PENDING;
    }

    RemoveEntryList(&Trace->Entry);
    RtlReleaseSRWLockExclusive(&EtwpTraceLock);
    EtwpFreeTrace(Trace);
    return ERROR_SUCCESS;
}

ULONG
WINAPI
EnableTraceEx2(IN TRACEHANDLE TraceHandle,
               IN LPCGUID ProviderId,
               IN ULONG ControlCode,
               IN UCHAR Level,
               IN ULONGLONG MatchAnyKeyword,
               IN ULONGLONG MatchAllKeyword,
               IN ULONG Timeout,
               IN PENABLE_TRACE_PARAMETERS EnableParameters OPTIONAL)
{
    ETW_ENABLE_GUID_INFO Info;
    ULONG ReturnSize;
    NTSTATUS Status;

    if (!TraceHandle || !ProviderId)
        return ERROR_INVALID_PARAMETER;

    if (ControlCode != EVENT_CONTROL_CODE_DISABLE_PROVIDER &&
        ControlCode != EVENT_CONTROL_CODE_ENABLE_PROVIDER &&
        ControlCode != EVENT_CONTROL_CODE_CAPTURE_STATE)
    {
        return ERROR_INVALID_PARAMETER;
    }

    if (EnableParameters && EnableParameters->Version != ENABLE_TRACE_PARAMETERS_VERSION &&
        EnableParameters->Version != ENABLE_TRACE_PARAMETERS_VERSION_2)
    {
        return ERROR_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    Info.ProviderId = *ProviderId;
    Info.TraceHandle = TraceHandle;
    Info.ControlCode = ControlCode;
    Info.Level = Level;
    Info.MatchAnyKeyword = MatchAnyKeyword;
    Info.MatchAllKeyword = MatchAllKeyword;
    Info.Timeout = Timeout;
    Status = NtTraceControl(EtwEnableGuidCode, &Info, sizeof(Info), NULL, 0, &ReturnSize);
    if (Status == STATUS_TIMEOUT)
        return ERROR_TIMEOUT;
    return RtlNtStatusToDosError(Status);
}

ULONG
WINAPI
EnableTraceEx(IN LPCGUID ProviderId,
              IN LPCGUID SourceId OPTIONAL,
              IN TRACEHANDLE TraceHandle,
              IN ULONG IsEnabled,
              IN UCHAR Level,
              IN ULONGLONG MatchAnyKeyword,
              IN ULONGLONG MatchAllKeyword,
              IN ULONG EnableProperty,
              IN PEVENT_FILTER_DESCRIPTOR EnableFilterDesc OPTIONAL)
{
    ENABLE_TRACE_PARAMETERS Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = ENABLE_TRACE_PARAMETERS_VERSION;
    Parameters.EnableProperty = EnableProperty;
    if (SourceId)
        Parameters.SourceId = *SourceId;
    Parameters.EnableFilterDesc = EnableFilterDesc;

    return EnableTraceEx2(TraceHandle, ProviderId, IsEnabled, Level, MatchAnyKeyword, MatchAllKeyword, 0, &Parameters);
}
