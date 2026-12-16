/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The adapter: bus interface, codec, endpoints, unsolicited responses and power
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hdadrv.h"
#include <ntstrsafe.h>

extern "C" {
#include <dev/sound/pci/hda/hda_reg.h>
}

#define HDA_MAX_MINIPORTS (HDA_MAX_ENDPOINTS * 2)
#define HDA_STALL_LIMIT_US 50

static const WCHAR HdaKsProxyClsid[] = L"{17CCA71B-ECD7-11D0-B908-00A0C9223196}";

PVOID __cdecl operator new(size_t Size, POOL_TYPE PoolType, ULONG Tag) noexcept
{
    PVOID Address = ExAllocatePoolWithTag(PoolType, Size, Tag);

    if (Address != NULL)
        RtlZeroMemory(Address, Size);
    return Address;
}

void __cdecl operator delete(PVOID Address) noexcept
{
    if (Address != NULL)
        ExFreePoolWithTag(Address, HDA_POOL_TAG);
}

void __cdecl operator delete(PVOID Address, size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    if (Address != NULL)
        ExFreePoolWithTag(Address, HDA_POOL_TAG);
}

/* What the codec layer asks of the host */

extern "C" void *HdaHostAllocate(size_t Size)
{
    return ExAllocatePoolWithTag(NonPagedPool, Size, HDA_POOL_TAG);
}

extern "C" void HdaHostFree(void *Address)
{
    ExFreePoolWithTag(Address, HDA_POOL_TAG);
}

extern "C" void HdaHostStall(unsigned Microseconds)
{
    LARGE_INTEGER Interval;

    if (Microseconds <= HDA_STALL_LIMIT_US || KeGetCurrentIrql() > PASSIVE_LEVEL)
    {
        KeStallExecutionProcessor(Microseconds);
        return;
    }
    Interval.QuadPart = -10LL * Microseconds;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

extern "C" int HdaHostVPrint(const char *Format, va_list Arguments)
{
    vDbgPrintEx(DPFLTR_IHVAUDIO_ID, DPFLTR_INFO_LEVEL, Format, Arguments);
    return 0;
}

extern "C" int HdaHostVFormat(char *Buffer, size_t Size, const char *Format, va_list Arguments)
{
    size_t Remaining = 0;

    if (Size == 0)
        return 0;
    RtlStringCbVPrintfExA(Buffer, Size, NULL, &Remaining, STRSAFE_IGNORE_NULLS, Format, Arguments);
    ASSERT(Remaining <= Size);
    return (int)(Size - Remaining);
}

extern "C" void HdaHostPanic(const char *Message)
{
    DPRINT1("hdaudio: codec code invariant broken: %s\n", Message);
    ASSERT(FALSE);
}

/* The adapter */

CHdaAdapter::CHdaAdapter(PDEVICE_OBJECT DeviceObject)
    : m_DeviceObject(DeviceObject), m_Pdo(NULL), m_BusAcquired(FALSE), m_CodecAddress(0), m_FunctionGroupNode(0),
      m_Codec(NULL), m_Owner(NULL), m_PowerState(PowerDeviceD0), m_EndpointCount(0), m_UnsolHead(0), m_UnsolTail(0),
      m_UnsolWorkQueued(FALSE), m_UnsolWorkItem(NULL), m_UnsolTagCount(0), m_PendingWork(0)
{
    RtlZeroMemory(&m_Bus, sizeof(m_Bus));
    RtlZeroMemory(m_Endpoints, sizeof(m_Endpoints));
    RtlZeroMemory(m_Callouts, sizeof(m_Callouts));
    KeInitializeMutex(&m_Mutex, 0);
    KeInitializeSpinLock(&m_UnsolLock);
    KeInitializeEvent(&m_WorkDone, NotificationEvent, TRUE);
}

CHdaAdapter::~CHdaAdapter()
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Index = 0; Index < HDA_MAX_CALLOUTS; Index++)
    {
        if (m_Callouts[Index].Callout == NULL)
            continue;
        InterlockedExchange(&m_Callouts[Index].Armed, FALSE);
        KeCancelTimer(&m_Callouts[Index].Timer);
    }
    for (Index = 0; Index < m_UnsolTagCount; Index++)
    {
        NTSTATUS Status = m_Bus.UnregisterEventCallback(m_Bus.Context, m_UnsolTags[Index]);
        if (!NT_SUCCESS(Status))
            DPRINT1("hdaudio: unsolicited tag %u was not released (0x%08lx)\n", m_UnsolTags[Index], Status);
    }
    m_UnsolTagCount = 0;
    KeFlushQueuedDpcs();
    KeWaitForSingleObject(&m_WorkDone, Executive, KernelMode, FALSE, NULL);
    ASSERT(m_PendingWork == 0);

    for (Index = 0; Index < m_EndpointCount; Index++)
    {
        if (m_Endpoints[Index].TopologyEvents != NULL)
            m_Endpoints[Index].TopologyEvents->Release();
    }

    if (m_Codec != NULL)
    {
        Lock();
        HdaCodecDetach(m_Codec);
        m_Codec = NULL;
        Unlock();
    }
    for (Index = 0; Index < HDA_MAX_CALLOUTS; Index++)
    {
        if (m_Callouts[Index].WorkItem != NULL)
            IoFreeWorkItem(m_Callouts[Index].WorkItem);
    }
    if (m_UnsolWorkItem != NULL)
        IoFreeWorkItem(m_UnsolWorkItem);
    if (m_BusAcquired && m_Bus.InterfaceDereference != NULL)
        m_Bus.InterfaceDereference(m_Bus.Context);
}

