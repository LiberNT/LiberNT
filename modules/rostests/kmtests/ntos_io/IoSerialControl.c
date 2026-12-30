/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serial controls, cancellation and UART loopback on a virtual UART
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntddser.h>

static NTSTATUS
OpenPort(PHANDLE Port, PCWSTR Path, BOOLEAN Sync)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwCreateFile(Port, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Io, NULL, 0,
                        0, FILE_OPEN, Sync ? FILE_SYNCHRONOUS_IO_NONALERT : 0, NULL, 0);
}

static VOID
CheckName(PDEVICE_OBJECT Pdo, PCWSTR PortName)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Map;
    NTSTATUS Status;
    PDEVICE_OBJECT Device;

    RtlInitUnicodeString(&Name, L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\SERIALCOMM");
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Map, KEY_QUERY_VALUE, &Attributes);
    ok(NT_SUCCESS(Status) || (!PortName && Status == STATUS_OBJECT_NAME_NOT_FOUND), "map %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Device = IoGetAttachedDeviceReference(Pdo);
    while (Device)
    {
        ULONGLONG Data[64] = {0}, Text[32] = {0};
        POBJECT_NAME_INFORMATION Info = (PVOID)Data;
        PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Text;
        PDEVICE_OBJECT Next;
        ULONG Size;

        Status = ObQueryNameString(Device, Info, sizeof(Data), &Size);
        if (NT_SUCCESS(Status) && Info->Name.Length >= 14 * sizeof(WCHAR) &&
            !_wcsnicmp(Info->Name.Buffer, L"\\Device\\Serial", 14))
        {
            Status = ZwQueryValueKey(Map, &Info->Name, KeyValuePartialInformation, Value, sizeof(Text)-2, &Size);
            if (PortName)
                ok(Status == STATUS_SUCCESS && Value->Type == REG_SZ && !_wcsicmp((PWSTR)Value->Data, PortName),
                   "map %wZ status %lx expected %ls\n", &Info->Name, Status, PortName);
            else
                ok_eq_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
        }
        Next = IoGetLowerDeviceObject(Device);
        ObDereferenceObject(Device);
        Device = Next;
    }
    ZwClose(Map);
}

static BOOLEAN
FixturePort(PWCHAR Path, ULONG Length)
{
    UNICODE_STRING Acpi, Value;
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, I, Bytes, Size;
    NTSTATUS Status;
    BOOLEAN Found = FALSE;

    RtlInitUnicodeString(&Acpi, L"\\Driver\\ACPI");
    Status = ObReferenceObjectByName(&Acpi, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Bytes = (Count + 16) * sizeof(*List);
    List = (PDEVICE_OBJECT *)ExAllocatePoolWithTag(NonPagedPool, Bytes, 'cSmK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Bytes, &Count) : STATUS_NO_MEMORY;
    ObDereferenceObject(Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
    {
        PDEVICE_OBJECT Device = List[I];
        ULONGLONG Buffer[32];
        PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Port = Boot->List->PartialResourceList.PartialDescriptors;
        HANDLE Key;
        NTSTATUS Result;

        if ((Device->Flags & DO_BUS_ENUMERATED_DEVICE) &&
            NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Boot, &Size)) &&
            Size >= FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors[1]) &&
            Boot->Count == 1 && Boot->List->PartialResourceList.Count &&
            ((Port->Type == CmResourceTypePort && Port->u.Port.Start.QuadPart == 0x2f8 && Port->u.Port.Length == 8) ||
             (Port->Type == CmResourceTypeMemory && Port->u.Memory.Start.QuadPart == 0xcf680000 && Port->u.Memory.Length == 8)))
        {
            Result = IoGetDeviceProperty(Device, DevicePropertyPhysicalDeviceObjectName, Length, Path, &Size);
            ok_eq_hex(Result, STATUS_SUCCESS);
            Found = NT_SUCCESS(Result);
            Result = IoOpenDeviceRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key);
            ok_eq_hex(Result, STATUS_SUCCESS);
            if (NT_SUCCESS(Result))
            {
                PKEY_VALUE_PARTIAL_INFORMATION Info = (PVOID)Buffer;
                RtlInitUnicodeString(&Value, L"PortName");
                RtlZeroMemory(Buffer, sizeof(Buffer));
                Result = ZwQueryValueKey(Key, &Value, KeyValuePartialInformation, Info, sizeof(Buffer) - sizeof(WCHAR), &Size);
                ok(Result == STATUS_OBJECT_NAME_NOT_FOUND || (NT_SUCCESS(Result) && Info->Type == REG_SZ),
                   "PortName %lx\n", Result);
                CheckName(Device, NT_SUCCESS(Result) ? (PWSTR)Info->Data : NULL);
                ZwClose(Key);
            }
        }
        ObDereferenceObject(Device);
    }
    if (List)
        ExFreePoolWithTag((PVOID)List, 'cSmK');
    return Found;
}

