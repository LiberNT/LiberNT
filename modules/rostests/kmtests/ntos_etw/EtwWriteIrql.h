/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EtwWrite from raised IRQL, shared definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static const GUID KmtEtwIrqlProviderGuid = { 0x3c1b5e7a, 0x2d94, 0x4f0e, { 0x8a, 0x6b, 0x71, 0xc2, 0x0d, 0x95, 0xe4, 0x18 } };

#define KMT_ETW_IRQL_DISPATCH_EVENT 1
#define KMT_ETW_IRQL_HIGH_EVENT     2
#define KMT_ETW_IRQL_PAYLOAD0       0x45545731UL
#define KMT_ETW_IRQL_PAYLOAD1       0x49524F4CUL