STDMETHODIMP CHdaAdapter::QueryInterface(REFIID Interface, PVOID *Object)
{
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IAdapterPowerManagement))
    {
        *Object = static_cast<IAdapterPowerManagement *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_INVALID_PARAMETER;
}

VOID CHdaAdapter::Lock()
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&m_Mutex, Executive, KernelMode, FALSE, NULL);
    ASSERT(m_Owner == NULL);
    m_Owner = KeGetCurrentThread();
}

VOID CHdaAdapter::Unlock()
{
    ASSERT(m_Owner == KeGetCurrentThread());
    m_Owner = NULL;
    KeReleaseMutex(&m_Mutex, FALSE);
}

BOOLEAN CHdaAdapter::IsLocked()
{
    return m_Owner == KeGetCurrentThread();
}

VOID CHdaAdapter::BeginWork()
{
    LONG Pending = InterlockedIncrement(&m_PendingWork);

    ASSERT(Pending > 0);
    if (Pending == 1)
        KeClearEvent(&m_WorkDone);
    AddRef();
}

VOID CHdaAdapter::EndWork()
{
    LONG Pending = InterlockedDecrement(&m_PendingWork);

    ASSERT(Pending >= 0);
    if (Pending == 0)
        KeSetEvent(&m_WorkDone, IO_NO_INCREMENT, FALSE);
    Release();
}

uint32_t CHdaAdapter::HostCommand(void *Context, uint32_t Verb)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    HDAUDIO_CODEC_TRANSFER Transfer;
    NTSTATUS Status;

    ASSERT(Adapter->IsLocked());
    RtlZeroMemory(&Transfer, sizeof(Transfer));
    Transfer.Output.Command = Verb;
    Status = Adapter->m_Bus.TransferCodecVerbs(Adapter->m_Bus.Context, 1, &Transfer, NULL, NULL);
    if (!NT_SUCCESS(Status) || !Transfer.Input.IsValid)
        return HDACODEC_INVALID;
    return Transfer.Input.Response;
}

VOID NTAPI CHdaAdapter::UnsolicitedCallback(HDAUDIO_CODEC_RESPONSE Response, PVOID Context)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    BOOLEAN Queue = FALSE;
    KIRQL OldIrql;
    ULONG Next;

    KeAcquireSpinLock(&Adapter->m_UnsolLock, &OldIrql);
    Next = (Adapter->m_UnsolTail + 1) % HDA_UNSOL_QUEUE;
    if (Next != Adapter->m_UnsolHead)
    {
        Adapter->m_UnsolQueue[Adapter->m_UnsolTail] = Response.Response;
        Adapter->m_UnsolTail = Next;
    }
    if (!Adapter->m_UnsolWorkQueued)
    {
        Adapter->m_UnsolWorkQueued = TRUE;
        Queue = TRUE;
    }
    KeReleaseSpinLock(&Adapter->m_UnsolLock, OldIrql);

    if (Queue)
    {
        Adapter->BeginWork();
        IoQueueWorkItem(Adapter->m_UnsolWorkItem, UnsolicitedWork, DelayedWorkQueue, Adapter);
    }
}

VOID NTAPI CHdaAdapter::UnsolicitedWork(PDEVICE_OBJECT DeviceObject, PVOID Context)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    ULONG Response;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);
    Adapter->Lock();
    for (;;)
    {
        KeAcquireSpinLock(&Adapter->m_UnsolLock, &OldIrql);
        if (Adapter->m_UnsolHead == Adapter->m_UnsolTail)
        {
            Adapter->m_UnsolWorkQueued = FALSE;
            KeReleaseSpinLock(&Adapter->m_UnsolLock, OldIrql);
            break;
        }
        Response = Adapter->m_UnsolQueue[Adapter->m_UnsolHead];
        Adapter->m_UnsolHead = (Adapter->m_UnsolHead + 1) % HDA_UNSOL_QUEUE;
        KeReleaseSpinLock(&Adapter->m_UnsolLock, OldIrql);
        if (Adapter->m_Codec != NULL)
            HdaCodecUnsolicited(Adapter->m_Codec, Response);
    }
    Adapter->Unlock();
    Adapter->NotifyJacks();
    Adapter->EndWork();
}

int CHdaAdapter::HostUnsolAlloc(void *Context)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    NTSTATUS Status;
    UCHAR Tag = 0;

    ASSERT(Adapter->IsLocked());
    if (Adapter->m_UnsolTagCount >= HDA_MAX_UNSOL_TAGS)
        return -1;
    Status = Adapter->m_Bus.RegisterEventCallback(Adapter->m_Bus.Context, UnsolicitedCallback, Adapter, &Tag);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("hdaudio: no unsolicited response tag (0x%08lx), the jack is polled\n", Status);
        return -1;
    }
    Adapter->m_UnsolTags[Adapter->m_UnsolTagCount++] = Tag;
    return Tag;
}

