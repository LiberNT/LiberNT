/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Fast486 MMX PMADDWD wrapping arithmetic on signed boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include <windef.h>
#include <debug.h>
#include <fast486.h>
#include "opcodes.h"
#include "common.h"
#include "extraops.h"
#include <hostcheck.h>

static FAST486_MOD_REG_RM g_NextModRegRm;
static BOOLEAN g_ExceptionRaised;
static ULONG g_ReadCount;
static ULONG g_ReadAddress;
static ULONG g_ReadSize;
static ULONG g_WriteCount;
static ULONG g_WriteAddress;
static ULONG g_WriteSize;
static ULONGLONG g_WrittenValue;

static VOID TestFast486Exception(PFAST486_STATE State, FAST486_EXCEPTIONS Code)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Code);
    g_ExceptionRaised = TRUE;
}

static BOOLEAN TestFast486ParseModRegRm(PFAST486_STATE State, BOOLEAN AddrSize, PFAST486_MOD_REG_RM Out)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(AddrSize);
    *Out = g_NextModRegRm;
    return TRUE;
}

static BOOLEAN ReadOperand(ULONG Addr, VOID *Buf, ULONG Size)
{
    static const UCHAR Operand[] = {0x13, 0x57, 0x9b, 0xdf, 0x11, 0x22, 0x33, 0x44};
    g_ReadCount++;
    g_ReadAddress = Addr;
    g_ReadSize = Size;
    if (Addr < 0xff8 || Addr >= 0x1000 || Size > 0x1000 - Addr)
        return FALSE;
    memcpy(Buf, Operand + (Addr - 0xff8), Size);
    return TRUE;
}

static BOOLEAN TestFast486ReadModrmDwordOperands(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, ULONG *RegVal, ULONG *RmVal)
{
    UNREFERENCED_PARAMETER(State);
    if (RegVal) *RegVal = 0;
    if (RmVal && ModRegRm->Memory)
        return ReadOperand(ModRegRm->MemoryAddress, RmVal, sizeof(*RmVal));
    if (RmVal) *RmVal = 0;
    return TRUE;
}

static BOOLEAN WriteOperand(ULONG Addr, const VOID *Buf, ULONG Size)
{
    g_WriteCount++;
    g_WriteAddress = Addr;
    g_WriteSize = Size;
    if (Addr < 0xff8 || Addr >= 0x1000 || Size > 0x1000 - Addr)
        return FALSE;
    memcpy(&g_WrittenValue, Buf, Size);
    return TRUE;
}

static BOOLEAN TestFast486WriteModrmDwordOperands(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, BOOLEAN WriteReg, ULONG Value)
{
    UNREFERENCED_PARAMETER(State);
    if (ModRegRm->Memory && !WriteReg)
        return WriteOperand(ModRegRm->MemoryAddress, &Value, sizeof(Value));
    return TRUE;
}

static BOOLEAN TestFast486ReadMemory(PFAST486_STATE State, FAST486_SEG_REGS Seg, ULONG Addr, BOOLEAN InstFetch, VOID *Buf, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Seg);
    return !InstFetch && ReadOperand(Addr, Buf, Size);
}

static BOOLEAN TestFast486WriteMemory(PFAST486_STATE State, FAST486_SEG_REGS Seg, ULONG Addr, VOID *Buf, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Seg);
    return WriteOperand(Addr, Buf, Size);
}

static BOOLEAN TestFast486FetchByte(PFAST486_STATE State, PUCHAR Out)
{
    UNREFERENCED_PARAMETER(State);
    *Out = 0;
    return TRUE;
}

#define Fast486Exception                TestFast486Exception
#define Fast486ParseModRegRm            TestFast486ParseModRegRm
#define Fast486ReadModrmDwordOperands   TestFast486ReadModrmDwordOperands
#define Fast486WriteModrmDwordOperands  TestFast486WriteModrmDwordOperands
#define Fast486ReadMemory               TestFast486ReadMemory
#define Fast486WriteMemory              TestFast486WriteMemory
#define Fast486FetchByte                TestFast486FetchByte
#include "sdk/lib/fast486/pentium_mmx.c"
#undef Fast486FetchByte
#undef Fast486WriteMemory
#undef Fast486ReadMemory
#undef Fast486WriteModrmDwordOperands
#undef Fast486ReadModrmDwordOperands
#undef Fast486ParseModRegRm
#undef Fast486Exception

static VOID ResetHarness(VOID)
{
    memset(&g_NextModRegRm, 0, sizeof(g_NextModRegRm));
    g_ExceptionRaised = FALSE;
    g_ReadCount = 0;
    g_ReadAddress = 0;
    g_ReadSize = 0;
    g_WriteCount = 0;
    g_WriteAddress = 0;
    g_WriteSize = 0;
    g_WrittenValue = 0;
}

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

