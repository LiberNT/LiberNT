/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Instance ownership, broker requests and Linux standard stream relay
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lxcore.h"
#include "../include/lxinterop.h"
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <debug.h>

typedef struct _LX_ENDPOINT LX_ENDPOINT;
typedef struct _LX_RELAY
{
    LX_ENDPOINT *Server;
    KEVENT Changed;
    LX_PACKET *Packet;
    ULONG Length, Result;
    ULONG64 Id;
    PKEVENT Cancel;
    LX_ENDPOINT *Streams[3];
    PLX_FILE Files[3];
    LX_POLL_ENTRY Poll[3];
    UCHAR Buffer[LX_PAGE_SIZE];
} LX_RELAY;

struct _LX_ENDPOINT
{
    PFILE_OBJECT File;
    PEPROCESS Process;
    PLX_INSTANCE Instance;
    PKEVENT Ready;
    LX_OWNER Owner;
    LX_BROKER_SESSION Session;
    LIST_ENTRY Link;
    LX_QUEUE Queue;
    LX_RELAY *Slots[LX_SLOTS];
    BOOLEAN Closed;
    LX_RELAY *Relay;
    ULONG Fd;
    KEVENT Done;
    ULONG Requested, Transferred;
    NTSTATUS Status;
    ULONG64 Serial;
    UCHAR Bytes[LX_PAGE_SIZE];
};

extern PDEVICE_OBJECT LxStreamDevice;
static FAST_MUTEX LxBrokerLock;

VOID
LxInteropInit(VOID)
{
    ExInitializeFastMutex(&LxBrokerLock);
}

NTSTATUS
LxStreamLabel(VOID)
{
    SID Label = {SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, {SECURITY_MANDATORY_LOW_RID}};
    ULONG Storage[(sizeof(ACL) + sizeof(SYSTEM_MANDATORY_LABEL_ACE) + sizeof(SID)) / sizeof(ULONG)];
    PACL Acl = (PACL)Storage;
    SECURITY_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(LxStreamDevice != NULL);
    ASSERT(LxStreamDevice->Flags & DO_DEVICE_INITIALIZING);
    Status = RtlCreateAcl(Acl, sizeof(Storage), ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddMandatoryAce(Acl, ACL_REVISION, 0, &Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetSaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);
    if (NT_SUCCESS(Status))
        Status = ObSetSecurityObjectByPointer(LxStreamDevice, LABEL_SECURITY_INFORMATION, &Descriptor);
    return Status;
}

BOOLEAN
LxInteropFile(PFILE_OBJECT File)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(LX_INTEROP_FILE_NAME);
    return File->DeviceObject == LxStreamDevice && RtlEqualUnicodeString(&File->FileName, &Name, TRUE);
}

static BOOLEAN
LxIdentify(LX_OWNER *Owner)
{
    HANDLE Token;
    TOKEN_STATISTICS Stats;
    TOKEN_ELEVATION Elevation;
    ULONG User[(sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE + 3) / 4];
    ULONG Label[(sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE + 3) / 4];
    PSID Sid;
    ULONG Size;
    BOOLEAN Ok;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (PsIsThreadImpersonating(PsGetCurrentThread()) || PsPicoGetProcessContext(PsGetCurrentProcess()) ||
        !NT_SUCCESS(ZwOpenProcessTokenEx(NtCurrentProcess(), TOKEN_QUERY, OBJ_KERNEL_HANDLE, &Token)))
        return FALSE;
    Ok = NT_SUCCESS(ZwQueryInformationToken(Token, TokenStatistics, &Stats, sizeof(Stats), &Size)) &&
         NT_SUCCESS(ZwQueryInformationToken(Token, TokenUser, User, sizeof(User), &Size)) &&
         NT_SUCCESS(ZwQueryInformationToken(Token, TokenSessionId, &Owner->Session, sizeof(ULONG), &Size)) &&
         NT_SUCCESS(ZwQueryInformationToken(Token, TokenIntegrityLevel, Label, sizeof(Label), &Size)) &&
         NT_SUCCESS(ZwQueryInformationToken(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size)) &&
         NT_SUCCESS(ZwQueryInformationToken(Token, TokenHasRestrictions, &Owner->Restricted, sizeof(ULONG), &Size));
    ZwClose(Token);
    if (!Ok)
        return FALSE;
    Sid = ((PTOKEN_MANDATORY_LABEL)Label)->Label.Sid;
    if (!RtlValidSid(Sid) || *RtlSubAuthorityCountSid(Sid) != 1)
        return FALSE;
    Owner->Integrity = *RtlSubAuthoritySid(Sid, 0);
    Owner->Elevated = Elevation.TokenIsElevated != 0;
    Owner->Token = Stats.TokenId;
    Owner->Logon = Stats.AuthenticationId;
    Sid = ((PTOKEN_USER)User)->User.Sid;
    if (!RtlValidSid(Sid) || !NT_SUCCESS(RtlCopySid(sizeof(Owner->Sid), Owner->Sid, Sid)))
        return FALSE;
    Owner->System = RtlEqualSid(Sid, SeExports->SeLocalSystemSid);
    return TRUE;
}

