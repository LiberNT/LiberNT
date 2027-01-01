/*
 * PROJECT:     LiberNT EventLog File Library
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Agreement between the event log service and wevtapi about change notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Tag bit of an event handle given to NotifyChangeEventLog: leave the event set instead of pulsing it */
#define EVENTLOG_NOTIFY_KEEP 1
