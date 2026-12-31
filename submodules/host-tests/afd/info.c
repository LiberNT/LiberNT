/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket driver: what a program asks and sets on a socket, with the complete driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#include <tdiinfo.h>
#include <sys/mman.h>

#define PAGE 0x1000

/* The length of a request on Windows */
#define INFO_LENGTH 16

/* The transport's answers to what socket.c leaves open: addresses and options */
static DRIVER_OBJECT AnswerDriver;
static PDEVICE_OBJECT AnswerDevice;
static PFILE_OBJECT RefusingFile;
static UCHAR Address[64];
static ULONG AddressLength, Questions;
static NTSTATUS OptionStatus;
static struct { PFILE_OBJECT File; ULONG Id, Type, Value; } Options[4];
static ULONG OptionCount;
static PIRP Question;

/* A page of the system, which only a caller that is not probed may write */
static PUCHAR SystemPage;

VOID NTAPI
ProbeForWrite(PVOID Target, SIZE_T Length, ULONG Alignment)
{
    if ((PUCHAR)Target >= SystemPage && (PUCHAR)Target < SystemPage + PAGE)
        ExRaiseAccessViolation();
}

PIRP NTAPI
__real_IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                                     BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io);

PIRP NTAPI
__wrap_IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                                     BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io)
{
    PIO_STACK_LOCATION Stack;

    if (Device != AnswerDevice)
        return __real_IoBuildDeviceIoControlRequest(Code, Device, Input, InputLength, Output, OutputLength, Internal, Event, Io);
    if (Question)
        IoFreeIrp(Question);
    Question = IoAllocateIrp(1, FALSE);
    Question->UserIosb = Io;
    Question->AssociatedIrp.SystemBuffer = Input;
    Stack = IoGetNextIrpStackLocation(Question);
    Stack->MajorFunction = Internal ? IRP_MJ_INTERNAL_DEVICE_CONTROL : IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    return Question;
}

static NTSTATUS
Complete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI
Answer(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTCP_REQUEST_SET_INFORMATION_EX Option;
    PMDL Mdl = Irp->MdlAddress;
    NTSTATUS Status;

    if (Irp != Question)
        return TransportDevice->DriverObject->MajorFunction[Stack->MajorFunction](TransportDevice, Irp);

    if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        Option = Irp->AssociatedIrp.SystemBuffer;
        HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_TCP_SET_INFORMATION_EX && Option->BufferSize == sizeof(ULONG));
        HOST_CHECK(OptionCount < RTL_NUMBER_OF(Options));
        Options[OptionCount].File = Stack->FileObject;
        Options[OptionCount].Id = Option->ID.toi_id;
        Options[OptionCount].Type = Option->ID.toi_type;
        Options[OptionCount++].Value = *(PULONG)Option->Buffer;
        return Complete(Irp, OptionStatus);
    }

    if (Stack->MinorFunction != TDI_QUERY_INFORMATION)
        return Complete(Irp, STATUS_NOT_SUPPORTED);
    HOST_CHECK(((PTDI_REQUEST_KERNEL_QUERY_INFORMATION)&Stack->Parameters)->QueryType == TDI_QUERY_ADDRESS_INFO);
    HOST_CHECK(Mdl && (Mdl->MdlFlags & MDL_PAGES_LOCKED));
    Questions++;
    Status = Stack->FileObject == RefusingFile ? STATUS_INVALID_CONNECTION : STATUS_SUCCESS;
    if (Status == STATUS_SUCCESS)
        RtlCopyMemory(MmGetMdlVirtualAddress(Mdl), Address, min(AddressLength, MmGetMdlByteCount(Mdl)));
    Irp->MdlAddress = NULL;
    MmUnlockPages(Mdl);
    IoFreeMdl(Mdl);
    return Complete(Irp, Status);
}