static BOOLEAN
LxSameOwner(LX_OWNER *First, LX_OWNER *Caller, BOOLEAN Broker)
{
    if (!RtlEqualSid(First->Sid, Caller->Sid) || !RtlEqualLuid(&First->Logon, &Caller->Logon) ||
        First->Session != Caller->Session || First->System != Caller->System)
        return FALSE;
    if (!Broker)
        return TRUE;
    return !Caller->System && First->Integrity == Caller->Integrity && First->Elevated == Caller->Elevated &&
           First->Restricted == Caller->Restricted && RtlEqualLuid(&First->Token, &Caller->Token);
}

NTSTATUS
LxInteropOpen(PFILE_OBJECT File)
{
    LX_ENDPOINT *Endpoint;

    if (PsPicoGetProcessContext(PsGetCurrentProcess()))
        return STATUS_ACCESS_DENIED;
    Endpoint = LxAlloc(sizeof(*Endpoint));
    if (!Endpoint)
        return STATUS_INSUFFICIENT_RESOURCES;
    Endpoint->Process = PsGetCurrentProcess();
    ObReferenceObject(Endpoint->Process);
    Endpoint->File = File;
    KeInitializeEvent(&Endpoint->Done, NotificationEvent, FALSE);
    File->FsContext2 = Endpoint;
    return STATUS_SUCCESS;
}

static NTSTATUS
LxEndpointHandle(PDEVICE_OBJECT Device, HANDLE Handle, ACCESS_MASK Access, LX_ENDPOINT **Result)
{
    PFILE_OBJECT File;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Handle, Access, *IoFileObjectType, UserMode, (PVOID *)&File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (File->DeviceObject != Device || !LxInteropFile(File) || !File->FsContext2 ||
        ((LX_ENDPOINT *)File->FsContext2)->Process != PsGetCurrentProcess())
    {
        ObDereferenceObject(File);
        return STATUS_ACCESS_DENIED;
    }
    *Result = File->FsContext2;
    return STATUS_SUCCESS;
}

NTSTATUS
LxInteropBind(PLX_INSTANCE Instance, PLX_CREATE_PROCESS_IN In, BOOLEAN New, LX_BROKER_SESSION *Session)
{
    LX_OWNER Caller = {0};
    LX_ENDPOINT *Server;
    NTSTATUS Status;
    PKEVENT Ready;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Session->Id);
    if (!LxIdentify(&Caller) || (Caller.System && In->Broker))
        return STATUS_ACCESS_DENIED;
    if (New)
    {
        InitializeListHead(&Instance->Brokers);
        Instance->Owner = Caller;
        Instance->InteropFlags = In->InteropFlags;
        if ((In->InteropFlags & LX_ENABLE_INTEROP) && !Caller.System)
        {
            int Registered = LxRegister(&Instance->Format, LX_REGISTRATION, sizeof(LX_REGISTRATION) - 1);
            ASSERT(Registered);
            if (!Registered)
                return STATUS_INVALID_PARAMETER;
        }
        else
            Instance->InteropFlags &= ~LX_ENABLE_INTEROP;
    }
    if (!LxSameOwner(&Instance->Owner, &Caller, FALSE))
        return STATUS_ACCESS_DENIED;
    if (!In->Broker || !(In->InteropFlags & Instance->InteropFlags & LX_ENABLE_INTEROP))
        return STATUS_SUCCESS;
    Status = LxEndpointHandle(LxStreamDevice, In->Broker, FILE_WRITE_DATA, &Server);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(In->Ready, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&Ready, NULL);
    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&LxBrokerLock);
        if (Server->Closed || Server->Instance || Server->Fd || Server->Relay)
            Status = STATUS_INVALID_PARAMETER;
        else if (Instance->LastBrokerId == MAXULONG)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            ASSERT(Server->Process == PsGetCurrentProcess());
            ASSERT(!Server->Queue.Connected);
            Session->Id = ++Instance->LastBrokerId;
            Status = RtlStringCbPrintfA(Session->Name, sizeof(Session->Name), LX_SERVER_ENV, Session->Id);
            ASSERT(NT_SUCCESS(Status));
        }
        if (NT_SUCCESS(Status))
        {
            LxInstanceReference(Instance);
            Server->Instance = Instance;
            Server->Owner = Caller;
            Server->Session = *Session;
            ASSERT(!Server->Owner.System);
            ASSERT(Server->Session.Id != 0);
            Server->Ready = Ready;
            Server->Queue.Connected = TRUE;
            InsertTailList(&Instance->Brokers, &Server->Link);
            Ready = NULL;
        }
        ExReleaseFastMutex(&LxBrokerLock);
        if (Ready)
            ObDereferenceObject(Ready);
    }
    ObDereferenceObject(Server->File);
    return Status;
}

