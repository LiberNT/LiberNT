/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A level change that runs while another one reaches the codec keeps codec, endpoint and saved levels the same
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <pthread.h>
#define private public
#define protected public
#include "drivers/wdm/audio/drivers/hdaudio/topology.cpp"
#include "drivers/wdm/audio/drivers/hdaudio/adapter.cpp"
#undef private
#undef protected
#include <hostrt.h>

static pthread_mutex_t Gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static BOOLEAN Held, OtherWaits, OtherDone;

static CHdaAdapter *Adapter;
static CHdaTopology *Topology;
static ULONG CodecCalls;
static int SecondError;
static int CodecQuarterDb[2], CodecMute[2];
static HDA_SAVED_LEVELS Stored;
static BOOLEAN StoredValid;

extern "C" NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                                BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    pthread_mutex_lock(&Gate);
    while (Held)
    {
        OtherWaits = TRUE;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &Gate);
    }
    Held = TRUE;
    pthread_mutex_unlock(&Gate);
    return STATUS_SUCCESS;
}

extern "C" LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    pthread_mutex_lock(&Gate);
    Held = FALSE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Gate);
    return 0;
}

extern "C" NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess,
                                                  PHANDLE DevInstRegKey)
{
    *DevInstRegKey = (HANDLE)1;
    return STATUS_SUCCESS;
}

extern "C" NTSTATUS NTAPI ZwCreateKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, ULONG TitleIndex,
                                      PUNICODE_STRING Class, ULONG CreateOptions, PULONG Disposition)
{
    *KeyHandle = (HANDLE)2;
    return STATUS_SUCCESS;
}

extern "C" NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

extern "C" NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG DataSize)
{
    HOST_CHECK(Type == REG_BINARY && DataSize == sizeof(Stored));
    RtlCopyMemory(&Stored, Data, sizeof(Stored));
    StoredValid = TRUE;
    return STATUS_SUCCESS;
}

struct Change
{
    KSPROPERTY_AUDIO Property;
    LONG Channel;
    LONG Value;
    NTSTATUS Status;
};

static NTSTATUS Access(KSPROPERTY_AUDIO Property, ULONG Verb, LONG Channel, PLONG Value)
{
    PCPROPERTY_REQUEST Request = {};
    PCPROPERTY_ITEM Item = {};

    Item.Set = &KSPROPSETID_Audio;
    Item.Id = Property;
    Item.Handler = (Property == KSPROPERTY_AUDIO_MUTE) ? CHdaTopology::PropertyMute : CHdaTopology::PropertyVolume;
    Request.MajorTarget = static_cast<IMiniportTopology *>(Topology);
    Request.PropertyItem = &Item;
    Request.Verb = Verb;
    Request.InstanceSize = sizeof(Channel);
    Request.Instance = &Channel;
    Request.ValueSize = sizeof(*Value);
    Request.Value = Value;
    return Item.Handler(&Request);
}

static struct Change Other;
static pthread_t OtherThread;
static BOOLEAN OtherStarted;

static void *RunOther(void *Context)
{
    Other.Status = Access(Other.Property, KSPROPERTY_TYPE_SET, Other.Channel, &Other.Value);
    pthread_mutex_lock(&Gate);
    OtherDone = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Gate);
    return NULL;
}

/* The first write lets the other change run until it waits for the lock or ends; the second write gives SecondError */
extern "C" int HdaCodecSetQuarterDb(HDACODEC *Codec, unsigned Index, const int QuarterDb[2], const int Mute[2])
{
    if (++CodecCalls == 1)
    {
        OtherWaits = OtherDone = FALSE;
        OtherStarted = pthread_create(&OtherThread, NULL, RunOther, NULL) == 0;
        HOST_CHECK(OtherStarted);
        if (OtherStarted)
        {
            pthread_mutex_lock(&Gate);
            while (!OtherWaits && !OtherDone)
                pthread_cond_wait(&Changed, &Gate);
            pthread_mutex_unlock(&Gate);
        }
    }
    else if (SecondError != 0)
    {
        return SecondError;
    }
    RtlCopyMemory(CodecQuarterDb, QuarterDb, sizeof(CodecQuarterDb));
    RtlCopyMemory(CodecMute, Mute, sizeof(CodecMute));
    return 0;
}

