/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Declarations shared by the adapter, WaveRT and topology parts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <portcls.h>
#include <ksmedia.h>
#include <hdaudio.h>
#include "hdacodec.h"

#define NDEBUG
#include <debug.h>

#define HDA_POOL_TAG 'aDHL'
#define HDA_MAX_ENDPOINTS 32
#define HDA_MAX_CALLOUTS 4
#define HDA_UNSOL_QUEUE 32
#define HDA_MAX_UNSOL_TAGS 32
#define HDA_MAX_DATA_RANGES (HDACODEC_MAX_RATES * 2)
#define HDA_QUARTER_DB 16384L

PVOID __cdecl operator new(size_t Size, POOL_TYPE PoolType, ULONG Tag) noexcept;
void __cdecl operator delete(PVOID Address) noexcept;
void __cdecl operator delete(PVOID Address, size_t Size) noexcept;

template <class Interface>
class CHdaObject : public Interface
{
public:
    CHdaObject() : m_References(1) { }
    virtual ~CHdaObject() { }

    STDMETHODIMP_(ULONG) AddRef()
    {
        LONG References = InterlockedIncrement(&m_References);
        ASSERT(References > 1);
        return (ULONG)References;
    }

    STDMETHODIMP_(ULONG) Release()
    {
        LONG References = InterlockedDecrement(&m_References);
        ASSERT(References >= 0);
        if (References == 0)
            delete this;
        return (ULONG)References;
    }

private:
    LONG m_References;
};

class CHdaAdapter;

typedef struct _HDA_CALLOUT
{
    struct callout *Callout;
    CHdaAdapter *Adapter;
    KTIMER Timer;
    KDPC Dpc;
    PIO_WORKITEM WorkItem;
    LONG Armed;
    LONG WorkQueued;
} HDA_CALLOUT, *PHDA_CALLOUT;

typedef struct _HDA_ENDPOINT
{
    HDACODEC_ENDPOINT Info;
    const GUID *ConnectorCategory;
    PCWSTR Name;
    BOOLEAN NumberFirst;
    /* KS keeps a pointer to the subdevice name for as long as the create item exists */
    PCWSTR Reference;
    WCHAR WaveName[32];
    WCHAR TopologyName[32];
    PPORTEVENTS TopologyEvents;
    LONG Volume[2];
    BOOL Mute[2];
} HDA_ENDPOINT, *PHDA_ENDPOINT;

typedef struct _HDA_SAVED_LEVELS
{
    LONG Volume[2];
    ULONG Mute[2];
} HDA_SAVED_LEVELS, *PHDA_SAVED_LEVELS;

class CHdaAdapter : public CHdaObject<IAdapterPowerManagement>
{
public:
    CHdaAdapter(PDEVICE_OBJECT DeviceObject);
    ~CHdaAdapter();

    STDMETHODIMP QueryInterface(REFIID Interface, PVOID *Object);
    IMP_IAdapterPowerManagement;

    NTSTATUS Start(PIRP Irp, PRESOURCELIST ResourceList);

    ULONG EndpointCount() const { return m_EndpointCount; }
    PHDA_ENDPOINT Endpoint(ULONG Index) { ASSERT(Index < m_EndpointCount); return &m_Endpoints[Index]; }
    PHDAUDIO_BUS_INTERFACE_V2 Bus() { return &m_Bus; }
    UCHAR CodecAddress() const { return m_CodecAddress; }

    VOID Lock();
    VOID Unlock();
    BOOLEAN IsLocked();

    NTSTATUS StartStream(ULONG Index, UCHAR StreamId, const WAVEFORMATEX *Format);
    VOID StopStream(ULONG Index);
    NTSTATUS SetLevels(ULONG Index);
    LONG ReadVolume(ULONG Index, ULONG Side);
    BOOL ReadMute(ULONG Index, ULONG Side);
    NTSTATUS ChangeVolume(ULONG Index, ULONG Side, LONG Volume);
    NTSTATUS ChangeMute(ULONG Index, ULONG Side, BOOL Mute);
    INT PinPresent(UCHAR Node);
    VOID SetTopologyEvents(ULONG Index, PPORTEVENTS Events);