VOID
LxInteropClose(PFILE_OBJECT File, BOOLEAN Cleanup)
{
    LX_ENDPOINT *Endpoint = File->FsContext2;
    ULONG i;

    if (!Endpoint)
        return;
    ExAcquireFastMutex(&LxBrokerLock);
    Endpoint->Closed = TRUE;
    if (Endpoint->Queue.Connected)
    {
        ASSERT(Endpoint->Instance != NULL);
        ASSERT(Endpoint->Session.Id != 0);
        RemoveEntryList(&Endpoint->Link);
        LxDisconnect(&Endpoint->Queue);
        for (i = 0; i < LX_SLOTS; i++)
        {
            LX_RELAY *Relay = Endpoint->Slots[i];

            if (Relay)
            {
                if (Relay->Cancel)
                    KeSetEvent(Relay->Cancel, IO_NO_INCREMENT, FALSE);
                KeSetEvent(&Relay->Changed, IO_NO_INCREMENT, FALSE);
            }
        }
        KeSetEvent(Endpoint->Ready, IO_NO_INCREMENT, FALSE);
    }
    KeSetEvent(&Endpoint->Done, IO_NO_INCREMENT, FALSE);
    ExReleaseFastMutex(&LxBrokerLock);
    if (!Cleanup)
    {
        ASSERT(!Endpoint->Relay);
        File->FsContext2 = NULL;
        if (Endpoint->Instance)
            LxInstanceDereference(Endpoint->Instance);
        if (Endpoint->Ready)
            ObDereferenceObject(Endpoint->Ready);
        ObDereferenceObject(Endpoint->Process);
        LxFree(Endpoint);
    }
}

static ULONG
LxMapsLocked(PLX_NS Ns, PCHAR Buffer, ULONG Capacity)
{
    PLIST_ENTRY Link;
    ULONG Used = 0;

    ASSERT(Ns->Instance->Lock.Owner == KeGetCurrentThread());
    for (Link = Ns->Mnt.Mounts.Flink; Link != &Ns->Mnt.Mounts; Link = Link->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Link, LX_MOUNT, Link);
        ULONG Target, Source;

        if (Mount->Kind != LxFsNt || (strcmp(Mount->FsType, "drvfs") != 0) ||
            LxMountFindLocked(Ns, Mount->Target, NULL) != Mount)
            continue;
        Target = (ULONG)strlen(Mount->Target) + 1;
        Source = (ULONG)strlen(Mount->Source) + 1;
        if (!LxRange(Capacity, Used, Target + Source))
            return MAXULONG;
        RtlCopyMemory(Buffer + Used, Mount->Target, Target);
        Used += Target;
        RtlCopyMemory(Buffer + Used, Mount->Source, Source);
        Used += Source;
    }
    return Used;
}

