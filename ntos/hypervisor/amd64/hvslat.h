/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Second level address translation tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define HV_SLAT_TAG 'lSyH'

ULONG64 HvpSlatAddressLimit(void);
NTSTATUS HvpSlatMapPages(struct pmap *Map, ULONG64 Gpa, const PFN_NUMBER *Pages, ULONG Count, ULONG Access);
NTSTATUS HvpSlatMapDevice(struct pmap *Map, ULONG64 Gpa, ULONG64 Address, ULONG64 Size, ULONG Access);
void HvpSlatUnmap(struct pmap *Map, ULONG64 Gpa, ULONG64 Size);
void HvpSlatFree(struct pmap *Map);
