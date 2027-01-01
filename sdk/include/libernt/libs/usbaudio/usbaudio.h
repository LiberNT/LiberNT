/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the drivers for both classes of USB audio devices have in common
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <usb.h>
#include <usbdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UA_TAG 'duAU'

/* Classes: USB Device Class Definition for Audio Devices 1.0 and 2.0 */
#define UA_CLASS_AUDIO 0x01
#define UA_SUBCLASS_CONTROL 0x01
#define UA_SUBCLASS_STREAMING 0x02
#define UA_SUBCLASS_MIDI 0x03
#define UA_PROTOCOL_2 0x20

/* Control selectors of a feature unit; the bit of a control in UA_ENTITY.Controls is 1 << (selector - 1) */
#define UA_FEATURE_MUTE 0x01
#define UA_FEATURE_VOLUME 0x02
#define UA_FEATURE_BASS 0x03
#define UA_FEATURE_MIDDLE 0x04
#define UA_FEATURE_TREBLE 0x05
#define UA_FEATURE_EQUALIZER 0x06
#define UA_FEATURE_AUTOMATIC_GAIN 0x07
#define UA_FEATURE_DELAY 0x08
#define UA_FEATURE_BASS_BOOST 0x09
#define UA_FEATURE_LOUDNESS 0x0A

/* Terminal types */
#define UA_TERMINAL_STREAMING 0x0101
#define UA_TERMINAL_SPEAKER 0x0301

#define UA_MAX_CHANNELS 32

typedef struct _UA_VOLUME
{
    BOOLEAN Known;
    SHORT Device;
    LONG Level;
} UA_VOLUME, *PUA_VOLUME;

typedef enum _UA_ENTITY_TYPE
{
    UaInputTerminal = 1,
    UaOutputTerminal,
    UaMixerUnit,
    UaSelectorUnit,
    UaFeatureUnit,
    UaEffectUnit,
    UaProcessingUnit,
    UaExtensionUnit,
    UaClockSource,
    UaClockSelector,
    UaClockMultiplier
} UA_ENTITY_TYPE;

/* A terminal, a unit or a clock of the audio function */
typedef struct _UA_ENTITY
{
    UA_ENTITY_TYPE Type;
    UCHAR Id;
    UCHAR Clock;
    UCHAR Associated;
    UCHAR Channels;
    UCHAR SourceCount;
    USHORT Kind;
    ULONG ChannelMask;
    const UCHAR *Sources;
    /* Feature units: the controls of the master channel and of the channels behind it, and those that can only be read */
    ULONG Controls[UA_MAX_CHANNELS + 1];
    ULONG ReadOnlyControls;
    /* The range of the volume as the device counts it, which it is asked for once */
    volatile LONG RangeKnown;
    LONG RangeMinimum;
    LONG RangeMaximum;
    LONG RangeStep;
    /* The device rounds a volume to its steps: the level set on each of its channels, kept while it reports what it took for it */
    UA_VOLUME Volumes[UA_MAX_CHANNELS + 1];
} UA_ENTITY, *PUA_ENTITY;

typedef enum _UA_ENCODING
{
    UaPcm = 1,
    UaPcm8,
    UaFloat,
    UaAc3,
    UaAacAdts,
    UaDts,
    UaWmaPro
} UA_ENCODING;

typedef enum _UA_SYNCHRONIZATION
{
    UaNotSynchronized,
    UaAsynchronous,
    UaAdaptive,
    UaSynchronous
} UA_SYNCHRONIZATION;

/* An alternate setting that carries one format */
typedef struct _UA_SETTING
{
    UCHAR Interface;
    UCHAR Alternate;
    UCHAR Terminal;
    BOOLEAN Input;
    UA_ENCODING Encoding;
    UCHAR Channels;
    UCHAR ContainerBytes;
    UCHAR ValidBits;
    ULONG ChannelMask;
    /* Class 1: the rates in the descriptor, either Count of them or, with Count zero, the two ends of a range */
    UCHAR RateCount;
    const UCHAR *Rates;
    UCHAR Endpoint;
    UCHAR Interval;
    ULONG MaximumPacket;
    UA_SYNCHRONIZATION Synchronization;
    BOOLEAN RateControl;
    UCHAR FeedbackEndpoint;
    UCHAR FeedbackInterval;
    USHORT FeedbackPacket;
} UA_SETTING, *PUA_SETTING;

