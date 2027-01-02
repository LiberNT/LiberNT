/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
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
    WhpDr0,
    WhpDr1,
    WhpDr2,
    WhpDr3,
    WhpDr6,
    WhpDr7,

    /* Internal dense slots for the sparse MSR register names. */
    WhpEfer,
    WhpApicBase,
    WhpTsc,
    WhpTscAux,
    WhpKernelGsBase,
    WhpPat,
    WhpSysenterCs,
    WhpSysenterEip,
    WhpSysenterEsp,
    WhpStar,
    WhpLstar,
    WhpCstar,
    WhpSfmask,
    WhpMtrrDefType,
    WhpMtrrFixedFirst,
    WhpMtrrFixedLast = WhpMtrrFixedFirst + 10,
    WhpPendingInterruption,
    WhpInterruptState,
    WhpPendingEvent,
    WhpDeliverability,
    WhpRegisterCount
} WHP_REGISTER_SLOT;

#define WHP_DR7_BREAKPOINT_ENABLES 0xffULL
#define WHP_DR7_GENERAL_DETECT (1ULL << 13)
#define WHP_DR7_RESERVED_ONE (1ULL << 10)

#define WHP_REGISTER_TSC 0x2000
#define WHP_REGISTER_TSC_AUX 0x207b
#define WHP_REGISTER_EFER 0x2001
#define WHP_REGISTER_APIC_BASE 0x2003
#define WHP_REGISTER_KERNEL_GS_BASE 0x2002
#define WHP_REGISTER_PAT 0x2004
#define WHP_REGISTER_SFMASK 0x200b
#define WHP_REGISTER_MTRR_DEF_TYPE 0x200e
#define WHP_REGISTER_MTRR_FIXED_FIRST 0x2070
#define WHP_REGISTER_MTRR_FIXED_LAST 0x207a
#define WHP_REGISTER_PENDING_INTERRUPTION 0x80000000
#define WHP_REGISTER_INTERRUPT_STATE 0x80000001
#define WHP_REGISTER_PENDING_EVENT 0x80000002
#define WHP_REGISTER_DELIVERABILITY 0x80000004
#define WHP_NOTIFY_EXTERNAL_INTERRUPT (1u << 1)
#define WHP_NOTIFY_INTERRUPT_PRIORITY_SHIFT 2
#define WHP_NOTIFY_INTERRUPT_PRIORITY (0xfu << WHP_NOTIFY_INTERRUPT_PRIORITY_SHIFT)
#define WHP_RESET_PAT 0x0007040600070406ULL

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
C_ASSERT(WhpDr0 == 0x21 && WhpDr7 == 0x26);

VOID WhpSvmEnter(WHP_VP_STATE *State, ULONG64 GuestVmcb, ULONG64 HostVmload);
ULONG WhpVmxLaunch(WHP_VP_STATE *State);

ULONG64 WhpGuestCr4Mask(VOID);
VOID WhpCpuidDefaults(ULONG Leaf, INT Cpu[4]);
VOID WhpEmulateCpuid(WHP_VP_STATE *State, UCHAR Length);
BOOLEAN WhpMoveDebugRegister(WHP_VP_STATE *State, ULONG DebugRegister,
                             ULONG GeneralRegister, BOOLEAN Read);