void CHdaAdapter::HostUnsolFree(void *Context, int Tag)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    NTSTATUS Status;
    ULONG Index;

    ASSERT(Adapter->IsLocked());
    for (Index = 0; Index < Adapter->m_UnsolTagCount; Index++)
    {
        if (Adapter->m_UnsolTags[Index] != Tag)
            continue;
        Status = Adapter->m_Bus.UnregisterEventCallback(Adapter->m_Bus.Context, (UCHAR)Tag);
        if (!NT_SUCCESS(Status))
            DPRINT1("hdaudio: unsolicited tag %d was not released (0x%08lx)\n", Tag, Status);
        Adapter->m_UnsolTags[Index] = Adapter->m_UnsolTags[--Adapter->m_UnsolTagCount];
        return;
    }
}

PHDA_CALLOUT CHdaAdapter::FindCallout(struct callout *Callout, BOOLEAN Create)
{
    ULONG Index;

    for (Index = 0; Index < HDA_MAX_CALLOUTS; Index++)
    {
        if (m_Callouts[Index].Callout == Callout)
            return &m_Callouts[Index];
    }
    if (!Create)
        return NULL;
    for (Index = 0; Index < HDA_MAX_CALLOUTS; Index++)
    {
        PHDA_CALLOUT Entry = &m_Callouts[Index];

        if (Entry->Callout != NULL)
            continue;
        Entry->WorkItem = IoAllocateWorkItem(m_DeviceObject);
        if (Entry->WorkItem == NULL)
            return NULL;
        Entry->Callout = Callout;
        Entry->Adapter = this;
        KeInitializeTimer(&Entry->Timer);
        KeInitializeDpc(&Entry->Dpc, CalloutDpc, Entry);
        return Entry;
    }
    return NULL;
}

void CHdaAdapter::HostScheduleCallout(void *Context, struct callout *Callout, unsigned Milliseconds)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    PHDA_CALLOUT Entry;
    LARGE_INTEGER DueTime;

    ASSERT(Adapter->IsLocked());
    Entry = Adapter->FindCallout(Callout, TRUE);
    if (Entry == NULL)
    {
        DPRINT1("hdaudio: no room for a timed codec callback\n");
        return;
    }
    InterlockedExchange(&Entry->Armed, TRUE);
    DueTime.QuadPart = -10000LL * (Milliseconds ? Milliseconds : 1);
    KeSetTimer(&Entry->Timer, DueTime, &Entry->Dpc);
}

void CHdaAdapter::HostCancelCallout(void *Context, struct callout *Callout)
{
    CHdaAdapter *Adapter = static_cast<CHdaAdapter *>(Context);
    PHDA_CALLOUT Entry;

    ASSERT(Adapter->IsLocked());
    Entry = Adapter->FindCallout(Callout, FALSE);
    if (Entry == NULL)
        return;
    InterlockedExchange(&Entry->Armed, FALSE);
    KeCancelTimer(&Entry->Timer);
}

VOID NTAPI CHdaAdapter::CalloutDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    PHDA_CALLOUT Entry = static_cast<PHDA_CALLOUT>(Context);

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    if (InterlockedCompareExchange(&Entry->WorkQueued, TRUE, FALSE) != FALSE)
        return;
    Entry->Adapter->BeginWork();
    IoQueueWorkItem(Entry->WorkItem, CalloutWork, DelayedWorkQueue, Entry);
}

VOID NTAPI CHdaAdapter::CalloutWork(PDEVICE_OBJECT DeviceObject, PVOID Context)
{
    PHDA_CALLOUT Entry = static_cast<PHDA_CALLOUT>(Context);
    CHdaAdapter *Adapter = Entry->Adapter;
    LONG WasQueued;

    UNREFERENCED_PARAMETER(DeviceObject);
    WasQueued = InterlockedExchange(&Entry->WorkQueued, FALSE);
    ASSERT(WasQueued == TRUE);
    Adapter->Lock();
    if (InterlockedExchange(&Entry->Armed, FALSE) && Adapter->m_Codec != NULL)
        HdaCodecRunCallout(Adapter->m_Codec, Entry->Callout);
    Adapter->Unlock();
    Adapter->NotifyJacks();
    Adapter->EndWork();
}

VOID CHdaAdapter::NotifyJacks()
{
    ULONG Index;

    for (Index = 0; Index < m_EndpointCount; Index++)
    {
        PHDA_ENDPOINT Endpoint = &m_Endpoints[Index];

        if (Endpoint->TopologyEvents == NULL || Endpoint->Info.PinCount == 0)
            continue;
        Endpoint->TopologyEvents->GenerateEventList((GUID *)&KSEVENTSETID_PinCapsChange, KSEVENT_PINCAPS_JACKINFOCHANGE,
                                                    TRUE, HDA_TOPO_PIN_CONNECTOR(Endpoint->Info.Render), FALSE, 0);
    }
}

VOID CHdaAdapter::SetTopologyEvents(ULONG Index, PPORTEVENTS Events)
{
    ASSERT(Index < m_EndpointCount);
    ASSERT(m_Endpoints[Index].TopologyEvents == NULL);
    m_Endpoints[Index].TopologyEvents = Events;
}

