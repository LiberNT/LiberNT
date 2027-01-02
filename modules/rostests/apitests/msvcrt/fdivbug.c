/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the i386 /QIfdiv x87 helper entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

struct mem_result {
    u64 result;
    u32 esp_delta;
    u16 control;
    u16 status;
    u16 tag;
    u16 opcode;
};

struct regn_result {
    u64 v0, v1, v2, v3;
    u32 esp_delta;
    u16 control;
    u16 status;
    u16 tag;
    u16 opcode;
    u32 pad;
    u64 v4, v5, v6, v7;
};

struct x87_probe_state {
    u16 control;
    u16 status;
    u16 tag;
    u16 opcode;
    u64 st0;
};

extern void seed_x87_probe(u16 control, const u64 *input);
extern void probe_x87_state(struct x87_probe_state *out);
extern void save_x87_probe(void *state);
extern void restore_x87_probe(const void *state);
extern void call_adj_mem4cw(struct mem_result *out, FARPROC proc, const u64 *input, u32 operand, u16 control);
extern void call_adj_mem8cw(struct mem_result *out, FARPROC proc, const u64 *input, u64 operand, u16 control);
extern void call_adj_regncw(struct regn_result *out, FARPROC proc, const u64 *inputs, u32 count, u16 control, u32 selector);

#define CW_DEFAULT 0x037f
#define CW_CALLER 0x027f
#define D_SEED 0x3ff4000000000000ULL
#define D_TWO 0x4000000000000000ULL
#define D_THREE 0x4008000000000000ULL
#define D_SIX 0x4018000000000000ULL
#define D_HALF 0x3fe0000000000000ULL

static const u64 Chain[8] = {
    0x4000000000000000ULL, 0x4008000000000000ULL, 0x4014000000000000ULL,
    0x401c000000000000ULL, 0x4026000000000000ULL, 0x402a000000000000ULL,
    0x4031000000000000ULL, 0x4033000000000000ULL
};

static HMODULE Crt;

static FARPROC
Get(const char *Name)
{
    FARPROC Proc = GetProcAddress(Crt, Name);

    ok(Proc != NULL, "%s is not exported\n", Name);
    return Proc;
}

static void
CheckMemoryCallerState(const char *Name,
                       const struct x87_probe_state *Before,
                       const struct x87_probe_state *After)
{
    ok(After->control == Before->control,
       "%s caller control word 0x%x, expected 0x%x\n", Name, After->control, Before->control);
    ok(After->status == Before->status,
       "%s caller status word 0x%x, expected 0x%x\n", Name, After->status, Before->status);
    ok(After->tag == Before->tag,
       "%s caller tag word 0x%x, expected 0x%x\n", Name, After->tag, Before->tag);
    ok(After->st0 == Before->st0,
       "%s caller st(0) 0x%I64x, expected 0x%I64x\n", Name, After->st0, Before->st0);
}

static void
SeedMemoryCaller(struct x87_probe_state *Before)
{
    static const u64 Seed = D_SEED;

    seed_x87_probe(CW_CALLER, &Seed);
    probe_x87_state(Before);
    ok(Before->control == CW_CALLER,
       "memory caller control word 0x%x, expected 0x%x\n", Before->control, CW_CALLER);
    ok(Before->st0 == Seed,
       "memory caller st(0) 0x%I64x, expected 0x%I64x\n", Before->st0, Seed);
}

static void
CallMem4(const char *Name, u64 Input, u32 Operand, u64 Expected)
{
    FARPROC Proc = Get(Name);
    struct mem_result r;
    struct x87_probe_state Before;
    struct x87_probe_state After;

    if (!Proc)
        return;
    memset(&r, 0, sizeof(r));
    r.control = r.status = r.tag = r.opcode = 0xffff;
    r.esp_delta = 0xdeadbeef;
    SeedMemoryCaller(&Before);
    call_adj_mem4cw(&r, Proc, &Input, Operand, CW_DEFAULT);
    probe_x87_state(&After);
    CheckMemoryCallerState(Name, &Before, &After);
    ok(r.result == Expected, "%s result 0x%I64x, expected 0x%I64x\n", Name, r.result, Expected);
    ok(r.esp_delta == 0, "%s ESP delta %d, expected 0\n", Name, (int)r.esp_delta);
    ok(r.control == CW_DEFAULT, "%s control word 0x%x\n", Name, r.control);
}