/* A MIDI port of the device: one cable of a bulk endpoint */
typedef struct _UA_CABLE
{
    UCHAR Interface;
    UCHAR Alternate;
    UCHAR Endpoint;
    UCHAR Number;
    BOOLEAN Input;
    USHORT MaximumPacket;
} UA_CABLE, *PUA_CABLE;

typedef struct _UA_FUNCTION
{
    UCHAR Class;
    UCHAR ControlInterface;
    ULONG EntityCount;
    PUA_ENTITY Entities;
    ULONG SettingCount;
    PUA_SETTING Settings;
    ULONG CableCount;
    PUA_CABLE Cables;
} UA_FUNCTION, *PUA_FUNCTION;

/* Reads the configuration descriptor, which must stay where it is as long as the function is used; UaFreeFunction gives the function back */
_Must_inspect_result_
NTSTATUS
UaReadFunction(
    _In_reads_bytes_(Length) const VOID *Configuration,
    _In_ ULONG Length,
    _Outptr_ PUA_FUNCTION *Function);

VOID
UaFreeFunction(
    _In_ PUA_FUNCTION Function);

PUA_ENTITY
UaFindEntity(
    _In_ const UA_FUNCTION *Function,
    _In_ UCHAR Id);

/* The terminal at the outer end of the path that the streaming terminal belongs to, or NULL */
PUA_ENTITY
UaFindFarTerminal(
    _In_ const UA_FUNCTION *Function,
    _In_ const UA_ENTITY *Terminal);

/* A rate in a descriptor of class 1 */
ULONG
UaReadRate(
    _In_reads_(3) const UCHAR *Rate);

/* Whether a setting of a class 1 device has a rate; the rates of class 2 belong to the clock */
BOOLEAN
UaSettingHasRate(
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate);

/*
 * Sizes of isochronous packets. Every packet carries whole frames; what is missing to the exact rate is carried over
 * to the next packet, so that no frame is lost or added in the long run.
 */
typedef struct _UA_PACE
{
    ULONG Rate;
    ULONG PacketsPerSecond;
    ULONG FrameBytes;
    ULONG MaximumFrames;
    /* Frames per packet with 16 binary digits after the point, as the device wants them; zero when it has not said so */
    ULONG Feedback;
    /* Part of a frame that is still owed, in units of 1 / PacketsPerSecond, or of 1 / 65536 with feedback */
    ULONG Owed;
} UA_PACE, *PUA_PACE;

_Must_inspect_result_
NTSTATUS
UaPaceStart(
    _Out_ PUA_PACE Pace,
    _In_ ULONG Rate,
    _In_ ULONG PacketsPerSecond,
    _In_ ULONG FrameBytes,
    _In_ ULONG MaximumPacket);

/* The number of frames in the next packet */
ULONG
UaPaceNext(
    _Inout_ PUA_PACE Pace);

/* Takes a value the feedback endpoint has sent; a value that cannot be right is ignored */
BOOLEAN
UaPaceFeedback(
    _Inout_ PUA_PACE Pace,
    _In_reads_bytes_(Length) const UCHAR *Value,
    _In_ ULONG Length);

/* MIDI travels in events of four bytes: the cable and the kind, and up to three bytes of a message */
#define UA_EVENT_BYTES 4

typedef struct _UA_MIDI_ENCODER
{
    UCHAR Cable;
    UCHAR Status;
    UCHAR Needed;
    UCHAR Count;
    UCHAR Data[3];
    BOOLEAN Exclusive;
} UA_MIDI_ENCODER, *PUA_MIDI_ENCODER;