NTSTATUS
LxInteropMounts(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    LX_OWNER Caller = {0};
    PLX_INSTANCE Instance;
    UNICODE_STRING Name;
    ULONG Length = Stack->Parameters.DeviceIoControl.InputBufferLength, Used;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;

    if (!Length || Length > MAXUSHORT || (Length & 1) || !LxIdentify(&Caller))
        return STATUS_INVALID_PARAMETER;
    Name.Buffer = Buffer;
    Name.Length = Name.MaximumLength = (USHORT)Length;
    KeWaitForSingleObject(&LxInstanceCreateLock, Executive, KernelMode, FALSE, NULL);
    Instance = LxInstanceFind(&Name);
    KeSetEvent(&LxInstanceCreateLock, IO_NO_INCREMENT, FALSE);
    if (!Instance)
        return STATUS_NOT_FOUND;
    if (!LxSameOwner(&Instance->Owner, &Caller, FALSE))
    {
        LxInstanceDereference(Instance);
        return STATUS_ACCESS_DENIED;
    }
    ExAcquireFastMutex(&Instance->Lock);
    Used = LxMapsLocked(Instance->RootNs[LxNsMnt], Buffer, Stack->Parameters.DeviceIoControl.OutputBufferLength);
    ExReleaseFastMutex(&Instance->Lock);
    LxInstanceDereference(Instance);
    if (Used == MAXULONG)
        return STATUS_BUFFER_TOO_SMALL;
    Irp->IoStatus.Information = Used;
    return STATUS_SUCCESS;
}

static LONG
LxCapturePacket(PLX_THREAD Thread, PLX_EXEC_REQUEST Request, PLX_FILE File, LX_RELAY *Relay)
{
    PLX_INSTANCE Instance = Thread->Process->Instance;
    PLX_NS Ns = Instance->RootNs[LxNsMnt];
    LX_PACKET *Packet;
    PSTR Cwd;
    PCSTR Relative;
    PLX_MOUNT Mount;
    ULONG Used = FIELD_OFFSET(LX_PACKET, Data), Prefix;
    BOOLEAN Resolved;

    if (!Request->ArgCount || !LxPacked(Request->Args, Request->ArgLength, Request->ArgCount) ||
        !LxPacked(Request->Env, Request->EnvLength, Request->EnvCount) ||
        !LxRange(LX_PACKET_LIMIT, Used, Request->ArgLength + Request->EnvLength))
        return -LX_E2BIG;
    if (!LxServerPath(Request->Env, Request->EnvLength, Relay->Server->Session.Name))
        return -LX_ENOTCONN;
    if (!File->Mount || !File->Path || File->Mount->Kind != LxFsNt)
        return -LX_ENOEXEC;
    Packet = Relay->Packet = LxAllocPaged(LX_PACKET_LIMIT);
    if (!Packet)
        return -LX_ENOMEM;
    if (!LxInteropAllowed(Thread, &Cwd))
        return -LX_EPERM;
    if (!Cwd)
        return -LX_ENOMEM;
    Packet->Directory[0] = 0;
    ExAcquireFastMutex(&Instance->Lock);
    /* Like WSL, CreateProcessW reopens the translated name and may see a replacement image. */
    Mount = LxMountFindLocked(Ns, File->Path, &Relative);
    Resolved = Mount == File->Mount && !strcmp(Mount->FsType, "drvfs") &&
               LxDrivePath(Packet->Application, sizeof(Packet->Application), Mount->Source, Relative);
    Mount = LxMountFindLocked(Ns, Cwd, &Relative);
    if (Mount && !strcmp(Mount->FsType, "drvfs") &&
        !LxDrivePath(Packet->Directory, sizeof(Packet->Directory), Mount->Source, Relative))
        Packet->Directory[0] = 0;
    Packet->Maps = LxMapsLocked(Ns, Packet->Data, LX_PACKET_LIMIT - Used - Request->ArgLength - Request->EnvLength);
    ExReleaseFastMutex(&Instance->Lock);
    LxFree(Cwd);
    if (!Resolved)
        return -LX_ENOEXEC;
    if (Packet->Maps == MAXULONG)
        return -LX_E2BIG;
    Prefix = LxArgPrefix(Request->FileName, Request->Args);
    ASSERT(Prefix < Request->ArgLength);
    Packet->Args = Request->ArgLength - Prefix;
    Packet->ArgCount = Request->ArgCount;
    Packet->Env = Request->EnvLength;
    Packet->EnvCount = Request->EnvCount;
    RtlCopyMemory(Packet->Data + Packet->Maps, Request->Args + Prefix, Packet->Args);
    if (Packet->Env)
        RtlCopyMemory(Packet->Data + Packet->Maps + Packet->Args, Request->Env, Packet->Env);
    Relay->Length = Used + Packet->Maps + Packet->Args + Packet->Env;
    return 0;
}

