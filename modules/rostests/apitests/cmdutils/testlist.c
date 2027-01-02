#define STANDALONE
#include <apitest.h>

extern void func_where_option_errors(void);
extern void func_attrib(void);
extern void func_chkdsk(void);
extern void func_choice(void);
extern void func_choice_extended_keys(void);
extern void func_choice_pipe_input(void);
extern void func_choice_timeout_values(void);
extern void func_clip(void);
extern void func_comp(void);
extern void func_dbgprint(void);
extern void func_doskey(void);
extern void func_comp_oem_case(void);
extern void func_comp_quoted_switches(void);
extern void func_eventmanifest(void);
extern void func_fc(void);
extern void func_fc_text_boundaries(void);
extern void func_find(void);
extern void func_find_pipe_input(void);
extern void func_find_text_detection(void);
extern void func_forfiles(void);
extern void func_help(void);
extern void func_forfiles_masks(void);
extern void func_forfiles_dates(void);
extern void func_hostname(void);
extern void func_more(void);
extern void func_more_pipe_input(void);
extern void func_more_bom_only(void);
extern void func_reg(void);
extern void func_format(void);
extern void func_replace(void);
extern void func_retired(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_setx_file_delimiters(void);
extern void func_setx_file_encoding(void);
extern void func_setx_file_eof(void);
extern void func_sort(void);
extern void func_sort_file_output(void);
extern void func_subst(void);
extern void func_takeown(void);
extern void func_where_environment(void);
extern void func_where_detail_format(void);
extern void func_timeout(void);
extern void func_timeout_help_values(void);
extern void func_timeout_empty_values(void);
extern void func_timeout_value_whitespace(void);
extern void func_tree(void);
extern void func_tzutil(void);
extern void func_wevtutil(void);
extern void func_wmic(void);
extern void func_where(void);
extern void func_where_absolute(void);
extern void func_where_relative(void);
extern void func_where_recursive_case(void);
extern void func_where_qualified(void);
extern void func_xcopy(void);
extern void func_where_match_order(void);

const struct test winetest_testlist[] =
{
    { "where_option_errors", func_where_option_errors },
    { "attrib", func_attrib },
    { "chkdsk", func_chkdsk },
    { "choice", func_choice },
    { "choice_extended_keys", func_choice_extended_keys },
    { "choice_pipe_input", func_choice_pipe_input },
    { "choice_timeout_values", func_choice_timeout_values },
    { "clip", func_clip },
    { "comp", func_comp },
    { "dbgprint", func_dbgprint },
    { "doskey", func_doskey },
    { "comp_oem_case", func_comp_oem_case },
    { "comp_quoted_switches", func_comp_quoted_switches },
    { "eventmanifest", func_eventmanifest },
    { "fc", func_fc },
    { "fc_text_boundaries", func_fc_text_boundaries },
    { "find", func_find },
    { "find_pipe_input", func_find_pipe_input },
    { "find_text_detection", func_find_text_detection },
    { "forfiles", func_forfiles },
    { "help", func_help },
    { "forfiles_masks", func_forfiles_masks },
    { "forfiles_dates", func_forfiles_dates },
    { "hostname", func_hostname },
    { "more", func_more },
    { "more_pipe_input", func_more_pipe_input },
    { "more_bom_only", func_more_bom_only },
    { "reg", func_reg },
    { "format", func_format },
    { "replace", func_replace },
    { "retired", func_retired },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "setx_file_delimiters", func_setx_file_delimiters },
    { "setx_file_encoding", func_setx_file_encoding },
    { "setx_file_eof", func_setx_file_eof },
    { "sort", func_sort },
    { "sort_file_output", func_sort_file_output },
    { "subst", func_subst },
    { "takeown", func_takeown },
    { "where_environment", func_where_environment },
    { "where_detail_format", func_where_detail_format },
    { "timeout", func_timeout },
    { "timeout_help_values", func_timeout_help_values },
    { "timeout_empty_values", func_timeout_empty_values },
    { "timeout_value_whitespace", func_timeout_value_whitespace },
    { "tree", func_tree },
    { "tzutil", func_tzutil },
    { "wevtutil", func_wevtutil },
    { "wmic", func_wmic },
    { "where", func_where },
    { "where_absolute", func_where_absolute },
    { "where_relative", func_where_relative },
    { "where_recursive_case", func_where_recursive_case },
    { "where_qualified", func_where_qualified },
    { "xcopy", func_xcopy },
    { "where_match_order", func_where_match_order },
    { 0, 0 }
};
