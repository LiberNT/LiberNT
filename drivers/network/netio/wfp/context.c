/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Windows Filtering Platform provider contexts for kernel callers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp.h"

C_ASSERT(sizeof(FWPM_PROVIDER_CONTEXT0) == sizeof(FWPM_PROVIDER_CONTEXT2));
C_ASSERT(sizeof(FWPM_PROVIDER_CONTEXT1) == sizeof(FWPM_PROVIDER_CONTEXT2));
C_ASSERT(sizeof(FWPM_PROVIDER_CONTEXT3) == sizeof(FWPM_PROVIDER_CONTEXT2));
C_ASSERT(sizeof(WFP_CONTEXT_COPY) % sizeof(UINT64) == 0);

VOID
WfpUnpackContext(
    _Inout_ PWFP_CONTEXT_COPY Copy,
    _In_ ULONG Length)
{
    FWPM_PROVIDER_CONTEXT2 *Context = &Copy->Context;
    PWFP_IOCTL_GENERAL_CONTEXT Data = &Copy->Data;
    PUCHAR Cursor = (PUCHAR)(Data + 1);

    RtlZeroMemory(Context, sizeof(*Context));
    Context->providerContextKey = Data->Key;
    Context->providerContextId = Data->Id;
    Context->flags = Data->Flags;
    Context->providerKey = Data->HasProvider ? &Data->ProviderKey : NULL;
    Context->type = Data->Type;
    Context->displayData.name = (PWSTR)Cursor;
    Cursor += Data->NameSize;
    Context->displayData.description = Data->DescriptionSize ? (PWSTR)Cursor : NULL;
    Cursor += Data->DescriptionSize;
    Context->providerData.size = Data->ProviderSize;
    Context->providerData.data = Data->ProviderSize ? Cursor : NULL;
    Cursor += Data->ProviderSize;
    if (Data->Type == FWPM_CLASSIFY_OPTIONS_CONTEXT)
    {
        Copy->Options.numOptions = Data->DataSize / sizeof(FWPM_CLASSIFY_OPTION0);
        Copy->Options.options = (FWPM_CLASSIFY_OPTION0 *)((PUCHAR)Data + ALIGN_UP_BY(Length, sizeof(UINT64)));
        RtlCopyMemory(Copy->Options.options, Cursor, Data->DataSize);
        Context->classifyOptions = &Copy->Options;
    }
    else
    {
        Copy->Blob.size = Data->DataSize;
        Copy->Blob.data = Data->DataSize ? Cursor : NULL;
        Context->dataBuffer = &Copy->Blob;
    }
}