/* Takes the next byte of the stream; TRUE when an event is complete */
BOOLEAN
UaEncodeMidi(
    _Inout_ PUA_MIDI_ENCODER Encoder,
    _In_ UCHAR Byte,
    _Out_writes_(UA_EVENT_BYTES) PUCHAR Event);

/* The number of bytes that an event carries, which stand behind its first byte */
ULONG
UaDecodeMidi(
    _In_reads_(UA_EVENT_BYTES) const UCHAR *Event,
    _Out_ PUCHAR Cable);

/* What a node of a filter stands for */
typedef enum _UA_NODE_KIND
{
    UaNodeConverter,
    UaNodeSum,
    UaNodeSelector,
    UaNodeTone,
    UaNodeLoudness,
    UaNodeAutomaticGain,
    UaNodeVolume,
    UaNodeMute
} UA_NODE_KIND;

typedef struct _UA_NODE
{
    UA_NODE_KIND Kind;
    PUA_ENTITY Entity;
} UA_NODE, *PUA_NODE;

typedef enum _UA_PIN_KIND
{
    /* A streaming terminal, a MIDI cable, a terminal to the outside, and the plug of a MIDI cable */
    UaPinSound,
    UaPinMidi,
    UaPinBridge,
    UaPinPlug
} UA_PIN_KIND;

typedef struct _UA_PIN
{
    UA_PIN_KIND Kind;
    /* TRUE: data goes into the filter here */
    BOOLEAN In;
    PUA_ENTITY Terminal;
    const UA_CABLE *Cable;
} UA_PIN, *PUA_PIN;

/* Has the layout of KSTOPOLOGY_CONNECTION and stands for the filter itself where its node number is UA_FILTER */
#define UA_FILTER ((ULONG)-1)
typedef struct _UA_CONNECTION
{
    ULONG FromNode;
    ULONG FromNodePin;
    ULONG ToNode;
    ULONG ToNodePin;
} UA_CONNECTION, *PUA_CONNECTION;

typedef struct _UA_TOPOLOGY
{
    ULONG PinCount;
    ULONG NodeCount;
    ULONG ConnectionCount;
    PUA_PIN Pins;
    PUA_NODE Nodes;
    PUA_CONNECTION Connections;
} UA_TOPOLOGY, *PUA_TOPOLOGY;

/* Whether a driver can offer a setting to programs */
typedef BOOLEAN UA_SETTING_FILTER(_In_ const UA_SETTING *Setting);

#define UA_TOPOLOGY_CONVERTERS 0x1
#define UA_TOPOLOGY_MIDI 0x2

/* Arranges the function as the pins and nodes of one filter; with converters, every streaming terminal has one. ExFreePoolWithTag gives it back */
_Must_inspect_result_
NTSTATUS
UaCreateTopology(
    _In_ PUA_FUNCTION Function,
    _In_ ULONG Flags,
    _In_ UA_SETTING_FILTER *Filter,
    _Outptr_ PUA_TOPOLOGY *Topology);

/* An interface of the function and the alternate setting it has now */
typedef struct _UA_INTERFACE
{
    UCHAR Number;
    UCHAR Alternate;
    USBD_INTERFACE_HANDLE Handle;
} UA_INTERFACE, *PUA_INTERFACE;

typedef struct _UA_DEVICE
{
    PDEVICE_OBJECT Lower;
    PUSB_CONFIGURATION_DESCRIPTOR Configuration;
    USB_DEVICE_DESCRIPTOR Descriptor;
    PUA_FUNCTION Function;
    BOOLEAN HighSpeed;
    /* The device has been unplugged; nothing is sent any more */
    volatile LONG Gone;
    USBD_CONFIGURATION_HANDLE ConfigurationHandle;
    ULONG InterfaceCount;
    PUA_INTERFACE Interfaces;
    /* Handles of the endpoints in the settings selected now: sixteen outputs, sixteen inputs */
    USBD_PIPE_HANDLE Endpoints[32];
    /* Serializes the requests that change a setting */
    KMUTEX Mutex;
} UA_DEVICE, *PUA_DEVICE;