static void CheckPmaddwd(const char *Name, ULONGLONG Dst, ULONGLONG Src, ULONGLONG Expected)
{
    FAST486_STATE State;
    memset(&State, 0, sizeof(State));
    ResetHarness();
    State.FpuRegisters[0].Mantissa = Dst;
    State.FpuRegisters[1].Mantissa = Src;
    g_NextModRegRm.Register = 0;
    g_NextModRegRm.SecondRegister = 1;
    g_NextModRegRm.Memory = FALSE;

    Fast486ExtOpcodeMmx(&State, 0xF5);
    HOST_CHECK_MSG(!g_ExceptionRaised && State.FpuRegisters[0].Mantissa == Expected,
                   "%s: got 0x%016llx (exc=%u), expected 0x%016llx",
                   Name, (unsigned long long)State.FpuRegisters[0].Mantissa,
                   (unsigned)g_ExceptionRaised, (unsigned long long)Expected);
}

static void CheckUnpack(UCHAR Op, ULONGLONG Expected)
{
    const ULONG Size = Op < 0x68 ? 4 : 8;
    FAST486_STATE State = {0};
    ResetHarness();
    State.SegmentRegs[FAST486_REG_CS].Size = TRUE;
    State.FpuStatus.Top = 7;
    State.FpuTag = 0x3fff;
    State.FpuRegisters[0].Mantissa = 0x88776655ddccbbaaULL;
    g_NextModRegRm.Memory = TRUE;
    g_NextModRegRm.MemoryAddress = 0x1000 - Size;

    Fast486ExtOpcodeMmx(&State, Op);
    HOST_CHECK_MSG(!g_ExceptionRaised && g_ReadCount == 1 && g_ReadAddress == 0x1000 - Size &&
                   g_ReadSize == Size && State.FpuRegisters[0].Mantissa == Expected &&
                   !State.FpuStatus.Top && !State.FpuTag,
                   "0F %02x reads=%u address=%x bytes=%u MM0=%016llx, expected %u bytes and %016llx",
                   (unsigned)Op, (unsigned)g_ReadCount, (unsigned)g_ReadAddress,
                   (unsigned)g_ReadSize, (unsigned long long)State.FpuRegisters[0].Mantissa,
                   (unsigned)Size, (unsigned long long)Expected);
}

static void CheckAccess(UCHAR Op, BOOLEAN Denied)
{
    const BOOLEAN Store = Op == 0x7e || Op == 0x7f;
    const ULONG Size = Op < 0x68 || Op == 0x6e || Op == 0x7e ? 4 : 8;
    const ULONGLONG Initial = 0xddccbbaaddccbbaaULL;
    const ULONGLONG Loaded = Size == 4 ? 0x44332211ULL : 0x44332211df9b5713ULL;
    const ULONGLONG Written = Size == 4 ? (ULONG)Initial : Initial;
    const ULONG Address = Denied ? 0x1000 : 0x1000 - Size;
    FAST486_STATE State = {0};
    ResetHarness();
    State.SegmentRegs[FAST486_REG_CS].Size = TRUE;
    State.FpuStatus.Top = 7;
    State.FpuTag = 0x3fff;
    State.FpuRegisters[0].Mantissa = Initial;
    g_NextModRegRm.Memory = TRUE;
    g_NextModRegRm.MemoryAddress = Address;

    Fast486ExtOpcodeMmx(&State, Op);
    HOST_CHECK_MSG(!g_ExceptionRaised && g_ReadCount == (ULONG)!Store && g_WriteCount == (ULONG)Store &&
                   (Store ? g_WriteSize : g_ReadSize) == Size &&
                   (Store ? g_WriteAddress : g_ReadAddress) == Address &&
                   g_WrittenValue == (Store && !Denied ? Written : 0) &&
                   State.FpuRegisters[0].Mantissa == (Store || Denied ? Initial : Loaded) &&
                   State.FpuStatus.Top == (Denied ? 7u : 0u) && State.FpuTag == (Denied ? 0x3fff : 0),
                   "0F %02x denied=%u TOP=%u tag=%04x MM0=%016llx",
                   (unsigned)Op, (unsigned)Denied, (unsigned)State.FpuStatus.Top,
                   (unsigned)State.FpuTag, (unsigned long long)State.FpuRegisters[0].Mantissa);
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

    CheckUnpack(0x60, 0x44dd33cc22bb11aaULL);
    CheckUnpack(0x61, 0x4433ddcc2211bbaaULL);
    CheckUnpack(0x62, 0x44332211ddccbbaaULL);
    CheckUnpack(0x68, 0x4488337722661155ULL);
    CheckUnpack(0x69, 0x4433887722116655ULL);
    CheckUnpack(0x6a, 0x4433221188776655ULL);

    for (UCHAR i = 0; i < 3; i++)
    {
        CheckAccess(0x60 + i, TRUE);
        CheckAccess(0x68 + i, TRUE);
    }
    for (UCHAR i = 0; i < 2; i++)
    {
        CheckAccess(0x6e + i, TRUE);
        CheckAccess(0x7e + i, TRUE);
        CheckAccess(0x6e + i, FALSE);
        CheckAccess(0x7e + i, FALSE);
    }

    return HOST_CHECK_DONE();
}