static VOID
CheckInternal(HANDLE Port)
{
    PFILE_OBJECT File;
    PDEVICE_OBJECT Device;
    KEVENT Event;
    SERIAL_BASIC_SETTINGS Basic = {0};
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    PIRP Irp;
    ULONG I;
    static const struct
    {
        ULONG Code, Input, Output;
        NTSTATUS Expected;
    } Cases[] = {
        {IOCTL_SERIAL_INTERNAL_BASIC_SETTINGS, 0, sizeof(Basic) - 1, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_SERIAL_INTERNAL_BASIC_SETTINGS, 0, sizeof(Basic), STATUS_SUCCESS},
        {IOCTL_SERIAL_INTERNAL_RESTORE_SETTINGS, sizeof(Basic) - 1, 0, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_SERIAL_INTERNAL_RESTORE_SETTINGS, sizeof(Basic), 0, STATUS_SUCCESS},
        {IOCTL_SERIAL_INTERNAL_CANCEL_WAIT_WAKE, 0, 0, STATUS_SUCCESS},
        {IOCTL_SERIAL_INTERNAL_DO_WAIT_WAKE, 0, 0, STATUS_NOT_SUPPORTED}
    };

    Status = ObReferenceObjectByHandle(Port, 0, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Device = IoGetRelatedDeviceObject(File);
    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        Irp = IoBuildDeviceIoControlRequest(Cases[I].Code, Device, Cases[I].Input ? &Basic : NULL, Cases[I].Input,
                                            Cases[I].Output ? &Basic : NULL, Cases[I].Output, TRUE, &Event, &Io);
        ok(Irp != NULL, "internal request allocation\n");
        if (!Irp)
            break;
        IoGetNextIrpStackLocation(Irp)->FileObject = File;
        Status = IoCallDriver(Device, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = Io.Status;
        }
        ok(Status == Cases[I].Expected, "internal %lx status %lx\n", Cases[I].Code, Status);
        if (NT_SUCCESS(Status))
        {
            ok(Io.Information == Cases[I].Output, "internal %lx bytes %Iu\n", Cases[I].Code, Io.Information);
            if (Cases[I].Output == sizeof(Basic))
            {
                ok_eq_ulong(Basic.RxFifo, SERIAL_IOC_FCR_RCVR_TRIGGER_MSB);
                ok_eq_ulong(Basic.TxFifo, 14);
            }
        }
    }
    ObDereferenceObject(File);
}

static NTSTATUS
Control(HANDLE Port, ULONG Code, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, NTSTATUS Expected, ULONG Bytes, ULONG Line)
{
    IO_STATUS_BLOCK Io = {0};
    HANDLE Done;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Done, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwDeviceIoControlFile(Port, Done, NULL, NULL, &Io, Code, In, InSize, Out, OutSize);
    if (Status == STATUS_PENDING)
    {
        ZwWaitForSingleObject(Done, FALSE, NULL);
        Status = Io.Status;
    }
    ZwClose(Done);
    ok(Status == Expected && (!NT_SUCCESS(Status) || Io.Information == Bytes),
       "line %lu ioctl %lx (%lu/%lu) returned %lx %Iu expected %lx %lu\n",
       Line, Code, InSize, OutSize, Status, Io.Information, Expected, Bytes);
    return Status;
}