static void
CallMem8(const char *Name, u64 Input, u64 Operand, u64 Expected)
{
    FARPROC Proc = Get(Name);
    struct mem_result r;
    struct x87_probe_state Before;
    struct x87_probe_state After;

    if (!Proc)
        return;
    memset(&r, 0, sizeof(r));
    r.control = r.status = r.tag = r.opcode = 0xffff;
    r.esp_delta = 0xdeadbeef;
    SeedMemoryCaller(&Before);
    call_adj_mem8cw(&r, Proc, &Input, Operand, CW_DEFAULT);
    probe_x87_state(&After);
    CheckMemoryCallerState(Name, &Before, &After);
    ok(r.result == Expected, "%s result 0x%I64x, expected 0x%I64x\n", Name, r.result, Expected);
    ok(r.esp_delta == 0, "%s ESP delta %d, expected 0\n", Name, (int)r.esp_delta);
    ok(r.control == CW_DEFAULT, "%s control word 0x%x\n", Name, r.control);
}

static void
TestMemoryForms(void)
{
    u64 Saved[14];

    save_x87_probe(Saved);
    CallMem4("_adj_fdiv_m16i", D_SIX, 3, D_TWO);
    CallMem4("_adj_fdivr_m16i", D_SIX, 3, D_HALF);
    CallMem4("_adj_fdiv_m32i", D_SIX, 3, D_TWO);
    CallMem4("_adj_fdivr_m32i", D_SIX, 3, D_HALF);
    CallMem4("_adj_fdiv_m32", D_SIX, 0x40400000u, D_TWO);
    CallMem4("_adj_fdivr_m32", D_SIX, 0x40400000u, D_HALF);
    CallMem8("_adj_fdiv_m64", D_SIX, D_THREE, D_TWO);
    CallMem8("_adj_fdivr_m64", D_SIX, D_THREE, D_HALF);

    ok(GetProcAddress(Crt, "_adj_fdiv_m32@4") == NULL, "_adj_fdiv_m32@4 is exported\n");
    ok(GetProcAddress(Crt, "_adj_fdiv_m64@8") == NULL, "_adj_fdiv_m64@8 is exported\n");
    restore_x87_probe(Saved);
}

static u64
RegValue(const struct regn_result *r, unsigned Index)
{
    switch (Index)
    {
        case 0: return r->v0;
        case 1: return r->v1;
        case 2: return r->v2;
        case 3: return r->v3;
        case 4: return r->v4;
        case 5: return r->v5;
        case 6: return r->v6;
        default: return r->v7;
    }
}

static void
CheckNonPopRow(FARPROC Proc, unsigned Depth, int Reverse, u64 Expected)
{
    static const u64 InputsAtDepth[8] = {
        0x4033000000000000ULL, 0x4031000000000000ULL, 0x402a000000000000ULL,
        0x4026000000000000ULL, 0x401c000000000000ULL, 0x4014000000000000ULL,
        0x4008000000000000ULL, 0x4000000000000000ULL
    };
    struct regn_result r;
    unsigned Selector = Depth * 8 + (Reverse ? 6 : 4);
    unsigned i;

    memset(&r, 0, sizeof(r));
    r.control = r.status = r.tag = r.opcode = 0xffff;
    r.esp_delta = 0xdeadbeef;
    call_adj_regncw(&r, Proc, Chain, 8, CW_DEFAULT, Selector);

    ok(RegValue(&r, Depth) == Expected,
       "_adj_fdiv_r selector %u depth result 0x%I64x, expected 0x%I64x\n",
       Selector, RegValue(&r, Depth), Expected);
    for (i = 0; i < 8; i++)
    {
        if (i != Depth)
            ok(RegValue(&r, i) == InputsAtDepth[i],
               "_adj_fdiv_r selector %u depth %u disturbed to 0x%I64x\n",
               Selector, i, RegValue(&r, i));
    }
    ok(r.opcode == 0x036c, "_adj_fdiv_r selector %u opcode 0x%x, expected 0x036c\n", Selector, r.opcode);
    ok((r.status & 0x0200) == 0, "_adj_fdiv_r selector %u status 0x%x has C1 set\n", Selector, r.status);
    ok(r.control == CW_DEFAULT, "_adj_fdiv_r selector %u control word 0x%x\n", Selector, r.control);
    ok(r.tag == 0, "_adj_fdiv_r selector %u tag word 0x%x\n", Selector, r.tag);
    ok(r.esp_delta == 0, "_adj_fdiv_r selector %u ESP delta %d\n", Selector, (int)r.esp_delta);
}

