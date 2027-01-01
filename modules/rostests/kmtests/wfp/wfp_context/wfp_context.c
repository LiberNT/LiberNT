/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test WFP provider contexts of kernel callers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndis.h>
#include <initguid.h>
#include <fwpsk.h>
#include <fwpmk.h>

#define NDEBUG
#include <debug.h>

#include "wfp_context.h"

DEFINE_GUID(TEST_PROVIDER, 0x5b0f7c1e, 0x2a64, 0x4d0b, 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x01);
DEFINE_GUID(TEST_SUBLAYER, 0x5b0f7c1e, 0x2a64, 0x4d0b, 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x02);
DEFINE_GUID(TEST_CONTEXT, 0x5b0f7c1e, 0x2a64, 0x4d0b, 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x05);
DEFINE_GUID(TEST_OPTIONS, 0x5b0f7c1e, 0x2a64, 0x4d0b, 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x06);

static const GUID TestCallout[] =
{
    { 0x5b0f7c1e, 0x2a64, 0x4d0b, { 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x03 } },
    { 0x5b0f7c1e, 0x2a64, 0x4d0b, { 0x91, 0x3c, 0x6e, 0x0d, 0x8a, 0x55, 0x17, 0x04 } },
};

typedef NTSTATUS (NTAPI *PADD_CONTEXT)(HANDLE, const VOID *, PSECURITY_DESCRIPTOR, UINT64 *);
typedef NTSTATUS (NTAPI *PGET_CONTEXT_BY_KEY)(HANDLE, const GUID *, VOID **);
typedef NTSTATUS (NTAPI *PGET_CONTEXT_BY_ID)(HANDLE, UINT64, VOID **);

static const struct
{
    PADD_CONTEXT Add;
    PGET_CONTEXT_BY_KEY GetByKey;
    PGET_CONTEXT_BY_ID GetById;
} Versions[] =
{
    { (PADD_CONTEXT)FwpmProviderContextAdd0, (PGET_CONTEXT_BY_KEY)FwpmProviderContextGetByKey0,
      (PGET_CONTEXT_BY_ID)FwpmProviderContextGetById0 },
    { (PADD_CONTEXT)FwpmProviderContextAdd1, (PGET_CONTEXT_BY_KEY)FwpmProviderContextGetByKey1,
      (PGET_CONTEXT_BY_ID)FwpmProviderContextGetById1 },
    { (PADD_CONTEXT)FwpmProviderContextAdd2, (PGET_CONTEXT_BY_KEY)FwpmProviderContextGetByKey2,
      (PGET_CONTEXT_BY_ID)FwpmProviderContextGetById2 },
    { (PADD_CONTEXT)FwpmProviderContextAdd3, (PGET_CONTEXT_BY_KEY)FwpmProviderContextGetByKey3,
      (PGET_CONTEXT_BY_ID)FwpmProviderContextGetById3 },
};

static KMT_MESSAGE_HANDLER TestMessageHandler;

typedef struct _SEEN_CONTEXT
{
    LONG Count;
    LONG WithContext;
    UINT64 RawContext;
    GUID Key;
    GUID ProviderKey;
    FWPM_PROVIDER_CONTEXT_TYPE Type;
    ULONG Size;
    UINT32 Value;
} SEEN_CONTEXT, *PSEEN_CONTEXT;

static SEEN_CONTEXT Notified[2], Classified[2];
static HANDLE Engine;
static UINT32 CalloutId[2];
static UINT64 FilterId[2], ContextId;

#define CATCH(Call) \
    _SEH2_TRY { Status = (Call); } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) { Status = _SEH2_GetExceptionCode(); } _SEH2_END

static
VOID
RecordContext(
    _Inout_ PSEEN_CONTEXT Array,
    _In_ const FWPS_FILTER0 *Filter)
{
    const FWPM_PROVIDER_CONTEXT0 *Context = Filter->providerContext;
    PSEEN_CONTEXT Seen = &Array[Filter->action.calloutId == CalloutId[1]];

    if (Context != NULL && InterlockedIncrement(&Seen->WithContext) == 1)
    {
        Seen->Key = Context->providerContextKey;
        Seen->Type = Context->type;
        if (Context->providerKey != NULL)
            Seen->ProviderKey = *Context->providerKey;
        if (Context->type == FWPM_GENERAL_CONTEXT && Context->dataBuffer != NULL)
        {
            Seen->Size = Context->dataBuffer->size;
            if (Context->dataBuffer->size == sizeof(UINT32))
                RtlCopyMemory(&Seen->Value, Context->dataBuffer->data, sizeof(UINT32));
        }
        else if (Context->type == FWPM_CLASSIFY_OPTIONS_CONTEXT && Context->classifyOptions != NULL)
        {
            Seen->Size = Context->classifyOptions->numOptions;
            if (Context->classifyOptions->numOptions == 2)
                Seen->Value = Context->classifyOptions->options[1].value.uint32;
        }
    }
    Seen->RawContext = Filter->context;
    InterlockedIncrement(&Seen->Count);
}

