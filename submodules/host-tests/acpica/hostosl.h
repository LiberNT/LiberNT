/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPICA OS layer of the ACPICA host tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Publishes Dsdt, and Table when not NULL, through an RSDP, XSDT and hardware-reduced FADT built in host memory */
void HostOslBuildTables(void *Dsdt, void *Table);

/* Runs the work AcpiOsExecute queued (notifications), in order, until none is left */
void HostOslRunQueued(void);

/* When set, AcpiOsExecute hands the work to it instead of queueing it, so a test can run it on a thread of its own */
extern void (*HostOslExecuteHook)(ACPI_OSD_EXEC_CALLBACK Function, void *Context);

/* When set, called by a thread about to block on a semaphore it cannot take */
extern void (*HostOslWaitHook)(ACPI_SEMAPHORE Handle);