INT CHdaAdapter::PinPresent(UCHAR Node)
{
    INT Present;

    Lock();
    Present = (m_Codec != NULL) ? HdaCodecPinPresent(m_Codec, Node) : -1;
    Unlock();
    return Present;
}

NTSTATUS CHdaAdapter::StartStream(ULONG Index, UCHAR StreamId, const WAVEFORMATEX *Format)
{
    const WAVEFORMATEXTENSIBLE *Extensible = (const WAVEFORMATEXTENSIBLE *)Format;
    BOOLEAN LowFrequency = FALSE;
    int Error;

    ASSERT(Index < m_EndpointCount);
    if (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        LowFrequency = (Extensible->dwChannelMask & SPEAKER_LOW_FREQUENCY) != 0;
    Lock();
    Error = (m_Codec != NULL) ? HdaCodecStreamStart(m_Codec, Index, StreamId, Format->nSamplesPerSec, Format->wBitsPerSample,
                                                    Format->nChannels, LowFrequency) : ENODEV;
    Unlock();
    if (Error != 0)
    {
        DPRINT1("hdaudio: endpoint %lu stream %u did not start (%d)\n", Index, StreamId, Error);
        return STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}

VOID CHdaAdapter::StopStream(ULONG Index)
{
    ASSERT(Index < m_EndpointCount);
    Lock();
    if (m_Codec != NULL)
        HdaCodecStreamStop(m_Codec, Index);
    Unlock();
}

NTSTATUS CHdaAdapter::WriteLevels(ULONG Index)
{
    PHDA_ENDPOINT Endpoint;
    int QuarterDb[2], Mute[2];
    ULONG Channel;
    int Error;

    ASSERT(IsLocked());
    ASSERT(Index < m_EndpointCount);
    Endpoint = &m_Endpoints[Index];
    if (m_Codec == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (Endpoint->Info.MutesPins)
    {
        ASSERT(Endpoint->Info.MaximumQuarterDb == Endpoint->Info.MinimumQuarterDb);
        ASSERT(Endpoint->Mute[0] == Endpoint->Mute[1]);
        Error = HdaCodecSetPinMute(m_Codec, Index, Endpoint->Mute[0]);
        return Error == 0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
    }
    if (Endpoint->Info.MaximumQuarterDb <= Endpoint->Info.MinimumQuarterDb)
        return STATUS_SUCCESS;
    for (Channel = 0; Channel < 2; Channel++)
    {
        LONG Value = Endpoint->Volume[Channel];

        QuarterDb[Channel] = (int)((Value + (Value < 0 ? -HDA_QUARTER_DB / 2 : HDA_QUARTER_DB / 2)) / HDA_QUARTER_DB);
        QuarterDb[Channel] = max(min(QuarterDb[Channel], Endpoint->Info.MaximumQuarterDb), Endpoint->Info.MinimumQuarterDb);
        Mute[Channel] = Endpoint->Mute[Channel] ? 1 : 0;
    }
    Error = HdaCodecSetQuarterDb(m_Codec, Index, QuarterDb, Mute);
    return Error == 0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

NTSTATUS CHdaAdapter::SetLevels(ULONG Index)
{
    NTSTATUS Status;

    Lock();
    Status = WriteLevels(Index);
    Unlock();
    return Status;
}

LONG CHdaAdapter::ReadVolume(ULONG Index, ULONG Side)
{
    LONG Volume;

    ASSERT(Side < 2);
    Lock();
    Volume = Endpoint(Index)->Volume[Side];
    Unlock();
    return Volume;
}

NTSTATUS CHdaAdapter::ReadMute(ULONG Index, ULONG Side, PBOOL Mute)
{
    PHDA_ENDPOINT Endpoint = this->Endpoint(Index);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Side < 2);
    Lock();
    if (Endpoint->Info.MutesPins)
    {
        if (m_Codec == NULL)
            Status = STATUS_DEVICE_NOT_READY;
        else if (HdaCodecRestorePins(m_Codec, Index) != 0)
            Status = STATUS_UNSUCCESSFUL;
    }
    if (NT_SUCCESS(Status))
        *Mute = Endpoint->Mute[Side];
    Unlock();
    return Status;
}

NTSTATUS CHdaAdapter::ChangeVolume(ULONG Index, ULONG Sides, LONG Volume)
{
    PHDA_ENDPOINT Endpoint = this->Endpoint(Index);
    LONG Old[2];
    NTSTATUS Status;
    ULONG Side;

    ASSERT(Sides != 0 && (Sides & ~3UL) == 0);
    Lock();
    for (Side = 0; Side < 2; Side++)
    {
        Old[Side] = Endpoint->Volume[Side];
        if (Sides & (1UL << Side))
            Endpoint->Volume[Side] = Volume;
    }
    Status = WriteLevels(Index);
    if (NT_SUCCESS(Status))
        SaveLevels(Endpoint);
    else
        RtlCopyMemory(Endpoint->Volume, Old, sizeof(Old));
    Unlock();
    return Status;
}

NTSTATUS CHdaAdapter::ChangeMute(ULONG Index, ULONG Sides, BOOL Mute)
{
    PHDA_ENDPOINT Endpoint = this->Endpoint(Index);
    BOOL Old[2];
    NTSTATUS Status;
    ULONG Side;

    ASSERT(Sides != 0 && (Sides & ~3UL) == 0);
    ASSERT(Mute == TRUE || Mute == FALSE);
    /* A pin carries both channels */
    if (Endpoint->Info.MutesPins)
        Sides = 3;
    Lock();
    for (Side = 0; Side < 2; Side++)
    {
        Old[Side] = Endpoint->Mute[Side];
        if (Sides & (1UL << Side))
            Endpoint->Mute[Side] = Mute;
    }
    Status = WriteLevels(Index);
    if (NT_SUCCESS(Status))
        SaveLevels(Endpoint);
    else
        RtlCopyMemory(Endpoint->Mute, Old, sizeof(Old));
    Unlock();
    return Status;
}

/* The volume and mute kept in the driver key over a restart of the device */

NTSTATUS CHdaAdapter::OpenSettings(PHANDLE Key)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Settings");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE DriverKey;
    NTSTATUS Status;

    Status = IoOpenDeviceRegistryKey(m_Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_CREATE_SUB_KEY, &DriverKey);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, DriverKey, NULL);
    Status = ZwCreateKey(Key, KEY_QUERY_VALUE | KEY_SET_VALUE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    ZwClose(DriverKey);
    return Status;
}

VOID CHdaAdapter::LoadLevels(PHDA_ENDPOINT Endpoint)
{
    LONG Minimum = Endpoint->Info.MinimumQuarterDb * HDA_QUARTER_DB;
    LONG Maximum = Endpoint->Info.MaximumQuarterDb * HDA_QUARTER_DB;
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(HDA_SAVED_LEVELS)];
    } Value;
    HDA_SAVED_LEVELS Saved;
    UNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Length, Side;
    HANDLE Key;

    ASSERT(Endpoint->TopologyName[0] != UNICODE_NULL);
    if (Maximum <= Minimum && !Endpoint->Info.MutesPins)
        return;
    Status = OpenSettings(&Key);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("hdaudio: no settings key (0x%08lx)\n", Status);
        return;
    }
    RtlInitUnicodeString(&Name, Endpoint->TopologyName);
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, &Value, sizeof(Value), &Length);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Value.Information.Type != REG_BINARY || Value.Information.DataLength != sizeof(Saved))
        return;
    RtlCopyMemory(&Saved, Value.Information.Data, sizeof(Saved));
    for (Side = 0; Side < 2; Side++)
    {
        Endpoint->Volume[Side] = max(min(Saved.Volume[Side], Maximum), Minimum);
        Endpoint->Mute[Side] = Saved.Mute[Endpoint->Info.MutesPins ? 0 : Side] ? TRUE : FALSE;
    }
}

