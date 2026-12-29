/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Fast486 MMX PMADDWD wrapping arithmetic on signed boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef uint8_t BOOLEAN, UCHAR;
typedef int8_t CHAR;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int32_t INT, LONG;
typedef uint32_t ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG, *PULONGLONG;

#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NO_LOCK_PREFIX() do { } while (0)
#define FAST486_OPCODE_HANDLER(name) static VOID name(PFAST486_STATE State, UCHAR Opcode)

enum {
    FAST486_REG_CS = 0,
    FAST486_PREFIX_ADSIZE = 1,
    FAST486_PREFIX_SEG = 2,
    FAST486_EXCEPTION_UD = 6
};

typedef struct _FAST486_FPU_DATA_REG {
    ULONGLONG Mantissa;
    USHORT Exponent;
    UCHAR Sign;
} FAST486_FPU_DATA_REG;

typedef struct _FAST486_MOD_REG_RM {
    ULONG Register;
    ULONG SecondRegister;
    BOOLEAN Memory;
    ULONG MemoryAddress;
} FAST486_MOD_REG_RM, *PFAST486_MOD_REG_RM;

typedef struct _FAST486_STATE {
    struct { BOOLEAN Size; } SegmentRegs[1];
    ULONG PrefixFlags;
    ULONG SegmentOverride;
    struct { ULONG Top; } FpuStatus;
    USHORT FpuTag;
    FAST486_FPU_DATA_REG FpuRegisters[8];
    FAST486_MOD_REG_RM NextModRegRm;
    BOOLEAN ExceptionRaised;
} FAST486_STATE, *PFAST486_STATE;

static VOID Fast486Exception(PFAST486_STATE State, ULONG Code)
{
    UNREFERENCED_PARAMETER(Code);
    State->ExceptionRaised = TRUE;
}

static BOOLEAN Fast486ParseModRegRm(PFAST486_STATE State, BOOLEAN AddrSize, PFAST486_MOD_REG_RM Out)
{
    UNREFERENCED_PARAMETER(AddrSize);
    *Out = State->NextModRegRm;
    return TRUE;
}

static BOOLEAN Fast486ReadModrmDwordOperands(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, ULONG *RegVal, ULONG *RmVal)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(ModRegRm);
    if (RegVal) *RegVal = 0;
    if (RmVal) *RmVal = 0;
    return TRUE;
}

static BOOLEAN Fast486WriteModrmDwordOperands(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, BOOLEAN WriteReg, ULONG Value)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(ModRegRm);
    UNREFERENCED_PARAMETER(WriteReg);
    UNREFERENCED_PARAMETER(Value);
    return TRUE;
}

static BOOLEAN Fast486ReadMemory(PFAST486_STATE State, ULONG Seg, ULONG Addr, BOOLEAN InstFetch, VOID *Buf, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Seg);
    UNREFERENCED_PARAMETER(Addr);
    UNREFERENCED_PARAMETER(InstFetch);
    memset(Buf, 0, Size);
    return TRUE;
}

static BOOLEAN Fast486WriteMemory(PFAST486_STATE State, ULONG Seg, ULONG Addr, VOID *Buf, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Seg);
    UNREFERENCED_PARAMETER(Addr);
    UNREFERENCED_PARAMETER(Buf);
    UNREFERENCED_PARAMETER(Size);
    return TRUE;
}

static BOOLEAN Fast486FetchByte(PFAST486_STATE State, UCHAR *Out)
{
    UNREFERENCED_PARAMETER(State);
    *Out = 0;
    return TRUE;
}

#define FAST486_REG_DS 0

#include "pmaddwd_code.h"

static ULONGLONG PackWords(SHORT w0, SHORT w1, SHORT w2, SHORT w3)
{
    return ((ULONGLONG)(USHORT)w0) |
           (((ULONGLONG)(USHORT)w1) << 16) |
           (((ULONGLONG)(USHORT)w2) << 32) |
           (((ULONGLONG)(USHORT)w3) << 48);
}

static ULONGLONG PackDwords(ULONG d0, ULONG d1)
{
    return ((ULONGLONG)d0) | (((ULONGLONG)d1) << 32);
}

static int g_Checks = 0;
static int g_Failures = 0;

static void CheckPmaddwd(const char *Name, ULONGLONG Dst, ULONGLONG Src, ULONGLONG Expected)
{
    FAST486_STATE State;
    memset(&State, 0, sizeof(State));
    State.FpuRegisters[0].Mantissa = Dst;
    State.FpuRegisters[1].Mantissa = Src;
    State.NextModRegRm.Register = 0;
    State.NextModRegRm.SecondRegister = 1;
    State.NextModRegRm.Memory = FALSE;

    Fast486ExtOpcodeMmx(&State, 0xF5);
    g_Checks++;

    if (State.ExceptionRaised || State.FpuRegisters[0].Mantissa != Expected)
    {
        fprintf(stderr, "FAIL %s: got 0x%016llx (exc=%u), expected 0x%016llx\n",
                Name,
                (unsigned long long)State.FpuRegisters[0].Mantissa,
                (unsigned)State.ExceptionRaised,
                (unsigned long long)Expected);
        g_Failures++;
    }
}

int main(void)
{
    /* Lane 0 boundary: (-32768 * -32768) + (-32768 * -32768) wraps to 0x80000000 */
    CheckPmaddwd("lane0_min16_wrap",
                 PackWords(-32768, -32768, 0, 0),
                 PackWords(-32768, -32768, 0, 0),
                 PackDwords(0x80000000U, 0x00000000U));

    /* Lane 1 boundary: (-32768 * -32768) + (-32768 * -32768) wraps to 0x80000000 */
    CheckPmaddwd("lane1_min16_wrap",
                 PackWords(0, 0, -32768, -32768),
                 PackWords(0, 0, -32768, -32768),
                 PackDwords(0x00000000U, 0x80000000U));

    /* Both lanes simultaneously at the -32768 boundary */
    CheckPmaddwd("both_lanes_min16_wrap",
                 PackWords(-32768, -32768, -32768, -32768),
                 PackWords(-32768, -32768, -32768, -32768),
                 PackDwords(0x80000000U, 0x80000000U));

    /* -32767 control: (-32767*-32767)*2 = 2147352578 = 0x7FFE0002 (no wrap) */
    CheckPmaddwd("minus_32767_control",
                 PackWords(-32767, -32767, -32767, -32768),
                 PackWords(-32767, -32767, -32767, -32768),
                 PackDwords(0x7FFE0002U, 0x7FFF0001U));

    /* Mixed-sign controls */
    CheckPmaddwd("mixed_sign_boundary",
                 PackWords(-32768, 32767, 32767, -32768),
                 PackWords(-32768, -32768, 32767, 32767),
                 PackDwords(0x00008000U, 0xFFFF8001U));

    CheckPmaddwd("mixed_sign_small",
                 PackWords(-1, 2, -100, 300),
                 PackWords(3, -4, 5, -2),
                 PackDwords((ULONG)(-11), (ULONG)(-1100)));

    printf("fast486.pmaddwd: %d / %d\n", g_Checks, g_Failures);
    return g_Failures ? 1 : 0;
}
