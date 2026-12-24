/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An emulated AMD-Vi unit (AMD publication 48882) that keeps what it read until it is told to forget it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>

#define UNIT_READ 1
#define UNIT_WRITE 2
#define UNIT_BLOCKED UINT64_MAX

/* The registers, 16 KB of them; physical addresses are host addresses */
void *UnitRegisters(void);
/* Runs the commands the driver queued */
void UnitRun(void);
/* A request of a device: the physical address it reaches, or UNIT_BLOCKED */
uint64_t UnitAccess(uint16_t RequesterId, uint64_t Address, unsigned Access);
/* Translations of a page the unit remembers */
unsigned UnitCached(uint16_t DomainId, uint64_t Address);
unsigned UnitErrors(void);