static void
TestRegisterForms(void)
{
    static const u64 Divide[7] = {
        0x3feca1af286bca1bULL, 0x3fe5e50d79435e51ULL, 0x3fe286bca1af286cULL,
        0x3fd79435e50d7943ULL, 0x3fd0d79435e50d79ULL, 0x3fc435e50d79435eULL,
        0x3fbaf286bca1af28ULL
    };
    static const u64 Reverse[7] = {
        0x3ff1e1e1e1e1e1e2ULL, 0x3ff7627627627627ULL, 0x3ffba2e8ba2e8ba3ULL,
        0x4005b6db6db6db6eULL, 0x400e666666666666ULL, 0x4019555555555555ULL,
        0x4023000000000000ULL
    };
    FARPROC Proc = Get("_adj_fdiv_r");
    struct regn_result r;
    unsigned Depth;

    if (!Proc)
        return;
    for (Depth = 1; Depth <= 7; Depth++)
    {
        CheckNonPopRow(Proc, Depth, 0, Divide[Depth - 1]);
        CheckNonPopRow(Proc, Depth, 1, Reverse[Depth - 1]);
    }

    memset(&r, 0, sizeof(r));
    r.control = r.status = r.tag = r.opcode = 0xffff;
    {
        static const u64 Seed = D_SEED;
        struct x87_probe_state Before;
        struct x87_probe_state After;
        u64 Saved[14];

        save_x87_probe(Saved);
        seed_x87_probe(CW_DEFAULT, &Seed);
        probe_x87_state(&Before);
        ok(Before.st0 == Seed,
           "seeded st(0) 0x%I64x, expected 0x%I64x\n", Before.st0, Seed);
        call_adj_regncw(&r, Proc, Chain, 8, CW_DEFAULT, 7);
        probe_x87_state(&After);
        restore_x87_probe(Saved);
        ok(After.control == Before.control,
           "selector 7 restored control word 0x%x, expected 0x%x\n", After.control, Before.control);
        ok(After.status == Before.status,
           "selector 7 restored status word 0x%x, expected 0x%x\n", After.status, Before.status);
        ok(After.tag == Before.tag,
           "selector 7 restored tag word 0x%x, expected 0x%x\n", After.tag, Before.tag);
        ok(After.st0 == Before.st0,
           "selector 7 restored st(0) 0x%I64x, expected 0x%I64x\n", After.st0, Before.st0);
    }
    ok(r.opcode == 0x06f0, "_adj_fdiv_r selector 7 opcode 0x%x, expected 0x06f0\n", r.opcode);
    ok(r.control == CW_DEFAULT, "_adj_fdiv_r selector 7 control word 0x%x\n", r.control);
    ok(r.esp_delta == 0, "_adj_fdiv_r selector 7 ESP delta %d\n", (int)r.esp_delta);
}

START_TEST(fdivbug)
{
    char Path[MAX_PATH];

    if (GetEnvironmentVariableA("MSVCRT_FDIVBUG_DLL", Path, ARRAYSIZE(Path)))
        Crt = LoadLibraryExA(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    else
        Crt = LoadLibraryExA("msvcrt.dll", NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    ok(Crt != NULL, "msvcrt.dll did not load, error %lu\n", GetLastError());
    if (!Crt)
        return;

    TestMemoryForms();
    TestRegisterForms();
    FreeLibrary(Crt);
}