static
NTSTATUS
WfpContextData(
    _In_ const FWPM_PROVIDER_CONTEXT2 *Context,
    _Out_ FWP_BYTE_BLOB *Blob)
{
    const FWPM_CLASSIFY_OPTIONS0 *Options;
    ULONG Index;

    if (Context->type != FWPM_GENERAL_CONTEXT && Context->type != FWPM_CLASSIFY_OPTIONS_CONTEXT)
        return STATUS_NOT_SUPPORTED;
    if (Context->dataBuffer == NULL)
        return STATUS_FWP_NULL_POINTER;
    if (Context->type == FWPM_GENERAL_CONTEXT)
    {
        *Blob = *Context->dataBuffer;
        return Blob->size && Blob->data == NULL ? STATUS_FWP_NULL_POINTER : STATUS_SUCCESS;
    }

    Options = Context->classifyOptions;
    if (Options->numOptions && Options->options == NULL)
        return STATUS_FWP_NULL_POINTER;
    if (Options->numOptions > MAXULONG / sizeof(*Options->options))
        return STATUS_INTEGER_OVERFLOW;
    for (Index = 0; Index < Options->numOptions; Index++)
    {
        if (Options->options[Index].value.type != FWP_UINT8 && Options->options[Index].value.type != FWP_UINT16 &&
            Options->options[Index].value.type != FWP_UINT32)
            return STATUS_NOT_SUPPORTED;
    }
    Blob->size = Options->numOptions * sizeof(*Options->options);
    Blob->data = (UINT8 *)Options->options;
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpAddContext(
    _In_ HANDLE EngineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT2 *Context,
    _Out_opt_ UINT64 *Id)
{
    const FWPM_DISPLAY_DATA0 *Display;
    PWFP_IOCTL_GENERAL_CONTEXT Data;
    FWP_BYTE_BLOB Blob;
    UINT64 NameSize, DescriptionSize, Size, NewId;
    PUCHAR Cursor;
    NTSTATUS Status;

    if (Context == NULL)
        return STATUS_FWP_NULL_POINTER;
    Display = &Context->displayData;
    if (Display->name == NULL)
        return STATUS_FWP_NULL_DISPLAY_NAME;
    if (Context->providerData.size && Context->providerData.data == NULL)
        return STATUS_FWP_NULL_POINTER;
    Status = WfpContextData(Context, &Blob);
    if (!NT_SUCCESS(Status))
        return Status;

    NameSize = ((UINT64)wcslen(Display->name) + 1) * sizeof(WCHAR);
    DescriptionSize = Display->description ? ((UINT64)wcslen(Display->description) + 1) * sizeof(WCHAR) : 0;
    Size = sizeof(*Data) + NameSize + DescriptionSize + Context->providerData.size + Blob.size;
    if (Size > MAXULONG / 4)
        return STATUS_INTEGER_OVERFLOW;
    Data = ExAllocatePoolWithTag(NonPagedPoolNx, (SIZE_T)Size, WFP_TAG);
    if (Data == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Data, sizeof(*Data));
    Data->Key = Context->providerContextKey;
    Data->Flags = Context->flags;
    Data->Type = Context->type;
    if (Context->providerKey != NULL)
    {
        Data->HasProvider = TRUE;
        Data->ProviderKey = *Context->providerKey;
    }
    Data->NameSize = (ULONG)NameSize;
    Data->DescriptionSize = (ULONG)DescriptionSize;
    Data->ProviderSize = Context->providerData.size;
    Data->DataSize = Blob.size;
    Cursor = (PUCHAR)(Data + 1);
    RtlCopyMemory(Cursor, Display->name, Data->NameSize);
    Cursor += Data->NameSize;
    RtlCopyMemory(Cursor, Display->description, Data->DescriptionSize);
    Cursor += Data->DescriptionSize;
    RtlCopyMemory(Cursor, Context->providerData.data, Data->ProviderSize);
    Cursor += Data->ProviderSize;
    RtlCopyMemory(Cursor, Blob.data, Data->DataSize);

    Status = WfpAddGeneralContext(EngineHandle, Data, (ULONG)Size, &NewId);
    ExFreePoolWithTag(Data, WFP_TAG);
    if (NT_SUCCESS(Status) && Id != NULL)
        *Id = NewId;
    return Status;
}

static
NTSTATUS
WfpGetContext(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id,
    _Outptr_ FWPM_PROVIDER_CONTEXT2 **Result)
{
    PWFP_CONTEXT_COPY Copy = NULL;
    ULONG Capacity = 0, Length = 0;
    NTSTATUS Status;

    if (Result == NULL)
        return STATUS_FWP_NULL_POINTER;
    *Result = NULL;
    for (;;)
    {
        Status = WfpGetProviderObject(EngineHandle, TRUE, Key, Id, Copy ? &Copy->Data : NULL, Capacity, &Length);
        if (NT_SUCCESS(Status))
        {
            WfpUnpackContext(Copy, Length);
            *Result = &Copy->Context;
            return STATUS_SUCCESS;
        }
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, WFP_TAG);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            return Status;
        Capacity = Length;
        Copy = ExAllocatePoolWithTag(NonPagedPoolNx, WFP_CONTEXT_COPY_SIZE(Capacity), WFP_TAG);
        if (Copy == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
}

NTSTATUS
NTAPI
FwpmProviderContextAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT0 *providerContext,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    UNREFERENCED_PARAMETER(sd);

    return WfpAddContext(engineHandle, (const FWPM_PROVIDER_CONTEXT2 *)providerContext, id);
}

NTSTATUS
NTAPI
FwpmProviderContextGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER_CONTEXT0 **providerContext)
{
    if (key == NULL)
        return STATUS_FWP_NULL_POINTER;
    return WfpGetContext(engineHandle, key, 0, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextGetById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Outptr_ FWPM_PROVIDER_CONTEXT0 **providerContext)
{
    return WfpGetContext(engineHandle, NULL, id, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextAdd1(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT1 *providerContext,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    UNREFERENCED_PARAMETER(sd);

    return WfpAddContext(engineHandle, (const FWPM_PROVIDER_CONTEXT2 *)providerContext, id);
}

NTSTATUS
NTAPI
FwpmProviderContextGetByKey1(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER_CONTEXT1 **providerContext)
{
    if (key == NULL)
        return STATUS_FWP_NULL_POINTER;
    return WfpGetContext(engineHandle, key, 0, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextGetById1(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Outptr_ FWPM_PROVIDER_CONTEXT1 **providerContext)
{
    return WfpGetContext(engineHandle, NULL, id, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextAdd2(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT2 *providerContext,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    UNREFERENCED_PARAMETER(sd);

    return WfpAddContext(engineHandle, (const FWPM_PROVIDER_CONTEXT2 *)providerContext, id);
}

NTSTATUS
NTAPI
FwpmProviderContextGetByKey2(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER_CONTEXT2 **providerContext)
{
    if (key == NULL)
        return STATUS_FWP_NULL_POINTER;
    return WfpGetContext(engineHandle, key, 0, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextGetById2(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Outptr_ FWPM_PROVIDER_CONTEXT2 **providerContext)
{
    return WfpGetContext(engineHandle, NULL, id, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextAdd3(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER_CONTEXT3 *providerContext,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    UNREFERENCED_PARAMETER(sd);

    return WfpAddContext(engineHandle, (const FWPM_PROVIDER_CONTEXT2 *)providerContext, id);
}

NTSTATUS
NTAPI
FwpmProviderContextGetByKey3(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_PROVIDER_CONTEXT3 **providerContext)
{
    if (key == NULL)
        return STATUS_FWP_NULL_POINTER;
    return WfpGetContext(engineHandle, key, 0, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextGetById3(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Outptr_ FWPM_PROVIDER_CONTEXT3 **providerContext)
{
    return WfpGetContext(engineHandle, NULL, id, (FWPM_PROVIDER_CONTEXT2 **)providerContext);
}

NTSTATUS
NTAPI
FwpmProviderContextDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    if (key == NULL)
        return STATUS_FWP_NULL_POINTER;
    return WfpDeleteGeneralContext(engineHandle, key, 0);
}

NTSTATUS
NTAPI
FwpmProviderContextDeleteById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id)
{
    return WfpDeleteGeneralContext(engineHandle, NULL, id);
}
