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
extern void func_more(void);
extern void func_reg(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_setx_file_delimiters(void);
extern void func_setx_file_encoding(void);
extern void func_setx_file_eof(void);
extern void func_sort(void);
extern void func_subst(void);
extern void func_takeown(void);
extern void func_timeout(void);
extern void func_tzutil(void);
extern void func_wevtutil(void);
extern void func_wmic(void);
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
    { "more", func_more },
    { "reg", func_reg },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "setx_file_delimiters", func_setx_file_delimiters },
    { "setx_file_encoding", func_setx_file_encoding },
    { "setx_file_eof", func_setx_file_eof },
    { "sort", func_sort },
    { "subst", func_subst },
    { "takeown", func_takeown },
    { "timeout", func_timeout },
    { "tzutil", func_tzutil },
    { "wevtutil", func_wevtutil },
    { "wmic", func_wmic },
    { "xcopy", func_xcopy },
    { 0, 0 }
};
