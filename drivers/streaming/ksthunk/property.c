/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Properties whose request or value holds a pointer or a handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksthunk.h"

typedef union _THUNK_REQUEST32
{
    KSPROPERTY Property;
    KSRTAUDIO_BUFFER_PROPERTY32 Buffer;
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION32 Notified;
    KSRTAUDIO_HWREGISTER_PROPERTY32 Register;
    KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY32 Event;
} THUNK_REQUEST32, *PTHUNK_REQUEST32;

typedef union _THUNK_REQUEST
{
    KSPROPERTY Property;
    KSRTAUDIO_BUFFER_PROPERTY Buffer;
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION Notified;
    KSRTAUDIO_HWREGISTER_PROPERTY Register;
    KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY Event;
} THUNK_REQUEST, *PTHUNK_REQUEST;

typedef union _THUNK_VALUE32
{
    KSRTAUDIO_BUFFER32 Buffer;
    KSRTAUDIO_HWREGISTER32 Register;
    ULONG Handle;
} THUNK_VALUE32, *PTHUNK_VALUE32;

typedef union _THUNK_VALUE
{
    KSRTAUDIO_BUFFER Buffer;
    KSRTAUDIO_HWREGISTER Register;
    HANDLE Handle;
} THUNK_VALUE, *PTHUNK_VALUE;

/* Both layouts together in the memory of the program */
typedef struct _THUNK_SCRATCH
{
    THUNK_REQUEST Request;
    THUNK_VALUE Value;
} THUNK_SCRATCH, *PTHUNK_SCRATCH;

typedef enum _THUNK_KIND
{
    ThunkKindNone,
    ThunkKindBuffer,
    ThunkKindNotifiedBuffer,
    ThunkKindRegister,
    ThunkKindEvent,
    ThunkKindHandle
} THUNK_KIND;

static const struct
{
    ULONG ClientRequest;
    ULONG NativeRequest;
    ULONG ClientValue;
    ULONG NativeValue;
} ThunkSizes[] =
{
    { 0, 0, 0, 0 },
    { sizeof(KSRTAUDIO_BUFFER_PROPERTY32), sizeof(KSRTAUDIO_BUFFER_PROPERTY), sizeof(KSRTAUDIO_BUFFER32), sizeof(KSRTAUDIO_BUFFER) },
    { RTL_SIZEOF_THROUGH_FIELD(KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION32, NotificationCount), sizeof(KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION),
      sizeof(KSRTAUDIO_BUFFER32), sizeof(KSRTAUDIO_BUFFER) },
    { RTL_SIZEOF_THROUGH_FIELD(KSRTAUDIO_HWREGISTER_PROPERTY32, BaseAddress), sizeof(KSRTAUDIO_HWREGISTER_PROPERTY),
      RTL_SIZEOF_THROUGH_FIELD(KSRTAUDIO_HWREGISTER32, Accuracy), sizeof(KSRTAUDIO_HWREGISTER) },
    { RTL_SIZEOF_THROUGH_FIELD(KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY32, NotificationEvent), sizeof(KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY), 0, 0 },
    { sizeof(KSPROPERTY), sizeof(KSPROPERTY), sizeof(ULONG), sizeof(HANDLE) }
};

static
THUNK_KIND
ThunkPropertyKind(
    _In_ const KSPROPERTY *Property)
{
    static const GUID RealTime = { STATICGUIDOF(KSPROPSETID_RtAudio) };
    static const GUID Stream = { STATICGUIDOF(KSPROPSETID_Stream) };

    if ((Property->Flags & (KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET)) == 0)
        return ThunkKindNone;
    if (IsEqualGUID(&Property->Set, &Stream) && (Property->Id == KSPROPERTY_STREAM_ALLOCATOR || Property->Id == KSPROPERTY_STREAM_MASTERCLOCK))
        return ThunkKindHandle;
    if (!IsEqualGUID(&Property->Set, &RealTime))
        return ThunkKindNone;
    switch (Property->Id)
    {
        case KSPROPERTY_RTAUDIO_BUFFER:
            return ThunkKindBuffer;
        case KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION:
            return ThunkKindNotifiedBuffer;
        case KSPROPERTY_RTAUDIO_POSITIONREGISTER:
        case KSPROPERTY_RTAUDIO_CLOCKREGISTER:
            return ThunkKindRegister;
        case KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT:
        case KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT:
            return ThunkKindEvent;
        /* TODO: the properties of video ports and KSPROPSETID_PinMDLCacheClearProp */
        default:
            return ThunkKindNone;
    }
}

