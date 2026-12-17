/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter device for the tests of the port drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

/* TEMPORARY */
extern "C" VOID PctMark(const char *Text)
{
    for (; *Text != 0; Text++)
    {
        while ((READ_PORT_UCHAR((PUCHAR)0x3FD) & 0x20) == 0)
            ;
        WRITE_PORT_UCHAR((PUCHAR)0x3F8, *Text);
    }
}

const GUID AudioSetId = { STATICGUIDOF(KSPROPSETID_Audio) };
const GUID RtAudioSetId = { STATICGUIDOF(KSPROPSETID_RtAudio) };
static const GUID UnknownSetId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x51 } };

static PCT_START *OnStart;

static
NTSTATUS
NTAPI
AdapterStart(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    KavLog(PctAdapterStart, ResourceList != NULL ? ResourceList->NumberOfEntries() : MAXULONG);
    PctMark("MARK start routine\r\n");
    return OnStart(DeviceObject, Irp, ResourceList);
}

static
NTSTATUS
NTAPI
AdapterAdd(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, AdapterStart, 2, 0);
}

static
NTSTATUS
NTAPI
AdapterEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Kmtest");

    UNREFERENCED_PARAMETER(RegistryPath);
    Kav.Object = DriverObject;
    return PcInitializeAdapterDriver(DriverObject, &Path, AdapterAdd);
}

static WCHAR SubdeviceName[] = L"Wave";

/* TEMPORARY */
static
VOID
AskSystem(VOID)
{
    static const DEVICE_REGISTRY_PROPERTY Properties[] = { DevicePropertyDriverKeyName, DevicePropertyPhysicalDeviceObjectName, DevicePropertyEnumeratorName, DevicePropertyHardwareID,
                                                           DevicePropertyClassGuid, DevicePropertyBusNumber, DevicePropertyInstallState, DevicePropertyBusTypeGuid };
    UNICODE_STRING Link;
    PO_FX_DEVICE_V1 Fx;
    POHANDLE Power;
    HANDLE Key;
    UCHAR Buffer[256];
    ULONG Length, i;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Properties); i++)
        trace("Property %d: 0x%lx\n", Properties[i], IoGetDeviceProperty(Kav.Pdo, Properties[i], sizeof(Buffer), Buffer, &Length));
    Status = IoOpenDeviceRegistryKey(Kav.Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &Key);
    trace("Driver key: 0x%lx\n", Status);
    if (NT_SUCCESS(Status)) ZwClose(Key);
    Status = IoOpenDeviceRegistryKey(Kav.Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &Key);
    trace("Device key: 0x%lx\n", Status);
    if (NT_SUCCESS(Status)) ZwClose(Key);
    Status = IoRegisterDeviceInterface(Kav.Pdo, &AudioSetId, NULL, &Link);
    trace("Interface: 0x%lx\n", Status);
    if (NT_SUCCESS(Status)) { trace("Enable: 0x%lx, disable 0x%lx\n", IoSetDeviceInterfaceState(&Link, TRUE), IoSetDeviceInterfaceState(&Link, FALSE)); RtlFreeUnicodeString(&Link); }
    trace("WMI: 0x%lx\n", IoWMIRegistrationControl(Kav.Top, WMIREG_ACTION_REGISTER));
    IoWMIRegistrationControl(Kav.Top, WMIREG_ACTION_DEREGISTER);
    RtlZeroMemory(&Fx, sizeof(Fx));
    Fx.Version = PO_FX_VERSION_V1;
    Fx.ComponentCount = 1;
    Status = PoFxRegisterDevice(Kav.Pdo, reinterpret_cast<PPO_FX_DEVICE>(&Fx), &Power);
    trace("Power framework: 0x%lx\n", Status);
    if (NT_SUCCESS(Status)) PoFxUnregisterDevice(Power);
}