#define SET_STATUS(Code, V, Result) Control(Port, IOCTL_SERIAL_##Code, &(V), sizeof(V), NULL, 0, Result, 0, __LINE__)
#define SET(Code, V) SET_STATUS(Code, V, STATUS_SUCCESS)
#define GET(Code, V) Control(Port, IOCTL_SERIAL_##Code, NULL, 0, &(V), sizeof(V), STATUS_SUCCESS, sizeof(V), __LINE__)
#define SIMPLE(Code) Control(Port, IOCTL_SERIAL_##Code, NULL, 0, NULL, 0, STATUS_SUCCESS, 0, __LINE__)

static VOID
CheckSizes(HANDLE Port)
{
    static const struct
    {
        ULONG Code, In, Out;
    } Cases[] = {
        {IOCTL_SERIAL_SET_BAUD_RATE, sizeof(SERIAL_BAUD_RATE), 0},
        {IOCTL_SERIAL_SET_QUEUE_SIZE, sizeof(SERIAL_QUEUE_SIZE), 0},
        {IOCTL_SERIAL_SET_LINE_CONTROL, sizeof(SERIAL_LINE_CONTROL), 0},
        {IOCTL_SERIAL_IMMEDIATE_CHAR, sizeof(UCHAR), 0},
        {IOCTL_SERIAL_SET_TIMEOUTS, sizeof(SERIAL_TIMEOUTS), 0},
        {IOCTL_SERIAL_GET_TIMEOUTS, 0, sizeof(SERIAL_TIMEOUTS)},
        {IOCTL_SERIAL_GET_WAIT_MASK, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_SET_WAIT_MASK, sizeof(ULONG), 0},
        {IOCTL_SERIAL_WAIT_ON_MASK, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_PURGE, sizeof(ULONG), 0},
        {IOCTL_SERIAL_GET_BAUD_RATE, 0, sizeof(SERIAL_BAUD_RATE)},
        {IOCTL_SERIAL_GET_LINE_CONTROL, 0, sizeof(SERIAL_LINE_CONTROL)},
        {IOCTL_SERIAL_GET_CHARS, 0, sizeof(SERIAL_CHARS)},
        {IOCTL_SERIAL_SET_CHARS, sizeof(SERIAL_CHARS), 0},
        {IOCTL_SERIAL_GET_HANDFLOW, 0, sizeof(SERIAL_HANDFLOW)},
        {IOCTL_SERIAL_SET_HANDFLOW, sizeof(SERIAL_HANDFLOW), 0},
        {IOCTL_SERIAL_GET_MODEMSTATUS, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_GET_COMMSTATUS, 0, sizeof(SERIAL_STATUS)},
        {IOCTL_SERIAL_XOFF_COUNTER, sizeof(SERIAL_XOFF_COUNTER), 0},
        {IOCTL_SERIAL_GET_PROPERTIES, 0, sizeof(SERIAL_COMMPROP)},
        {IOCTL_SERIAL_GET_DTRRTS, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_LSRMST_INSERT, sizeof(UCHAR), 0},
        {IOCTL_SERIAL_CONFIG_SIZE, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_GET_STATS, 0, sizeof(SERIALPERF_STATS)},
        {IOCTL_SERIAL_GET_MODEM_CONTROL, 0, sizeof(ULONG)},
        {IOCTL_SERIAL_SET_MODEM_CONTROL, sizeof(ULONG), 0},
        {IOCTL_SERIAL_SET_FIFO_CONTROL, sizeof(ULONG), 0}
    };
    ULONG I, In, Out;
    ULONG Buffer[24] = {0};

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        In = Cases[I].In ? Cases[I].In - 1 : 0;
        Out = Cases[I].Out ? Cases[I].Out - 1 : 0;
        Control(Port, Cases[I].Code, In ? Buffer : NULL, In, Out ? Buffer : NULL, Out, STATUS_BUFFER_TOO_SMALL, 0, __LINE__);
        if (Cases[I].Out && Cases[I].Code != IOCTL_SERIAL_WAIT_ON_MASK)
            Control(Port, Cases[I].Code, NULL, 0, Buffer, sizeof(Buffer), STATUS_SUCCESS, Cases[I].Out, __LINE__);
    }
}