static NTSTATUS
LxTakeRequest(LX_ENDPOINT *Server, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    LX_TAKE *Take = Irp->AssociatedIrp.SystemBuffer;
    LX_ENDPOINT *Streams[3] = {0};
    LX_RELAY *Relay = NULL;
    ULONG i;
    PKEVENT Cancel;
    NTSTATUS Status;

    if (Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Take) ||
        Stack->Parameters.DeviceIoControl.OutputBufferLength < LX_PACKET_LIMIT)
        return STATUS_INVALID_PARAMETER;
    Status = ObReferenceObjectByHandle(Take->Cancel, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&Cancel, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    for (i = 0; i < 3; i++)
    {
        Status = LxEndpointHandle(LxStreamDevice, Take->Streams[i], i ? FILE_WRITE_DATA : FILE_READ_DATA, &Streams[i]);
        if (!NT_SUCCESS(Status))
            break;
    }
    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&LxBrokerLock);
        for (i = 0; i < 3; i++)
        {
            if (Streams[i]->Closed || Streams[i]->Instance || Streams[i]->Fd ||
                Streams[i] == Streams[(i + 1) % 3])
                Status = STATUS_INVALID_PARAMETER;
        }
        if (NT_SUCCESS(Status))
        {
            for (i = 0; i < LX_SLOTS; i++)
            {
                if (Server->Queue.State[i] == LxQueued && Server->Slots[i] &&
                    (!Relay || Server->Slots[i]->Id < Relay->Id))
                    Relay = Server->Slots[i];
            }
            if (Relay && LxAdvance(&Server->Queue, Relay->Id, LxQueued, LxTaken))
            {
                ASSERT(Relay->Length <= LX_PACKET_LIMIT);
                ASSERT(!Relay->Cancel);
                Relay->Cancel = Cancel;
                for (i = 0; i < 3; i++)
                {
                    Streams[i]->Relay = Relay;
                    Streams[i]->Fd = i + 1;
                    Relay->Streams[i] = Streams[i];
                }
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Relay->Packet, Relay->Length);
                Irp->IoStatus.Information = Relay->Length;
            }
            else
                Status = STATUS_NO_MORE_ENTRIES;
        }
        ExReleaseFastMutex(&LxBrokerLock);
    }
    if (!NT_SUCCESS(Status))
    {
        for (i = 0; i < 3; i++)
            if (Streams[i])
                ObDereferenceObject(Streams[i]->File);
        ObDereferenceObject(Cancel);
    }
    return Status;
}

NTSTATUS
LxInteropIoctl(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    LX_ENDPOINT *Server = Stack->FileObject->FsContext2;
    LX_REPLY *Reply = Irp->AssociatedIrp.SystemBuffer;
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    LX_OWNER Caller = {0};
    LX_RELAY *Relay;
    NTSTATUS Status = STATUS_NOT_FOUND;
    BOOLEAN Authorized;

    Irp->IoStatus.Information = 0;
    if (!Server || Server->Process != PsGetCurrentProcess() || !LxIdentify(&Caller))
        return STATUS_ACCESS_DENIED;
    ExAcquireFastMutex(&LxBrokerLock);
    Authorized = Server->Queue.Connected && !Server->Closed && LxSameOwner(&Server->Owner, &Caller, TRUE);
    ExReleaseFastMutex(&LxBrokerLock);
    if (!Authorized)
        return STATUS_ACCESS_DENIED;
    if (Code == IOCTL_LX_TAKE)
        return LxTakeRequest(Server, Irp, Stack);
    if (Code != IOCTL_LX_REPLY || Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Reply) ||
        Reply->Started > 1 || (Reply->Started && Reply->Result > 4095))
        return STATUS_INVALID_PARAMETER;
    ExAcquireFastMutex(&LxBrokerLock);
    Relay = Server->Slots[Reply->Id % LX_SLOTS];
    if (Relay && LxAdvance(&Server->Queue, Reply->Id, Reply->Started ? LxTaken : LxRunning,
                           Reply->Started ? LxRunning : LxFinished))
    {
        ASSERT(Relay->Id == Reply->Id);
        Relay->Result = Reply->Result;
        KeSetEvent(&Relay->Changed, IO_NO_INCREMENT, FALSE);
        Status = STATUS_SUCCESS;
    }
    ExReleaseFastMutex(&LxBrokerLock);
    return Status;
}