VOID CHdaAdapter::SaveLevels(PHDA_ENDPOINT Endpoint)
{
    HDA_SAVED_LEVELS Saved;
    UNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Side;
    HANDLE Key;

    ASSERT(IsLocked());
    ASSERT(Endpoint->TopologyName[0] != UNICODE_NULL);
    for (Side = 0; Side < 2; Side++)
    {
        Saved.Volume[Side] = Endpoint->Volume[Side];
        Saved.Mute[Side] = Endpoint->Mute[Side] ? 1 : 0;
    }
    Status = OpenSettings(&Key);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, Endpoint->TopologyName);
        Status = ZwSetValueKey(Key, &Name, 0, REG_BINARY, &Saved, sizeof(Saved));
        ZwClose(Key);
    }
    if (!NT_SUCCESS(Status))
        DPRINT1("hdaudio: levels of %S not saved (0x%08lx)\n", Endpoint->TopologyName, Status);
}

/* Power */

STDMETHODIMP_(void) CHdaAdapter::PowerChangeState(POWER_STATE NewState)
{
    if (NewState.DeviceState == m_PowerState)
        return;
    Lock();
    if (m_Codec != NULL)
    {
        if (NewState.DeviceState == PowerDeviceD0)
            HdaCodecResume(m_Codec);
        else if (m_PowerState == PowerDeviceD0)
            HdaCodecSuspend(m_Codec);
    }
    m_PowerState = NewState.DeviceState;
    Unlock();
}

STDMETHODIMP_(NTSTATUS) CHdaAdapter::QueryPowerChangeState(POWER_STATE NewStateQuery)
{
    UNREFERENCED_PARAMETER(NewStateQuery);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaAdapter::QueryDeviceCapabilities(PDEVICE_CAPABILITIES PowerDeviceCaps)
{
    UNREFERENCED_PARAMETER(PowerDeviceCaps);
    return STATUS_SUCCESS;
}

/* Start */

NTSTATUS CHdaAdapter::QueryBusInterface()
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    PDEVICE_OBJECT Top;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    Top = IoGetAttachedDeviceReference(m_Pdo);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_HDAUDIO_BUS_INTERFACE_V2;
    Stack->Parameters.QueryInterface.Size = sizeof(m_Bus);
    Stack->Parameters.QueryInterface.Version = 0x0100;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)&m_Bus;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Status = IoCallDriver(Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    ObDereferenceObject(Top);
    if (!NT_SUCCESS(Status))
        return Status;
    if (m_Bus.Size < sizeof(m_Bus) || m_Bus.TransferCodecVerbs == NULL || m_Bus.AllocateDmaBufferWithNotification == NULL)
        return STATUS_NOT_SUPPORTED;
    m_BusAcquired = TRUE;
    return STATUS_SUCCESS;
}

