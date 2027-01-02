#define STANDALONE
#include <apitest.h>

extern void func_category(void);
extern void func_compartment(void);
extern void func_composition(void);
extern void func_ctfmon(void);
extern void func_editsession(void);
extern void func_hotkeychange(void);
extern void func_inputmode(void);
extern void func_inputmodefocus(void);
extern void func_keyroute(void);
extern void func_langbar(void);
extern void func_langbarmgr(void);
extern void func_layouttip(void);
extern void func_liberpy(void);
extern void func_liberpy_mode(void);
extern void func_liberpy_reg(void);
extern void func_mtaproxy(void);
extern void func_notify(void);
extern void func_owner(void);
extern void func_profilemgr(void);
extern void func_profiles(void);
extern void func_property(void);
extern void func_range(void);
extern void func_selection(void);
extern void func_sinkthreads(void);
extern void func_textedit(void);
extern void func_threadfocus(void);
extern void func_threadmgr(void);
extern void func_tipthread(void);
extern void func_trackprop(void);

const struct test winetest_testlist[] =
{
    { "category", func_category },
    { "compartment", func_compartment },
    { "composition", func_composition },
    { "ctfmon", func_ctfmon },
    { "editsession", func_editsession },
    { "hotkeychange", func_hotkeychange },
    { "inputmode", func_inputmode },
    { "inputmodefocus", func_inputmodefocus },
    { "keyroute", func_keyroute },
    { "langbar", func_langbar },
    { "langbarmgr", func_langbarmgr },
    { "layouttip", func_layouttip },
    { "liberpy", func_liberpy },
    { "liberpy_mode", func_liberpy_mode },
    { "liberpy_reg", func_liberpy_reg },
    { "mtaproxy", func_mtaproxy },
    { "notify", func_notify },
    { "owner", func_owner },
    { "profilemgr", func_profilemgr },
    { "profiles", func_profiles },
    { "property", func_property },
    { "range", func_range },
    { "selection", func_selection },
    { "sinkthreads", func_sinkthreads },
    { "textedit", func_textedit },
    { "threadfocus", func_threadfocus },
    { "threadmgr", func_threadmgr },
    { "tipthread", func_tipthread },
    { "trackprop", func_trackprop },
    { 0, 0 }
};
