/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A volume or mute read while the codec refuses a new one gives the value that stays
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
static BOOLEAN Held, ReaderWaits, ReaderDone;

static CHdaAdapter *Adapter;
static CHdaTopology *Topology;
static PCPROPERTY_ITEM Item;
static NTSTATUS ReadStatus;
static LONG ReadValue;
static int WriteError;

extern "C" NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                                BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    pthread_mutex_lock(&Gate);
    while (Held)
    {
        ReaderWaits = TRUE;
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
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS Access(ULONG Verb, PLONG Value)
{
    PCPROPERTY_REQUEST Request = {};
    LONG Channel = -1;

    Request.MajorTarget = static_cast<IMiniportTopology *>(Topology);
    Request.PropertyItem = &Item;
    Request.Verb = Verb;
    Request.InstanceSize = sizeof(Channel);
    Request.Instance = &Channel;
    Request.ValueSize = sizeof(*Value);
    Request.Value = Value;
    return Item.Handler(&Request);
}

static void *Reader(void *Context)
{
    ReadStatus = Access(KSPROPERTY_TYPE_GET, &ReadValue);
    pthread_mutex_lock(&Gate);
    ReaderDone = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Gate);
    return NULL;
}

static pthread_t ReaderThread;

/* The reader runs inside the write until it has its value or waits for the writer */
static int CodecWrite(void)
{
    ReaderWaits = ReaderDone = FALSE;
    HOST_CHECK(pthread_create(&ReaderThread, NULL, Reader, NULL) == 0);
    pthread_mutex_lock(&Gate);
    while (!ReaderWaits && !ReaderDone)
        pthread_cond_wait(&Changed, &Gate);
    pthread_mutex_unlock(&Gate);
    return WriteError;
}

extern "C" int HdaCodecSetPinMute(HDACODEC *Codec, unsigned Index, int Mute) { return CodecWrite(); }
extern "C" int HdaCodecSetQuarterDb(HDACODEC *Codec, unsigned Index, const int QuarterDb[2], const int Mute[2]) { return CodecWrite(); }
static int PinError;
extern "C" int HdaCodecRestorePins(HDACODEC *Codec, unsigned Index) { return PinError; }

static void Check(const char *Name, KSPROPERTY_AUDIO Property, LONG Old, LONG New, int Error)
{
    LONG Value = New, Expected = Error ? Old : New;
    NTSTATUS Status;

    Item.Set = &KSPROPSETID_Audio;
    Item.Id = Property;
    Item.Handler = (Property == KSPROPERTY_AUDIO_MUTE) ? CHdaTopology::PropertyMute : CHdaTopology::PropertyVolume;
    WriteError = Error;
    Status = Access(KSPROPERTY_TYPE_SET, &Value);
    pthread_join(ReaderThread, NULL);
    HOST_CHECK_MSG(NT_SUCCESS(Status) == !Error, "%s: the write returned 0x%08X", Name, (unsigned)Status);
    HOST_CHECK_MSG(ReadStatus == STATUS_SUCCESS && ReadValue == Expected,
                   "%s: a read during the write returned 0x%08X, %d instead of %d", Name, (unsigned)ReadStatus,
                   (int)ReadValue, (int)Expected);
    Status = Access(KSPROPERTY_TYPE_GET, &Value);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Value == Expected, "%s: after the write the value is %d instead of %d", Name,
                   (int)Value, (int)Expected);
}

int main()
{
    alignas(16) static UCHAR AdapterStorage[sizeof(CHdaAdapter)], TopologyStorage[sizeof(CHdaTopology)];
    static UCHAR Codec;
    PHDA_ENDPOINT Endpoint;
    LONG Value = 0;

    Adapter = ::new (static_cast<void *>(AdapterStorage)) CHdaAdapter(NULL);
    Adapter->m_EndpointCount = 1;
    Adapter->m_Codec = reinterpret_cast<HDACODEC *>(&Codec);
    Endpoint = &Adapter->m_Endpoints[0];
    Endpoint->Info.Render = 1;
    Endpoint->Info.MaxChannels = 2;
    Endpoint->Info.MutesPins = 1;
    Endpoint->TopologyName[0] = L'T';
    Topology = ::new (static_cast<void *>(TopologyStorage)) CHdaTopology(Adapter, 0);

    Check("pin mute, refused", KSPROPERTY_AUDIO_MUTE, FALSE, TRUE, 1);
    Check("pin mute, taken", KSPROPERTY_AUDIO_MUTE, FALSE, TRUE, 0);
    Check("pin unmute, refused", KSPROPERTY_AUDIO_MUTE, TRUE, FALSE, 1);
    PinError = 1;
    HOST_CHECK(!NT_SUCCESS(Access(KSPROPERTY_TYPE_GET, &Value)));
    PinError = 0;

    Endpoint->Info.MutesPins = 0;
    Endpoint->Info.MinimumQuarterDb = -100;
    Endpoint->Info.StepQuarterDb = 4;
    Endpoint->Mute[0] = Endpoint->Mute[1] = FALSE;
    Check("amplifier mute, refused", KSPROPERTY_AUDIO_MUTE, FALSE, TRUE, 1);
    Check("volume, refused", KSPROPERTY_AUDIO_VOLUMELEVEL, 0, -40 * HDA_QUARTER_DB, 1);
    Check("volume, taken", KSPROPERTY_AUDIO_VOLUMELEVEL, 0, -40 * HDA_QUARTER_DB, 0);
    return HOST_CHECK_DONE();
}
