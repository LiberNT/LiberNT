/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compilation unit for the real classpnp source in the DK-2 harness
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DEBUG_USE_KDPRINT
#define DriverEntry ClasspnpDriverEntry
#include "drivers/storage/class/classpnp/class.c"
#undef DriverEntry