BOOLEAN
AdapterBegin(
    _In_ PCT_START *Start,
    _Out_ PKAV_FILE Filter)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    RtlZeroMemory(Filter, sizeof(*Filter));
    OnStart = Start;
    PctMark("MARK before the driver\r\n");
    if (!KavCreateDriver(AdapterEntry))
        return FALSE;
    PctMark("MARK driver made\r\n");
    KavExpectNothing();
    Status = KavStartDevice();
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        AskSystem();
    if (skip(NT_SUCCESS(Status), "The device does not start\n"))
        return FALSE;
    PctMark("MARK started\r\n");
    RtlInitUnicodeString(&Name, SubdeviceName);
    ok_eq_hex(KavOpenName(&Name, Filter), STATUS_SUCCESS);
    PctMark("MARK opened\r\n");
    return !skip(Filter->Object != NULL, "The filter does not open\n");
}

VOID
AdapterEnd(
    _Inout_ PKAV_FILE Filter)
{
    PctMark("MARK closing\r\n");
    KavClose(Filter);
    PctMark("MARK removing\r\n");
    KavDelete();
    PctMark("MARK removed\r\n");
}

NTSTATUS
AdapterInstall(
    _In_ REFCLSID ClassId,
    _In_ PUNKNOWN Miniport,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    PPORT Port = NULL;
    NTSTATUS Status;

    Status = PcNewPort(&Port, ClassId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Port->Init(DeviceObject, Irp, Miniport, NULL, ResourceList);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = PcRegisterSubdevice(DeviceObject, SubdeviceName, Port);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    Port->Release();
    return Status;
}

typedef struct _WAVE_CONNECT
{
    KSPIN_CONNECT Connect;
    KSDATAFORMAT_WAVEFORMATEX Format;
} WAVE_CONNECT, *PWAVE_CONNECT;

VOID
WaveFormat(
    _Out_ PKSDATAFORMAT_WAVEFORMATEX Format,
    _In_ ULONG Rate)
{
    static const GUID TypeAudio = { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) };
    static const GUID SubtypePcm = { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM) };
    static const GUID SpecifierWave = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) };

    RtlZeroMemory(Format, sizeof(*Format));
    Format->DataFormat.FormatSize = sizeof(*Format);
    Format->DataFormat.SampleSize = 4;
    Format->DataFormat.MajorFormat = TypeAudio;
    Format->DataFormat.SubFormat = SubtypePcm;
    Format->DataFormat.Specifier = SpecifierWave;
    Format->WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
    Format->WaveFormatEx.nChannels = 2;
    Format->WaveFormatEx.nSamplesPerSec = Rate;
    Format->WaveFormatEx.nAvgBytesPerSec = Rate * 4;
    Format->WaveFormatEx.nBlockAlign = 4;
    Format->WaveFormatEx.wBitsPerSample = 16;
}

NTSTATUS
WaveConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _In_ ULONG Interface,
    _In_ ULONG Rate,
    _Out_ PKAV_FILE File)
{
    WAVE_CONNECT Request;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = KSINTERFACESETID_Standard;
    Request.Connect.Interface.Id = Interface;
    Request.Connect.Medium.Set = KSMEDIUMSETID_Standard;
    Request.Connect.PinId = PinId;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    WaveFormat(&Request.Format, Rate);
    Status = KsCreatePin(Filter->Handle, &Request.Connect, GENERIC_READ | GENERIC_WRITE, &File->Handle);
    if (!NT_SUCCESS(Status))
    {
        File->Handle = NULL;
        return Status;
    }
    return ObReferenceObjectByHandle(File->Handle, 0, *IoFileObjectType, KernelMode, reinterpret_cast<PVOID *>(&File->Object), NULL);
}

static KSDATARANGE_AUDIO WaveRange =
{
    {
        {
            sizeof(KSDATARANGE_AUDIO), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM) },
            { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) }
        }
    },
    2, 16, 16, 44100, 48000
};
static KSDATARANGE BridgeRange =
{
    {
        sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) },
        { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
    }
};
static PKSDATARANGE WaveRanges[] = { &WaveRange.DataRange };
static PKSDATARANGE BridgeRanges[] = { &BridgeRange };