static const struct
{
    ULONG Device;
    const GUID *Category;
    PCWSTR Name;
    PCWSTR Reference;
} HdaConnectorNames[] =
{
    { HDA_CONFIG_DEFAULTCONF_DEVICE_LINE_OUT, &KSNODETYPE_LINE_CONNECTOR, L"Line Out", L"eLineOut" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_SPEAKER, &KSNODETYPE_SPEAKER, L"Speakers", L"eSpeaker" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_HP_OUT, &KSNODETYPE_HEADPHONES, L"Headphones", L"eHeadphone" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_CD, &KSNODETYPE_CD_PLAYER, L"CD Audio", L"eCdIn" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_SPDIF_OUT, &KSNODETYPE_SPDIF_INTERFACE, L"Digital Output", L"eSpdifOut" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_DIGITAL_OTHER_OUT, &KSNODETYPE_SPDIF_INTERFACE, L"Digital Output", L"eDigitalOut" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_LINE_IN, &KSNODETYPE_LINE_CONNECTOR, L"Line In", L"eLineIn" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_AUX, &KSNODETYPE_LINE_CONNECTOR, L"Aux In", L"eAuxIn" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_MIC_IN, &KSNODETYPE_MICROPHONE, L"Microphone", L"eMicIn" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_SPDIF_IN, &KSNODETYPE_SPDIF_INTERFACE, L"Digital Input", L"eSpdifIn" },
    { HDA_CONFIG_DEFAULTCONF_DEVICE_DIGITAL_OTHER_IN, &KSNODETYPE_SPDIF_INTERFACE, L"Digital Input", L"eDigitalIn" },
};

VOID CHdaAdapter::DescribeEndpoint(PHDA_ENDPOINT Endpoint)
{
    const HDACODEC_ENDPOINT *Info = &Endpoint->Info;
    ULONG Device;
    ULONG Index;

    Endpoint->ConnectorCategory = Info->Render ? &KSNODETYPE_SPEAKER : &KSNODETYPE_MICROPHONE;
    RtlStringCbCopyW(Endpoint->FriendlyName, sizeof(Endpoint->FriendlyName), Info->Render ? L"Speakers" : L"Microphone");
    RtlStringCbCopyW(Endpoint->Reference, sizeof(Endpoint->Reference), Info->Render ? L"eSpeaker" : L"eMicIn");
    if (Info->PinCount == 0)
        return;

    if (Info->Digital & (HDACODEC_DIGITAL_HDMI | HDACODEC_DIGITAL_DP))
    {
        BOOLEAN DisplayPort = HDA_PARAM_PIN_CAP_DP(Info->Pins[0].Capabilities) && !HDA_PARAM_PIN_CAP_HDMI(Info->Pins[0].Capabilities);

        Endpoint->ConnectorCategory = &KSNODETYPE_HDMI_INTERFACE;
        RtlStringCbCopyW(Endpoint->FriendlyName, sizeof(Endpoint->FriendlyName), DisplayPort ? L"DisplayPort Output" : L"HDMI Output");
        /* TODO: check the reference string Windows 11 gives HDMI and DisplayPort endpoints */
        RtlStringCbCopyW(Endpoint->Reference, sizeof(Endpoint->Reference), DisplayPort ? L"eDpOut" : L"eHdmiOut");
        return;
    }

    Device = Info->Pins[0].Config & HDA_CONFIG_DEFAULTCONF_DEVICE_MASK;
    for (Index = 0; Index < RTL_NUMBER_OF(HdaConnectorNames); Index++)
    {
        if (HdaConnectorNames[Index].Device != Device)
            continue;
        Endpoint->ConnectorCategory = HdaConnectorNames[Index].Category;
        RtlStringCbCopyW(Endpoint->FriendlyName, sizeof(Endpoint->FriendlyName), HdaConnectorNames[Index].Name);
        RtlStringCbCopyW(Endpoint->Reference, sizeof(Endpoint->Reference), HdaConnectorNames[Index].Reference);
        return;
    }
}

VOID CHdaAdapter::NameInterfaces(const GUID *Category, PCWSTR Reference, PCWSTR FriendlyName)
{
    UNICODE_STRING ReferenceString, ValueName;
    UNICODE_STRING SymbolicLink;
    HANDLE Key;
    NTSTATUS Status;

    RtlInitUnicodeString(&ReferenceString, Reference);
    Status = IoRegisterDeviceInterface(m_Pdo, Category, &ReferenceString, &SymbolicLink);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoOpenDeviceInterfaceRegistryKey(&SymbolicLink, KEY_SET_VALUE, &Key);
    RtlFreeUnicodeString(&SymbolicLink);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("hdaudio: interface %S has no registry key (0x%08lx)\n", Reference, Status);
        return;
    }
    RtlInitUnicodeString(&ValueName, L"FriendlyName");
    Status = ZwSetValueKey(Key, &ValueName, 0, REG_SZ, (PVOID)FriendlyName, (ULONG)(wcslen(FriendlyName) + 1) * sizeof(WCHAR));
    if (!NT_SUCCESS(Status))
        DPRINT1("hdaudio: interface %S keeps no friendly name (0x%08lx)\n", Reference, Status);
    RtlInitUnicodeString(&ValueName, L"CLSID");
    Status = ZwSetValueKey(Key, &ValueName, 0, REG_SZ, (PVOID)HdaKsProxyClsid, sizeof(HdaKsProxyClsid));
    if (!NT_SUCCESS(Status))
        DPRINT1("hdaudio: interface %S keeps no proxy class (0x%08lx)\n", Reference, Status);
    ZwClose(Key);
}

