/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FwArmWritable of the ARMv7 loader, built for Cortex-A9 for bootloader.arm_par_access
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef unsigned long ULONG;
typedef unsigned int ULONG_PTR;
typedef unsigned char BOOLEAN;
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define _ARM_BARRIER_SY 0xF
#define _In_
void __isb(unsigned int);

#include "arm_par_probe.h"

BOOLEAN Probe(ULONG_PTR Address) { return FwArmWritable(Address); }
