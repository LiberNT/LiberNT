/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations of the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _KSDDK_
#include <ntddk.h>
#include <windef.h>
#include <wingdi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <usbaudio/usbaudio.h>

#undef UA_TAG
#define UA_TAG 'sAsU'

/* Length of one transfer with sound, and the number of transfers that the host controller has at a time */
#define TRANSFER_MILLISECONDS 5
#define TRANSFERS 4

/* The filter that ks.sys shows; its pins and nodes have the numbers of those in Shape */
typedef struct _TOPOLOGY
{
    PUA_TOPOLOGY Shape;
    PKSPIN_DESCRIPTOR_EX Pins;
    PKSNODE_DESCRIPTOR Nodes;
    GUID Categories[3];
    KSFILTER_DESCRIPTOR Filter;
} TOPOLOGY, *PTOPOLOGY;

typedef struct _MIDI_INPUT *PMIDI_INPUT;

typedef struct _DEVICE
{
    PUA_DEVICE Usb;
    PTOPOLOGY Topology;
    /* Guards the list of MIDI inputs and the number of their listeners */
    KMUTEX Mutex;
    PMIDI_INPUT MidiInput;
} DEVICE, *PDEVICE;

FORCEINLINE
PDEVICE
GetDevice(
    _In_ PVOID Object)
{
    PDEVICE Device = KsGetDevice(Object)->Context;

    ASSERT(Device != NULL);
    return Device;
}

/* topology.c */
_IRQL_requires_(PASSIVE_LEVEL)
_Must_inspect_result_
NTSTATUS
CreateTopology(
    _In_ PUA_DEVICE Usb,
    _Outptr_ PTOPOLOGY *Topology);

VOID
FreeTopology(
    _In_ PTOPOLOGY Topology);

/* property.c */
extern const KSAUTOMATION_TABLE ConverterAutomation;
extern const KSAUTOMATION_TABLE SelectorAutomation;
extern const KSAUTOMATION_TABLE ToneAutomation;
extern const KSAUTOMATION_TABLE LoudnessAutomation;
extern const KSAUTOMATION_TABLE AutomaticGainAutomation;
extern const KSAUTOMATION_TABLE VolumeAutomation;
extern const KSAUTOMATION_TABLE MuteAutomation;

/* frame.c */
_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
HoldFrame(
    _Inout_ PLIST_ENTRY Frames,
    _In_ PKSPIN_LOCK Lock,
    _In_ PKSSTREAM_POINTER Pointer);

_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
ReleaseFrames(
    _Inout_ PLIST_ENTRY Frames,
    _In_ PKSPIN_LOCK Lock);

/* Gives all frames that wait back with an error */
_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
RefuseFrames(
    _In_ PKSPIN Pin,
    _In_ NTSTATUS Status);

/* stream.c */
extern const KSPIN_DISPATCH SoundPinDispatch;
extern const KSAUTOMATION_TABLE SoundPinAutomation;
extern const KSALLOCATOR_FRAMING_EX SoundFraming;

NTSTATUS
NTAPI
IntersectSound(
    _In_opt_ PVOID Context,
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG DataBufferSize,
    _Out_writes_bytes_to_opt_(DataBufferSize, *DataSize) PVOID Data,
    _Out_ PULONG DataSize);

/* The wave format identifier of a setting, and the size of a container in its data range */
const GUID *
SettingSubtype(
    _In_ const UA_SETTING *Setting);

/* midi.c */
extern const KSPIN_DISPATCH MidiPinDispatch;
extern const KSALLOCATOR_FRAMING_EX MidiFraming;

_IRQL_requires_(PASSIVE_LEVEL)
VOID
FreeMidiInput(
    _Inout_ PDEVICE Device);

NTSTATUS
NTAPI
IntersectMidi(
    _In_opt_ PVOID Context,
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG DataBufferSize,
    _Out_writes_bytes_to_opt_(DataBufferSize, *DataSize) PVOID Data,
    _Out_ PULONG DataSize);
