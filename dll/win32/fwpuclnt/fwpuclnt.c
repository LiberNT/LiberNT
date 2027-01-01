/*
 * PROJECT:     LiberNT WFP user-mode client
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform management API
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#include <rpc.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <fwpmu.h>
#include <drivers/wfp/wfpioctl.h>
#include <drivers/wfp/wfprelocate.h>

#define FWP_FACILITY_STATUS 0xC0220000
#define FWP_FACILITY_ERROR  0x80320000

static
DWORD
WfpControl(
    _In_ HANDLE EngineHandle,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(EngineHandle,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &IoStatus,
                                   ControlCode,
                                   Input,
                                   InputLength,
                                   Output,
                                   OutputLength);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(EngineHandle, FALSE, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = IoStatus.Status;
        }
    }

    if (NT_SUCCESS(Status))
    {
        return ERROR_SUCCESS;
    }
    if (((ULONG)Status & 0xFFFF0000) == FWP_FACILITY_STATUS)
    {
        return FWP_FACILITY_ERROR | ((ULONG)Status & 0xFFFF);
    }
    return RtlNtStatusToDosError(Status);
}

static
VOID
WfpEncodeObject(
    _Out_ PWFP_IOCTL_OBJECT Object,
    _In_ const GUID *Key,
    _In_opt_ const GUID *ProviderKey,
    _In_opt_ const GUID *LayerKey,
    _In_ ULONG Flags,
    _In_ USHORT Weight)
{
    ZeroMemory(Object, sizeof(*Object));
    Object->Key = *Key;
    Object->Flags = Flags;
    Object->Weight = Weight;
    if (ProviderKey != NULL)
    {
        Object->HasProvider = TRUE;
        Object->ProviderKey = *ProviderKey;
    }
    if (LayerKey != NULL)
    {
        Object->LayerKey = *LayerKey;
    }
}

void
WINAPI
FwpmFreeMemory0(
    _Inout_ void **p)
{
    if (p != NULL && *p != NULL)
    {
        HeapFree(GetProcessHeap(), 0, *p);
        *p = NULL;
    }
}

DWORD
WINAPI
FwpmEngineOpen0(
    _In_opt_ const wchar_t *serverName,
    _In_ UINT32 authnService,
    _In_opt_ SEC_WINNT_AUTH_IDENTITY_W *authIdentity,
    _In_opt_ const FWPM_SESSION0 *session,
    _Out_ HANDLE *engineHandle)
{
    WFP_IOCTL_OPEN Open;
    HANDLE Handle;
    DWORD Error;

    UNREFERENCED_PARAMETER(authnService);
    UNREFERENCED_PARAMETER(authIdentity);

    if (engineHandle == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    *engineHandle = NULL;
    if (serverName != NULL)
    {
        return RPC_S_CANNOT_SUPPORT;
    }

    Handle = CreateFileW(WFP_ENGINE_WIN32_NAME,
                         GENERIC_READ | GENERIC_WRITE,
                         0,
                         NULL,
                         OPEN_EXISTING,
                         0,
                         NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError();
    }

    Open.Flags = session != NULL ? session->flags : 0;
    Open.TransactionTimeout = session != NULL ? session->txnWaitTimeoutInMSec : 0;
    Error = WfpControl(Handle, IOCTL_WFP_OPEN, &Open, sizeof(Open), NULL, 0);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return Error;
    }

    *engineHandle = Handle;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
FwpmEngineClose0(
    _Inout_ HANDLE engineHandle)
{
    return CloseHandle(engineHandle) ? ERROR_SUCCESS : GetLastError();
}

DWORD
WINAPI
FwpmTransactionBegin0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 flags)
{
    ULONG Flags = flags;

    return WfpControl(engineHandle, IOCTL_WFP_TRANSACTION_BEGIN, &Flags, sizeof(Flags), NULL, 0);
}

DWORD
WINAPI
FwpmTransactionCommit0(
    _In_ HANDLE engineHandle)
{
    return WfpControl(engineHandle, IOCTL_WFP_TRANSACTION_COMMIT, NULL, 0, NULL, 0);
}

DWORD
WINAPI
FwpmTransactionAbort0(
    _In_ HANDLE engineHandle)
{
    return WfpControl(engineHandle, IOCTL_WFP_TRANSACTION_ABORT, NULL, 0, NULL, 0);
}

DWORD
WINAPI
FwpmProviderAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER0 *provider,
    _In_opt_ PSECURITY_DESCRIPTOR sd)
{
    FWPM_PROVIDER0 Input;
    WFP_IOCTL_PROVIDER Header, *Record;
    ULONG Length;
    DWORD Error;

    UNREFERENCED_PARAMETER(sd);

    if (!provider)
        return ERROR_INVALID_PARAMETER;
    Input = *provider;
    if (!Input.displayData.name)
        return FWP_E_NULL_DISPLAY_NAME;
    if (Input.providerData.size && !Input.providerData.data)
        return FWP_E_NULL_POINTER;
    Length = WfpMeasureProvider(&Input, &Header);
    if (!Length)
        return ERROR_ARITHMETIC_OVERFLOW;
    Record = HeapAlloc(GetProcessHeap(), 0, Length);
    if (!Record)
        return ERROR_NOT_ENOUGH_MEMORY;
    WfpPackProvider(&Input, &Header, Record);
    Error = WfpControl(engineHandle, IOCTL_WFP_PROVIDER_ADD, Record, Length, NULL, 0);
    HeapFree(GetProcessHeap(), 0, Record);
    return Error;
}

DWORD
WINAPI
FwpmProviderDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    WFP_IOCTL_OBJECT Object;

    if (key == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    WfpEncodeObject(&Object, key, NULL, NULL, 0, 0);
    return WfpControl(engineHandle, IOCTL_WFP_PROVIDER_DELETE, &Object, sizeof(Object), NULL, 0);
}

DWORD
WINAPI
FwpmSubLayerAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_SUBLAYER0 *subLayer,
    _In_opt_ PSECURITY_DESCRIPTOR sd)
{
    WFP_IOCTL_OBJECT Object;

    UNREFERENCED_PARAMETER(sd);

    if (subLayer == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    WfpEncodeObject(&Object, &subLayer->subLayerKey, subLayer->providerKey, NULL, subLayer->flags, subLayer->weight);
    return WfpControl(engineHandle, IOCTL_WFP_SUBLAYER_ADD, &Object, sizeof(Object), NULL, 0);
}

DWORD
WINAPI
FwpmSubLayerDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    WFP_IOCTL_OBJECT Object;

    if (key == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    WfpEncodeObject(&Object, key, NULL, NULL, 0, 0);
    return WfpControl(engineHandle, IOCTL_WFP_SUBLAYER_DELETE, &Object, sizeof(Object), NULL, 0);
}

DWORD
WINAPI
FwpmSubLayerGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_SUBLAYER0 **subLayer)
{
    UNREFERENCED_PARAMETER(engineHandle);
    UNREFERENCED_PARAMETER(key);

    *subLayer = NULL;
    return RPC_S_CANNOT_SUPPORT;
}

DWORD
WINAPI
FwpmCalloutAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_CALLOUT0 *callout,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT32 *id)
{
    FWPM_CALLOUT0 Input;
    WFP_IOCTL_CALLOUT Header, *Record;
    ULONG Length;
    UINT32 Id;
    DWORD Error;

    UNREFERENCED_PARAMETER(sd);

    if (callout == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    Input = *callout;
    if (!Input.displayData.name)
        return FWP_E_NULL_DISPLAY_NAME;
    if (Input.providerData.size && !Input.providerData.data)
        return FWP_E_NULL_POINTER;
    Length = WfpMeasureCallout(&Input, &Header);
    if (!Length)
        return ERROR_ARITHMETIC_OVERFLOW;
    Record = HeapAlloc(GetProcessHeap(), 0, Length);
    if (!Record)
        return ERROR_NOT_ENOUGH_MEMORY;
    WfpPackCallout(&Input, &Header, Record);
    Error = WfpControl(engineHandle, IOCTL_WFP_CALLOUT_ADD, Record, Length, &Id, sizeof(Id));
    HeapFree(GetProcessHeap(), 0, Record);
    if (Error == ERROR_SUCCESS && id != NULL)
    {
        *id = Id;
    }
    return Error;
}

DWORD
WINAPI
FwpmCalloutDeleteById0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 id)
{
    return WfpControl(engineHandle, IOCTL_WFP_CALLOUT_DELETE_ID, &id, sizeof(id), NULL, 0);
}

DWORD
WINAPI
FwpmCalloutDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    WFP_IOCTL_OBJECT Object;

    if (key == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    WfpEncodeObject(&Object, key, NULL, NULL, 0, 0);
    return WfpControl(engineHandle, IOCTL_WFP_CALLOUT_DELETE_KEY, &Object, sizeof(Object), NULL, 0);
}

DWORD
WINAPI
FwpmFilterAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_FILTER0 *filter,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    FWPM_FILTER0 Input;
    PWFP_IOCTL_FILTER Encoded;
    ULONG Total, Used;
    DWORD Error;

    UNREFERENCED_PARAMETER(sd);

    if (!filter)
        return ERROR_INVALID_PARAMETER;
    Input = *filter;
    if ((Input.numFilterConditions && !Input.filterCondition) || (Input.providerData.size && !Input.providerData.data))
        return ERROR_INVALID_PARAMETER;
    if (!WfpEncodeFilter(&Input, NULL, MAXULONG, &Total))
        return FWP_E_TYPE_MISMATCH;
    Encoded = HeapAlloc(GetProcessHeap(), 0, Total);
    if (!Encoded)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!WfpEncodeFilter(&Input, Encoded, Total, &Used) || Used != Total)
    {
        HeapFree(GetProcessHeap(), 0, Encoded);
        return FWP_E_TYPE_MISMATCH;
    }

    Error = WfpControl(engineHandle, IOCTL_WFP_FILTER_ADD, Encoded, Total, Encoded, sizeof(UINT64));
    if (Error == ERROR_SUCCESS && id != NULL)
    {
        *id = *(UINT64 *)Encoded;
    }
    HeapFree(GetProcessHeap(), 0, Encoded);
    return Error;
}

DWORD
WINAPI
FwpmFilterDeleteById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id)
{
    return WfpControl(engineHandle, IOCTL_WFP_FILTER_DELETE_ID, &id, sizeof(id), NULL, 0);
}

DWORD
WINAPI
FwpmFilterDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    WFP_IOCTL_OBJECT Object;

    if (key == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    WfpEncodeObject(&Object, key, NULL, NULL, 0, 0);
    return WfpControl(engineHandle, IOCTL_WFP_FILTER_DELETE_KEY, &Object, sizeof(Object), NULL, 0);
}

static
DWORD
WfpQueryBlock(
    _In_ HANDLE EngineHandle,
    _In_ ULONG ControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_ PWFP_IOCTL_BLOCK *Result)
{
    PWFP_IOCTL_BLOCK Block;
    ULONG Size = sizeof(WFP_IOCTL_BLOCK) + 1024;
    DWORD Error;

    *Result = NULL;
    for (;;)
    {
        Block = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Block == NULL)
        {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        Error = WfpControl(EngineHandle, ControlCode, Input, InputLength, Block, Size);
        if (Error != ERROR_SUCCESS)
        {
            HeapFree(GetProcessHeap(), 0, Block);
            return Error;
        }
        if (Block->Size <= Size)
        {
            *Result = Block;
            return ERROR_SUCCESS;
        }
        Size = Block->Size;
        HeapFree(GetProcessHeap(), 0, Block);
    }
}

DWORD
WINAPI
FwpmProviderGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER0 **provider)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block;
    FWPM_PROVIDER0 *Copy;
    ULONG Length;
    DWORD Error;

    if (!key || !provider)
        return ERROR_INVALID_PARAMETER;
    *provider = NULL;
    Error = WfpQueryBlock(engineHandle, IOCTL_WFP_PROVIDER_GET, (PVOID)key, sizeof(*key), &Block);
    if (Error)
        return Error;
    if (Block->Count != 1 || Block->Size < Header + sizeof(WFP_IOCTL_PROVIDER))
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_INVALID_DATA;
    }
    Length = Block->Size - Header;
    if (Length > MAXULONG - sizeof(*Copy))
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_ARITHMETIC_OVERFLOW;
    }
    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Copy) + Length);
    if (!Copy)
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CopyMemory(Copy + 1, Block->Data, Length);
    HeapFree(GetProcessHeap(), 0, Block);
    if (!WfpUnpackProvider((PWFP_IOCTL_PROVIDER)(Copy + 1), Length, Copy))
    {
        HeapFree(GetProcessHeap(), 0, Copy);
        return ERROR_INVALID_DATA;
    }
    *provider = Copy;
    return ERROR_SUCCESS;
}

static
DWORD
WfpGetCallout(
    _In_ HANDLE EngineHandle,
    _In_ const WFP_IOCTL_FILTER_QUERY *Query,
    _Outptr_ FWPM_CALLOUT0 **Callout)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block;
    FWPM_CALLOUT0 *Copy;
    ULONG Length;
    DWORD Error;

    *Callout = NULL;
    Error = WfpQueryBlock(EngineHandle, IOCTL_WFP_CALLOUT_GET, (PVOID)Query, sizeof(*Query), &Block);
    if (Error)
        return Error;
    if (Block->Count != 1 || Block->Size < Header)
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_INVALID_DATA;
    }
    Length = Block->Size - Header;
    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Copy) + (SIZE_T)Length);
    if (!Copy)
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CopyMemory(Copy + 1, Block->Data, Length);
    HeapFree(GetProcessHeap(), 0, Block);
    if (!WfpUnpackCallout((PWFP_IOCTL_CALLOUT)(Copy + 1), Length, Copy))
    {
        HeapFree(GetProcessHeap(), 0, Copy);
        return ERROR_INVALID_DATA;
    }
    *Callout = Copy;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
FwpmCalloutGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_CALLOUT0 **callout)
{
    WFP_IOCTL_FILTER_QUERY Query = { 0 };

    if (!key || !callout)
        return FWP_E_NULL_POINTER;
    Query.Key = *key;
    Query.ByKey = TRUE;
    return WfpGetCallout(engineHandle, &Query, callout);
}

DWORD
WINAPI
FwpmCalloutGetById0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 id,
    _Outptr_ FWPM_CALLOUT0 **callout)
{
    WFP_IOCTL_FILTER_QUERY Query = { 0 };

    if (!callout)
        return FWP_E_NULL_POINTER;
    Query.Id = id;
    return WfpGetCallout(engineHandle, &Query, callout);
}

typedef struct _WFP_CALLOUT_LISTENER
{
    HANDLE Engine;
    HANDLE Event;
    HANDLE Wait;
    ULONG Id;
    SRWLOCK Lock;
    FWPM_CALLOUT_CHANGE_CALLBACK0 Callback;
    PVOID Context;
} WFP_CALLOUT_LISTENER, *PWFP_CALLOUT_LISTENER;

static
VOID
CALLBACK
WfpDeliverCalloutChanges(
    _In_ PVOID Parameter,
    _In_ BOOLEAN TimedOut)
{
    PWFP_CALLOUT_LISTENER Listener = Parameter;
    WFP_IOCTL_CALLOUT_CHANGE Data;
    FWPM_CALLOUT_CHANGE0 Change;

    UNREFERENCED_PARAMETER(TimedOut);

    AcquireSRWLockExclusive(&Listener->Lock);
    while (!WfpControl(Listener->Engine, IOCTL_WFP_CALLOUT_CHANGE, &Listener->Id, sizeof(Listener->Id), &Data, sizeof(Data)))
    {
        Change.changeType = Data.Type;
        Change.calloutKey = Data.Key;
        Change.calloutId = Data.Id;
        Listener->Callback(Listener->Context, &Change);
    }
    ReleaseSRWLockExclusive(&Listener->Lock);
}

DWORD
WINAPI
FwpmCalloutSubscribeChanges0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_CALLOUT_SUBSCRIPTION0 *subscription,
    _In_ FWPM_CALLOUT_CHANGE_CALLBACK0 callback,
    _In_opt_ void *context,
    _Out_ HANDLE *changeHandle)
{
    WFP_IOCTL_CALLOUT_SUBSCRIPTION Input = { 0 };
    PWFP_CALLOUT_LISTENER Listener;
    DWORD Error;

    if (!subscription || !callback || !changeHandle)
        return FWP_E_NULL_POINTER;
    *changeHandle = NULL;
    Listener = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Listener));
    if (!Listener)
        return ERROR_NOT_ENOUGH_MEMORY;
    Listener->Engine = engineHandle;
    Listener->Callback = callback;
    Listener->Context = context;
    InitializeSRWLock(&Listener->Lock);
    Listener->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Listener->Event)
    {
        Error = GetLastError();
        HeapFree(GetProcessHeap(), 0, Listener);
        return Error;
    }

    Input.Event = (ULONG_PTR)Listener->Event;
    Input.Flags = subscription->flags;
    if (subscription->enumTemplate)
    {
        Input.LayerKey = subscription->enumTemplate->layerKey;
        if (subscription->enumTemplate->providerKey)
        {
            Input.HasProvider = TRUE;
            Input.ProviderKey = *subscription->enumTemplate->providerKey;
        }
    }
    Error = WfpControl(engineHandle, IOCTL_WFP_CALLOUT_SUBSCRIBE, &Input, sizeof(Input), &Listener->Id, sizeof(Listener->Id));
    if (!Error && !RegisterWaitForSingleObject(&Listener->Wait, Listener->Event, WfpDeliverCalloutChanges, Listener,
                                               INFINITE, WT_EXECUTELONGFUNCTION))
    {
        Error = GetLastError();
        WfpControl(engineHandle, IOCTL_WFP_CALLOUT_UNSUBSCRIBE, &Listener->Id, sizeof(Listener->Id), NULL, 0);
    }
    if (Error)
    {
        CloseHandle(Listener->Event);
        HeapFree(GetProcessHeap(), 0, Listener);
        return Error;
    }
    *changeHandle = Listener;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
FwpmCalloutUnsubscribeChanges0(
    _In_ HANDLE engineHandle,
    _Inout_ HANDLE changeHandle)
{
    PWFP_CALLOUT_LISTENER Listener = changeHandle;
    DWORD Error;

    if (!Listener || Listener->Engine != engineHandle)
        return ERROR_INVALID_HANDLE;
    Error = WfpControl(engineHandle, IOCTL_WFP_CALLOUT_UNSUBSCRIBE, &Listener->Id, sizeof(Listener->Id), NULL, 0);
    UnregisterWaitEx(Listener->Wait, INVALID_HANDLE_VALUE);
    CloseHandle(Listener->Event);
    HeapFree(GetProcessHeap(), 0, Listener);
    return Error;
}

static
DWORD
WfpEncodeGeneralContext(
    _In_ const FWPM_PROVIDER_CONTEXT2 *Context,
    _Out_ PWFP_IOCTL_GENERAL_CONTEXT *Result,
    _Out_ PULONG Length)
{
    const FWPM_DISPLAY_DATA0 Display = Context->displayData;
    const FWP_BYTE_BLOB ProviderData = Context->providerData;
    FWP_BYTE_BLOB Blob;
    PWFP_IOCTL_GENERAL_CONTEXT Encoded;
    UINT64 NameSize, DescriptionSize, Size;
    PUCHAR Cursor;

    if (!Display.name)
        return FWP_E_NULL_DISPLAY_NAME;
    if (!Context->dataBuffer)
        return FWP_E_NULL_POINTER;
    Blob = *Context->dataBuffer;
    if ((Blob.size && !Blob.data) || (ProviderData.size && !ProviderData.data))
        return FWP_E_NULL_POINTER;

    NameSize = ((UINT64)lstrlenW(Display.name) + 1) * sizeof(WCHAR);
    DescriptionSize = Display.description ? ((UINT64)lstrlenW(Display.description) + 1) * sizeof(WCHAR) : 0;
    Size = sizeof(*Encoded) + NameSize + DescriptionSize + ProviderData.size + Blob.size;
    if (Size > MAXULONG)
        return ERROR_ARITHMETIC_OVERFLOW;
    Encoded = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Size);
    if (!Encoded)
        return ERROR_NOT_ENOUGH_MEMORY;
    Encoded->Key = Context->providerContextKey;
    Encoded->Type = FWPM_GENERAL_CONTEXT;
    Encoded->Flags = Context->flags;
    if (Context->providerKey)
    {
        Encoded->HasProvider = TRUE;
        Encoded->ProviderKey = *Context->providerKey;
    }
    Encoded->NameSize = (ULONG)NameSize;
    Encoded->DescriptionSize = (ULONG)DescriptionSize;
    Encoded->ProviderSize = ProviderData.size;
    Encoded->DataSize = Blob.size;
    Cursor = (PUCHAR)(Encoded + 1);
    CopyMemory(Cursor, Display.name, Encoded->NameSize);
    Cursor += Encoded->NameSize;
    if (Display.description)
    {
        CopyMemory(Cursor, Display.description, Encoded->DescriptionSize);
        Cursor += Encoded->DescriptionSize;
    }
    if (Encoded->ProviderSize)
    {
        CopyMemory(Cursor, ProviderData.data, Encoded->ProviderSize);
        Cursor += Encoded->ProviderSize;
    }
    if (Encoded->DataSize)
        CopyMemory(Cursor, Blob.data, Encoded->DataSize);
    *Result = Encoded;
    *Length = (ULONG)Size;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
FwpmProviderContextAdd2(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT2 *providerContext,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    PWFP_IOCTL_GENERAL_CONTEXT Encoded;
    UINT64 ContextId;
    ULONG Length;
    DWORD Error;

    if (!providerContext)
        return ERROR_INVALID_PARAMETER;
    if (sd || providerContext->type != FWPM_GENERAL_CONTEXT)
        return ERROR_NOT_SUPPORTED;

    Error = WfpEncodeGeneralContext(providerContext, &Encoded, &Length);
    if (Error)
        return Error;
    Error = WfpControl(engineHandle, IOCTL_WFP_CONTEXT_ADD, Encoded, Length, &ContextId, sizeof(ContextId));
    HeapFree(GetProcessHeap(), 0, Encoded);
    if (!Error && id)
        *id = ContextId;
    return Error;
}

DWORD
WINAPI
FwpmProviderContextDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    if (!key)
        return ERROR_INVALID_PARAMETER;
    return WfpControl(engineHandle, IOCTL_WFP_CONTEXT_DELETE, (PVOID)key, sizeof(*key), NULL, 0);
}

DWORD
WINAPI
FwpmProviderContextGetByKey2(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER_CONTEXT2 **providerContext)
{
    PWFP_IOCTL_BLOCK Block;
    PWFP_IOCTL_GENERAL_CONTEXT Encoded;
    FWPM_PROVIDER_CONTEXT2 *Copy;
    FWP_BYTE_BLOB *Blob;
    PUCHAR Cursor;
    DWORD Error;
    ULONG Size;

    if (!key || !providerContext)
        return ERROR_INVALID_PARAMETER;
    Error = WfpQueryBlock(engineHandle, IOCTL_WFP_CONTEXT_GET, (PVOID)key, sizeof(*key), &Block);
    if (Error)
        return Error;

    Encoded = (PWFP_IOCTL_GENERAL_CONTEXT)Block->Data;
    if (Block->Count != 1 || Block->Size < FIELD_OFFSET(WFP_IOCTL_BLOCK, Data) ||
        !WfpValidContext(Encoded, Block->Size - FIELD_OFFSET(WFP_IOCTL_BLOCK, Data)))
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_INVALID_DATA;
    }
    if (Encoded->Type != FWPM_GENERAL_CONTEXT)
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_NOT_SUPPORTED;
    }
    Size = Block->Size - FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    if (Size > MAXULONG - sizeof(*Copy) - sizeof(*Blob))
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_ARITHMETIC_OVERFLOW;
    }
    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Copy) + sizeof(*Blob) + Size);
    if (!Copy)
    {
        HeapFree(GetProcessHeap(), 0, Block);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Blob = (FWP_BYTE_BLOB *)(Copy + 1);
    Encoded = (PWFP_IOCTL_GENERAL_CONTEXT)(Blob + 1);
    CopyMemory(Encoded, Block->Data, Size);
    HeapFree(GetProcessHeap(), 0, Block);

    Copy->providerContextKey = Encoded->Key;
    Copy->providerContextId = Encoded->Id;
    Copy->flags = Encoded->Flags;
    Copy->providerKey = Encoded->HasProvider ? &Encoded->ProviderKey : NULL;
    Copy->type = FWPM_GENERAL_CONTEXT;
    Copy->dataBuffer = Blob;
    Cursor = (PUCHAR)(Encoded + 1);
    Copy->displayData.name = (PWSTR)Cursor;
    Cursor += Encoded->NameSize;
    Copy->displayData.description = Encoded->DescriptionSize ? (PWSTR)Cursor : NULL;
    Cursor += Encoded->DescriptionSize;
    Copy->providerData.size = Encoded->ProviderSize;
    Copy->providerData.data = Encoded->ProviderSize ? Cursor : NULL;
    Cursor += Encoded->ProviderSize;
    Blob->size = Encoded->DataSize;
    Blob->data = Encoded->DataSize ? Cursor : NULL;
    *providerContext = Copy;
    return ERROR_SUCCESS;
}

static
DWORD
WfpExpandFilter(
    _In_reads_bytes_(Available) const WFP_FILTER_RESULT *Result,
    _In_ ULONG Available,
    _Out_opt_ FWPM_FILTER0 *Copy,
    _Out_ PULONG Size)
{
    const ULONG Header = FIELD_OFFSET(WFP_FILTER_RESULT, Filter);
    ULONG Workspace, Length;
    PWFP_FILTER_RESULT Local;
    FWPM_FILTER_CONDITION0 *Conditions;

    if (Available < Header || Result->Size < Header || Result->Size > Available ||
        Result->Size % sizeof(UINT64))
        return ERROR_INVALID_DATA;
    Length = Result->Size - Header;
    if (!WfpFilterWorkspace(&Result->Filter, Length, &Workspace))
        return ERROR_INVALID_DATA;
    if ((UINT64)sizeof(*Copy) + Workspace + Result->Size > MAXULONG)
        return ERROR_ARITHMETIC_OVERFLOW;
    *Size = sizeof(*Copy) + Workspace + Result->Size;
    if (!Copy)
        return ERROR_SUCCESS;

    Conditions = Workspace ? (FWPM_FILTER_CONDITION0 *)(Copy + 1) : NULL;
    Local = (PWFP_FILTER_RESULT)((PUCHAR)(Copy + 1) + Workspace);
    CopyMemory(Local, Result, Result->Size);
    if (!NT_SUCCESS(WfpDecodeFilter(&Local->Filter, Length, Conditions, Copy)))
        return ERROR_INVALID_DATA;
    Copy->filterId = Local->Id;
    Copy->effectiveWeight.type = FWP_UINT64;
    Copy->effectiveWeight.uint64 = &Local->EffectiveWeight;
    return ERROR_SUCCESS;
}

static
DWORD
WfpGetFilter(
    _In_ HANDLE EngineHandle,
    _In_ const WFP_IOCTL_FILTER_QUERY *Query,
    _Outptr_ FWPM_FILTER0 **Filter)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block;
    PWFP_FILTER_RESULT Result;
    FWPM_FILTER0 *Copy;
    ULONG Size;
    DWORD Error;

    Error = WfpQueryBlock(EngineHandle, IOCTL_WFP_FILTER_GET, (PVOID)Query, sizeof(*Query), &Block);
    if (Error)
        return Error;
    Result = (PWFP_FILTER_RESULT)Block->Data;
    Error = Block->Count == 1 && Block->Size >= Header ?
            WfpExpandFilter(Result, Block->Size - Header, NULL, &Size) : ERROR_INVALID_DATA;
    if (!Error)
    {
        Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (!Copy)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
        }
        else
        {
            Error = WfpExpandFilter(Result, Block->Size - Header, Copy, &Size);
            if (Error)
                HeapFree(GetProcessHeap(), 0, Copy);
            else
                *Filter = Copy;
        }
    }
    HeapFree(GetProcessHeap(), 0, Block);
    return Error;
}

DWORD
WINAPI
FwpmFilterGetById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Outptr_ FWPM_FILTER0 **filter)
{
    WFP_IOCTL_FILTER_QUERY Query;

    if (filter == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    *filter = NULL;
    ZeroMemory(&Query, sizeof(Query));
    Query.Id = id;
    return WfpGetFilter(engineHandle, &Query, filter);
}

DWORD
WINAPI
FwpmFilterGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_FILTER0 **filter)
{
    WFP_IOCTL_FILTER_QUERY Query;

    if (filter == NULL || key == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    *filter = NULL;
    ZeroMemory(&Query, sizeof(Query));
    Query.Key = *key;
    Query.ByKey = TRUE;
    return WfpGetFilter(engineHandle, &Query, filter);
}

DWORD
WINAPI
FwpmFilterCreateEnumHandle0(
    _In_ HANDLE engineHandle,
    _In_opt_ const FWPM_FILTER_ENUM_TEMPLATE0 *enumTemplate,
    _Out_ HANDLE *enumHandle)
{
    WFP_IOCTL_FILTER_TEMPLATE Input = { 0 };
    ULONG Id;
    DWORD Error;

    if (!enumHandle)
        return ERROR_INVALID_PARAMETER;
    *enumHandle = NULL;
    if (enumTemplate)
    {
        if (enumTemplate->providerContextTemplate || enumTemplate->numFilterConditions ||
            (enumTemplate->flags & (FWP_FILTER_ENUM_FLAG_SORTED | FWP_FILTER_ENUM_FLAG_BEST_TERMINATING_MATCH)))
            return RPC_S_CANNOT_SUPPORT;
        if (enumTemplate->providerKey)
        {
            Input.HasProvider = TRUE;
            Input.Provider = *enumTemplate->providerKey;
        }
        if (enumTemplate->calloutKey)
        {
            Input.HasCallout = TRUE;
            Input.Callout = *enumTemplate->calloutKey;
        }
        Input.Layer = enumTemplate->layerKey;
        Input.ActionMask = enumTemplate->actionMask;
        Input.Type = enumTemplate->enumType;
        Input.Flags = enumTemplate->flags;
    }

    Error = WfpControl(engineHandle, IOCTL_WFP_FILTER_ENUM_CREATE, &Input, enumTemplate ? sizeof(Input) : 0, &Id, sizeof(Id));
    if (!Error)
        *enumHandle = ULongToHandle(Id);
    return Error;
}

DWORD
WINAPI
FwpmFilterDestroyEnumHandle0(
    _In_ HANDLE engineHandle,
    _Inout_ HANDLE enumHandle)
{
    ULONG Id = HandleToULong(enumHandle);

    if (!Id || ULongToHandle(Id) != enumHandle)
        return ERROR_INVALID_HANDLE;
    return WfpControl(engineHandle, IOCTL_WFP_FILTER_ENUM_DESTROY, &Id, sizeof(Id), NULL, 0);
}

static
DWORD
WfpExpandFilterPage(
    _In_ const WFP_IOCTL_BLOCK *Block,
    _Out_ FWPM_FILTER0 ***Entries)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    const WFP_FILTER_RESULT *Result;
    const UCHAR *Data = (const UCHAR *)Block->Data;
    FWPM_FILTER0 **Array;
    ULONG Size, Index, Offset = 0, Start, Total, Remaining;
    DWORD Error;

    if (Block->Size < Header || Block->Count > (MAXULONG - (sizeof(UINT64) - 1)) / sizeof(*Array))
        return ERROR_INVALID_DATA;
    Remaining = Block->Size - Header;
    Start = (Block->Count * sizeof(*Array) + sizeof(UINT64) - 1) & ~(sizeof(UINT64) - 1);
    Total = Start;
    for (Index = 0; Index < Block->Count; Index++)
    {
        Result = (const WFP_FILTER_RESULT *)(Data + Offset);
        Error = WfpExpandFilter(Result, Remaining, NULL, &Size);
        if (Error)
            return Error;
        if (Size > MAXULONG - Total)
            return ERROR_ARITHMETIC_OVERFLOW;
        Total += Size;
        Offset += Result->Size;
        Remaining -= Result->Size;
    }
    if (Remaining)
        return ERROR_INVALID_DATA;
    if (!Block->Count)
        return ERROR_SUCCESS;

    Array = (FWPM_FILTER0 **)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Total);
    if (!Array)
        return ERROR_NOT_ENOUGH_MEMORY;
    Offset = 0;
    for (Index = 0; Index < Block->Count; Index++)
    {
        Array[Index] = (FWPM_FILTER0 *)((PUCHAR)Array + Start);
        Result = (const WFP_FILTER_RESULT *)(Data + Offset);
        Error = WfpExpandFilter(Result, Block->Size - Header - Offset, Array[Index], &Size);
        if (Error)
        {
            HeapFree(GetProcessHeap(), 0, Array);
            return Error;
        }
        Start += Size;
        Offset += Result->Size;
    }
    *Entries = Array;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
FwpmFilterEnum0(
    _In_ HANDLE engineHandle,
    _In_ HANDLE enumHandle,
    _In_ UINT32 numEntriesRequested,
    _Outptr_ FWPM_FILTER0 ***entries,
    _Out_ UINT32 *numEntriesReturned)
{
    WFP_IOCTL_ENUM_PAGE Page;
    PWFP_IOCTL_BLOCK Block;
    DWORD Error;

    if (!entries || !numEntriesReturned)
        return ERROR_INVALID_PARAMETER;
    *entries = NULL;
    *numEntriesReturned = 0;
    Page.Id = HandleToULong(enumHandle);
    if (!Page.Id || ULongToHandle(Page.Id) != enumHandle)
        return ERROR_INVALID_HANDLE;
    Page.Requested = numEntriesRequested;
    Error = WfpQueryBlock(engineHandle, IOCTL_WFP_FILTER_ENUM_PAGE, &Page, sizeof(Page), &Block);
    if (Error)
        return Error;
    Error = Block->Count <= numEntriesRequested ? WfpExpandFilterPage(Block, entries) : ERROR_INVALID_DATA;
    if (!Error)
        *numEntriesReturned = Block->Count;
    HeapFree(GetProcessHeap(), 0, Block);
    return Error;
}

DWORD
WINAPI
FwpmGetAppIdFromFileName0(
    _In_ PCWSTR fileName,
    _Outptr_ FWP_BYTE_BLOB **appId)
{
    union
    {
        OBJECT_NAME_INFORMATION Information;
        WCHAR Storage[1024];
    } Name;
    FWP_BYTE_BLOB *Blob;
    HANDLE File;
    NTSTATUS Status;
    PWCHAR Text;
    ULONG Length, Index;

    if (fileName == NULL || appId == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }
    *appId = NULL;

    File = CreateFileW(fileName,
                       0,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL,
                       OPEN_EXISTING,
                       0,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        return GetLastError();
    }

    Status = NtQueryObject(File, ObjectNameInformation, &Name, sizeof(Name), &Length);
    CloseHandle(File);
    if (!NT_SUCCESS(Status))
    {
        return RtlNtStatusToDosError(Status);
    }

    Length = Name.Information.Name.Length;
    Blob = HeapAlloc(GetProcessHeap(), 0, sizeof(*Blob) + Length + sizeof(WCHAR));
    if (Blob == NULL)
    {
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    Text = (PWCHAR)(Blob + 1);
    for (Index = 0; Index < Length / sizeof(WCHAR); Index++)
    {
        Text[Index] = RtlDowncaseUnicodeChar(Name.Information.Name.Buffer[Index]);
    }
    Text[Index] = UNICODE_NULL;
    Blob->size = Length + sizeof(WCHAR);
    Blob->data = (UINT8 *)Text;

    *appId = Blob;
    return ERROR_SUCCESS;
}
