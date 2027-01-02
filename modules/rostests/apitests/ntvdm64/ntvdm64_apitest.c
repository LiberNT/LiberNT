/*
 * PROJECT:     LiberNT API Tests (modules/rostests/apitests/ntvdm64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Unit tests for wow16to64 bidirectional message thunks and
 *              multi-arch x86jit Tier 2 compilers + EFLAGS materialization.
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <wine/test.h>
#include <string.h>
#include <wow16to64.h>
#include <x86jit_riscv64.h>
#include <x86jit_arm64.h>

void func_wow16_msgthunk(void)
{
    WOW16_MSG_THUNK mt;
    HWND fakeCtl = (HWND)(ULONG_PTR)0x12340000ULL;
    HDC  fakeDc  = (HDC)(ULONG_PTR)0x56780000ULL;

    /* WM_COMMAND: 64 -> 16 -> 64 round-trip */
    memset(&mt, 0, sizeof(mt));
    ok(Wow16TranslateMsg64To16(WM_COMMAND, MAKEWPARAM(0x0105, BN_CLICKED), (LPARAM)fakeCtl, &mt),
       "WM_COMMAND 64->16 failed\n");
    ok_hex(mt.Msg16, WM_COMMAND);
    ok_hex(mt.WParam16, 0x0105);
    ok_hex((USHORT)(mt.LParam16 >> 16), BN_CLICKED);
    ok((mt.LParam16 & 0xFFFF) >= 0x0040, "HWND16 must avoid reserved sentinel slots (< 0x40)\n");

    WOW16_MSG_THUNK back;
    memset(&back, 0, sizeof(back));
    ok(Wow16TranslateMsg16To64(mt.Msg16, mt.WParam16, mt.LParam16, &back),
       "WM_COMMAND 16->64 failed\n");
    ok_hex(back.Msg64, WM_COMMAND);
    ok_hex(LOWORD(back.WParam64), 0x0105);
    ok_hex(HIWORD(back.WParam64), BN_CLICKED);
    ok_ptr((PVOID)back.LParam64, fakeCtl);

    /* WM_CTLCOLORSTATIC (0x0138) -> Win16 WM_CTLCOLOR (0x0019) -> 0x0138 */
    memset(&mt, 0, sizeof(mt));
    ok(Wow16TranslateMsg64To16(WM_CTLCOLORSTATIC, (WPARAM)fakeDc, (LPARAM)fakeCtl, &mt),
       "WM_CTLCOLORSTATIC 64->16 failed\n");
    ok_hex(mt.Msg16, 0x0019);
    ok_hex((USHORT)(mt.LParam16 >> 16), 6 /* CTLCOLOR_STATIC */);

    memset(&back, 0, sizeof(back));
    ok(Wow16TranslateMsg16To64(mt.Msg16, mt.WParam16, mt.LParam16, &back),
       "WM_CTLCOLOR 16->64 failed\n");
    ok_hex(back.Msg64, WM_CTLCOLORSTATIC);
    ok_ptr((PVOID)back.WParam64, fakeDc);
    ok_ptr((PVOID)back.LParam64, fakeCtl);

    /* WM_VSCROLL: code=SB_THUMBPOSITION(4), pos=123 */
    memset(&mt, 0, sizeof(mt));
    ok(Wow16TranslateMsg64To16(WM_VSCROLL, MAKEWPARAM(4, 123), (LPARAM)fakeCtl, &mt),
       "WM_VSCROLL 64->16 failed\n");
    ok_hex(mt.WParam16, 4);
    ok_hex((USHORT)(mt.LParam16 & 0xFFFF), 123);
    memset(&back, 0, sizeof(back));
    ok(Wow16TranslateMsg16To64(mt.Msg16, mt.WParam16, mt.LParam16, &back),
       "WM_VSCROLL 16->64 failed\n");
    ok_hex(LOWORD(back.WParam64), 4);
    ok_hex(HIWORD(back.WParam64), 123);
    ok_ptr((PVOID)back.LParam64, fakeCtl);
}

void func_x86jit_multiarch(void)
{
    static const uint8_t k1[] = {
        0x01,0xC8, 0x0F,0xAF,0xC2, 0x0F,0xBC,0xF0, 0x0F,0xBD,0xF8,
        0x31,0xF2, 0x01,0xFA, 0x49, 0x75,0xEE
    };
    uint32_t outBuf[512];
    RISCV64_CAPS rva20 = { 0, 0, 0, 0 };
    RISCV64_CAPS k1Cap = { 1, 1, 1, 1 };
    RV64_T2_STATS st20, st22;

    ok(X86JitTier2CompileRiscv64(k1, sizeof(k1), 0x4014C2U, &rva20, outBuf, 512, &st20) == 1,
       "RV64 RVA20 compile failed\n");
    ok(X86JitTier2CompileRiscv64(k1, sizeof(k1), 0x4014C2U, &k1Cap, outBuf, 512, &st22) == 1,
       "RV64 RVA22+RVV compile failed\n");
    ok_int((int)st22.DeadFlagsElim, 5);
    ok_int((int)st22.ZextsElim, 5);
    ok(st22.RvInsns < st20.RvInsns, "Expected RVA22+Zbb to emit fewer insns than RVA20 (%u vs %u)\n",
       st22.RvInsns, st20.RvInsns);

    /* Verify exact EFLAGS materialization on both RV64 and ARM64 helpers */
    RV64_X86_GDP rvGdp;
    memset(&rvGdp, 0, sizeof(rvGdp));
    rvGdp.Eflags = 0x203U; /* CF=1 */
    rvGdp.LazyOp = RV64_FLAG_INC;
    rvGdp.LazyA  = 0x7FFFFFFFU;
    rvGdp.LazyB  = 1U;
    rvGdp.LazyRes= 0x80000000U;
    Rv64MaterializeEflags(&rvGdp);
    ok_hex((uint32_t)(rvGdp.Eflags & 0x8D5U), 0x895U);

    ARM64_X86_GDP a64Gdp;
    memset(&a64Gdp, 0, sizeof(a64Gdp));
    a64Gdp.Eflags  = 0x202U;
    a64Gdp.LazyOp  = ARM64_FLAG_SUB;
    a64Gdp.LazyA   = 1U;
    a64Gdp.LazyB   = 2U;
    a64Gdp.LazyRes = 0xFFFFFFFFU;
    Arm64MaterializeEflags(&a64Gdp);
    ok_hex((uint32_t)(a64Gdp.Eflags & 0x8D5U), 0x095U);
}