NTSTATUS CHdaAdapter::RegisterEndpoint(ULONG Index, PIRP Irp, PRESOURCELIST ResourceList)
{
    PHDA_ENDPOINT Endpoint = &m_Endpoints[Index];
    PPORT WavePort = NULL, TopologyPort = NULL;
    PUNKNOWN WaveMiniport = NULL, TopologyMiniport = NULL;
    PCWSTR WaveName = Endpoint->WaveName, TopologyName = Endpoint->TopologyName;
    BOOLEAN Render = Endpoint->Info.Render != 0;
    NTSTATUS Status;

    ULONG Same = 0, Other;

    for (Other = 0; Other < Index; Other++)
    {
        if (!wcscmp(m_Endpoints[Other].Reference, Endpoint->Reference))
            Same++;
    }
    if (Same == 0)
    {
        RtlStringCbPrintfW(Endpoint->WaveName, sizeof(Endpoint->WaveName), L"%sWave", Endpoint->Reference);
        RtlStringCbPrintfW(Endpoint->TopologyName, sizeof(Endpoint->TopologyName), L"%sTopo", Endpoint->Reference);
    }
    else
    {
        RtlStringCbPrintfW(Endpoint->WaveName, sizeof(Endpoint->WaveName), L"%sWave%lu", Endpoint->Reference, Same);
        RtlStringCbPrintfW(Endpoint->TopologyName, sizeof(Endpoint->TopologyName), L"%sTopo%lu", Endpoint->Reference, Same);
    }

    LoadLevels(Endpoint);

    Status = PcNewPort(&TopologyPort, CLSID_PortTopology);
    if (NT_SUCCESS(Status))
        Status = HdaCreateTopologyMiniport(this, Index, &TopologyMiniport);
    if (NT_SUCCESS(Status))
        Status = TopologyPort->Init(m_DeviceObject, Irp, TopologyMiniport, static_cast<IAdapterPowerManagement *>(this), ResourceList);
    if (NT_SUCCESS(Status))
        Status = PcRegisterSubdevice(m_DeviceObject, (PWSTR)TopologyName, TopologyPort);

    if (NT_SUCCESS(Status))
        Status = PcNewPort(&WavePort, CLSID_PortWaveRT);
    if (NT_SUCCESS(Status))
        Status = HdaCreateWaveRTMiniport(this, Index, &WaveMiniport);
    if (NT_SUCCESS(Status))
        Status = WavePort->Init(m_DeviceObject, Irp, WaveMiniport, static_cast<IAdapterPowerManagement *>(this), ResourceList);
    if (NT_SUCCESS(Status))
        Status = PcRegisterSubdevice(m_DeviceObject, (PWSTR)WaveName, WavePort);

    if (NT_SUCCESS(Status))
    {
        if (Render)
            Status = PcRegisterPhysicalConnection(m_DeviceObject, WavePort, HDA_WAVE_PIN_BRIDGE(TRUE), TopologyPort, HDA_TOPO_PIN_BRIDGE(TRUE));
        else
            Status = PcRegisterPhysicalConnection(m_DeviceObject, TopologyPort, HDA_TOPO_PIN_BRIDGE(FALSE), WavePort, HDA_WAVE_PIN_BRIDGE(FALSE));
    }

    if (NT_SUCCESS(Status))
    {
        NameInterfaces(&KSCATEGORY_AUDIO, WaveName, Endpoint->FriendlyName);
        NameInterfaces(Render ? &KSCATEGORY_RENDER : &KSCATEGORY_CAPTURE, WaveName, Endpoint->FriendlyName);
        NameInterfaces(&HdaCategoryRealtime, WaveName, Endpoint->FriendlyName);
        NameInterfaces(&KSCATEGORY_AUDIO, TopologyName, Endpoint->FriendlyName);
        NameInterfaces(&KSCATEGORY_TOPOLOGY, TopologyName, Endpoint->FriendlyName);
    }
    else
    {
        DPRINT1("hdaudio: endpoint %lu (%S) not registered (0x%08lx)\n", Index, Endpoint->FriendlyName, Status);
    }

    if (WaveMiniport != NULL)
        WaveMiniport->Release();
    if (TopologyMiniport != NULL)
        TopologyMiniport->Release();
    if (WavePort != NULL)
        WavePort->Release();
    if (TopologyPort != NULL)
        TopologyPort->Release();
    return Status;
}

