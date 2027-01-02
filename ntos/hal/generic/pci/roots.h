/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI bridge lookup and firmware window registration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN
HalpPciFindRoot(
    _In_ ULONG Segment,
    _In_ UCHAR Bus,
    _Out_opt_ PUSHORT Resolved,
    _Out_opt_ PULONGLONG ConfigBase);

USHORT
HalpPciResolveSegment(
    _In_ UCHAR Bus,
    _In_ BOOLEAN RequireConfig);

BOOLEAN
HalpPciQueryRootBusRange(
    _Out_opt_ PULONG MinBus,
    _Out_opt_ PULONG MaxBus);

VOID
HalpPciAddBootWindow(
    _In_ ULONG Segment,
    _In_ ULONG FirstBus,
    _In_ ULONG LastBus,
    _In_ ULONGLONG BusBase,
    _In_ ULONGLONG CpuBase,
    _In_ ULONGLONG Size,
    _In_ BOOLEAN Io);
