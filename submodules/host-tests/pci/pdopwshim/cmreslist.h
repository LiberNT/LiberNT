/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host declarations for the PCI restart test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef HOSTSHIM_CMRESLIST_H
#define HOSTSHIM_CMRESLIST_H
/* The power sequencing unit never walks resource lists; pci.h only names the
 * descriptor types in prototypes and inline helpers. */
typedef enum _CM_RESOURCE_TYPE {
    CmResourceTypeNull = 0,
    CmResourceTypePort = 1,
    CmResourceTypeInterrupt = 2,
    CmResourceTypeMemory = 3,
    CmResourceTypeMemoryLarge = 0x80 | 3
} CM_RESOURCE_TYPE;

typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR {
    UCHAR Type;
    UCHAR ShareDisposition;
    USHORT Flags;
    union {
        struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory;
        struct { PHYSICAL_ADDRESS Start; ULONG Length; } Port;
        struct { ULONG Level; ULONG Vector; KAFFINITY Affinity; } Interrupt;
        struct { ULONG Length40; } Memory40;
        struct { ULONG Length48; } Memory48;
        struct { ULONG Length64; } Memory64;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;

#define CM_RESOURCE_MEMORY_WINDOW_DECODE 0x40
#define CM_RESOURCE_PORT_WINDOW_DECODE  0x20
#define CM_RESOURCE_INTERRUPT_MESSAGE   0x4
#define CM_RESOURCE_MEMORY_LARGE        0xE0
#define CM_RESOURCE_MEMORY_LARGE_40     0x80
#define CM_RESOURCE_MEMORY_LARGE_48     0x40
#define CM_RESOURCE_MEMORY_LARGE_64     0x20
#define MAXULONG 0xFFFFFFFF

#endif
