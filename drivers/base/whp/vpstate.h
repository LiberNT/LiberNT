/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Layout of x64 WHP register values
 */

#pragma once

/* WHV_REGISTER_NAME values in the dense register range used by KvikDOS. */
typedef enum
{
    WhpRax = 0,
    WhpRcx = 1,
    WhpRdx = 2,
    WhpRbx = 3,
    WhpRsp = 4,
    WhpRsi = 6,
    WhpRdi = 7,
    WhpRip = 0x10,
    WhpRflags,
    WhpEs,
    WhpCs,
    WhpSs,
    WhpDs,
    WhpFs,
    WhpGs,
    WhpLdtr,
    WhpTr,
    WhpIdtr,
    WhpGdtr,
    WhpCr0,
    WhpCr2,
    WhpCr3,
    WhpCr4,
    WhpCr8,

    /* Internal dense slots for the sparse MSR register names. */
    WhpEfer,
    WhpApicBase,
    WhpRegisterCount
} WHP_REGISTER_SLOT;

#define WHP_REGISTER_EFER 0x2001
#define WHP_REGISTER_APIC_BASE 0x2003

typedef struct
{
    ULONG64 Base;
    ULONG Limit;
    USHORT Selector;
    USHORT Attributes;
} WHP_SEGMENT;

typedef struct
{
    USHORT Reserved[3];
    USHORT Limit;
    ULONG64 Base;
} WHP_DESCRIPTOR_TABLE;

typedef union
{
    ULONG64 Scalar;
    WHP_SEGMENT Segment;
    WHP_DESCRIPTOR_TABLE Table;
    UCHAR Bytes[LNT_WHP_REGISTER_VALUE_SIZE];
} WHP_REGISTER_VALUE;

typedef struct
{
    WHP_REGISTER_VALUE Registers[WhpRegisterCount];
    ULONG Interruptibility;
    UCHAR PendingVector;
    BOOLEAN InterruptPending;
} WHP_VP_STATE;

C_ASSERT(sizeof(WHP_REGISTER_VALUE) == LNT_WHP_REGISTER_VALUE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_SEGMENT, Attributes) == 14);
C_ASSERT(FIELD_OFFSET(WHP_DESCRIPTOR_TABLE, Limit) == 6);
C_ASSERT(FIELD_OFFSET(WHP_DESCRIPTOR_TABLE, Base) == 8);
C_ASSERT(WhpCr8 == 0x20);

VOID WhpSvmEnter(WHP_VP_STATE *State, ULONG64 GuestVmcb, ULONG64 HostVmload);
ULONG WhpVmxLaunch(WHP_VP_STATE *State);

VOID WhpEmulateCpuid(WHP_VP_STATE *State, UCHAR Length);
