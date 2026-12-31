/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffers of a request, which belong to the caller and may change or go away at any time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* usermemory.c: the input as a block with this tag, which the caller frees */
NTSTATUS AfdReadInput(PIRP Irp, PIO_STACK_LOCATION IrpSp, ULONG Tag, PVOID *Input);
NTSTATUS AfdWriteOutput(PIRP Irp, const VOID *Source, ULONG Length);
