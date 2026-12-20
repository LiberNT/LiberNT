/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Environment for compiling the HAL CMOS routines against a fake CMOS
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef HALCMOS_TEST_HAL_H
#define HALCMOS_TEST_HAL_H

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#define NTAPI
#define IN
#define OUT
#define VOID void
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define _In_reads_bytes_(x)
#define _Out_writes_bytes_(x)
#define _Out_writes_z_(x)
#define _Requires_lock_held_(x)
#define CODE_SEG(x)
#define ASSERT(x) assert(x)
#define _stricmp strcasecmp

typedef unsigned char UCHAR, BOOLEAN, *PUCHAR;
typedef char CHAR, *PCH;
typedef short CSHORT;
typedef unsigned short USHORT;
typedef uint32_t ULONG;
typedef void *PVOID;

typedef struct _TIME_FIELDS
{
    CSHORT Year;
    CSHORT Month;
    CSHORT Day;
    CSHORT Hour;
    CSHORT Minute;
    CSHORT Second;
    CSHORT Milliseconds;
    CSHORT Weekday;
} TIME_FIELDS, *PTIME_FIELDS;

typedef enum _ARC_CODES
{
    ESUCCESS,
    ENOENT = 12,
    ENOMEM = 13
} ARC_CODES;
typedef ULONG ARC_STATUS;

#define MACHINE_TYPE_ISA 0x0000
#define CMOS_CONTROL_PORT (PUCHAR)0x70
#define CMOS_DATA_PORT (PUCHAR)0x71
#define RTC_REGISTER_A 0x0A
#define RTC_REG_A_UIP 0x80
#define RTC_REGISTER_B 0x0B

extern ULONG HalpBusType;

FORCEINLINE
UCHAR
BCD_INT(
    _In_ UCHAR Bcd)
{
    return ((Bcd & 0xF0) >> 4) * 10 + (Bcd & 0x0F);
}

FORCEINLINE
UCHAR
INT_BCD(
    _In_ CSHORT Int)
{
    return ((Int / 10) << 4) + (Int % 10);
}

UCHAR READ_PORT_UCHAR(PUCHAR Port);
VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value);
VOID HalpAcquireCmosSpinLock(VOID);
VOID HalpReleaseCmosSpinLock(VOID);
BOOLEAN NTAPI HalpIsCmosRtcPresent(VOID);

#endif