static PCPIN_DESCRIPTOR WavePins[] =
{
    { 1, 1, 0, NULL, { 0, NULL, 0, NULL, 1, WaveRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } } },
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, BridgeRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, NULL, NULL, { 0 } } }
};
static PCCONNECTION_DESCRIPTOR WaveConnections[] = { { PCFILTER_NODE, PIN_STREAM, PCFILTER_NODE, PIN_BRIDGE } };
PCFILTER_DESCRIPTOR WaveFilter =
{
    0, NULL, sizeof(PCPIN_DESCRIPTOR), RTL_NUMBER_OF(WavePins), WavePins, sizeof(PCNODE_DESCRIPTOR), 0, NULL, RTL_NUMBER_OF(WaveConnections), WaveConnections, 0, NULL
};

VOID
CheckFilter(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG Interface)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[512];
    PKSMULTIPLE_ITEM List = reinterpret_cast<PKSMULTIPLE_ITEM>(Buffer);
    PKSIDENTIFIER Identifier = reinterpret_cast<PKSIDENTIFIER>(List + 1);
    PKSDATAFORMAT_WAVEFORMATEX Wave = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(Buffer);
    KSPIN_CINSTANCES Instances;
    ULONG Value, Returned;

    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 2UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Instances, sizeof(Instances), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Instances.PossibleCount, 1UL);
    ok_eq_ulong(Instances.CurrentCount, 0UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_GLOBALCINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Instances, sizeof(Instances), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Instances.PossibleCount, 1UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_NECESSARYINSTANCES, KSPROPERTY_TYPE_GET, PIN_STREAM, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 0UL);
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES + 99, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_NOT_FOUND);
    ok_eq_hex(KavProperty(Filter, &UnknownSetId, 0, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_PROPSET_NOT_FOUND);

    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_INTERFACES, KSPROPERTY_TYPE_GET, PIN_STREAM, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    trace("Interfaces of the stream pin: %lu, the first is %lu\n", List->Count, Identifier->Id);
    if (Interface != MAXULONG)
    {
        ok_eq_ulong(List->Count, 1UL);
        ok_eq_ulong(Identifier->Id, Interface);
    }
    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CATEGORIES, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 3UL);
    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(Filter, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CONNECTIONS, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 1UL);

    /* The format is looked for by the port when the miniport driver does not do it */
    {
        struct
        {
            KSP_PIN Pin;
            KSMULTIPLE_ITEM List;
            KSDATARANGE_AUDIO Range;
        } Request;
        ULONG Bytes = 0;

        RtlZeroMemory(&Request, sizeof(Request));
        Request.Pin.Property.Set = KSPROPSETID_Pin;
        Request.Pin.Property.Id = KSPROPERTY_PIN_DATAINTERSECTION;
        Request.Pin.Property.Flags = KSPROPERTY_TYPE_GET;
        Request.Pin.PinId = PIN_STREAM;
        Request.List.Size = sizeof(Request.List) + sizeof(Request.Range);
        Request.List.Count = 1;
        Request.Range = WaveRange;
        Request.Range.MinimumSampleFrequency = 8000;
        Request.Range.MaximumSampleFrequency = 46000;
        RtlZeroMemory(Buffer, sizeof(Buffer));
        ok_eq_hex(KsSynchronousIoControlDevice(Filter->Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), Buffer, sizeof(Buffer), &Bytes), STATUS_SUCCESS);
        trace("The port chooses %lu bytes: tag %u, %u channels, %lu Hz, %u bits\n", Bytes, Wave->WaveFormatEx.wFormatTag, Wave->WaveFormatEx.nChannels,
              Wave->WaveFormatEx.nSamplesPerSec, Wave->WaveFormatEx.wBitsPerSample);
        ok_eq_ulong(Bytes, static_cast<ULONG>(sizeof(KSDATAFORMAT_WAVEFORMATEX)));
        ok_eq_ulong(Wave->WaveFormatEx.nSamplesPerSec, 46000UL);
    }
}
