/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compute list entry offsets without forming a member access through null
 */

#pragma once
#include <stddef.h>

/* The SDK supplies a fallback only if CONTAINING_RECORD is undefined. */
#define CONTAINING_RECORD(address, type, field) \
    ((type *)((char *)(address) - offsetof(type, field)))
