/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations of the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <portcls.h>
#include <windef.h>
#include <wingdi.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <stdunk.h>
#include <usbaudio/usbaudio.h>

#undef UA_TAG
#define UA_TAG '2AsU'

/* The memory of a new object is zero */
PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept;

/* The rates of a clock that the driver offers */
#define MAXIMUM_RATES 32

/* The audio function of one device. The device object and every miniport driver hold a reference */
class CFunction : public IUnknown, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CFunction);
    ~CFunction();

    _IRQL_requires_(PASSIVE_LEVEL)
    NTSTATUS Open(_In_ PDEVICE_OBJECT PhysicalDevice, _In_ PDEVICE_OBJECT Lower);

    /* All streams of a device run at the rate of its clock: the first one sets it, and the others must fit */
    NTSTATUS HoldRate(_In_ ULONG Rate);
    VOID ReleaseRate();

    /* The device has been unplugged */
    VOID Leave() { if (m_Usb != NULL) WriteRelease(&m_Usb->Gone, TRUE); }

    PDEVICE_OBJECT PhysicalDevice() const { return m_PhysicalDevice; }
    PUA_DEVICE Usb() const { return m_Usb; }
    const UA_TOPOLOGY *Topology() const { return m_Topology; }

private:
    PDEVICE_OBJECT m_PhysicalDevice;
    PUA_DEVICE m_Usb;
    PUA_TOPOLOGY m_Topology;
    KMUTEX m_Mutex;
    ULONG m_Rate;
    ULONG m_Streams;
};

/* Whether the driver offers a setting to programs */
EXTERN_C
BOOLEAN
IsOffered(
    _In_ const UA_SETTING *Setting);

/* The filter with the terminals to the outside and the controls */
NTSTATUS
CreateTopologyMiniport(
    _In_ CFunction *Function,
    _Outptr_ PUNKNOWN *Miniport);

/* The filter with the streams. Every streaming terminal has two pins there, in the order of the pins of the topology: one for the programs, and behind it
   the one that leads to the topology filter */
#define STREAM_PIN(Index) (2 * (Index))
#define INNER_PIN(Index) (2 * (Index) + 1)

NTSTATUS
CreateWaveMiniport(
    _In_ CFunction *Function,
    _Outptr_ PUNKNOWN *Miniport);

NTSTATUS
CreateWaveStream(
    _In_ CFunction *Function,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate,
    _In_ PPORTWAVERTSTREAM PortStream,
    _Outptr_ PMINIPORTWAVERTSTREAM *Stream);
