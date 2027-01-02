/* SPDX-License-Identifier: GPL-2.0-or-later */
#define STANDALONE
#include <apitest.h>

extern void func_arm64_chpe(void);
extern void func_arm64ec_stack_probe(void);
extern void func_wow64_startup(void);
extern void func_Wow64AddressLimit(void);
extern void func_Wow64Transition(void);
extern void func_LdrFindResource_U(void);
extern void func_LdrLoadDll(void);
#if defined(_M_IX86) || defined(_M_AMD64)
extern void func_NtContinue(void);
extern void func_UserModeException(void);
#endif
#ifdef _M_ARM64
extern void func_RtlRestoreContextArm64(void);
#endif

const struct test winetest_testlist[] =
{
    { "arm64_chpe", func_arm64_chpe },
    { "arm64ec_stack_probe", func_arm64ec_stack_probe },
    { "wow64_startup", func_wow64_startup },
    { "Wow64AddressLimit", func_Wow64AddressLimit },
    { "Wow64Transition", func_Wow64Transition },
    { "LdrFindResource_U", func_LdrFindResource_U },
    { "LdrLoadDll", func_LdrLoadDll },
#if defined(_M_IX86) || defined(_M_AMD64)
    { "NtContinue", func_NtContinue },
    { "UserModeException", func_UserModeException },
#endif
#ifdef _M_ARM64
    { "RtlRestoreContextArm64", func_RtlRestoreContextArm64 },
#endif
    { 0, 0 }
};
