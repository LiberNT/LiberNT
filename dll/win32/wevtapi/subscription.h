/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Deliver new events to subscribers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "eventquery.h"

typedef struct _SUBSCRIPTION SUBSCRIPTION, *PSUBSCRIPTION;

BOOL
ReadSubscription(
    _Inout_ PSUBSCRIPTION Subscription,
    _In_ DWORD Size,
    _Out_writes_to_(Size, *Count) EVT_HANDLE *Events,
    _Out_ PDWORD Count);

VOID
CancelSubscription(
    _Inout_ PSUBSCRIPTION Subscription);

VOID
CloseSubscription(
    _Inout_ PSUBSCRIPTION Subscription);

VOID
ReleaseSubscription(
    _In_opt_ PSUBSCRIPTION Subscription);

PEVENT_QUERY
GetSubscriptionQuery(
    _In_ const SUBSCRIPTION *Subscription);
