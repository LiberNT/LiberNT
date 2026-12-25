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
/* A translation request of a device: the address it is told to use, or UNIT_BLOCKED */
uint64_t UnitTranslate(uint16_t RequesterId, uint64_t Address);
/* A request to an address the device had translated before */
uint64_t UnitAccessTranslated(uint16_t RequesterId, uint64_t Address);
/* A request to the port or the system management address range: whether it is let through as it is */
unsigned UnitForwardsPort(uint16_t RequesterId);
unsigned UnitForwardsSystemManagement(uint16_t RequesterId);
/* Translations of a page the unit remembers */
unsigned UnitCached(uint16_t DomainId, uint64_t Address);
/* Faults in the log that the driver did not take yet, and whether one was lost because the log was full */
unsigned UnitEvents(void);
unsigned UnitOverflow(void);
/* An entry that is still being written when the log fills up: until it is let go, the log runs and must not be restarted */
void UnitHoldEvents(unsigned Hold);
/* Whether the unit knows the command that makes it forget everything */
void UnitKnowsInvalidateAll(unsigned Known);
/* Takes the power away: the registers and all the unit remembers are lost */
void UnitLosePower(void);
unsigned UnitErrors(void);