    static uint32_t HostCommand(void *Context, uint32_t Verb);
    static int HostUnsolAlloc(void *Context);
    static void HostUnsolFree(void *Context, int Tag);
    static void HostScheduleCallout(void *Context, struct callout *Callout, unsigned Milliseconds);
    static void HostCancelCallout(void *Context, struct callout *Callout);

private:
    NTSTATUS QueryBusInterface();
    NTSTATUS RegisterEndpoint(ULONG Index, PIRP Irp, PRESOURCELIST ResourceList);
    VOID NameInterfaces(const GUID *Category, PCWSTR Reference, PCWSTR FriendlyName);
    VOID PublishPacketSizes(PCWSTR Reference);
    VOID DescribeEndpoint(PHDA_ENDPOINT Endpoint);
    NTSTATUS OpenSettings(PHANDLE Key);
    VOID LoadLevels(PHDA_ENDPOINT Endpoint);
    NTSTATUS WriteLevels(ULONG Index, PHDA_SAVED_LEVELS Snapshot);
    VOID SaveLevels(PHDA_ENDPOINT Endpoint, const HDA_SAVED_LEVELS *Snapshot);
    VOID NotifyJacks();
    PHDA_CALLOUT FindCallout(struct callout *Callout, BOOLEAN Create);
    VOID BeginWork();
    VOID EndWork();

    static VOID NTAPI UnsolicitedCallback(HDAUDIO_CODEC_RESPONSE Response, PVOID Context);
    static IO_WORKITEM_ROUTINE UnsolicitedWork;
    static KDEFERRED_ROUTINE CalloutDpc;
    static IO_WORKITEM_ROUTINE CalloutWork;

    PDEVICE_OBJECT m_DeviceObject;
    PDEVICE_OBJECT m_Pdo;
    HDAUDIO_BUS_INTERFACE_V2 m_Bus;
    BOOLEAN m_BusAcquired;
    UCHAR m_CodecAddress;
    UCHAR m_FunctionGroupNode;
    HDACODEC *m_Codec;
    KMUTEX m_Mutex;
    PKTHREAD m_Owner;
    DEVICE_POWER_STATE m_PowerState;

    ULONG m_EndpointCount;
    HDA_ENDPOINT m_Endpoints[HDA_MAX_ENDPOINTS];

    KSPIN_LOCK m_UnsolLock;
    ULONG m_UnsolQueue[HDA_UNSOL_QUEUE];
    ULONG m_UnsolHead;
    ULONG m_UnsolTail;
    BOOLEAN m_UnsolWorkQueued;
    PIO_WORKITEM m_UnsolWorkItem;
    UCHAR m_UnsolTags[HDA_MAX_UNSOL_TAGS];
    ULONG m_UnsolTagCount;

    HDA_CALLOUT m_Callouts[HDA_MAX_CALLOUTS];

    LONG m_PendingWork;
    KEVENT m_WorkDone;
};

extern const GUID HdaCategoryRealtime;

NTSTATUS HdaCreateWaveRTMiniport(CHdaAdapter *Adapter, ULONG Index, PUNKNOWN *Miniport);
NTSTATUS HdaCreateTopologyMiniport(CHdaAdapter *Adapter, ULONG Index, PUNKNOWN *Miniport);
BOOLEAN HdaFormatSupported(const HDACODEC_ENDPOINT *Endpoint, const WAVEFORMATEX *Format);

/* Pin numbers of the two filters of an endpoint */
#define HDA_WAVE_PIN_STREAM 0
#define HDA_WAVE_PIN_BRIDGE 1
#define HDA_TOPO_PIN_BRIDGE 0
#define HDA_TOPO_PIN_CONNECTOR 1
