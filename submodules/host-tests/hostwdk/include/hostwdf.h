/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The framework function table of a KMDF driver; a test fills in the entries its source calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static WDFFUNC HostWdfTable[WdfFunctionTableNumEntries];
const WDFFUNC *WdfFunctions = HostWdfTable;
PWDF_DRIVER_GLOBALS WdfDriverGlobals;

#define HostWdfSet(Name, Routine) (HostWdfTable[Name##TableIndex] = (WDFFUNC)(Routine))
