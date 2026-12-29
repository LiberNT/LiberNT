/*
 * PROJECT:     LiberNT Pool Allocator
 * FILE:        ntoskrnl/nvs/pool/backing/resident.c
 * PURPOSE:     Backing for the precommitted resident pool
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "../include/poolenv.h"
#include "../include/poolva.h"
#include "../include/poolback.h"

static
NTSTATUS
PoolBackResidentCommit(
    _In_opt_ PVOID Context,
    _In_ PVOID Base,
    _In_ SIZE_T Bytes)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Base);
    UNREFERENCED_PARAMETER(Bytes);
    return STATUS_SUCCESS;
}

static
VOID
PoolBackResidentDecommit(
    _In_opt_ PVOID Context,
    _In_ PVOID Base,
    _In_ SIZE_T Bytes)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Base);
    UNREFERENCED_PARAMETER(Bytes);
}

VOID
PoolBackResidentBacking(
    _Out_ PPOOL_BACKING Backing)
{
    Backing->Commit = PoolBackResidentCommit;
    Backing->Decommit = PoolBackResidentDecommit;
    Backing->Context = NULL;
}
