/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DWARF expression reads and writes only the entries that are on its stack, and jumps only inside itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dbghelp/dwarf.c"
#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

#define HOST_PROCESS ((HANDLE)(ULONG_PTR)0x2000)

static struct cpu Cpu;
static struct module Module;
static struct module_format ModuleFormat;
static struct dwarf2_module_info_s ModuleInfo;
static struct cpu_stack_walk Walk;
static dwarf2_cuhead_t Head;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line,
                const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

static unsigned MapRegister(unsigned Register, const struct module *Owner, BOOL EhFrame)
{
    (void)Owner; (void)EhFrame;
    return Register;
}

static void *FetchRegister(union ctx *Context, unsigned Register, unsigned *Size)
{
    static ULONG64 Value;

    (void)Context;
    Value = 0x1000 + Register;
    *Size = sizeof(Value);
    return &Value;
}

static const char *RegisterName(unsigned Register)
{
    (void)Register;
    return "";
}

BOOL WINAPI ReadProcessMemory(HANDLE Process, LPCVOID Address, LPVOID Buffer, SIZE_T Size, SIZE_T *Read)
{
    (void)Process; (void)Address; (void)Read;
    memset(Buffer, 0x5a, Size);
    return TRUE;
}

BOOL sw_read_mem(struct cpu_stack_walk *StackWalk, DWORD64 Address, void *Buffer, DWORD Size)
{
    (void)StackWalk; (void)Address;
    memset(Buffer, 0x5a, Size);
    return TRUE;
}

static enum location_error Locate(const unsigned char *Code, size_t Size, ULONG_PTR *Value)
{
    dwarf2_traverse_context_t Context = { Code, Code + Size };
    struct location Location;
    enum location_error Error;

    memset(&Location, 0, sizeof(Location));
    Error = compute_location(&Module, &Head, &Context, &Location, HOST_PROCESS, NULL);
    *Value = Location.offset;
    return Error;
}

static ULONG_PTR Evaluate(const unsigned char *Code, size_t Size)
{
    unsigned char Block[256];
    union ctx Context;

    memset(&Context, 0, sizeof(Context));
    Block[0] = (unsigned char)(0x80 | (Size & 0x7f));
    Block[1] = (unsigned char)(Size >> 7);
    memcpy(Block + 2, Code, Size);
    return eval_expression(&Module, &Walk, Block, &Context);
}

#define CHECK_VALUE(Expected, ...) do { \
        static const unsigned char Code[] = { __VA_ARGS__ }; \
        ULONG_PTR Value; \
        enum location_error Error = Locate(Code, sizeof(Code), &Value); \
        HOST_CHECK_MSG(Error == 0 && Value == (ULONG_PTR)(Expected), "location: error %d, value 0x%llx", (int)Error, (unsigned long long)Value); \
        Value = Evaluate(Code, sizeof(Code)); \
        HOST_CHECK_MSG(Value == (ULONG_PTR)(Expected), "frame: value 0x%llx", (unsigned long long)Value); \
    } while (0)

static VOID TestSignedConstants(VOID)
{
    CHECK_VALUE(-1, DW_OP_const1s, 0xff);
    CHECK_VALUE(0x7f, DW_OP_const1s, 0x7f);
    CHECK_VALUE(0xff, DW_OP_const1u, 0xff);
    CHECK_VALUE(-2, DW_OP_const2s, 0xfe, 0xff);
    CHECK_VALUE(0xfffe, DW_OP_const2u, 0xfe, 0xff);
    CHECK_VALUE(-3, DW_OP_const4s, 0xfd, 0xff, 0xff, 0xff);
    CHECK_VALUE(0xfffffffd, DW_OP_const4u, 0xfd, 0xff, 0xff, 0xff);
    CHECK_VALUE(0x10 - 8, DW_OP_lit16, DW_OP_const1s, 0xf8, DW_OP_plus);
}

