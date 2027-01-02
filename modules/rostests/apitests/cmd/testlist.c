#define STANDALONE
#include <apitest.h>

extern void func_activation(void);
extern void func_attrib(void);
extern void func_block(void);
extern void func_break(void);
extern void func_cd(void);
extern void func_chcp(void);
extern void func_codepage(void);
extern void func_confirm(void);
extern void func_copy(void);
extern void func_ctrlc(void);
extern void func_date(void);
extern void func_dir(void);
extern void func_echo(void);
extern void func_exit(void);
extern void func_fc(void);
extern void func_longcommand(void);
extern void func_mklink(void);
extern void func_mode(void);
extern void func_more(void);
extern void func_move(void);
extern void func_movevolume(void);
extern void func_path(void);
extern void func_prompt(void);
extern void func_pushd(void);
extern void func_redirect(void);
extern void func_script(void);
extern void func_setp(void);
extern void func_time(void);
extern void func_title(void);
extern void func_tree(void);
extern void func_type(void);
extern void func_where(void);

const struct test winetest_testlist[] =
{
    { "activation", func_activation },
    { "attrib", func_attrib },
    { "block", func_block },
    { "break", func_break },
    { "cd", func_cd },
    { "chcp", func_chcp },
    { "codepage", func_codepage },
    { "confirm", func_confirm },
    { "copy", func_copy },
    { "ctrlc", func_ctrlc },
    { "date", func_date },
    { "dir", func_dir },
    { "echo", func_echo },
    { "exit", func_exit },
    { "fc", func_fc },
    { "longcommand", func_longcommand },
    { "mklink", func_mklink },
    { "mode", func_mode },
    { "more", func_more },
    { "move", func_move },
    { "movevolume", func_movevolume },
    { "path", func_path },
    { "prompt", func_prompt },
    { "pushd", func_pushd },
    { "redirect", func_redirect },
    { "script", func_script },
    { "setp", func_setp },
    { "time", func_time },
    { "title", func_title },
    { "tree", func_tree },
    { "type", func_type },
    { "where", func_where },
    { 0, 0 }
};
