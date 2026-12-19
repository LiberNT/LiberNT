/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Structures of streaming requests as 32-bit programs lay them out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <ntintsafe.h>
#include <pseh/pseh2.h>
#include <windef.h>
#include <wingdi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

#define THUNK_TAG 'htsK'

typedef struct _THUNK_EXTENSION
{
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK RemoveLock;
    FAST_MUTEX EventsMutex;
    LIST_ENTRY Events;
} THUNK_EXTENSION, *PTHUNK_EXTENSION;

/* An event that a 32-bit program has enabled: the class driver knows it by the address of the data in the layout of this system */
typedef struct _THUNK_EVENT
{
    LIST_ENTRY ListEntry;
    PFILE_OBJECT FileObject;
    PEPROCESS Process;
    PVOID ClientData;
    PVOID NativeData;
} THUNK_EVENT, *PTHUNK_EVENT;

typedef struct _KSPIN_CONNECT32
{
    KSPIN_INTERFACE Interface;
    KSPIN_MEDIUM Medium;
    ULONG PinId;
    ULONG PinToHandle;
    KSPRIORITY Priority;
} KSPIN_CONNECT32, *PKSPIN_CONNECT32;

typedef struct _KSEVENTDATA32
{
    ULONG NotificationType;
    ULONG Handle;
    ULONG Second;
    ULONG Third;
} KSEVENTDATA32, *PKSEVENTDATA32;

typedef struct _KSSTREAM_HEADER32
{
    ULONG Size;
    ULONG TypeSpecificFlags;
    KSTIME PresentationTime;
    LONGLONG Duration;
    ULONG FrameExtent;
    ULONG DataUsed;
    ULONG Data;
    ULONG OptionsFlags;
} KSSTREAM_HEADER32, *PKSSTREAM_HEADER32;

C_ASSERT(sizeof(KSPIN_CONNECT32) == 64);
C_ASSERT(sizeof(KSPIN_CONNECT) == 72);
C_ASSERT(sizeof(KSEVENTDATA32) == 16);
C_ASSERT(sizeof(KSEVENTDATA) == 32);
C_ASSERT(sizeof(KSSTREAM_HEADER32) == 48);
C_ASSERT(sizeof(KSSTREAM_HEADER) == 56);
C_ASSERT(sizeof(KSRTAUDIO_BUFFER32) == 12);
C_ASSERT(sizeof(KSRTAUDIO_HWREGISTER32) == 32);

/* create.c */
NTSTATUS ThunkCreate(_In_ PIRP Irp);

/* event.c */
NTSTATUS ThunkEnableEvent(_In_ PTHUNK_EXTENSION Extension, _In_ PIRP Irp, _Out_ PBOOLEAN Handled);
NTSTATUS ThunkDisableEvent(_In_ PTHUNK_EXTENSION Extension, _In_ PIRP Irp, _Out_ PBOOLEAN Handled);
VOID ThunkForgetEvents(_In_ PTHUNK_EXTENSION Extension, _In_ PFILE_OBJECT FileObject);

/* property.c */
NTSTATUS ThunkProperty(_In_ PTHUNK_EXTENSION Extension, _In_ PIRP Irp, _Out_ PBOOLEAN Handled);

/* stream.c */
NTSTATUS ThunkStream(_In_ PTHUNK_EXTENSION Extension, _In_ PIRP Irp);

/* ksthunk.c */
NTSTATUS ThunkComplete(_In_ PIRP Irp, _In_ NTSTATUS Status);
NTSTATUS ThunkCallAndWait(_In_ PTHUNK_EXTENSION Extension, _In_ PIRP Irp, _In_opt_ PVOID Input, _In_ ULONG InputLength, _In_opt_ PVOID Output, _In_ ULONG OutputLength);
NTSTATUS ThunkAllocate(_In_ SIZE_T Size, _Outptr_ PVOID *Memory);
VOID ThunkFree(_In_ PVOID Memory);

/* Handles of 32-bit programs are extended with their sign */
FORCEINLINE
HANDLE
ThunkHandle(
    _In_ ULONG Handle)
{
    return (HANDLE)(LONG_PTR)(LONG)Handle;
}
