#define STANDALONE
#include <apitest.h>

extern void func_attrib(void);
extern void func_choice(void);
extern void func_comp(void);
extern void func_eventmanifest(void);
extern void func_fc(void);
extern void func_find(void);
extern void func_forfiles(void);
extern void func_hostname(void);
extern void func_hvpci(void);
extern void func_more(void);
extern void func_reg(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_sort(void);
extern void func_subst(void);
extern void func_takeown(void);
extern void func_timeout(void);
extern void func_timeout_help_values(void);
extern void func_timeout_empty_values(void);
extern void func_timeout_value_whitespace(void);
extern void func_tree(void);
extern void func_tzutil(void);
extern void func_wevtutil(void);
extern void func_wmic(void);
extern void func_where(void);
extern void func_xcopy(void);

const struct test winetest_testlist[] =
{
    { "attrib", func_attrib },
    { "choice", func_choice },
    { "comp", func_comp },
    { "eventmanifest", func_eventmanifest },
    { "fc", func_fc },
    { "find", func_find },
    { "forfiles", func_forfiles },
    { "hostname", func_hostname },
    { "hvpci", func_hvpci },
    { "more", func_more },
    { "reg", func_reg },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "sort", func_sort },
    { "subst", func_subst },
    { "takeown", func_takeown },
    { "timeout", func_timeout },
    { "timeout_help_values", func_timeout_help_values },
    { "timeout_empty_values", func_timeout_empty_values },
    { "timeout_value_whitespace", func_timeout_value_whitespace },
    { "tree", func_tree },
    { "tzutil", func_tzutil },
    { "wevtutil", func_wevtutil },
    { "wmic", func_wmic },
    { "where", func_where },
    { "xcopy", func_xcopy },
    { 0, 0 }
};