static VOID TestGoodExpressions(VOID)
{
    ULONG_PTR Value;
    static const unsigned char MemberOffset[] = { DW_OP_plus_uconst, 0x18 };

    CHECK_VALUE(7, DW_OP_lit3, DW_OP_lit4, DW_OP_plus);
    CHECK_VALUE(3, DW_OP_lit3, DW_OP_lit4, DW_OP_drop);
    CHECK_VALUE(3, DW_OP_lit3, DW_OP_lit4, DW_OP_over);
    CHECK_VALUE(2, DW_OP_lit2, DW_OP_lit3, DW_OP_lit4, DW_OP_pick, 2);
    CHECK_VALUE(3, DW_OP_lit2, DW_OP_lit3, DW_OP_lit4, DW_OP_rot);
    CHECK_VALUE(0x5a5a, DW_OP_lit2, DW_OP_deref_size, 2);
    CHECK_VALUE(0x5a5a5a5a5a5a5a5aULL, DW_OP_lit2, DW_OP_deref);

    /* A location starts with one entry of zero */
    HOST_CHECK(Locate(MemberOffset, sizeof(MemberOffset), &Value) == 0 && Value == 0x18);
}

static VOID TestGoodJumps(VOID)
{
    CHECK_VALUE(1, DW_OP_lit1, DW_OP_skip, 1, 0, DW_OP_lit2);
    CHECK_VALUE(2, DW_OP_lit1, DW_OP_skip, 0, 0, DW_OP_lit2);
    CHECK_VALUE(8, DW_OP_lit5, DW_OP_skip, 5, 0, DW_OP_plus_uconst, 3, DW_OP_skip, 3, 0, DW_OP_skip, 0xf8, 0xff);

    CHECK_VALUE(5, DW_OP_lit5, DW_OP_lit1, DW_OP_bra, 1, 0, DW_OP_lit9);
    CHECK_VALUE(9, DW_OP_lit5, DW_OP_lit0, DW_OP_bra, 1, 0, DW_OP_lit9);
    CHECK_VALUE(9, DW_OP_lit5, DW_OP_lit0, DW_OP_bra, 0, 0x80, DW_OP_lit9);
    CHECK_VALUE(12, DW_OP_lit0, DW_OP_lit4, DW_OP_swap, DW_OP_plus_uconst, 3, DW_OP_swap, DW_OP_lit1, DW_OP_minus, DW_OP_dup,
                DW_OP_bra, 0xf6, 0xff, DW_OP_drop);
}

static VOID CheckRefused(const unsigned char *Code, size_t Size, BOOL Location)
{
    ULONG_PTR Value;

    if (Location)
    {
        enum location_error Error = Locate(Code, Size, &Value);
        HOST_CHECK_MSG(Error == loc_err_internal, "error %d", (int)Error);
    }
    else
    {
        Value = Evaluate(Code, Size);
        HOST_CHECK_MSG(Value == 0, "value 0x%llx", (unsigned long long)Value);
    }
}

static VOID TestPushes(BOOL Location)
{
    unsigned char Code[80];

    memset(Code, DW_OP_lit1, sizeof(Code));
    CheckRefused(Code, sizeof(Code), Location);
    memset(Code + 1, DW_OP_dup, sizeof(Code) - 1);
    CheckRefused(Code, sizeof(Code), Location);
}

#define REFUSED(Name, ...) \
    static VOID Name(BOOL Location) \
    { \
        static const unsigned char Code[] = { __VA_ARGS__ }; \
        CheckRefused(Code, sizeof(Code), Location); \
    }

REFUSED(TestDrop, DW_OP_drop, DW_OP_drop, DW_OP_drop, DW_OP_lit1)
REFUSED(TestDropAll, DW_OP_lit1, DW_OP_drop, DW_OP_drop)
REFUSED(TestDup, DW_OP_drop, DW_OP_dup)
REFUSED(TestOver, DW_OP_over)
REFUSED(TestPick, DW_OP_lit1, DW_OP_pick, 200)
REFUSED(TestSwap, DW_OP_swap)
REFUSED(TestRot, DW_OP_lit1, DW_OP_rot)
REFUSED(TestPlus, DW_OP_plus)
REFUSED(TestPlusConstant, DW_OP_drop, DW_OP_plus_uconst, 1)
REFUSED(TestDivide, DW_OP_drop, DW_OP_lit1, DW_OP_div)
REFUSED(TestCompare, DW_OP_drop, DW_OP_lit1, DW_OP_eq)
REFUSED(TestBranch, DW_OP_drop, DW_OP_bra, 0, 0, DW_OP_lit1)
REFUSED(TestWideRead, DW_OP_lit1, DW_OP_deref_size, 200)
REFUSED(TestSkipBeforeStart, DW_OP_lit1, DW_OP_skip, 0xfb, 0xff)
REFUSED(TestBranchBeforeStart, DW_OP_lit2, DW_OP_lit1, DW_OP_bra, 0xfa, 0xff)
REFUSED(TestSkipPastEnd, DW_OP_lit1, DW_OP_skip, 1, 0)
REFUSED(TestBranchPastEnd, DW_OP_lit2, DW_OP_lit1, DW_OP_bra, 0xff, 0x7f)
REFUSED(TestSkipForever, DW_OP_lit1, DW_OP_skip, 0xfd, 0xff)
REFUSED(TestBranchForever, DW_OP_lit2, DW_OP_lit1, DW_OP_bra, 0xfc, 0xff)
REFUSED(TestCutSkip, DW_OP_lit1, DW_OP_skip, 0)

