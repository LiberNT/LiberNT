/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check both write paths and fault retirement of the Fast486 CMPXCHG8B handler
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

static ULONG g_Exception;
static BOOLEAN g_Memory, g_Readable, g_Writable;
static unsigned g_Reads, g_Writes;
static ULONGLONG g_Data;

static VOID
TestFast486Exception(PFAST486_STATE State, FAST486_EXCEPTIONS Code)
{
    UNREFERENCED_PARAMETER(State);
    g_Exception = Code;
}

static BOOLEAN
TestFast486ParseModRegRm(PFAST486_STATE State, BOOLEAN Wide, PFAST486_MOD_REG_RM Operand)
{
    UNREFERENCED_PARAMETER(State);
    if (!Wide)
        abort();
    memset(Operand, 0, sizeof(*Operand));
    Operand->Register = 1;
    Operand->Memory = g_Memory;
    Operand->MemoryAddress = 0x1000;
    return TRUE;
}

static BOOLEAN
TestFast486ReadMemory(PFAST486_STATE State, FAST486_SEG_REGS Segment, ULONG Address, BOOLEAN Fetch,
                      VOID *Buffer, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    if (Fetch || Segment != FAST486_REG_DS || Address != 0x1000 || Size != sizeof(g_Data))
        abort();
    ++g_Reads;
    if (!g_Readable)
        return FALSE;
    memcpy(Buffer, &g_Data, Size);
    return TRUE;
}

static BOOLEAN
TestFast486WriteMemory(PFAST486_STATE State, FAST486_SEG_REGS Segment, ULONG Address, VOID *Buffer, ULONG Size)
{
    UNREFERENCED_PARAMETER(State);
    if (Segment != FAST486_REG_DS || Address != 0x1000 || Size != sizeof(g_Data))
        abort();
    ++g_Writes;
    if (!g_Writable)
        return FALSE;
    memcpy(&g_Data, Buffer, Size);
    return TRUE;
}

#define Fast486Exception     TestFast486Exception
#define Fast486ParseModRegRm TestFast486ParseModRegRm
#define Fast486ReadMemory    TestFast486ReadMemory
#define Fast486WriteMemory   TestFast486WriteMemory
#include "sdk/lib/fast486/pentium_mmx.c"
#undef Fast486WriteMemory
#undef Fast486ReadMemory
#undef Fast486ParseModRegRm
#undef Fast486Exception

static void
Check(unsigned Difference, BOOLEAN Memory, BOOLEAN Readable, BOOLEAN Writable)
{
    FAST486_STATE State = {0};
    const ULONGLONG Input = UINT64_C(0x89abcdef76543210);
    const ULONGLONG Desired = UINT64_C(0xfedcba9801234567);
    const ULONG Low = (ULONG)Input ^ (ULONG)(Difference == 1);
    const ULONG High = (ULONG)(Input >> 32u) ^ (ULONG)(Difference == 2);
    const BOOLEAN Complete = Memory && Readable && Writable;
    const BOOLEAN Match = Difference == 0;
    g_Exception = 0;
    g_Memory = Memory;
    g_Readable = Readable;
    g_Writable = Writable;
    g_Reads = 0;
    g_Writes = 0;
    g_Data = Input;
    State.SegmentRegs[FAST486_REG_CS].Size = TRUE;
    State.GeneralRegs[FAST486_REG_EAX].Long = Low;
    State.GeneralRegs[FAST486_REG_EDX].Long = High;
    State.GeneralRegs[FAST486_REG_EBX].Long = (ULONG)Desired;
    State.GeneralRegs[FAST486_REG_ECX].Long = (ULONG)(Desired >> 32u);
    State.Flags.Zf = !Match;
    Fast486ExtOpcodeGroup0FC7(&State, 0xc7);

    HOST_CHECK_MSG(g_Exception == (ULONG)(Memory ? 0 : FAST486_EXCEPTION_UD) &&
                   g_Reads == (unsigned)Memory && g_Writes == (unsigned)(Memory && Readable) &&
                   State.Flags.Zf == (Complete ? Match : !Match) &&
                   g_Data == (Complete && Match ? Desired : Input) &&
                   State.GeneralRegs[FAST486_REG_EAX].Long == (Complete ? (ULONG)Input : Low) &&
                   State.GeneralRegs[FAST486_REG_EDX].Long == (Complete ? (ULONG)(Input >> 32u) : High) &&
                   State.GeneralRegs[FAST486_REG_EBX].Long == (ULONG)Desired &&
                   State.GeneralRegs[FAST486_REG_ECX].Long == (ULONG)(Desired >> 32u),
                   "difference=%u memory=%u readable=%u writable=%u reads=%u writes=%u ZF=%u",
                   Difference, (unsigned)Memory, (unsigned)Readable, (unsigned)Writable,
                   g_Reads, g_Writes, (unsigned)State.Flags.Zf);
}

int
main(void)
{
    Check(0, FALSE, TRUE, TRUE);
    for (unsigned Difference = 0; Difference < 3; ++Difference)
    {
        Check(Difference, TRUE, TRUE, TRUE);
        Check(Difference, TRUE, TRUE, FALSE);
        Check(Difference, TRUE, FALSE, TRUE);
    }
    return HOST_CHECK_DONE();
}
