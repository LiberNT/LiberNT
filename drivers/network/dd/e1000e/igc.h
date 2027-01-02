/*
 * PROJECT:     LiberNT Intel Gigabit Ethernet Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel 82576 and I225/I226 Ethernet controllers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

BOOLEAN
E1000IgcRecognize(
    _Inout_ PE1000_ADAPTER Adapter);

NDIS_STATUS
E1000IgcResetHardware(
    _Inout_ PE1000_ADAPTER Adapter);

VOID
E1000IgcPrepareQueues(
    _Inout_ PE1000_ADAPTER Adapter);

NDIS_STATUS
E1000IgcStartQueues(
    _Inout_ PE1000_ADAPTER Adapter);

VOID
E1000IgcDetectMsix(
    _Inout_ PE1000_ADAPTER Adapter);

VOID
E1000IgcEnableInterrupts(
    _In_ PE1000_ADAPTER Adapter);

VOID
E1000IgcDisableInterrupts(
    _In_ PE1000_ADAPTER Adapter);

ULONG
E1000IgcAcknowledgeInterrupt(
    _In_ PE1000_ADAPTER Adapter);

VOID
E1000IgcHalt(
    _Inout_ PE1000_ADAPTER Adapter);