/* Reads the descriptors and selects the configuration with every interface in its setting without bandwidth */
_IRQL_requires_(PASSIVE_LEVEL)
_Must_inspect_result_
NTSTATUS
UaOpenDevice(
    _In_ PDEVICE_OBJECT Lower,
    _Outptr_ PUA_DEVICE *Device);

_IRQL_requires_(PASSIVE_LEVEL)
VOID
UaCloseDevice(
    _In_ PUA_DEVICE Device);

/* Selects the configuration again after the device has lost its power */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaConfigureDevice(
    _Inout_ PUA_DEVICE Device);

#define UA_RECIPIENT_INTERFACE 0x01
#define UA_RECIPIENT_ENDPOINT 0x02
#define UA_INPUT 0x80

/* A class request, which takes at most as long as the specification allows */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaRequest(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Recipient,
    _In_ UCHAR Request,
    _In_ USHORT Value,
    _In_ USHORT Index,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ USHORT Length,
    _Out_opt_ PULONG Returned);

/* Class 2: whether a terminal can tell that something is plugged into it, and whether that is the case now */
#define UA_TERMINAL_CONNECTOR 0x02

BOOLEAN
UaHasConnector(
    _In_ const UA_ENTITY *Terminal);

_IRQL_requires_(PASSIVE_LEVEL)
BOOLEAN
UaIsConnected(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Terminal);

/* Text of the device in the language of the system, or in the first one it has; Text is always terminated */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaReadString(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Index,
    _Out_writes_z_(Count) PWCHAR Text,
    _In_ ULONG Count);

typedef struct _UA_RANGE
{
    LONG Minimum;
    LONG Maximum;
    LONG Step;
} UA_RANGE, *PUA_RANGE;

/* Controls of an entity: Size is 1, 2 or 4 bytes; values are signed unless they have one byte of a switch */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaGetControl(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_ PLONG Value);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaSetControl(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _In_ LONG Value);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaGetControlRange(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_ PUA_RANGE Range);

/* Every channel of a node: its number in a request of a program, where one control can stand for all of them */
#define UA_ALL_CHANNELS (-1)

