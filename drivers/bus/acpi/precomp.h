#ifndef _ACPI_PCH_
#define _ACPI_PCH_

#include <stdio.h>

#include <acpi.h>

// ACPI_BIOS_ERROR was defined in acoutput.h, but is
// redefined in bugcodes.h included from the DDK.
#undef ACPI_BIOS_ERROR

#include <libernt/drivers/acpigpio.h>
#include <acpisys.h>
#include <acpi_bus.h>
#include <acpi_drivers.h>
#include <glue.h>
#include <wdmguid.h>
#include <acpiioct.h>
#include <ntintsafe.h>
#include <libernt/hal/acpi_pci.h>
#include <libernt/drivers/acpi/acpipci.h>
#include <libernt/drivers/acpi/acpisystem.h>
#include <libernt/drivers/acpi/acpipm.h>

BOOLEAN
OslInitializeExecQueue(VOID);

#endif /* _ACPI_PCH_ */
