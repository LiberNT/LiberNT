/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the runtime power management test and its display miniport share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define POWER_COMPONENT_OTHER   0
#define POWER_COMPONENT_SHARED  1
#define POWER_COMPONENT_COUNT   2

/* What the miniport does once its shared component is idle */
#define POWER_REQUEST_ACTIVATE  1
#define POWER_REQUEST_LEAVE     2

/* Signaled when the shared component reached the state the request ends in */
#define POWER_EVENT_SHARED      L"KmtestDxgkPowerShared"

/* Values of the miniport's service key */
#define POWER_VALUE_REQUEST L"PowerComponents"
#define POWER_VALUE_PREPARE L"PowerPrepareStep"
#define POWER_VALUE_STARTED L"PowerStartedStep"
#define CAPS_VALUE_QUERIES  L"DriverCapsQueries"