static VOID TestWideWord(BOOL Location)
{
    static const unsigned char Code[] = { DW_OP_lit1, DW_OP_deref };

    if (!Location)
        return;
    Head.word_size = 200;
    CheckRefused(Code, sizeof(Code), Location);
}

static VOID TestEmptyFrameStack(BOOL Location)
{
    static const unsigned char Codes[][3] =
    {
        { DW_OP_dup }, { DW_OP_abs }, { DW_OP_neg }, { DW_OP_not }, { DW_OP_drop }, { DW_OP_deref }, { DW_OP_plus_uconst, 1 },
        { DW_OP_deref_size, 8 }, { DW_OP_bra, 0, 0 },
    };
    ULONG Index;

    if (Location)
        return;
    for (Index = 0; Index < ARRAY_SIZE(Codes); Index++)
        CheckRefused(Codes[Index], 1 + (Codes[Index][0] == DW_OP_plus_uconst || Codes[Index][0] == DW_OP_deref_size) +
                     2 * (Codes[Index][0] == DW_OP_bra), Location);
}

static VOID RunValues(BOOL Unused)
{
    (void)Unused;
    TestSignedConstants();
    TestGoodExpressions();
}

static VOID RunJumps(BOOL Unused)
{
    (void)Unused;
    TestGoodJumps();
}

static VOID Run(const char *Name, VOID (*Test)(BOOL), BOOL Location)
{
    int Status;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        alarm(10);
        Test(Location);
        fflush(stderr);
        _exit(HostCheckFailures != 0);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s (%s) ended with 0x%x", Name, Location ? "location" : "frame", Status);
}

int main(void)
{
    static const struct
    {
        const char *Name;
        VOID (*Test)(BOOL);
    } Tests[] =
    {
        { "pushes", TestPushes }, { "drop", TestDrop }, { "drop all", TestDropAll }, { "dup", TestDup }, { "over", TestOver },
        { "pick", TestPick }, { "swap", TestSwap }, { "rot", TestRot }, { "plus", TestPlus }, { "plus constant", TestPlusConstant },
        { "divide", TestDivide }, { "compare", TestCompare }, { "branch", TestBranch }, { "wide read", TestWideRead },
        { "wide word", TestWideWord }, { "empty stack", TestEmptyFrameStack },
        { "skip before the start", TestSkipBeforeStart }, { "branch before the start", TestBranchBeforeStart },
        { "skip past the end", TestSkipPastEnd }, { "branch past the end", TestBranchPastEnd },
        { "skip forever", TestSkipForever }, { "branch forever", TestBranchForever }, { "cut skip", TestCutSkip },
    };
    ULONG Index;

    Cpu.word_size = 8;
    Cpu.map_dwarf_register = MapRegister;
    Cpu.fetch_context_reg = FetchRegister;
    Cpu.fetch_regname = RegisterName;
    Module.cpu = &Cpu;
    Module.format_info[DFI_DWARF] = &ModuleFormat;
    ModuleFormat.module = &Module;
    ModuleFormat.u.dwarf2_info = &ModuleInfo;
    ModuleInfo.word_size = 8;
    Walk.cpu = &Cpu;
    Head.word_size = 8;

    Run("values", RunValues, TRUE);
    Run("jumps", RunJumps, TRUE);
    for (Index = 0; Index < ARRAY_SIZE(Tests); Index++)
    {
        Run(Tests[Index].Name, Tests[Index].Test, TRUE);
        Run(Tests[Index].Name, Tests[Index].Test, FALSE);
    }
    return HOST_CHECK_DONE();
}