/* One request of a program with buffers of its own */
static NTSTATUS
Ask(PTEST_SOCKET Socket, UCHAR Major, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG_PTR Information)
{
    IO_STATUS_BLOCK Io = { { STATUS_PENDING }, 0x7777 };
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status;

    Irp->RequestorMode = Major == IRP_MJ_INTERNAL_DEVICE_CONTROL ? KernelMode : CallerMode;
    Irp->UserIosb = &Io;
    Irp->UserBuffer = Output;
    Stack->MajorFunction = Major;
    Stack->FileObject = &Socket->File;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    if (Major == IRP_MJ_INTERNAL_DEVICE_CONTROL)
        Irp->AssociatedIrp.SystemBuffer = Input;
    else
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    Status = IoCallDriver(Afd, Irp);
    HOST_CHECK(Status != STATUS_PENDING && Io.Status == Status && !Irp->MdlAddress);
    HOST_CHECK(!Socket->Fcb || Socket->Fcb->Mutex.Header.SignalState == 1);
    IoFreeIrp(Irp);
    if (Information)
        *Information = Io.Information;
    return Status;
}

static NTSTATUS
Set(PTEST_SOCKET Socket, ULONG Class, ULONG Value)
{
    AFD_INFO Info = { Class };
    ULONG_PTR Information;
    NTSTATUS Status;

    Info.Information.Ulong = Value;
    Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, &Info, INFO_LENGTH, NULL, 0, &Information);
    HOST_CHECK(Information == 0);
    return Status;
}

static NTSTATUS
Query(PTEST_SOCKET Socket, ULONG Class, PLARGE_INTEGER Value)
{
    AFD_INFO Info = { Class };
    ULONG_PTR Information;
    NTSTATUS Status;

    Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Info, INFO_LENGTH, &Info, INFO_LENGTH, &Information);
    HOST_CHECK(NT_SUCCESS(Status) || Information == 0);
    HOST_CHECK(Info.InformationClass == Class);
    *Value = Info.Information.LargeInteger;
    return Status;
}

static ULONG
Told(PTEST_SOCKET Socket, ULONG Class)
{
    LARGE_INTEGER Value;

    HOST_CHECK(Query(Socket, Class, &Value) == STATUS_SUCCESS);
    return Value.LowPart;
}

static const ULONG Sizes[] = { 0, 1, 8192, 65534, 65535, 65536, 65537, 1048576, 1048577, 16 * 1048576, 0x7fffffff, 0xffffffff };