static
VOID
NTAPI
Classify(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _Inout_opt_ PVOID LayerData,
    _In_ const FWPS_FILTER0 *Filter,
    _In_ UINT64 FlowContext,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    UNREFERENCED_PARAMETER(Values);
    UNREFERENCED_PARAMETER(Metadata);
    UNREFERENCED_PARAMETER(LayerData);
    UNREFERENCED_PARAMETER(FlowContext);

    RecordContext(Classified, Filter);
    ClassifyOut->actionType = FWP_ACTION_CONTINUE;
}

static
NTSTATUS
NTAPI
Notify(
    _In_ FWPS_CALLOUT_NOTIFY_TYPE NotifyType,
    _In_ const GUID *FilterKey,
    _Inout_ FWPS_FILTER0 *Filter)
{
    UNREFERENCED_PARAMETER(FilterKey);

    if (NotifyType == FWPS_CALLOUT_NOTIFY_ADD_FILTER)
        RecordContext(Notified, Filter);
    return STATUS_SUCCESS;
}

static
VOID
CheckContext(
    _In_ ULONG Version,
    _In_ const FWPM_PROVIDER_CONTEXT0 *Context,
    _In_ UINT64 Id)
{
    ok(IsEqualGUID(&Context->providerContextKey, &TEST_CONTEXT), "%lu: wrong key\n", Version);
    ok(Context->providerContextId == Id, "%lu: id %I64u, expected %I64u\n", Version, Context->providerContextId, Id);
    ok(Context->flags == 0, "%lu: flags %x\n", Version, Context->flags);
    ok(Context->displayData.name && !wcscmp(Context->displayData.name, L"Context name"), "%lu: wrong name\n", Version);
    ok(Context->displayData.description && !wcscmp(Context->displayData.description, L"Context description"),
       "%lu: wrong description\n", Version);
    ok(Context->providerKey && IsEqualGUID(Context->providerKey, &TEST_PROVIDER), "%lu: wrong provider\n", Version);
    ok(Context->providerData.size == 3 && Context->providerData.data && Context->providerData.data[2] == 7,
       "%lu: wrong provider data\n", Version);
    ok(Context->type == FWPM_GENERAL_CONTEXT, "%lu: type %d\n", Version, Context->type);
    ok(Context->dataBuffer && Context->dataBuffer->size == sizeof(UINT32) && Context->dataBuffer->data &&
       *(UNALIGNED UINT32 *)Context->dataBuffer->data == 0x12345678, "%lu: wrong data\n", Version);
}

static
VOID
FillContext(
    _Out_ FWPM_PROVIDER_CONTEXT0 *Context,
    _In_ FWP_BYTE_BLOB *Blob,
    _In_ UINT32 *Value)
{
    static UINT8 ProviderData[] = { 5, 6, 7 };

    *Value = 0x12345678;
    Blob->size = sizeof(*Value);
    Blob->data = (UINT8 *)Value;
    RtlZeroMemory(Context, sizeof(*Context));
    Context->providerContextKey = TEST_CONTEXT;
    Context->displayData.name = L"Context name";
    Context->displayData.description = L"Context description";
    Context->providerKey = (GUID *)&TEST_PROVIDER;
    Context->providerData.size = sizeof(ProviderData);
    Context->providerData.data = ProviderData;
    Context->type = FWPM_GENERAL_CONTEXT;
    Context->dataBuffer = Blob;
}

