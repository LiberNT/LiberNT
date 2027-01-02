
#define STANDALONE
#include <wine/test.h>

extern void func_clientimc(void);
extern void func_coinit(void);
extern void func_CompositionFollowsFocus(void);
extern void func_CompositionKeepsAcrossLayouts(void);
extern void func_CompositionMessages(void);
extern void func_cuas(void);
extern void func_cuascaretblink(void);
extern void func_cuascomplines(void);
extern void func_cuascompwnd(void);
extern void func_cuaspreservedkey(void);
extern void func_himc(void);
extern void func_ImeProperty(void);
extern void func_imcc(void);
extern void func_ImmDisableLegacyIME(void);
extern void func_ImmEnumInputContext(void);
extern void func_ImmExports(void);
extern void func_ImmGetImeInfoEx(void);
extern void func_ImmIsUIMessage(void);
extern void func_KLID(void);
extern void func_PrivateImmExports(void);
extern void func_StatusWindowNotify(void);
extern void func_JapanImeConvTestA(void);
extern void func_JapanImeConvTestW(void);

const struct test winetest_testlist[] =
{
    { "clientimc", func_clientimc },
    { "coinit", func_coinit },
    { "CompositionFollowsFocus", func_CompositionFollowsFocus },
    { "CompositionKeepsAcrossLayouts", func_CompositionKeepsAcrossLayouts },
    { "CompositionMessages", func_CompositionMessages },
    { "cuas", func_cuas },
    { "cuascaretblink", func_cuascaretblink },
    { "cuascomplines", func_cuascomplines },
    { "cuascompwnd", func_cuascompwnd },
    { "cuaspreservedkey", func_cuaspreservedkey },
    { "himc", func_himc },
    { "ImeProperty", func_ImeProperty },
    { "imcc", func_imcc },
    { "ImmDisableLegacyIME", func_ImmDisableLegacyIME },
    { "ImmEnumInputContext", func_ImmEnumInputContext },
    { "ImmExports", func_ImmExports },
    { "ImmGetImeInfoEx", func_ImmGetImeInfoEx },
    { "ImmIsUIMessage", func_ImmIsUIMessage },
    { "KLID", func_KLID },
    { "PrivateImmExports", func_PrivateImmExports },
    { "StatusWindowNotify", func_StatusWindowNotify },
    { "JapanImeConvTestA", func_JapanImeConvTestA },
    { "JapanImeConvTestW", func_JapanImeConvTestW },
    { 0, 0 }
};