/* A size that is set without a connection is dropped, a connection tells the one it was given */
static VOID
SendWindow(VOID)
{
    PTEST_SOCKET Unconnected = NewSocket(0), Connected = ConnectedSocket(0), Datagram = DatagramSocket();
    PTEST_SOCKET Others[16];
    ULONG Index;

    HOST_CHECK(Told(Unconnected, AFD_INFO_SEND_WINDOW_SIZE) == 65536 && Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 65536);
    HOST_CHECK(Told(Datagram, AFD_INFO_SEND_WINDOW_SIZE) == 65536);
    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        HOST_CHECK(Set(Unconnected, AFD_INFO_SEND_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Told(Unconnected, AFD_INFO_SEND_WINDOW_SIZE) == 65536, "without a connection, %u is told as %u", Sizes[Index],
                       Told(Unconnected, AFD_INFO_SEND_WINDOW_SIZE));
        HOST_CHECK(Set(Datagram, AFD_INFO_SEND_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Told(Datagram, AFD_INFO_SEND_WINDOW_SIZE) == 65536, "of datagrams, %u is told as %u", Sizes[Index],
                       Told(Datagram, AFD_INFO_SEND_WINDOW_SIZE));
        HOST_CHECK(Set(Connected, AFD_INFO_SEND_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == Sizes[Index], "with a connection, %u is told as %u", Sizes[Index],
                       Told(Connected, AFD_INFO_SEND_WINDOW_SIZE));
        HOST_CHECK(SendByte(Connected) == STATUS_SUCCESS);
    }
    HOST_CHECK(Unconnected->Fcb->Send.Size == 65536 && Connected->Fcb->Send.Size == 1048576);
    HOST_CHECK(Datagram->Fcb->Send.Size == 65534);
    HOST_CHECK(Connected->SentLength == RTL_NUMBER_OF(Sizes));

    /* The connection keeps it when this side has ended, and when the peer has broken it */
    HOST_CHECK(Set(Connected, AFD_INFO_SEND_WINDOW_SIZE, 4097) == STATUS_SUCCESS);
    HOST_CHECK(Disconnect(Connected, AFD_DISCONNECT_SEND) == STATUS_SUCCESS && Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 4097);
    HOST_CHECK(Set(Connected, AFD_INFO_SEND_WINDOW_SIZE, 4098) == STATUS_SUCCESS && Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 4098);
    End(Connected, STATUS_CONNECTION_RESET);
    HOST_CHECK(Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 4098);
    HOST_CHECK(Set(Connected, AFD_INFO_SEND_WINDOW_SIZE, 4099) == STATUS_SUCCESS && Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 4099);
    CloseSocket(Unconnected);
    CloseSocket(Connected);
    CloseSocket(Datagram);

    /* A window that finds no memory changes nothing. The others have taken all that stays resident, so it asks once */
    for (Index = 0; Index < RTL_NUMBER_OF(Others); Index++)
    {
        Others[Index] = ConnectedSocket(0);
        HOST_CHECK(Set(Others[Index], AFD_INFO_SEND_WINDOW_SIZE, 1048576) == STATUS_SUCCESS);
    }
    Connected = ConnectedSocket(0);
    HostPoolFailAfter = 1; /* The request packet is the first */
    HOST_CHECK(Set(Connected, AFD_INFO_SEND_WINDOW_SIZE, 5000) == STATUS_NO_MEMORY);
    HostPoolFailAfter = -1;
    HOST_CHECK(Told(Connected, AFD_INFO_SEND_WINDOW_SIZE) == 65536 && Connected->Fcb->Send.Size == 65536);
    CloseSocket(Connected);
    for (Index = 0; Index < RTL_NUMBER_OF(Others); Index++)
        CloseSocket(Others[Index]);
}

static VOID
ReceiveWindow(VOID)
{
    static const NTSTATUS Without[] = { STATUS_INVALID_PARAMETER, STATUS_INVALID_DEVICE_REQUEST, STATUS_NOT_IMPLEMENTED, STATUS_NOT_SUPPORTED };
    PTEST_SOCKET Unconnected = NewSocket(0), Connected = ConnectedSocket(0), Datagram = DatagramSocket();
    UNICODE_STRING Name = Datagram->Fcb->TdiDeviceName;
    CHAR Data[8];
    ULONG Index, Used;

    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        HOST_CHECK(Set(Unconnected, AFD_INFO_RECEIVE_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK(Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK(Set(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE, Sizes[Index]) == STATUS_SUCCESS);
        HOST_CHECK(Told(Unconnected, AFD_INFO_RECEIVE_WINDOW_SIZE) == 65536 && Told(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE) == 65536);
        HOST_CHECK_MSG(Told(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE) == 65536, "of datagrams, %u is told as %u", Sizes[Index],
                       Told(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE));
        HOST_CHECK(Datagram->Fcb->Recv.Size == Sizes[Index]);
        Used = (LONG)Sizes[Index] > 0 ? min(Sizes[Index], AfdReceiveWindowSize) : AfdReceiveWindowSize;
        HOST_CHECK(Unconnected->Fcb->Recv.Size == Used);
    }

    HOST_CHECK(Set(Unconnected, AFD_INFO_RECEIVE_WINDOW_SIZE, 100) == STATUS_SUCCESS);
    HOST_CHECK(Set(Unconnected, AFD_INFO_RECEIVE_WINDOW_SIZE, 0xffffffff) == STATUS_SUCCESS && Unconnected->Fcb->Recv.Size == 100);

    /* The transport writes to the window: the new size waits for it, and then for the program to read what is too much */
    CloseSocket(Connected);
    Connected = ConnectedSocket(8);
    HOST_CHECK(Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, 2) == STATUS_SUCCESS);
    HOST_CHECK(Connected->Fcb->Recv.Size == 8 && Connected->Fcb->PendingReceiveWindowSize == 2);
    HOST_CHECK(Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, 8) == STATUS_SUCCESS && !Connected->Fcb->PendingReceiveWindowSize);
    HOST_CHECK(Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, 2) == STATUS_SUCCESS);
    Arrive(Connected, "abcde", 5);
    HOST_CHECK(Told(Connected, AFD_INFO_RECEIVE_CONTENT_SIZE) == 5);
    HOST_CHECK(Get(Connected, Data, 1, TDI_RECEIVE_NORMAL) == 1 && Data[0] == 'a' && Told(Connected, AFD_INFO_RECEIVE_CONTENT_SIZE) == 4);
    HOST_CHECK(Get(Connected, Data, 3, TDI_RECEIVE_NORMAL) == 3 && !memcmp(Data, "bcd", 3));
    HOST_CHECK(Get(Connected, Data, 8, TDI_RECEIVE_NORMAL) == 1 && Data[0] == 'e');
    Arrive(Connected, "fg", 2);
    HOST_CHECK(Connected->Fcb->Recv.Size == 2 && !Connected->Fcb->PendingReceiveWindowSize);
    HOST_CHECK(Get(Connected, Data, 8, TDI_RECEIVE_NORMAL) == 2 && !memcmp(Data, "fg", 2));

    CloseSocket(Connected);
    Connected = ConnectedSocket(8);
    Arrive(Connected, "abcdef", 6);
    HOST_CHECK(Get(Connected, Data, 1, TDI_RECEIVE_NORMAL) == 1 && Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, 4) == STATUS_SUCCESS);
    Arrive(Connected, "gh", 2);
    HOST_CHECK(Connected->Fcb->Recv.Size == 8 && Told(Connected, AFD_INFO_RECEIVE_CONTENT_SIZE) == 7);
    HOST_CHECK(Get(Connected, Data, 4, TDI_RECEIVE_NORMAL) == 4 && !memcmp(Data, "bcde", 4));
    HOST_CHECK(Get(Connected, Data, 8, TDI_RECEIVE_NORMAL) == 3 && !memcmp(Data, "fgh", 3));
    Arrive(Connected, "ijk", 3);
    HOST_CHECK(Connected->Fcb->Recv.Size == 4 && !Connected->Fcb->PendingReceiveWindowSize);

    /* The peer has ended, so the transport has no more to write */
    End(Connected, STATUS_SUCCESS);
    HOST_CHECK(Get(Connected, Data, 1, TDI_RECEIVE_NORMAL) == 1 && Set(Connected, AFD_INFO_RECEIVE_WINDOW_SIZE, 3) == STATUS_SUCCESS);
    HOST_CHECK(Connected->Fcb->Recv.Size == 3 && Get(Connected, Data, 8, TDI_RECEIVE_NORMAL) == 2 && !memcmp(Data, "jk", 2));
    CloseSocket(Unconnected);
    CloseSocket(Connected);

    /* The transport is told the size of a datagram socket */
    Datagram->Transport.DeviceObject = AnswerDevice;
    RtlInitUnicodeString(&Datagram->Fcb->TdiDeviceName, L"\\DEVICE\\UDP");
    OptionCount = 0;
    HOST_CHECK(Set(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE, 100) == STATUS_SUCCESS);
    HOST_CHECK(OptionCount == 1 && Options[0].File == &Datagram->Transport && Options[0].Type == INFO_TYPE_ADDRESS_OBJECT);
    HOST_CHECK(Options[0].Id == AO_OPTION_UDP_RECEIVE_WINDOW && Options[0].Value == 100);
    RtlInitUnicodeString(&Datagram->Fcb->TdiDeviceName, L"\\Device\\Udp6");
    for (Index = 0; Index < RTL_NUMBER_OF(Without); Index++)
    {
        OptionStatus = Without[Index];
        OptionCount = 0;
        HOST_CHECK(Set(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE, 200 + Index) == STATUS_SUCCESS);
        HOST_CHECK(OptionCount == 1 && Datagram->Fcb->Recv.Size == 200 + Index);
    }
    OptionStatus = STATUS_INSUFFICIENT_RESOURCES;
    OptionCount = 0;
    HOST_CHECK(Set(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE, 300) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(OptionCount == 1 && Datagram->Fcb->Recv.Size == 203);
    OptionStatus = STATUS_SUCCESS;
    RtlInitUnicodeString(&Datagram->Fcb->TdiDeviceName, L"\\Device\\Tcp");
    OptionCount = 0;
    HOST_CHECK(Set(Datagram, AFD_INFO_RECEIVE_WINDOW_SIZE, 400) == STATUS_SUCCESS && OptionCount == 0 && Datagram->Fcb->Recv.Size == 400);
    Datagram->Fcb->TdiDeviceName = Name;
    CloseSocket(Datagram);
}

static VOID
OtherClasses(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    LARGE_INTEGER Value;
    CALL Calls[2];
    ULONG Class;

    HOST_CHECK(Set(Socket, AFD_INFO_BLOCKING_MODE, TRUE) == STATUS_SUCCESS && Socket->Fcb->NonBlocking && !Socket->Fcb->OobInline);
    HOST_CHECK(Set(Socket, AFD_INFO_INLINING_MODE, TRUE) == STATUS_SUCCESS && Socket->Fcb->OobInline);
    HOST_CHECK(Set(Socket, AFD_INFO_BLOCKING_MODE, FALSE) == STATUS_SUCCESS && !Socket->Fcb->NonBlocking && Socket->Fcb->OobInline);
    HOST_CHECK(Set(Socket, AFD_INFO_INLINING_MODE, FALSE) == STATUS_SUCCESS && !Socket->Fcb->OobInline);

    Socket->Fcb->GroupID = 5;
    Socket->Fcb->GroupType = 6;
    HOST_CHECK(Query(Socket, AFD_INFO_GROUP_ID_TYPE, &Value) == STATUS_SUCCESS && Value.LowPart == 5 && Value.HighPart == 6);

    /* One send in the transport, one that waits for room */
    HOST_CHECK(Told(Socket, AFD_INFO_SENDS_IN_PROGRESS) == 0);
    HOST_CHECK(Set(Socket, AFD_INFO_SEND_WINDOW_SIZE, 4) == STATUS_SUCCESS);
    Socket->HoldSends = TRUE;
    Send(&Calls[0], Socket, "1234", 4, 0, 0);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Told(Socket, AFD_INFO_SENDS_IN_PROGRESS) == 1);
    Send(&Calls[1], Socket, "56789", 5, AFD_OVERLAPPED, 0);
    HOST_CHECK(IsWaiting(&Calls[1]) && Told(Socket, AFD_INFO_SENDS_IN_PROGRESS) == 2);
    Socket->HoldSends = FALSE;
    FinishSend(Socket, STATUS_SUCCESS);
    HOST_CHECK(Done(&Calls[1]) == STATUS_SUCCESS && SentIs(Socket, "123456789") && Told(Socket, AFD_INFO_SENDS_IN_PROGRESS) == 0);

    for (Class = 0; Class < 32; Class++)
    {
        if (Class != AFD_INFO_INLINING_MODE && Class != AFD_INFO_BLOCKING_MODE && Class != AFD_INFO_RECEIVE_WINDOW_SIZE &&
            Class != AFD_INFO_SEND_WINDOW_SIZE)
            HOST_CHECK_MSG(Set(Socket, Class, 0) == STATUS_INVALID_PARAMETER, "class %x can be set", Class);
        if (Class != AFD_INFO_SENDS_IN_PROGRESS && Class != AFD_INFO_RECEIVE_WINDOW_SIZE && Class != AFD_INFO_SEND_WINDOW_SIZE &&
            Class != AFD_INFO_GROUP_ID_TYPE && Class != AFD_INFO_RECEIVE_CONTENT_SIZE)
            HOST_CHECK_MSG(Query(Socket, Class, &Value) == STATUS_INVALID_PARAMETER, "class %x can be asked", Class);
    }
    CloseSocket(Socket);
}