static
NTSTATUS
ThunkReadClient(
    _Out_writes_bytes_(Length) PVOID Copy,
    _In_reads_bytes_(Length) const VOID *Client,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead((PVOID)Client, Length, sizeof(UCHAR));
        RtlCopyMemory(Copy, Client, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
ThunkWriteClient(
    _Out_writes_bytes_(Length) PVOID Client,
    _In_reads_bytes_(Length) const VOID *Value,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(Client, Length, sizeof(UCHAR));
        RtlCopyMemory(Client, Value, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
VOID
ThunkWidenRequest(
    _In_ THUNK_KIND Kind,
    _In_ const THUNK_REQUEST32 *Client,
    _Out_ PTHUNK_REQUEST Native)
{
    RtlZeroMemory(Native, sizeof(*Native));
    Native->Property = Client->Property;
    switch (Kind)
    {
        case ThunkKindNotifiedBuffer:
            Native->Notified.NotificationCount = Client->Notified.NotificationCount;
            /* Fall through */
        case ThunkKindBuffer:
            Native->Buffer.BaseAddress = ULongToPtr(Client->Buffer.BaseAddress);
            Native->Buffer.RequestedBufferSize = Client->Buffer.RequestedBufferSize;
            break;
        case ThunkKindRegister:
            Native->Register.BaseAddress = ULongToPtr(Client->Register.BaseAddress);
            break;
        case ThunkKindEvent:
            Native->Event.NotificationEvent = ThunkHandle(Client->Event.NotificationEvent);
            break;
        default:
            break;
    }
}

/* An address that does not fit is of no use to the program */
static
NTSTATUS
ThunkNarrowValue(
    _In_ THUNK_KIND Kind,
    _In_ const THUNK_VALUE *Native,
    _Out_ PTHUNK_VALUE32 Client)
{
    const VOID *Address = NULL;

    RtlZeroMemory(Client, sizeof(*Client));
    switch (Kind)
    {
        case ThunkKindBuffer:
        case ThunkKindNotifiedBuffer:
            Address = Native->Buffer.BufferAddress;
            Client->Buffer.BufferAddress = PtrToUlong(Address);
            Client->Buffer.ActualBufferSize = Native->Buffer.ActualBufferSize;
            Client->Buffer.CallMemoryBarrier = Native->Buffer.CallMemoryBarrier;
            break;
        case ThunkKindRegister:
            Address = Native->Register.Register;
            Client->Register.Register = PtrToUlong(Address);
            Client->Register.Width = Native->Register.Width;
            Client->Register.Numerator = Native->Register.Numerator;
            Client->Register.Denominator = Native->Register.Denominator;
            Client->Register.Accuracy = Native->Register.Accuracy;
            break;
        case ThunkKindHandle:
            Client->Handle = HandleToUlong(Native->Handle);
            break;
        default:
            break;
    }
    return (ULONG_PTR)Address > MAXULONG ? STATUS_NO_MEMORY : STATUS_SUCCESS;
}

NTSTATUS
ThunkProperty(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp,
    _Out_ PBOOLEAN Handled)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG InputLength = IoStack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = IoStack->Parameters.DeviceIoControl.OutputBufferLength, ValueLength;
    PVOID Input = IoStack->Parameters.DeviceIoControl.Type3InputBuffer;
    THUNK_REQUEST32 ClientRequest;
    THUNK_VALUE32 ClientValue;
    PTHUNK_SCRATCH Scratch;
    THUNK_REQUEST Request;
    THUNK_VALUE Value;
    THUNK_KIND Kind;
    NTSTATUS Status;

    PAGED_CODE();
    *Handled = FALSE;
    if (InputLength < sizeof(KSPROPERTY))
        return STATUS_SUCCESS;
    RtlZeroMemory(&ClientRequest, sizeof(ClientRequest));
    Status = ThunkReadClient(&ClientRequest, Input, min(InputLength, sizeof(ClientRequest)));
    if (!NT_SUCCESS(Status))
    {
        *Handled = TRUE;
        return Status;
    }
    Kind = ThunkPropertyKind(&ClientRequest.Property);
    if (Kind == ThunkKindNone)
        return STATUS_SUCCESS;

    *Handled = TRUE;
    Irp->IoStatus.Information = 0;
    if (InputLength < ThunkSizes[Kind].ClientRequest)
        return STATUS_INVALID_BUFFER_SIZE;
    if (OutputLength != 0 && OutputLength < ThunkSizes[Kind].ClientValue)
        return STATUS_BUFFER_TOO_SMALL;
    ValueLength = OutputLength != 0 ? ThunkSizes[Kind].NativeValue : 0;

    ThunkWidenRequest(Kind, &ClientRequest, &Request);
    RtlZeroMemory(&Value, sizeof(Value));
    if (Kind == ThunkKindHandle && (Request.Property.Flags & KSPROPERTY_TYPE_SET) != 0 && OutputLength != 0)
    {
        Status = ThunkReadClient(&ClientValue.Handle, Irp->UserBuffer, sizeof(ClientValue.Handle));
        if (!NT_SUCCESS(Status))
            return Status;
        Value.Handle = ThunkHandle(ClientValue.Handle);
    }
    Status = ThunkAllocate(sizeof(*Scratch), (PVOID *)&Scratch);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ThunkWriteClient(&Scratch->Request, &Request, sizeof(Request));
    if (NT_SUCCESS(Status))
        Status = ThunkWriteClient(&Scratch->Value, &Value, sizeof(Value));
    if (NT_SUCCESS(Status))
        Status = ThunkCallAndWait(Extension, Irp, &Scratch->Request, ThunkSizes[Kind].NativeRequest, ValueLength != 0 ? &Scratch->Value : NULL, ValueLength);

    /* The class driver keeps the value in its own buffer until the I/O manager copies it, which the program could not read */
    if (NT_SUCCESS(Status) && Irp->IoStatus.Information != 0 && ValueLength != 0)
    {
        ASSERT(Irp->IoStatus.Information == ValueLength);
        if ((Irp->Flags & IRP_INPUT_OPERATION) != 0 && Irp->AssociatedIrp.SystemBuffer != NULL)
            RtlCopyMemory(&Value, Irp->AssociatedIrp.SystemBuffer, ValueLength);
        else
            Status = ThunkReadClient(&Value, &Scratch->Value, ValueLength);
        if (NT_SUCCESS(Status))
            Status = ThunkNarrowValue(Kind, &Value, &ClientValue);
        if (NT_SUCCESS(Status))
            Status = ThunkWriteClient(Irp->UserBuffer, &ClientValue, ThunkSizes[Kind].ClientValue);
    }
    if (Irp->IoStatus.Information == ThunkSizes[Kind].NativeValue)
        Irp->IoStatus.Information = ThunkSizes[Kind].ClientValue;
    Irp->Flags &= ~IRP_INPUT_OPERATION;
    ThunkFree(Scratch);
    return Status;
}
