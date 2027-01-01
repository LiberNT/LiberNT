/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The memory that a request names. It belongs to the caller and may change or go away at any time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* usermemory.c: copies. A request that is shorter than this length is refused, other input comes as a block that the caller frees */
NTSTATUS AfdMemoryError(NTSTATUS Status);
NTSTATUS AfdReadMemory(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode);
NTSTATUS AfdReadRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp, PVOID Request, ULONG Length);
NTSTATUS AfdReadInput(PIRP Irp, PIO_STACK_LOCATION IrpSp, ULONG Tag, PVOID *Input);
NTSTATUS AfdWriteMemory(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode);
NTSTATUS AfdWriteOutput(PIRP Irp, const VOID *Source, ULONG Length);

/* userbuffers.c: memory that stays locked and mapped until it is given back. Of a list of buffers the empty ones are left out,
   and all lengths together fit into a ULONG */
NTSTATUS AfdLockMemory(PVOID Address, ULONG Length, KPROCESSOR_MODE Mode, LOCK_OPERATION Operation, PMDL *Mdl);
NTSTATUS AfdLockBuffers(PAFD_WSABUF Buffers, ULONG Count, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, LOCK_OPERATION Operation, PMDL *First,
                        PULONG Length);
VOID AfdUnlockMemory(PMDL *First);
NTSTATUS AfdReadBuffers(PAFD_WSABUF Buffers, ULONG Index, ULONG Count, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_WSABUF Copy);

/* Sends and receives on a connection have the same request */
NTSTATUS AfdReadStreamRequest(const VOID *Input, ULONG Length, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_RECV_INFO Request);