VOID
LxInteropCancel(PLX_THREAD Thread)
{
    LX_RELAY *Relay = Thread->Relay;
    LX_ENDPOINT *Server;
    ULONG i, Index;
    int Removed;

    if (!Relay)
        return;
    Thread->Relay = NULL;
    Server = Relay->Server;
    Index = Relay->Id % LX_SLOTS;
    ExAcquireFastMutex(&LxBrokerLock);
    ASSERT(!Server->Slots[Index] || Server->Slots[Index] == Relay);
    Server->Slots[Index] = NULL;
    Removed = LxAdvance(&Server->Queue, Relay->Id, Server->Queue.State[Index], LxFreeSlot);
    ASSERT(Removed);
    UNREFERENCED_PARAMETER(Removed);
    if (Relay->Cancel)
        KeSetEvent(Relay->Cancel, IO_NO_INCREMENT, FALSE);
    for (i = 0; i < 3; i++)
    {
        LX_ENDPOINT *Stream = Relay->Streams[i];
        if (Stream)
        {
            ASSERT(Stream->Relay == Relay);
            Stream->Relay = NULL;
            KeSetEvent(&Stream->Done, IO_NO_INCREMENT, FALSE);
        }
    }
    ExReleaseFastMutex(&LxBrokerLock);
    for (i = 0; i < 3; i++)
    {
        LxPollRemove(&Relay->Poll[i]);
        if (Relay->Files[i])
            LxFileDereference(Relay->Files[i]);
        if (Relay->Streams[i])
            ObDereferenceObject(Relay->Streams[i]->File);
    }
    if (Relay->Cancel)
        ObDereferenceObject(Relay->Cancel);
    ObDereferenceObject(Server->File);
    LxFreePaged(Relay->Packet);
    LxFree(Relay);
}

static LX_ENDPOINT *
LxFindBrokerLocked(PLX_INSTANCE Instance, ULONG Id)
{
    PLIST_ENTRY Link;

    ASSERT(LxBrokerLock.Owner == KeGetCurrentThread());
    if (!Id)
        return NULL;
    for (Link = Instance->Brokers.Flink; Link != &Instance->Brokers; Link = Link->Flink)
    {
        LX_ENDPOINT *Server = CONTAINING_RECORD(Link, LX_ENDPOINT, Link);

        ASSERT(Server->Instance == Instance);
        ASSERT(Server->Queue.Connected);
        ASSERT(!Server->Closed);
        if (Server->Session.Id == Id)
            return Server;
    }
    return NULL;
}

LONG
LxInteropStart(PLX_THREAD Thread, PLX_EXEC_REQUEST Request, PLX_FILE File)
{
    PLX_INSTANCE Instance = Thread->Process->Instance;
    LX_RELAY *Relay;
    LX_ENDPOINT *Server;
    LONG Error;
    NTSTATUS Status;
    ULONG State, Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Thread->Relay);
    ASSERT(Thread->Cred != NULL);
    if (!LxInteropAllowed(Thread, NULL))
        return -LX_EPERM;
    Relay = LxAlloc(sizeof(*Relay));
    if (!Relay)
        return -LX_ENOMEM;
    KeInitializeEvent(&Relay->Changed, NotificationEvent, FALSE);
    ExAcquireFastMutex(&LxBrokerLock);
    Server = LxFindBrokerLocked(Instance, Thread->Cred->BrokerId);
    if (Server)
    {
        Relay->Id = LxReserve(&Server->Queue);
        if (Relay->Id)
        {
            ObReferenceObject(Server->File);
            Relay->Server = Server;
            Thread->Relay = Relay;
        }
    }
    ExReleaseFastMutex(&LxBrokerLock);
    if (!Relay->Id)
    {
        LxFree(Relay);
        return Server ? -LX_EAGAIN : -LX_ENOTCONN;
    }
    Index = Relay->Id % LX_SLOTS;
    Error = LxCapturePacket(Thread, Request, File, Relay);
    if (!Error)
    {
        Relay->Packet->Id = Relay->Id;
        ExAcquireFastMutex(&LxBrokerLock);
        ASSERT(!Server->Slots[Index]);
        if (Server->Queue.State[Index] == LxQueued)
        {
            Server->Slots[Index] = Relay;
            KeSetEvent(Server->Ready, IO_NO_INCREMENT, FALSE);
        }
        else
            Error = -LX_EPIPE;
        ExReleaseFastMutex(&LxBrokerLock);
    }
    if (!Error)
    {
        Status = LxWaitForEvent(&Relay->Changed, NULL);
        ExAcquireFastMutex(&LxBrokerLock);
        State = Server->Queue.State[Index];
        if (State == LxRunning)
            Error = -(LONG)Relay->Result;
        else if (State != LxFinished)
            Error = Status == STATUS_ALERTED ? -LX_EINTR : -LX_EPIPE;
        ExReleaseFastMutex(&LxBrokerLock);
    }
    if (Error)
        LxInteropCancel(Thread);
    return Error;
}