/* Channels that have a control of their own; one that only exists for all of them together counts as one channel */
ULONG
UaCountChannels(
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaGetFeature(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ ULONG Size,
    _Out_ PLONG Value);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaSetFeature(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ ULONG Size,
    _In_ LONG Value);

/* Levels in decibels with 16 binary digits behind the point: volume, and the bass, middle and treble of the tone */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaGetLevel(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _Out_ PLONG Level);

/* The device gets the nearest level that it has */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaSetLevel(
    _In_ PUA_DEVICE Device,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ LONG Level);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaGetLevelRange(
    _In_ PUA_DEVICE Device,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector,
    _Out_ PUA_RANGE Range);

/* Writes the answer to a question for the basic support of a property with the same range for every channel; Returned is the full size if Length is zero */
NTSTATUS
UaDescribeProperty(
    _Out_writes_bytes_to_opt_(Length, *Returned) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG Type,
    _In_ ULONG Channels,
    _In_ const UA_RANGE *Range,
    _Out_ PULONG Returned);

/* Gives a device and its interfaces the name of the product, if the device has one. Programs see them once the filter exists, so this comes first */
_IRQL_requires_(PASSIVE_LEVEL)
VOID
UaNameInterfaces(
    _In_ PUA_DEVICE Device,
    _In_ PDEVICE_OBJECT PhysicalDevice,
    _In_ PCWSTR Reference,
    _In_reads_(Count) const GUID *Categories,
    _In_ ULONG Count);

/* Class 2: the clock source behind the clock of a terminal, and the rates it can have */
_IRQL_requires_(PASSIVE_LEVEL)
PUA_ENTITY
UaFindClock(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Clock);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
UaReadClockRates(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Clock,
    _Out_writes_to_(Capacity, *Count) PUA_RANGE Rates,
    _In_ ULONG Capacity,
    _Out_ PULONG Count);

/* The most transfers that the host controller has at a time */
#define UA_MAXIMUM_TRANSFERS 8

typedef struct _UA_PIPE UA_PIPE, *PUA_PIPE;

typedef struct _UA_TRANSFER
{
    PUA_PIPE Pipe;
    PIRP Irp;
    PURB Urb;
    PUCHAR Buffer;
    /* Output: the bytes to fill, and then those that went out. Input: the bytes that arrived, without gaps */
    ULONG Bytes;
    NTSTATUS Status;
    BOOLEAN Busy;
    /* For the caller */
    LIST_ENTRY Link;
    PVOID Context;
} UA_TRANSFER, *PUA_TRANSFER;

/* A transfer has come back. It is the caller's again until the caller submits it */
typedef
_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
UA_COMPLETED(
    _In_ PVOID Context,
    _In_ PUA_TRANSFER Transfer);

struct _UA_PIPE
{
    PUA_DEVICE Device;
    /* Either a sound stream or a MIDI cable */
    const UA_SETTING *Setting;
    const UA_CABLE *Cable;
    BOOLEAN Input;
    USBD_PIPE_HANDLE Data;
    USBD_PIPE_HANDLE FeedbackPipe;
    ULONG TransferCount;
    ULONG PacketsPerTransfer;
    /* The bytes that go into a transfer on average */
    ULONG NominalBytes;
    UA_COMPLETED *Completed;
    PVOID Context;
    KSPIN_LOCK Lock;
    UA_PACE Pace;
    BOOLEAN Stopping;
    /* Transfers under way and the stop routine share this count; the event is set when it reaches zero */
    LONG Pending;
    KEVENT Idle;
    UA_TRANSFER Transfers[UA_MAXIMUM_TRANSFERS];
    UA_TRANSFER Feedback;
};

/* Whether the packets of a setting are large enough for a rate */
BOOLEAN
UaSettingCarries(
    _In_ PUA_DEVICE Device,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate);

/* Selects the setting and the rate, for transfers of this length; all of them belong to the caller then. The pipe starts stopped */
_IRQL_requires_(PASSIVE_LEVEL)
_Must_inspect_result_
NTSTATUS
UaOpenPipe(
    _In_ PUA_DEVICE Device,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate,
    _In_ ULONG TransferCount,
    _In_ ULONG Milliseconds,
    _In_ UA_COMPLETED *Completed,
    _In_ PVOID Context,
    _Outptr_ PUA_PIPE *Pipe);

/* Opens the endpoint of a MIDI cable; its transfers carry up to one packet */
_IRQL_requires_(PASSIVE_LEVEL)
_Must_inspect_result_
NTSTATUS
UaOpenCable(
    _In_ PUA_DEVICE Device,
    _In_ const UA_CABLE *Cable,
    _In_ ULONG TransferCount,
    _In_ UA_COMPLETED *Completed,
    _In_ PVOID Context,
    _Outptr_ PUA_PIPE *Pipe);

/* Output of sound: decides the size of the packets and sets Bytes */
_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
UaPrepareTransfer(
    _Inout_ PUA_TRANSFER Transfer);

/* Completed is called in any case, possibly before the routine returns. FALSE: the pipe is stopping, and it is not called */
_IRQL_requires_max_(DISPATCH_LEVEL)
BOOLEAN
UaSubmitTransfer(
    _Inout_ PUA_TRANSFER Transfer);

/* Waits until all transfers have come back, either cancelled or played to their end; UaStartPipe makes the pipe usable again */
_IRQL_requires_(PASSIVE_LEVEL)
VOID
UaStopPipe(
    _Inout_ PUA_PIPE Pipe,
    _In_ BOOLEAN Cancel);

_IRQL_requires_(PASSIVE_LEVEL)
VOID
UaStartPipe(
    _Inout_ PUA_PIPE Pipe);

/* Stops the pipe and gives the bandwidth back */
_IRQL_requires_(PASSIVE_LEVEL)
VOID
UaClosePipe(
    _In_ PUA_PIPE Pipe);

#ifdef __cplusplus
}
#endif