/* The answer goes to the output buffer alone, and both buffers must hold a whole request */
static VOID
Buffers(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    const AFD_INFO Window = { AFD_INFO_SEND_WINDOW_SIZE };
    AFD_INFO Input = Window, Output;
    PUCHAR Space, Page;
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Length;

    RtlFillMemory(&Output, sizeof(Output), 0xcc);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, &Output, INFO_LENGTH, &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == INFO_LENGTH && Output.InformationClass == AFD_INFO_SEND_WINDOW_SIZE && Output.Information.Ulong == 65536);
    HOST_CHECK(!memcmp(&Input, &Window, sizeof(Window)));

    Page = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    *(PAFD_INFO)Page = Window;
    mprotect(Page, PAGE, PROT_READ);
    RtlFillMemory(&Output, sizeof(Output), 0xcc);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, Page, INFO_LENGTH, &Output, INFO_LENGTH, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Output.Information.Ulong == 65536);
    Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, Page, INFO_LENGTH, &Information);
    HOST_CHECK(Status == STATUS_ACCESS_VIOLATION && Information == 0);
    munmap(Page, PAGE);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, Page, INFO_LENGTH, &Output, INFO_LENGTH, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, Page, INFO_LENGTH, NULL, 0, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, NOWHERE, INFO_LENGTH, NULL, 0, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, NOWHERE, INFO_LENGTH, NULL) == STATUS_ACCESS_VIOLATION);

    Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, SystemPage, INFO_LENGTH, NULL);
    HOST_CHECK(Status == STATUS_ACCESS_VIOLATION && SystemPage[0] == 0x11);

    Space = malloc(2 * sizeof(AFD_INFO));
    for (Length = 0; Length < 8; Length++)
    {
        RtlCopyMemory(Space + Length, &Window, sizeof(Window));
        Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, Space + Length, INFO_LENGTH, &Output, INFO_LENGTH, NULL);
        HOST_CHECK_MSG(Status == (Length % 4 ? STATUS_DATATYPE_MISALIGNMENT_ERROR : STATUS_SUCCESS), "input at %u: %x", Length, Status);
        Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, Space + Length, INFO_LENGTH, NULL);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "output at %u: %x", Length, Status);
    }
    free(Space);

    /* The socket is gone */
    Socket->File.FsContext = NULL;
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, &Output, INFO_LENGTH, NULL) == STATUS_FILE_CLOSED);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, &Input, INFO_LENGTH, NULL, 0, NULL) == STATUS_FILE_CLOSED);
    Socket->File.FsContext = Socket->Fcb;

    /* Each buffer ends where its memory ends */
    for (Length = 0; Length < INFO_LENGTH; Length++)
    {
        Space = malloc(Length);
        RtlCopyMemory(Space, &Window, Length);
        RtlFillMemory(&Output, sizeof(Output), 0xcc);
        Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, Space, Length, &Output, INFO_LENGTH, &Information);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && Information == 0, "%u bytes of input: %x", Length, Status);
        HOST_CHECK(Output.InformationClass == 0xcccccccc && Output.Information.Ulong == 0xcccccccc);
        Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, Space, Length, NULL, 0, NULL);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "set with %u bytes: %x", Length, Status);
        Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, &Input, INFO_LENGTH, Space, Length, &Information);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && Information == 0, "%u bytes of output: %x", Length, Status);
        HOST_CHECK(!memcmp(Space, &Window, Length));
        free(Space);
    }
    CloseSocket(Socket);
}