static
VOID
TestGeneral(VOID)
{
    FWPM_PROVIDER_CONTEXT0 Context, *Copy;
    FWP_BYTE_BLOB Blob;
    UINT32 Value;
    UINT64 Id;
    NTSTATUS Status;
    ULONG Version;

    for (Version = 0; Version < RTL_NUMBER_OF(Versions); Version++)
    {
        Copy = NULL;
        CATCH(Versions[Version].GetByKey(Engine, &TEST_CONTEXT, (VOID **)&Copy));
        ok(Status == STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND, "%lu: missing key: 0x%08lx\n", Version, Status);
        CATCH(Versions[Version].GetById(Engine, 0x7FFFFFFFFFFFULL, (VOID **)&Copy));
        ok(Status == STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND, "%lu: missing id: 0x%08lx\n", Version, Status);

        FillContext(&Context, &Blob, &Value);
        Context.displayData.name = NULL;
        CATCH(Versions[Version].Add(Engine, &Context, NULL, NULL));
        ok(Status == STATUS_FWP_NULL_DISPLAY_NAME, "%lu: no name: 0x%08lx\n", Version, Status);
        FillContext(&Context, &Blob, &Value);
        Context.dataBuffer = NULL;
        CATCH(Versions[Version].Add(Engine, &Context, NULL, NULL));
        ok(Status == STATUS_FWP_NULL_POINTER, "%lu: no data: 0x%08lx\n", Version, Status);
        FillContext(&Context, &Blob, &Value);
        Context.providerKey = (GUID *)&TEST_SUBLAYER;
        CATCH(Versions[Version].Add(Engine, &Context, NULL, NULL));
        ok(Status == STATUS_FWP_PROVIDER_NOT_FOUND, "%lu: unknown provider: 0x%08lx\n", Version, Status);

        FillContext(&Context, &Blob, &Value);
        Id = 0;
        CATCH(Versions[Version].Add(Engine, &Context, NULL, &Id));
        ok(Status == STATUS_SUCCESS && Id != 0, "%lu: add: 0x%08lx, id %I64u\n", Version, Status, Id);
        if (!NT_SUCCESS(Status))
            continue;
        CATCH(Versions[Version].Add(Engine, &Context, NULL, NULL));
        ok(Status == STATUS_FWP_ALREADY_EXISTS, "%lu: second add: 0x%08lx\n", Version, Status);
        Value = 0;

        Copy = NULL;
        CATCH(Versions[Version].GetByKey(Engine, &TEST_CONTEXT, (VOID **)&Copy));
        ok(Status == STATUS_SUCCESS && Copy != NULL, "%lu: get by key: 0x%08lx\n", Version, Status);
        if (NT_SUCCESS(Status) && Copy != NULL)
        {
            CheckContext(Version, Copy, Id);
            FwpmFreeMemory0((VOID **)&Copy);
            ok(Copy == NULL, "%lu: not freed\n", Version);
        }
        Copy = NULL;
        CATCH(Versions[Version].GetById(Engine, Id, (VOID **)&Copy));
        ok(Status == STATUS_SUCCESS && Copy != NULL, "%lu: get by id: 0x%08lx\n", Version, Status);
        if (NT_SUCCESS(Status) && Copy != NULL)
        {
            CheckContext(Version, Copy, Id);
            FwpmFreeMemory0((VOID **)&Copy);
        }

        if (Version % 2)
        {
            CATCH(FwpmProviderContextDeleteById0(Engine, Id));
        }
        else
        {
            CATCH(FwpmProviderContextDeleteByKey0(Engine, &TEST_CONTEXT));
        }
        ok(Status == STATUS_SUCCESS, "%lu: delete: 0x%08lx\n", Version, Status);
        if (Version % 2)
        {
            CATCH(FwpmProviderContextDeleteById0(Engine, Id));
        }
        else
        {
            CATCH(FwpmProviderContextDeleteByKey0(Engine, &TEST_CONTEXT));
        }
        ok(Status == STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND, "%lu: second delete: 0x%08lx\n", Version, Status);
    }
}

static
NTSTATUS
AddFilter(
    _In_ const GUID *ContextKey,
    _In_ ULONG Index)
{
    FWPM_FILTER0 Filter;

    RtlZeroMemory(&Notified[Index], sizeof(Notified[Index]));
    RtlZeroMemory(&Classified[Index], sizeof(Classified[Index]));
    RtlZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"LiberNT WFP context test filter";
    Filter.flags = FWPM_FILTER_FLAG_HAS_PROVIDER_CONTEXT;
    Filter.providerContextKey = *ContextKey;
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_LISTEN_V4;
    Filter.subLayerKey = TEST_SUBLAYER;
    Filter.weight.type = FWP_EMPTY;
    Filter.action.type = FWP_ACTION_CALLOUT_INSPECTION;
    Filter.action.calloutKey = TestCallout[Index];
    return FwpmFilterAdd0(Engine, &Filter, NULL, &FilterId[Index]);
}

