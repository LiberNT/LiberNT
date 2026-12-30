/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the debugger stopped when a processor cannot take over
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#ifdef KD_SWITCH_SOURCE
#include KD_SWITCH_SOURCE
#include <hostrt.h>
#else
#include <hostrt.h>
#include <debug.h>
#include "kd_switch_unavailable.h"
#endif

int main(void)
{
    HOST_CHECK(KxSwitchKdProcessor(0) == ContinueProcessorReselected);
    HOST_CHECK(KxSwitchKdProcessor(1) == ContinueProcessorReselected);
    HOST_CHECK(KxSwitchKdProcessor(MAXULONG) == ContinueProcessorReselected);
    return HOST_CHECK_DONE();
}