NTSTATUS CHdaAdapter::Start(PIRP Irp, PRESOURCELIST ResourceList)
{
    HDAUDIO_DEVICE_INFORMATION Information;
    HDACODEC_IDENTITY Identity;
    HDACODEC_HOST Host;
    uint32_t Vendor, Revision, Subsystem;
    ULONG Index, Registered = 0;
    NTSTATUS Status;
    int Error;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = PcGetPhysicalDeviceObject(m_DeviceObject, &m_Pdo);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = QueryBusInterface();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("hdaudio: no HD Audio bus interface (0x%08lx)\n", Status);
        return Status;
    }
    m_UnsolWorkItem = IoAllocateWorkItem(m_DeviceObject);
    if (m_UnsolWorkItem == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    m_Bus.GetResourceInformation(m_Bus.Context, &m_CodecAddress, &m_FunctionGroupNode);
    RtlZeroMemory(&Information, sizeof(Information));
    Information.Size = sizeof(Information);
    Status = m_Bus.GetDeviceInformation(m_Bus.Context, &Information);
    if (!NT_SUCCESS(Status))
        Information.IsStripingSupported = FALSE;

    Lock();
    Vendor = HostCommand(this, HDA_CMD_GET_PARAMETER(m_CodecAddress, 0, HDA_PARAM_VENDOR_ID));
    Revision = HostCommand(this, HDA_CMD_GET_PARAMETER(m_CodecAddress, 0, HDA_PARAM_REVISION_ID));
    Subsystem = HostCommand(this, HDA_CMD_GET_SUBSYSTEM_ID(m_CodecAddress, m_FunctionGroupNode));
    Unlock();
    if (Vendor == HDACODEC_INVALID)
    {
        DPRINT1("hdaudio: codec %u does not answer\n", m_CodecAddress);
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    RtlZeroMemory(&Identity, sizeof(Identity));
    Identity.CodecAddress = m_CodecAddress;
    Identity.FunctionGroupNode = m_FunctionGroupNode;
    Identity.VendorId = (uint16_t)(Vendor >> 16);
    Identity.DeviceId = (uint16_t)Vendor;
    Identity.RevisionId = (Revision == HDACODEC_INVALID) ? 0 : (uint8_t)(Revision >> 8);
    Identity.SteppingId = (Revision == HDACODEC_INVALID) ? 0 : (uint8_t)Revision;
    Identity.SubsystemId = (Subsystem == HDACODEC_INVALID) ? 0 : Subsystem;
    Identity.StripesMask = Information.IsStripingSupported ? 3 : 1;

    RtlZeroMemory(&Host, sizeof(Host));
    Host.Context = this;
    Host.Command = HostCommand;
    Host.UnsolAlloc = HostUnsolAlloc;
    Host.UnsolFree = HostUnsolFree;
    Host.ScheduleCallout = HostScheduleCallout;
    Host.CancelCallout = HostCancelCallout;

    Lock();
    Error = HdaCodecAttach(&Host, &Identity, &m_Codec);
    if (Error == 0)
    {
        m_EndpointCount = min(HdaCodecEndpointCount(m_Codec), (unsigned)HDA_MAX_ENDPOINTS);
        for (Index = 0; Index < m_EndpointCount; Index++)
        {
            Error = HdaCodecGetEndpoint(m_Codec, Index, &m_Endpoints[Index].Info);
            ASSERT(Error == 0);
            DescribeEndpoint(&m_Endpoints[Index]);
            for (ULONG Channel = 0; Channel < 2; Channel++)
            {
                m_Endpoints[Index].Volume[Channel] = m_Endpoints[Index].Info.InitialQuarterDb[Channel] * HDA_QUARTER_DB;
                m_Endpoints[Index].Mute[Channel] = m_Endpoints[Index].Info.InitialMute[Channel] ? TRUE : FALSE;
            }
        }
        Error = 0;
    }
    Unlock();
    if (Error != 0)
    {
        DPRINT1("hdaudio: codec %04x:%04x at %u not attached (%d)\n", Identity.VendorId, Identity.DeviceId, m_CodecAddress, Error);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    DPRINT1("hdaudio: codec %04x:%04x subsystem %08lx at %u: %lu endpoints\n", Identity.VendorId, Identity.DeviceId,
            (ULONG)Identity.SubsystemId, m_CodecAddress, m_EndpointCount);

    for (Index = 0; Index < m_EndpointCount; Index++)
    {
        if (NT_SUCCESS(RegisterEndpoint(Index, Irp, ResourceList)))
            Registered++;
    }
    if (m_EndpointCount != 0 && Registered == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return STATUS_SUCCESS;
}

/* Driver entry */

static NTSTATUS NTAPI HdaStartDevice(PDEVICE_OBJECT DeviceObject, PIRP Irp, PRESOURCELIST ResourceList)
{
    CHdaAdapter *Adapter;
    NTSTATUS Status;

    Adapter = new (NonPagedPool, HDA_POOL_TAG) CHdaAdapter(DeviceObject);
    if (Adapter == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = Adapter->Start(Irp, ResourceList);
    if (NT_SUCCESS(Status))
    {
        Status = PcRegisterAdapterPowerManagement(static_cast<IAdapterPowerManagement *>(Adapter), DeviceObject);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("hdaudio: power management not registered (0x%08lx)\n", Status);
            Status = STATUS_SUCCESS;
        }
    }
    Adapter->Release();
    return Status;
}

static NTSTATUS NTAPI HdaAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, HdaStartDevice, HDA_MAX_MINIPORTS, 0);
}

extern "C" DRIVER_INITIALIZE DriverEntry;

extern "C" NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    return PcInitializeAdapterDriver(DriverObject, RegistryPath, (PDRIVER_ADD_DEVICE)HdaAddDevice);
}