static
VOID
DeleteFilters(VOID)
{
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(FilterId); Index++)
    {
        if (FilterId[Index] == 0)
            continue;
        CATCH(FwpmProviderContextDeleteById0(Engine, ContextId));
        ok_eq_hex(Status, STATUS_FWP_IN_USE);
        Status = FwpmFilterDeleteById0(Engine, FilterId[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        FilterId[Index] = 0;
    }
    CATCH(FwpmProviderContextDeleteById0(Engine, ContextId));
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static
VOID
CheckSeen(
    _In_ const SEEN_CONTEXT *Seen,
    _In_ const GUID *Key,
    _In_ FWPM_PROVIDER_CONTEXT_TYPE Type,
    _In_ ULONG Size,
    _In_ UINT32 Value)
{
    ok(Seen->Count > 0, "The callout was not called\n");
    ok(Seen->WithContext > 0, "The callout got no context\n");
    ok(Seen->RawContext == ContextId, "The callout got the id %I64x, expected %I64x\n", Seen->RawContext, ContextId);
    ok(IsEqualGUID(&Seen->Key, Key), "The callout got another context\n");
    ok(IsEqualGUID(&Seen->ProviderKey, &TEST_PROVIDER), "The callout got another provider\n");
    ok_eq_int(Seen->Type, Type);
    ok_eq_ulong(Seen->Size, Size);
    ok_eq_hex(Seen->Value, Value);
}

static
VOID
CheckSeenPlain(
    _In_ const SEEN_CONTEXT *Seen)
{
    ok(Seen->Count > 0, "The plain callout was not called\n");
    ok_eq_long(Seen->WithContext, 0L);
    ok(Seen->RawContext == ContextId, "The plain callout got the id %I64x, expected %I64x\n",
       Seen->RawContext, ContextId);
}

static
VOID
AddGeneralFilters(VOID)
{
    FWPM_PROVIDER_CONTEXT0 Context;
    FWP_BYTE_BLOB Blob;
    UINT32 Value;
    NTSTATUS Status;

    Status = AddFilter(&TEST_CONTEXT, 0);
    ok_eq_hex(Status, STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND);
    ok_eq_long(Notified[0].Count, 0L);

    FillContext(&Context, &Blob, &Value);
    CATCH(FwpmProviderContextAdd0(Engine, &Context, NULL, &ContextId));
    ok_eq_hex(Status, STATUS_SUCCESS);
    Value = 0;
    Status = AddFilter(&TEST_CONTEXT, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    CheckSeen(&Notified[0], &TEST_CONTEXT, FWPM_GENERAL_CONTEXT, sizeof(UINT32), 0x12345678);
    Status = AddFilter(&TEST_CONTEXT, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    CheckSeenPlain(&Notified[1]);
}

static
VOID
CheckGeneralFilters(VOID)
{
    FWPM_FILTER0 *Filter = NULL;
    NTSTATUS Status;

    CheckSeen(&Classified[0], &TEST_CONTEXT, FWPM_GENERAL_CONTEXT, sizeof(UINT32), 0x12345678);
    CheckSeenPlain(&Classified[1]);

    if (FilterId[1] != 0)
    {
        Status = FwpmFilterGetById0(Engine, FilterId[1], &Filter);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Filter->flags & FWPM_FILTER_FLAG_HAS_PROVIDER_CONTEXT, "Filter flags 0x%x\n", Filter->flags);
            ok(IsEqualGUID(&Filter->providerContextKey, &TEST_CONTEXT), "The filter has another context\n");
            FwpmFreeMemory0((VOID **)&Filter);
        }
    }
    DeleteFilters();
}

static
VOID
AddOptionsFilter(VOID)
{
    FWPM_CLASSIFY_OPTION0 Option[2];
    FWPM_CLASSIFY_OPTIONS0 Options;
    FWPM_PROVIDER_CONTEXT0 Context, *Copy = NULL;
    FWP_BYTE_BLOB Blob;
    UINT32 Value;
    NTSTATUS Status;

    RtlZeroMemory(Option, sizeof(Option));
    Option[0].type = FWP_CLASSIFY_OPTION_MCAST_BCAST_LIFETIME;
    Option[0].value.type = FWP_UINT32;
    Option[0].value.uint32 = 70;
    Option[1].type = FWP_CLASSIFY_OPTION_UNICAST_LIFETIME;
    Option[1].value.type = FWP_UINT32;
    Option[1].value.uint32 = 90;
    Options.numOptions = RTL_NUMBER_OF(Option);
    Options.options = Option;
    FillContext(&Context, &Blob, &Value);
    Context.providerContextKey = TEST_OPTIONS;
    Context.type = FWPM_CLASSIFY_OPTIONS_CONTEXT;
    Context.classifyOptions = &Options;
    CATCH(FwpmProviderContextAdd0(Engine, &Context, NULL, &ContextId));
    ok_eq_hex(Status, STATUS_SUCCESS);
    RtlZeroMemory(Option, sizeof(Option));

    CATCH(FwpmProviderContextGetById0(Engine, ContextId, &Copy));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Copy != NULL)
    {
        ok_eq_int(Copy->type, FWPM_CLASSIFY_OPTIONS_CONTEXT);
        ok(Copy->classifyOptions && Copy->classifyOptions->numOptions == 2, "Wrong options\n");
        if (Copy->classifyOptions && Copy->classifyOptions->numOptions == 2)
        {
            ok_eq_int(Copy->classifyOptions->options[0].type, FWP_CLASSIFY_OPTION_MCAST_BCAST_LIFETIME);
            ok_eq_int(Copy->classifyOptions->options[0].value.type, FWP_UINT32);
            ok_eq_uint(Copy->classifyOptions->options[0].value.uint32, 70U);
            ok_eq_int(Copy->classifyOptions->options[1].type, FWP_CLASSIFY_OPTION_UNICAST_LIFETIME);
            ok_eq_uint(Copy->classifyOptions->options[1].value.uint32, 90U);
        }
        FwpmFreeMemory0((VOID **)&Copy);
    }
    Status = AddFilter(&TEST_OPTIONS, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    CheckSeen(&Notified[0], &TEST_OPTIONS, FWPM_CLASSIFY_OPTIONS_CONTEXT, 2, 90);
}

static
VOID
TestStart(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    FWPM_PROVIDER0 Provider;
    FWPM_SUBLAYER0 SubLayer;
    FWPM_CALLOUT0 Management;
    FWPM_SESSION0 Session;
    FWPS_CALLOUT0 Callout;
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(&Session, sizeof(Session));
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Status = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Engine = NULL;
        return;
    }

    RtlZeroMemory(&Provider, sizeof(Provider));
    Provider.providerKey = TEST_PROVIDER;
    Provider.displayData.name = L"LiberNT WFP context test provider";
    Status = FwpmProviderAdd0(Engine, &Provider, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    RtlZeroMemory(&SubLayer, sizeof(SubLayer));
    SubLayer.subLayerKey = TEST_SUBLAYER;
    SubLayer.displayData.name = L"LiberNT WFP context test sublayer";
    SubLayer.weight = 0x100;
    Status = FwpmSubLayerAdd0(Engine, &SubLayer, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Index = 0; Index < RTL_NUMBER_OF(TestCallout); Index++)
    {
        RtlZeroMemory(&Callout, sizeof(Callout));
        Callout.calloutKey = TestCallout[Index];
        Callout.classifyFn = Classify;
        Callout.notifyFn = Notify;
        Status = FwpsCalloutRegister0(DeviceObject, &Callout, &CalloutId[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        RtlZeroMemory(&Management, sizeof(Management));
        Management.calloutKey = TestCallout[Index];
        Management.flags = Index == 0 ? FWPM_CALLOUT_FLAG_USES_PROVIDER_CONTEXT : 0;
        Management.displayData.name = L"LiberNT WFP context test callout";
        Management.applicableLayer = FWPM_LAYER_ALE_AUTH_LISTEN_V4;
        Status = FwpmCalloutAdd0(Engine, &Management, NULL, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    TestGeneral();
    AddGeneralFilters();
}

static
VOID
Close(VOID)
{
    NTSTATUS Status;
    ULONG Index;

    if (Engine != NULL)
    {
        Status = FwpmEngineClose0(Engine);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Engine = NULL;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(CalloutId); Index++)
    {
        if (CalloutId[Index] == 0)
            continue;
        Status = FwpsCalloutUnregisterById0(CalloutId[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        CalloutId[Index] = 0;
    }
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"WfpContext";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    Close();
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    switch (ControlCode)
    {
        case IOCTL_WFPCONTEXT_START:
            TestStart(DeviceObject);
            break;

        case IOCTL_WFPCONTEXT_OPTIONS:
            if (Engine != NULL)
            {
                CheckGeneralFilters();
                AddOptionsFilter();
            }
            break;

        case IOCTL_WFPCONTEXT_FINISH:
            if (Engine != NULL)
            {
                CheckSeen(&Classified[0], &TEST_OPTIONS, FWPM_CLASSIFY_OPTIONS_CONTEXT, 2, 90);
                DeleteFilters();
            }
            Close();
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }
    return STATUS_SUCCESS;
}