NTSTATUS
LxInteropStream(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    LX_ENDPOINT *Stream = Stack->FileObject->FsContext2;
    BOOLEAN Read = Stack->MajorFunction == IRP_MJ_READ;
    ULONG Length = Read ? Stack->Parameters.Read.Length : Stack->Parameters.Write.Length;
    ULONG Done = 0;
    PUCHAR Buffer = Irp->AssociatedIrp.SystemBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    if (!Stream || PsPicoGetProcessContext(PsGetCurrentProcess()))
        return STATUS_ACCESS_DENIED;
    ExAcquireFastMutex(&LxBrokerLock);
    if (!Stream->Fd || Read != (Stream->Fd == 1) || Stream->Requested)
        Status = STATUS_INVALID_DEVICE_REQUEST;
    while (NT_SUCCESS(Status) && Done < Length)
    {
        if (Stream->Closed || !Stream->Relay)
        {
            Status = STATUS_PIPE_BROKEN;
            break;
        }
        Stream->Requested = min(Length - Done, (ULONG)sizeof(Stream->Bytes));
        Stream->Serial++;
        if (!Read)
            RtlCopyMemory(Stream->Bytes, Buffer + Done, Stream->Requested);
        KeClearEvent(&Stream->Done);
        KeSetEvent(&Stream->Relay->Changed, IO_NO_INCREMENT, FALSE);
        ExReleaseFastMutex(&LxBrokerLock);
        Status = KeWaitForSingleObject(&Stream->Done, UserRequest, UserMode, FALSE, NULL);
        ExAcquireFastMutex(&LxBrokerLock);
        Stream->Requested = 0;
        if (Status != STATUS_SUCCESS || !Stream->Relay || Stream->Closed)
        {
            Status = STATUS_PIPE_BROKEN;
            break;
        }
        Status = Stream->Status;
        if (!NT_SUCCESS(Status) || !Stream->Transferred)
            break;
        ASSERT(Stream->Transferred <= Length - Done);
        if (Read)
            RtlCopyMemory(Buffer, Stream->Bytes, Stream->Transferred);
        Done += Stream->Transferred;
        if (Read)
            break;
    }
    ExReleaseFastMutex(&LxBrokerLock);
    Irp->IoStatus.Information = Done;
    return Done ? STATUS_SUCCESS : Status;
}

static VOID
LxStreamWake(PLX_POLL_ENTRY Entry, ULONG Events)
{
    UNREFERENCED_PARAMETER(Events);
    KeSetEvent(Entry->Context, IO_NO_INCREMENT, FALSE);
}

