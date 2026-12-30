/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter device for the tests of the port drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define PC_IMPLEMENTATION
#define PC_NO_IMPORTS
#include "KsAv.h"
#include <windef.h>
#include <wingdi.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <portcls.h>
#include <dmusicks.h>
#include <stdunk.h>

PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept;

#define PCT_TAG 'tcPK'
#define PIN_STREAM 0
#define PIN_BRIDGE 1

extern const GUID AudioSetId;
extern const GUID RtAudioSetId;
extern PCFILTER_DESCRIPTOR WaveFilter;

typedef NTSTATUS PCT_START(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp, _In_ PRESOURCELIST ResourceList);

/* Starts an adapter device without a filter; KavDelete follows in any case */
BOOLEAN
AdapterRun(
    _In_ PCT_START *Start);

/* Starts an adapter device, whose routine installs a port, and opens its filter; AdapterEnd follows in any case */
BOOLEAN
AdapterBegin(
    _In_ PCT_START *Start,
    _Out_ PKAV_FILE Filter);

VOID
AdapterEnd(
    _Inout_ PKAV_FILE Filter);

/* Makes the port and registers it with the miniport driver */
NTSTATUS
AdapterInstall(
    _In_ REFCLSID ClassId,
    _In_ PUNKNOWN Miniport,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList);

VOID
WaveFormat(
    _Out_ PKSDATAFORMAT_WAVEFORMATEX Format,
    _In_ ULONG Rate);

NTSTATUS
WaveConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _In_ ULONG Interface,
    _In_ ULONG Rate,
    _Out_ PKAV_FILE File);

/* The properties that do not depend on the kind of wave port; MAXULONG leaves the interface open */
VOID
CheckFilter(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG Interface);

/* The properties of the miniport driver itself */
VOID
CheckAutomation(
    _In_ const KAV_FILE *Filter,
    _In_ const KAV_FILE *Pin);

template<typename Class, typename Interface>
NTSTATUS
InstallTest(
    _In_ REFCLSID ClassId,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    Class *Miniport = new(NonPagedPoolNx, PCT_TAG) Class();
    NTSTATUS Status;

    if (Miniport == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Miniport->AddRef();
    Status = AdapterInstall(ClassId, static_cast<Interface *>(Miniport), DeviceObject, Irp, ResourceList);
    Miniport->Release();
    return Status;
}

/* What every test miniport driver does the same way */
#define TEST_MINIPORT_BASICS() \
    STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description) \
    { \
        *Description = &WaveFilter; \
        return STATUS_SUCCESS; \
    } \
    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(_In_ ULONG PinId, _In_ PKSDATARANGE DataRange, _In_ PKSDATARANGE MatchingDataRange, \
                                                  _In_ ULONG OutputBufferLength, _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat, \
                                                  _Out_ PULONG ResultantFormatLength) \
    { \
        UNREFERENCED_PARAMETER(PinId); \
        UNREFERENCED_PARAMETER(DataRange); \
        UNREFERENCED_PARAMETER(MatchingDataRange); \
        UNREFERENCED_PARAMETER(OutputBufferLength); \
        UNREFERENCED_PARAMETER(ResultantFormat); \
        UNREFERENCED_PARAMETER(ResultantFormatLength); \
        return STATUS_NOT_IMPLEMENTED; \
    }

#define TEST_QUERY(Class, Interface) \
    STDMETHODIMP_(NTSTATUS) Class::NonDelegatingQueryInterface(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Result) \
    { \
        if (!IsEqualGUIDAligned(InterfaceId, IID_##Interface)) \
            return CUnknown::NonDelegatingQueryInterface(InterfaceId, Result); \
        *Result = static_cast<Interface *>(this); \
        AddRef(); \
        return STATUS_SUCCESS; \
    }