static VOID
CheckValues(HANDLE Port)
{
    SERIAL_BAUD_RATE Baud = {9600};
    SERIAL_LINE_CONTROL Line = {STOP_BIT_1, NO_PARITY, 8};
    SERIAL_HANDFLOW Flow = {SERIAL_DTR_CONTROL, SERIAL_RTS_CONTROL, 200, 80}, Current;
    SERIAL_CHARS Chars = {0, 0, 0, 'q', 17, 19}, Reported = {0};
    SERIAL_TIMEOUTS Timeouts = {MAXULONG, MAXULONG, 987, 4, 5}, Got = {0};
    SERIAL_XOFF_COUNTER Counter = {0};
    SERIAL_COMMPROP Prop = {0};
    SERIAL_QUEUE_SIZE Sizes = {0};
    SERIAL_STATUS Comm = {0};
    ULONG Value = 0, Mask, I;
    UCHAR Byte;
    static const ULONG BadRates[] = {0, 115201, 230400, 12345, 100000};
    static const SERIAL_LINE_CONTROL BadLines[] = {
        {STOP_BITS_2, NO_PARITY, 5}, {STOP_BITS_1_5, NO_PARITY, 8}, {3, NO_PARITY, 8},
        {0, 5, 8}, {0, NO_PARITY, 4}, {0, NO_PARITY, 9}
    };

    GET(GET_BAUD_RATE, Baud);
    ok_eq_ulong(Baud.BaudRate, 1200);
    GET(GET_LINE_CONTROL, Line);
    ok(Line.WordLength == 7 && !Line.Parity && !Line.StopBits, "initial line %u %u %u\n", Line.WordLength, Line.Parity, Line.StopBits);
    Line.WordLength = 8;
    GET(GET_CHARS, Reported);
    ok(Reported.XonChar == 17 && Reported.XoffChar == 19, "XON %u XOFF %u\n", Reported.XonChar, Reported.XoffChar);
    GET(GET_PROPERTIES, Prop);
    ok_eq_ulong(Prop.PacketLength, sizeof(Prop));
    ok_eq_ulong(Prop.PacketVersion, 2);
    ok_eq_ulong(Prop.ServiceMask, SERIAL_SP_SERIALCOMM);
    ok_eq_ulong(Prop.ProvSubType, SERIAL_SP_RS232);
    ok_eq_ulong(Prop.MaxBaud, SERIAL_BAUD_USER);
    ok_eq_ulong(Prop.ProvCapabilities, 0xff);
    ok_eq_ulong(Prop.SettableParams, 0x7f);
    ok_eq_ulong(Prop.SettableBaud, 0x1006ffff);
    ok_eq_ulong(Prop.SettableData, 15);
    ok_eq_ulong(Prop.SettableStopParity, 0x1f07);
    ok_eq_ulong(Prop.CurrentRxQueue, 4096);
    GET(CONFIG_SIZE, Value);
    ok_eq_ulong(Value, 0);
    Control(Port, IOCTL_SERIAL_GET_COMMCONFIG, NULL, 0, &Prop, sizeof(Prop), STATUS_INVALID_PARAMETER, 0, __LINE__);
    Control(Port, IOCTL_SERIAL_SET_COMMCONFIG, &Prop, sizeof(Prop), NULL, 0, STATUS_INVALID_PARAMETER, 0, __LINE__);
    Control(Port, IOCTL_SERIAL_APPLY_DEFAULT_CONFIGURATION, NULL, 0, NULL, 0, STATUS_INVALID_PARAMETER, 0, __LINE__);
    Value = 1;
    SET_STATUS(SET_INTERVAL_TIMER_RESOLUTION, Value, STATUS_INVALID_PARAMETER);
    SIMPLE(RESET_DEVICE);
    Baud.BaudRate = 1;
    SET(SET_BAUD_RATE, Baud);
    Baud.BaudRate = 56000;
    SET(SET_BAUD_RATE, Baud);
    Baud.BaudRate = 9600;
    SET(SET_BAUD_RATE, Baud);
    for (I = 0; I < RTL_NUMBER_OF(BadRates); ++I)
    {
        Baud.BaudRate = BadRates[I];
        SET_STATUS(SET_BAUD_RATE, Baud, STATUS_INVALID_PARAMETER);
    }
    GET(GET_BAUD_RATE, Baud);
    ok_eq_ulong(Baud.BaudRate, 9600);
    SET(SET_LINE_CONTROL, Line);
    for (I = 0; I < RTL_NUMBER_OF(BadLines); ++I)
    {
        Line = BadLines[I];
        SET_STATUS(SET_LINE_CONTROL, Line, STATUS_INVALID_PARAMETER);
    }
    GET(GET_LINE_CONTROL, Line);
    ok(Line.WordLength == 8 && !Line.Parity && !Line.StopBits,
       "line %u %u %u\n", Line.WordLength, Line.Parity, Line.StopBits);
    SET(SET_TIMEOUTS, Timeouts);
    Timeouts.ReadTotalTimeoutConstant = MAXULONG;
    SET_STATUS(SET_TIMEOUTS, Timeouts, STATUS_INVALID_PARAMETER);
    GET(GET_TIMEOUTS, Got);
    ok(Got.ReadIntervalTimeout == MAXULONG && Got.ReadTotalTimeoutMultiplier == MAXULONG &&
       Got.ReadTotalTimeoutConstant == 987 && Got.WriteTotalTimeoutMultiplier == 4 && Got.WriteTotalTimeoutConstant == 5,
       "timeouts changed\n");
    SET(SET_HANDFLOW, Flow);
    Current = Flow;
    Current.ControlHandShake = SERIAL_DTR_MASK;
    SET_STATUS(SET_HANDFLOW, Current, STATUS_INVALID_PARAMETER);
    Current = Flow;
    Current.XonLimit = -1;
    SET_STATUS(SET_HANDFLOW, Current, STATUS_INVALID_PARAMETER);
    Current = Flow;
    Current.FlowReplace = SERIAL_FLOW_INVALID;
    SET_STATUS(SET_HANDFLOW, Current, STATUS_INVALID_PARAMETER);
    GET(GET_HANDFLOW, Current);
    ok(RtlCompareMemory(&Current, &Flow, sizeof(Flow)) == sizeof(Flow), "handshake changed\n");
    Reported = Chars;
    Reported.XoffChar = Reported.XonChar;
    SET(SET_CHARS, Reported);
    SET(SET_CHARS, Chars);
    GET(GET_CHARS, Reported);
    ok(RtlCompareMemory(&Chars, &Reported, sizeof(Chars)) == sizeof(Chars), "chars changed\n");
    Byte = Chars.XonChar;
    SET_STATUS(LSRMST_INSERT, Byte, STATUS_INVALID_PARAMETER);
    Byte = 0x7d;
    SET(LSRMST_INSERT, Byte);
    Chars.XoffChar = Byte;
    SET_STATUS(SET_CHARS, Chars, STATUS_INVALID_PARAMETER);
    Byte = 0;
    SET(LSRMST_INSERT, Byte);
    Mask = 0;
    SET(SET_WAIT_MASK, Mask);
    Control(Port, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, &Value, sizeof(Value), STATUS_INVALID_PARAMETER, 0, __LINE__);
    Mask = SERIAL_EV_RXFLAG | SERIAL_EV_TXEMPTY;
    SET(SET_WAIT_MASK, Mask);
    Mask = MAXULONG;
    SET_STATUS(SET_WAIT_MASK, Mask, STATUS_INVALID_PARAMETER);
    GET(GET_WAIT_MASK, Value);
    ok_eq_ulong(Value, SERIAL_EV_RXFLAG | SERIAL_EV_TXEMPTY);
    Value = 0;
    SET_STATUS(PURGE, Value, STATUS_INVALID_PARAMETER);
    Value = 16;
    SET_STATUS(PURGE, Value, STATUS_INVALID_PARAMETER);
    Counter.Counter = -1;
    SET_STATUS(XOFF_COUNTER, Counter, STATUS_INVALID_PARAMETER);
    SIMPLE(SET_DTR);
    SIMPLE(SET_RTS);
    GET(GET_DTRRTS, Value);
    ok_eq_ulong(Value, SERIAL_DTR_STATE | SERIAL_RTS_STATE);
    SIMPLE(CLR_DTR);
    SIMPLE(CLR_RTS);
    GET(GET_DTRRTS, Value);
    ok_eq_ulong(Value, 0);
    GET(GET_MODEM_CONTROL, Value);
    ok_eq_ulong(Value, SERIAL_IOC_MCR_OUT2);
    SIMPLE(SET_BREAK_ON);
    SIMPLE(SET_BREAK_OFF);
    SIMPLE(SET_XOFF);
    GET(GET_COMMSTATUS, Comm);
    ok_eq_ulong(Comm.HoldReasons, SERIAL_TX_WAITING_FOR_XON);
    SIMPLE(SET_XON);
    GET(GET_COMMSTATUS, Comm);
    ok_eq_ulong(Comm.HoldReasons, 0);
    SET(SET_QUEUE_SIZE, Sizes);
    Sizes.InSize = 8192;
    Sizes.OutSize = 4096;
    SET(SET_QUEUE_SIZE, Sizes);
    Sizes.InSize = 16;
    SET(SET_QUEUE_SIZE, Sizes);
    GET(GET_PROPERTIES, Prop);
    ok_eq_ulong(Prop.CurrentRxQueue, 8192);
    ok_eq_ulong(Prop.CurrentTxQueue, 0);
}

