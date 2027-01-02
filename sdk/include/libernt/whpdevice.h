/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Buffered interface between WinHvPlatform and the hypervisor
 */

#pragma once

#define LNT_WHP_DEVICE_NAME L"\\\\.\\LiberNTWhp"
#define LNT_WHP_IOCTL(Code) CTL_CODE(FILE_DEVICE_UNKNOWN, (Code), METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA)
#define IOCTL_WHP_CAPABILITY LNT_WHP_IOCTL(0x800)
#define IOCTL_WHP_SETUP      LNT_WHP_IOCTL(0x801)
#define IOCTL_WHP_PROPERTY   LNT_WHP_IOCTL(0x802)
#define IOCTL_WHP_MAP        LNT_WHP_IOCTL(0x803)
#define IOCTL_WHP_UNMAP      LNT_WHP_IOCTL(0x804)
#define IOCTL_WHP_CREATE_VP  LNT_WHP_IOCTL(0x805)
#define IOCTL_WHP_DELETE_VP  LNT_WHP_IOCTL(0x806)
#define IOCTL_WHP_RUN_VP     LNT_WHP_IOCTL(0x807)
#define IOCTL_WHP_GET_REGS   LNT_WHP_IOCTL(0x808)
#define IOCTL_WHP_SET_REGS   LNT_WHP_IOCTL(0x809)
#define IOCTL_WHP_INTERRUPT  LNT_WHP_IOCTL(0x80A)
#define IOCTL_WHP_GET_PROPERTY LNT_WHP_IOCTL(0x80B)
#define IOCTL_WHP_TRANSLATE LNT_WHP_IOCTL(0x80C)
#define IOCTL_WHP_CANCEL_VP LNT_WHP_IOCTL(0x80D)

#define LNT_WHP_MAX_REGISTERS 512
#define LNT_WHP_MAX_PROPERTY 4096

typedef struct
{
    ULONG64 GuestAddress;
    ULONG64 Size;
    ULONG64 SourceAddress;
    ULONG Flags;
    ULONG Reserved;
} LNT_WHP_MAP;

typedef struct
{
    ULONG Code;
    ULONG Size;
} LNT_WHP_PROPERTY;

typedef struct
{
    ULONG Index;
    ULONG Flags;
} LNT_WHP_VP;

typedef struct
{
    ULONG Index;
    ULONG Count;
} LNT_WHP_REGISTERS;

/* Public WHV_INTERRUPT_CONTROL wire layout. */
typedef struct
{
    ULONG64 Flags;
    ULONG Destination;
    ULONG Vector;
} LNT_WHP_INTERRUPT;

/* Public WHV_REGISTER_VALUE is a 16-byte value. Its memory representation
 * is passed by value. No nested pointers are allowed except SourceAddress
 * on map, which the driver must interpret in the calling process. */
#define LNT_WHP_REGISTER_VALUE_SIZE 16

typedef struct
{
    ULONG64 GuestVirtualAddress;
    ULONG Index;
    ULONG Flags;
} LNT_WHP_TRANSLATE;

typedef struct
{
    ULONG Code;
    ULONG Reserved;
    ULONG64 GuestPhysicalAddress;
} LNT_WHP_TRANSLATION;