static VOID
SetAnswer(USHORT Type, const VOID *Data, USHORT Length)
{
    PTDI_ADDRESS_INFO Info = (PTDI_ADDRESS_INFO)Address;

    RtlZeroMemory(Address, sizeof(Address));
    Info->Address.TAAddressCount = 1;
    Info->Address.Address[0].AddressType = Type;
    Info->Address.Address[0].AddressLength = Length;
    RtlCopyMemory(Info->Address.Address[0].Address, Data, Length);
    AddressLength = FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address) + Length;
}

static NTSTATUS
SocketName(PTEST_SOCKET Socket, PVOID Output, ULONG Length)
{
    ULONG_PTR Information;
    NTSTATUS Status;

    Questions = 0;
    Status = Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_SOCK_NAME, NULL, 0, Output, Length, &Information);
    HOST_CHECK(Information == 0);
    return Status;
}

static VOID
Names(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0), Other = NewSocket(0), Datagram = DatagramSocket();
    const TDI_ADDRESS_IP Here = { 0x1234, 0x0200007f }, Any = { 0x1234, 0 };
    TDI_ADDRESS_IP6 Any6 = { .sin6_port = 0x1234 }, Here6 = Any6;
    PTDI_ADDRESS_INFO Info;
    PTDI_ADDRESS_IP6 Ip6;
    PTDI_ADDRESS_IP Ip;
    UCHAR Output[64], Peer[64];
    ULONG Length, PeerLength;

    Info = (PTDI_ADDRESS_INFO)Output;
    Ip = (PTDI_ADDRESS_IP)Info->Address.Address[0].Address;
    Ip6 = (PTDI_ADDRESS_IP6)Info->Address.Address[0].Address;

    /* A connection answers for itself, the address of the socket only when the connection does not */
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_INVALID_PARAMETER && Questions == 0);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_PEER_NAME, NULL, 0, Output, sizeof(Output), NULL) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    Socket = ConnectedSocket(0);
    Socket->Transport.DeviceObject = Other->Transport.DeviceObject = AnswerDevice;
    SetAnswer(TDI_ADDRESS_TYPE_IP, &Any, sizeof(Any));
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_SUCCESS && Questions == 1);
    HOST_CHECK(!memcmp(Output, Address, AddressLength));
    RefusingFile = &Socket->Transport;
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_INVALID_CONNECTION && Questions == 2);
    Socket->Fcb->AddressFile.Object = &Other->Transport;
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_SUCCESS && Questions == 2);
    RefusingFile = &Other->Transport;
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_SUCCESS && Questions == 1);
    RefusingFile = NULL;
    BadPage = Output;
    HOST_CHECK(SocketName(Socket, Output, sizeof(Output)) == STATUS_ACCESS_VIOLATION && Questions == 0);
    BadPage = NULL;
    HOST_CHECK(Ip->in_addr == 0);
    Socket->Fcb->AddressFile.Object = NULL;

    /* The peer is copied only to a buffer that holds it whole and that the program may write */
    PeerLength = TaLengthOfTransportAddress(Socket->Fcb->RemoteAddress);
    for (Length = 0; Length <= PeerLength + 1; Length++)
    {
        RtlFillMemory(Peer, sizeof(Peer), 0xcc);
        if (Length < PeerLength)
        {
            HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_PEER_NAME, NULL, 0, Peer, Length, NULL) == STATUS_BUFFER_TOO_SMALL);
            HOST_CHECK(Peer[0] == 0xcc);
            continue;
        }
        HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_PEER_NAME, NULL, 0, Peer, Length, NULL) == STATUS_SUCCESS);
        HOST_CHECK(!memcmp(Peer, Socket->Fcb->RemoteAddress, PeerLength) && Peer[PeerLength] == 0xcc);
    }
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_PEER_NAME, NULL, 0, NOWHERE, PeerLength, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Ask(Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_PEER_NAME, NULL, 0, SystemPage, PeerLength, NULL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK_MSG(SystemPage[0] == 0x11, "a program has written to the system");

    /* A datagram socket that is bound to any address tells the one its datagrams to the peer leave from */
    Datagram->Transport.DeviceObject = AnswerDevice;
    Datagram->Fcb->ConnectedSourceAddress = 0x0300007f;
    HOST_CHECK(SocketName(Datagram, Output, sizeof(Output)) == STATUS_SUCCESS && Ip->in_addr == 0);
    Datagram->Fcb->RemoteAddress = TaBuildNullTransportAddress(TDI_ADDRESS_TYPE_IP);
    HOST_CHECK(SocketName(Datagram, Output, sizeof(Output)) == STATUS_SUCCESS && Ip->in_addr == 0x0300007f && Ip->sin_port == 0x1234);
    RtlFillMemory(Output, sizeof(Output), 0xcc);
    HOST_CHECK(SocketName(Datagram, Output, AddressLength - 1) == STATUS_SUCCESS && Ip->in_addr == 0);
    SetAnswer(TDI_ADDRESS_TYPE_IP, &Here, sizeof(Here));
    HOST_CHECK(SocketName(Datagram, Output, AddressLength) == STATUS_SUCCESS && Ip->in_addr == 0x0200007f);
    SetAnswer(TDI_ADDRESS_TYPE_IP, &Any, sizeof(Any));
    ((PTDI_ADDRESS_INFO)Address)->Address.TAAddressCount = 0;
    HOST_CHECK(SocketName(Datagram, Output, sizeof(Output)) == STATUS_SUCCESS && Ip->in_addr == 0);
    SetAnswer(TDI_ADDRESS_TYPE_IP, &Any, sizeof(Any));
    ((PTDI_ADDRESS_INFO)Address)->Address.Address[0].AddressLength = sizeof(Any) - 1;
    HOST_CHECK(SocketName(Datagram, Output, sizeof(Output)) == STATUS_SUCCESS && Ip->in_addr == 0);
    SetAnswer(TDI_ADDRESS_TYPE_IP, &Any, sizeof(Any));
    Datagram->Fcb->ConnectedSourceAddress = 0;
    HOST_CHECK(SocketName(Datagram, Output, sizeof(Output)) == STATUS_SUCCESS && Ip->in_addr == 0);

    Datagram->Fcb->ConnectedSource6[7] = 0x0100;
    Datagram->Fcb->ConnectedSourceScope = 9;
    SetAnswer(TDI_ADDRESS_TYPE_IP6, &Any6, sizeof(Any6));
    HOST_CHECK(SocketName(Datagram, Output, AddressLength) == STATUS_SUCCESS && Ip6->sin6_addr[7] == 0x0100 && Ip6->sin6_scope_id == 9);
    HOST_CHECK(Ip6->sin6_port == 0x1234);
    RtlFillMemory(Output, sizeof(Output), 0xcc);
    HOST_CHECK(SocketName(Datagram, Output, AddressLength - 1) == STATUS_SUCCESS && Ip6->sin6_addr[7] == 0);
    Here6.sin6_addr[6] = 1;
    SetAnswer(TDI_ADDRESS_TYPE_IP6, &Here6, sizeof(Here6));
    HOST_CHECK(SocketName(Datagram, Output, AddressLength) == STATUS_SUCCESS && Ip6->sin6_addr[7] == 0 && Ip6->sin6_scope_id == 0);

    CloseSocket(Datagram);
    CloseSocket(Socket);
    CloseSocket(Other);
}