static VOID
CheckAsync(HANDLE Port)
{
    HANDLE Event, Signal, Sent;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Read = {0}, Wait = {0}, Write = {0}, Io;
    NTSTATUS Status;
    ULONG Flags = 0, Mask = SERIAL_EV_RXCHAR;
    SERIAL_TIMEOUTS Timeouts = {0};
    SERIAL_CHARS Chars = {0, 0, 0, 0, 17, 19};
    SERIAL_HANDFLOW Flow = {0};
    SERIAL_LINE_CONTROL Line = {STOP_BIT_1, NO_PARITY, 8};
    SERIALPERF_STATS Stats = {0};
    LARGE_INTEGER Offset = {0};
    UCHAR Data[] = {0, 0x7f, 0xff, 0x13, 0x11, 0x40};
    UCHAR Buffer[sizeof(Data)] = {0};
    ULONG Mcr = SERIAL_IOC_MCR_OUT2 | SERIAL_IOC_MCR_RTS | SERIAL_IOC_MCR_DTR;
    ULONG Purge = SERIAL_PURGE_TXCLEAR | SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXABORT | SERIAL_PURGE_RXABORT;
    ULONG Fcr = SERIAL_IOC_FCR_FIFO_ENABLE | SERIAL_IOC_FCR_RCVR_RESET | SERIAL_IOC_FCR_XMIT_RESET;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ZwCreateEvent(&Signal, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Event);
        return;
    }
    Status = ZwCreateEvent(&Sent, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Signal);
        ZwClose(Event);
        return;
    }
    SET(SET_TIMEOUTS, Timeouts);
    SET(SET_LINE_CONTROL, Line);
    SET(SET_HANDFLOW, Flow);
    SET(SET_CHARS, Chars);
    SET(SET_FIFO_CONTROL, Fcr);
    Mcr |= SERIAL_IOC_MCR_LOOP;
    SET(SET_MODEM_CONTROL, Mcr);
    GET(GET_MODEM_CONTROL, Flags);
    ok_eq_ulong(Flags, 0);
    Mcr &= ~SERIAL_IOC_MCR_LOOP;
    SET(SET_MODEM_CONTROL, Mcr);
    GET(GET_MODEM_CONTROL, Flags);
    ok_eq_ulong(Flags, 0);
    GET(GET_MODEMSTATUS, Flags);
    ok_eq_ulong(Flags, SERIAL_CTS_STATE | SERIAL_DSR_STATE | SERIAL_DCD_STATE);
    Flags = 0;
    SET(PURGE, Purge);
    SET(SET_WAIT_MASK, Mask);
    Status = ZwDeviceIoControlFile(Port, Signal, NULL, NULL, &Wait, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, &Flags, sizeof(Flags));
    ok_eq_hex(Status, STATUS_PENDING);
    if (Status == STATUS_PENDING)
    {
        SET(SET_WAIT_MASK, Mask);
        ZwWaitForSingleObject(Signal, FALSE, NULL);
        ok(Wait.Status == STATUS_SUCCESS && Wait.Information == sizeof(Flags) && !Flags,
           "mask change %lx %Iu %lx\n", Wait.Status, Wait.Information, Flags);
    }
    Status = ZwReadFile(Port, Event, NULL, NULL, &Read, Buffer, sizeof(Buffer), &Offset, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    if (Status == STATUS_PENDING)
    {
        Status = ZwCancelIoFile(Port, &Io);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwWaitForSingleObject(Event, FALSE, NULL);
        ok_eq_hex(Read.Status, STATUS_CANCELLED);
    }
    SIMPLE(SET_XOFF);
    Status = ZwWriteFile(Port, Event, NULL, NULL, &Write, Data, sizeof(Data), &Offset, NULL);
    ok_eq_hex(Status, STATUS_PENDING);
    SET(PURGE, Purge);
    if (Status == STATUS_PENDING)
    {
        ZwWaitForSingleObject(Event, FALSE, NULL);
        ok_eq_hex(Write.Status, STATUS_CANCELLED);
    }
    SIMPLE(SET_XON);
    SIMPLE(CLEAR_STATS);
    Status = ZwDeviceIoControlFile(Port, Signal, NULL, NULL, &Wait, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, &Flags, sizeof(Flags));
    ok_eq_hex(Status, STATUS_PENDING);
    if (Status == STATUS_PENDING)
    {
        NTSTATUS Started = ZwReadFile(Port, Event, NULL, NULL, &Read, Buffer, sizeof(Buffer), &Offset, NULL);

        ok_eq_hex(Started, STATUS_PENDING);
        Status = ZwWriteFile(Port, Sent, NULL, NULL, &Write, Data, sizeof(Data), &Offset, NULL);
        if (Status == STATUS_PENDING)
        {
            ZwWaitForSingleObject(Sent, FALSE, NULL);
            Status = Write.Status;
        }
        ok(Status == STATUS_SUCCESS && Write.Information == sizeof(Data), "write %lx %Iu\n", Status, Write.Information);
        if (!NT_SUCCESS(Status))
            ZwCancelIoFile(Port, &Io);
        ZwWaitForSingleObject(Signal, FALSE, NULL);
        ok(Wait.Status == STATUS_SUCCESS && Wait.Information == sizeof(Flags) && Flags == Mask,
           "RXCHAR %lx %Iu %lx\n", Wait.Status, Wait.Information, Flags);
        if (Started == STATUS_PENDING)
        {
            ZwWaitForSingleObject(Event, FALSE, NULL);
            ok(Read.Status == STATUS_SUCCESS && Read.Information == sizeof(Data) &&
               RtlCompareMemory(Data, Buffer, sizeof(Data)) == sizeof(Data),
               "loopback %lx bytes %Iu\n", Read.Status, Read.Information);
        }
    }
    GET(GET_STATS, Stats);
    ok(Stats.ReceivedCount == sizeof(Data) && Stats.TransmittedCount == sizeof(Data),
       "rx %lu tx %lu\n", Stats.ReceivedCount, Stats.TransmittedCount);
    SET(IMMEDIATE_CHAR, Data[1]);
    ZwClose(Sent);
    ZwClose(Signal);
    ZwClose(Event);
}

START_TEST(IoSerialControl)
{
    WCHAR Path[128] = {0};
    HANDLE Port, Other;
    NTSTATUS Status;

    if (skip(KmtIsVirtualMachine, "Needs a virtual UART\n"))
        return;
    if (skip(FixturePort(Path, sizeof(Path) - sizeof(WCHAR)), "Needs a single echo UART at 2F8 or IoSerialResources.asl UM01\n"))
        return;
    Status = OpenPort(&Port, Path, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = OpenPort(&Other, Path, TRUE);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    if (NT_SUCCESS(Status))
        ZwClose(Other);
    CheckInternal(Port);
    CheckSizes(Port);
    CheckValues(Port);
    ZwClose(Port);
    Status = OpenPort(&Port, Path, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckAsync(Port);
        ZwClose(Port);
    }
}