static VOID
LxPumpStream(LX_RELAY *Relay, ULONG Index, ULONG64 Address)
{
    LX_ENDPOINT *Stream = Relay->Streams[Index];
    PLX_FILE File = Relay->Files[Index];
    PLX_POLL_ENTRY Poll = &Relay->Poll[Index];
    ULONG Mask = Index ? LX_POLLOUT : LX_POLLIN;
    ULONG Count;
    LX_FILE Pipe = {0};
    ULONG64 Serial;
    LONG64 Result = -LX_EBADF;

    ExAcquireFastMutex(&LxBrokerLock);
    Count = Stream->Requested;
    Serial = Stream->Serial;
    if (!Count || Stream->Closed || KeReadStateEvent(&Stream->Done))
    {
        ExReleaseFastMutex(&LxBrokerLock);
        return;
    }
    ASSERT(Count <= sizeof(Stream->Bytes));
    if (Index)
        RtlCopyMemory(Relay->Buffer, Stream->Bytes, Count);
    ExReleaseFastMutex(&LxBrokerLock);
    if (File)
    {
        Poll->Notify = LxStreamWake;
        Poll->Context = &Relay->Changed;
        if (!(LxFilePoll(File, Poll->Head ? NULL : Poll) & (Mask | LX_POLLHUP | LX_POLLERR)))
        {
            if (!File->PollOnly || Poll->Head)
                return;
            Result = LxFileWait(File, Mask, NULL);
            if (!Result)
            {
                KeSetEvent(&Relay->Changed, IO_NO_INCREMENT, FALSE);
                return;
            }
        }
        else
        {
            LxPollRemove(Poll);
            if (LxFileIsPipe(File))
            {
                Pipe.Flags = File->Flags | LX_O_NONBLOCK;
                Pipe.Object = File->Object;
                Pipe.Ops = File->Ops;
                File = &Pipe;
            }
            if (!Index)
            {
                Result = LxFileRead(File, Address, Count, NULL);
                if (Result > 0 && ((ULONG64)Result > Count || LxCopyFromUser(Relay->Buffer, Address, Result)))
                    Result = -LX_EFAULT;
            }
            else if (!LxCopyToUser(Address, Relay->Buffer, Count))
                Result = LxFileWrite(File, Address, Count, NULL);
            if (File == &Pipe && Result == -LX_EAGAIN)
            {
                KeSetEvent(&Relay->Changed, IO_NO_INCREMENT, FALSE);
                return;
            }
        }
    }
    ExAcquireFastMutex(&LxBrokerLock);
    if (Stream->Serial == Serial && Stream->Requested)
    {
        Stream->Status = Result < 0 || Result > Count ? STATUS_PIPE_BROKEN : STATUS_SUCCESS;
        Stream->Transferred = NT_SUCCESS(Stream->Status) ? (ULONG)Result : 0;
        if (!Index && Stream->Transferred)
            RtlCopyMemory(Stream->Bytes, Relay->Buffer, Stream->Transferred);
        KeSetEvent(&Stream->Done, IO_NO_INCREMENT, FALSE);
    }
    ExReleaseFastMutex(&LxBrokerLock);
}

VOID
LxInteropRun(PLX_THREAD Thread)
{
    LX_RELAY *Relay = Thread->Relay;
    PLX_PROCESS Process = Thread->Process;
    LONG64 Address;
    LONG Exit = 127 << 8;
    ULONG i, State;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Relay != NULL);
    Address = LxMmMap(Process, 0, LX_PAGE_SIZE, LX_PROT_READ | LX_PROT_WRITE, LX_MAP_PRIVATE, NULL, 0);
    for (i = 0; i < 3; i++)
        Relay->Files[i] = LxFdGet(Process, i);
    while (Address > 0)
    {
        ExAcquireFastMutex(&LxBrokerLock);
        State = Relay->Server->Queue.State[Relay->Id % LX_SLOTS];
        if (State == LxFinished)
            Exit = (Relay->Result & 255) << 8;
        KeClearEvent(&Relay->Changed);
        ExReleaseFastMutex(&LxBrokerLock);
        if (State != LxRunning)
            break;
        for (i = 0; i < 3; i++)
            LxPumpStream(Relay, i, Address);
        /* TODO: Deliver a Windows console interrupt to console-aware children before job cancellation. */
        if (LxWaitForEvent(&Relay->Changed, NULL) != STATUS_SUCCESS)
        {
            ULONG64 Pending = LxSignalPendingSet(Thread) & ~Thread->SigMask;
            Exit = Pending ? (LONG)RtlFindLeastSignificantBit(Pending) + 1 : LX_SIGKILL;
            break;
        }
    }
    LxInteropCancel(Thread);
    LxProcessExitGroup(Process, Exit);
}