static void Run(const char *Name, KSPROPERTY_AUDIO FirstProperty, LONG FirstValue, KSPROPERTY_AUDIO OtherProperty, LONG OtherValue,
                int OtherError)
{
    PHDA_ENDPOINT Endpoint = &Adapter->m_Endpoints[0];
    LONG Value = FirstValue, Volume, Mute;
    NTSTATUS Status;
    ULONG Side;

    Endpoint->Volume[0] = Endpoint->Volume[1] = -20 * HDA_QUARTER_DB;
    Endpoint->Mute[0] = Endpoint->Mute[1] = TRUE;
    CodecCalls = 0;
    OtherStarted = FALSE;
    StoredValid = FALSE;
    SecondError = OtherError;
    Other.Property = OtherProperty;
    Other.Channel = 0;
    Other.Value = OtherValue;

    Status = Access(FirstProperty, KSPROPERTY_TYPE_SET, 0, &Value);
    if (OtherStarted)
        pthread_join(OtherThread, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the first change returned 0x%08X", Name, (unsigned)Status);
    HOST_CHECK_MSG(NT_SUCCESS(Other.Status) == !OtherError, "%s: the other change returned 0x%08X", Name, (unsigned)Other.Status);
    HOST_CHECK_MSG(CodecCalls == 2, "%s: %u codec writes", Name, (unsigned)CodecCalls);
    HOST_CHECK_MSG(StoredValid, "%s: nothing saved", Name);

    for (Side = 0; Side < 2; Side++)
    {
        HOST_CHECK_MSG((Stored.Mute[Side] != 0) == (CodecMute[Side] != 0), "%s: channel %u saved mute %u, codec %d", Name, (unsigned)Side,
                       (unsigned)Stored.Mute[Side], CodecMute[Side]);
        HOST_CHECK_MSG(Stored.Volume[Side] / HDA_QUARTER_DB == CodecQuarterDb[Side], "%s: channel %u saved volume %d, codec %d quarter dB", Name,
                       (unsigned)Side, (int)Stored.Volume[Side], CodecQuarterDb[Side]);
        Status = Access(KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_GET, (LONG)Side, &Mute);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && (Mute != 0) == (CodecMute[Side] != 0), "%s: channel %u reads mute %d, codec %d", Name,
                       (unsigned)Side, (int)Mute, CodecMute[Side]);
        Status = Access(KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_GET, (LONG)Side, &Volume);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Volume / HDA_QUARTER_DB == CodecQuarterDb[Side], "%s: channel %u reads volume %d, codec %d", Name,
                       (unsigned)Side, (int)Volume, CodecQuarterDb[Side]);
    }
}

int main()
{
    alignas(16) static UCHAR AdapterStorage[sizeof(CHdaAdapter)], TopologyStorage[sizeof(CHdaTopology)];
    static UCHAR Codec;
    PHDA_ENDPOINT Endpoint;

    Adapter = ::new (static_cast<void *>(AdapterStorage)) CHdaAdapter(NULL);
    Adapter->m_EndpointCount = 1;
    Adapter->m_Codec = reinterpret_cast<HDACODEC *>(&Codec);
    Adapter->m_Pdo = reinterpret_cast<PDEVICE_OBJECT>(&Codec);
    Endpoint = &Adapter->m_Endpoints[0];
    Endpoint->Info.Render = 1;
    Endpoint->Info.MaxChannels = 2;
    Endpoint->Info.MinimumQuarterDb = -100;
    Endpoint->Info.StepQuarterDb = 4;
    Endpoint->TopologyName[0] = L'T';
    Topology = ::new (static_cast<void *>(TopologyStorage)) CHdaTopology(Adapter, 0);

    Run("unmute taken, mute refused", KSPROPERTY_AUDIO_MUTE, FALSE, KSPROPERTY_AUDIO_MUTE, TRUE, EIO);
    Run("unmute taken, mute taken", KSPROPERTY_AUDIO_MUTE, FALSE, KSPROPERTY_AUDIO_MUTE, TRUE, 0);
    Run("volume taken, other volume refused", KSPROPERTY_AUDIO_VOLUMELEVEL, -40 * HDA_QUARTER_DB, KSPROPERTY_AUDIO_VOLUMELEVEL,
        -60 * HDA_QUARTER_DB, EIO);
    Run("volume taken, mute refused", KSPROPERTY_AUDIO_VOLUMELEVEL, -40 * HDA_QUARTER_DB, KSPROPERTY_AUDIO_MUTE, FALSE, EIO);
    return HOST_CHECK_DONE();
}
