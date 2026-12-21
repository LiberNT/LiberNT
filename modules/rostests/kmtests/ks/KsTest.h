/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests the tests of ks.sys send
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <kmt_test.h>
#include <ks.h>
#include <ksi.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef NTSTATUS KST_HANDLER(_In_ PIRP Irp);

/* Runs the handler on a request from kernel mode and returns what it returned */
NTSTATUS
KstIoControl(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Inout_updates_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information);

typedef struct _KST_FILE
{
    HANDLE Handle;
    PFILE_OBJECT Object;
} KST_FILE, *PKST_FILE;

/* A named device of a driver of its own, with a device header */
/* The one open file of the device itself; a second one would take its header */
extern HANDLE KstRoot;

BOOLEAN
KstStartDevice(VOID);

VOID
KstStopDevice(VOID);

/* A request of the I/O manager to the device itself; the handler gets it before it is completed */
NTSTATUS
KstDeviceCall(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _Inout_updates_bytes_opt_(Length) PVOID Output,
    _In_ ULONG Length,
    _Out_ PULONG Information);

/* Opens an object of the class below the device. The handler gets the create request and returns its status; without a file the object is closed again. */
NTSTATUS
KstOpen(
    _In_ KST_HANDLER *Handler,
    _In_ PCWSTR ClassName,
    _In_reads_bytes_(Length) const VOID *Parameters,
    _In_ ULONG Length,
    _Out_opt_ PKST_FILE File);

VOID
KstClose(
    _Inout_ PKST_FILE File);

/* A request to an object that the handler has made */
NTSTATUS
KstObjectCall(
    _In_ const KST_FILE *File,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Inout_updates_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG Information);

/* Requests of KstIoControl name a device of the system from here on: friendly names are read from the key of a PnP device */
BOOLEAN
KstUsePnpDevice(VOID);

VOID
KstReleasePnpDevice(VOID);

/* What the I/O manager passes with every create request */
PIO_SECURITY_CONTEXT
KstSecurityContext(VOID);

#ifdef __cplusplus
}
#endif