static VOID
Marking(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0), Other = NewSocket(0);
    ULONG Dscp = QOS_MARK_DSCP_LAST, Index;
    static const ULONG Bad[] = { QOS_MARK_DSCP_LAST + 1, QOS_MARK_UNMARKED - 1 };

    Socket->Transport.DeviceObject = Other->Transport.DeviceObject = AnswerDevice;
    Socket->Fcb->AddressFile.Object = &Other->Transport;
    OptionCount = 0;
    HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_SET_QOS_DSCP, &Dscp, sizeof(Dscp), NULL, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(OptionCount == 2 && Options[0].File == &Other->Transport && Options[1].File == &Socket->Transport);
    HOST_CHECK(Options[0].Id == AO_OPTION_QOS_DSCP && Options[0].Type == INFO_TYPE_ADDRESS_OBJECT && Options[0].Value == Dscp);
    HOST_CHECK(Options[1].Id == TCP_SOCKET_QOS_DSCP && Options[1].Type == INFO_TYPE_CONNECTION && Options[1].Value == Dscp);
    for (Index = 0; Index < RTL_NUMBER_OF(Bad); Index++)
    {
        Dscp = Bad[Index];
        HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_SET_QOS_DSCP, &Dscp, sizeof(Dscp), NULL, 0, NULL) ==
                   STATUS_INVALID_PARAMETER);
    }
    Dscp = QOS_MARK_UNMARKED;
    HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_SET_QOS_DSCP, &Dscp, sizeof(Dscp) - 1, NULL, 0, NULL) ==
               STATUS_INVALID_PARAMETER);
    HOST_CHECK(OptionCount == 2 && Socket->Fcb->QosDscp == QOS_MARK_DSCP_LAST);
    OptionStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_SET_QOS_DSCP, &Dscp, sizeof(Dscp), NULL, 0, NULL) == STATUS_ACCESS_DENIED);
    HOST_CHECK(OptionCount == 3 && Options[2].Value == QOS_MARK_UNMARKED && Socket->Fcb->QosDscp == QOS_MARK_UNMARKED);
    OptionStatus = STATUS_SUCCESS;
    Socket->File.FsContext = NULL;
    HOST_CHECK(Ask(Socket, IRP_MJ_INTERNAL_DEVICE_CONTROL, IOCTL_AFD_SET_QOS_DSCP, &Dscp, sizeof(Dscp), NULL, 0, NULL) == STATUS_INVALID_PARAMETER);
    Socket->File.FsContext = Socket->Fcb;
    Socket->Fcb->AddressFile.Object = NULL;
    CloseSocket(Socket);
    CloseSocket(Other);
}

int
main(void)
{
    ULONG Before, Index;

    StartDriver();
    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        AnswerDriver.MajorFunction[Index] = Answer;
    if (!NT_SUCCESS(IoCreateDevice(&AnswerDriver, 0, NULL, FILE_DEVICE_NETWORK, 0, FALSE, &AnswerDevice)))
        HostFail("no device");
    SystemPage = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    RtlFillMemory(SystemPage, PAGE, 0x11);

    Before = HostPoolAllocations - HostPoolFrees;
    SendWindow();
    ReceiveWindow();
    OtherClasses();
    Names();
    Marking();
    Buffers();
    if (Question)
        IoFreeIrp(Question);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "%d blocks are left", (int)(HostPoolAllocations - HostPoolFrees - Before));
    return HOST_CHECK_DONE();
}
