/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An AVStream device that the tests of ks.sys drive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once


#include "KsTest.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* What the routines of the driver were called with, in the order of the calls */
typedef enum _KAV_EVENT
{
    KavAdd = 1,
    KavStart,
    KavPostStart,
    KavQueryStop,
    KavCancelStop,
    KavStop,
    KavQueryRemove,
    KavCancelRemove,
    KavSurprise,
    KavRemove,
    KavFilterCreate,
    KavFilterClose,
    KavFilterProcess,
    KavFilterReset,
    KavPinCreate,
    KavPinClose,
    KavPinProcess,
    KavPinReset,
    KavPinFormat,
    KavPinState,
    KavPinConnect,
    KavPinDisconnect,
    KavCancelClone,
    KavFrameReturn,
    KavQueryPower,
    KavSetPower,
    KavPinSleep,
    KavPinWake,
    KavFilterSleep,
    KavFilterWake,
    PctAdapterStart,
    PctInit,
    PctService,
    PctNewStream,
    PctStreamGone,
    PctState,
    PctFormat,
    PctAllocate,
    PctFree,
    PctRegister,
    PctUnregister,
    PctPosition,
    PctSilence,
    PctMapping,
    PctRevoke,
    PctWrite,
    PctRead
} KAV_EVENT;

#define KAV_STATES(From, To) (((ULONG)(From) << 4) | (ULONG)(To))

typedef struct _KAV_RECORD
{
    KAV_EVENT Event;
    ULONG Argument;
} KAV_RECORD;

VOID
KavClear(VOID);

VOID
KavLog(
    _In_ KAV_EVENT Event,
    _In_ ULONG Argument);

/* Compares the calls since the last KavClear with the expected ones and forgets them */
VOID
KavExpect_(
    _In_ ULONG Line,
    _In_ ULONG Count,
    _In_reads_(Count) const KAV_RECORD *Records);

#define KavExpect(...) do { static const KAV_RECORD Expected_[] = { __VA_ARGS__ }; KavExpect_(__LINE__, RTL_NUMBER_OF(Expected_), Expected_); } while (0)
#define KavExpectNothing() KavExpect_(__LINE__, 0, NULL)

typedef struct _KAV_DRIVER
{
    PDRIVER_OBJECT Object;
    PDRIVER_OBJECT Lower;
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT Top;
    PKSDEVICE Device;
    NTSTATUS AddStatus;
    BOOLEAN Started;
    IO_STACK_LOCATION Asked;
} KAV_DRIVER, *PKAV_DRIVER;

extern KAV_DRIVER Kav;

/* The device of the next test hangs on a bus of its own; otherwise the system has only been told of it */
extern BOOLEAN KavUseBus;

/* Hooks of the tests into the routines of the driver */
extern VOID (*KavOnAdd)(_In_ PKSDEVICE Device);
extern NTSTATUS KavPinProcessStatus;
extern NTSTATUS KavPinStateStatus;
extern NTSTATUS KavPinFormatStatus;
extern NTSTATUS KavPowerStatus;
extern PKSFILTER KavFilter;
extern PKSPIN KavPins[8];
extern ULONG KavPinsCount;

/* Makes a driver with this entry point, and the device it drives; FALSE skips the test */
BOOLEAN
KavCreateDriver(
    _In_ PDRIVER_INITIALIZE Entry);

/* The same for an AVStream driver with these filters */
BOOLEAN
KavCreate(
    _In_ ULONG FactoriesCount,
    _In_reads_(FactoriesCount) const KSFILTER_DESCRIPTOR *const *Factories);

NTSTATUS
KavStartDevice(VOID);

VOID
KavDelete(VOID);

/* KavCreate and KavStartDevice with one filter that is named by Reference */
BOOLEAN
KavBegin(
    _In_ const KSFILTER_DESCRIPTOR *Filter);

NTSTATUS
KavSendPnp(
    _In_ UCHAR MinorFunction);

typedef struct _KAV_FILE
{
    HANDLE Handle;
    PFILE_OBJECT Object;
} KAV_FILE, *PKAV_FILE;

/* Opens what has this name behind the device */
NTSTATUS
KavOpenName(
    _In_ PCUNICODE_STRING Reference,
    _Out_ PKAV_FILE File);

NTSTATUS
KavOpenFilter(
    _In_ const GUID *Reference,
    _Out_ PKAV_FILE File);

NTSTATUS
KavConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _In_opt_ HANDLE PinToHandle,
    _Out_ PKAV_FILE File);

VOID
KavClose(
    _Inout_ PKAV_FILE File);

NTSTATUS
KavProperty(
    _In_ const KAV_FILE *File,
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ ULONG PinId,
    _Inout_updates_bytes_opt_(Length) PVOID Data,
    _In_ ULONG Length,
    _Out_opt_ PULONG Returned);

NTSTATUS
KavSetState(
    _In_ const KAV_FILE *File,
    _In_ KSSTATE State);

/* A stream request that stays pending until the driver is done with its frames */
typedef struct _KAV_STREAM
{
    KSSTREAM_HEADER Headers[2];
    UCHAR Data[2][64];
    KEVENT Event;
    IO_STATUS_BLOCK IoStatus;
    PIRP Irp;
    NTSTATUS Status;
} KAV_STREAM, *PKAV_STREAM;

VOID
KavStream(
    _Out_ PKAV_STREAM Stream,
    _In_ const KAV_FILE *File,
    _In_ BOOLEAN Write,
    _In_ ULONG Frames,
    _In_ ULONG Used);

BOOLEAN
KavIsDone(
    _In_ PKAV_STREAM Stream);

extern const GUID KavReference;
extern const GUID KavMajor;
extern const GUID KavSub;
extern const GUID KavSpecifier;
extern const KSDATARANGE KavRange;
extern const PKSDATARANGE KavRanges[1];
extern const KSDEVICE_DISPATCH KavDeviceDispatch;
extern const KSFILTER_DISPATCH KavPlainFilter;
extern const KSPIN_DISPATCH KavPinDispatch;

#ifdef __cplusplus
}
#endif
