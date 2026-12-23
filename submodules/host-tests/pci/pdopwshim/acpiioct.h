#ifndef HOSTSHIM_ACPIIOCT_H
#define HOSTSHIM_ACPIIOCT_H
typedef struct _ACPI_INTERFACE_STANDARD2 {
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PVOID InterfaceReference;
    PVOID InterfaceDereference;
} ACPI_INTERFACE_STANDARD2, *PACPI_INTERFACE_STANDARD2;
#endif
