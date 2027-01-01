/*
 * PROJECT:     LiberNT application compatibility library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layers of a program in the registry and in the environment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Longest list of layer names with its terminator, in characters */
#define MAX_LAYER_LENGTH    256

/* Where SdbGetPermLayerKeys looks */
#define GPLK_USER           0x1
#define GPLK_MACHINE        0x2

/* Access right that leads a 32-bit process to the keys of the 64-bit system */
ACCESS_MASK Wow64QueryFlag(VOID);
