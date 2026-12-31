
#define STANDALONE
#include <apitest.h>

extern void func__ecvt(void);
extern void func__finite(void);
extern void func__gcvt(void);
extern void func__fpclass(void);
extern void func___iscsym(void);
extern void func__abs64(void);
extern void func__i64toa(void);
extern void func__itoa(void);
extern void func__fcvt(void);
extern void func__atoi(void);
extern void func__atof(void);
extern void func__ltoa(void);
extern void func__ltoa_s(void);
extern void func__i64toa_s(void);
extern void func__ultoa_s(void);
extern void func__ui64toa_s(void);
extern void func__atodbl(void);
extern void func__atoldbl(void);
extern void func__ecvt_s(void);
extern void func__strtoi64(void);
extern void func__itoa_s(void);
extern void func_isascii(void);
extern void func_isctype(void);
extern void func__ismbcsymbol(void);
extern void func__ismbcl012(void);
extern void func__isnan(void);
extern void func__mbsntcnt(void);
extern void func__mbctocase(void);
extern void func__mbsspn(void);
extern void func__mbscspn(void);
extern void func__mbsrev(void);
extern void func__mbschr(void);
extern void func__mbslen(void);
extern void func__mbsnlen(void);
extern void func__mbsnbcmp(void);
extern void func__mbsnextc(void);
extern void func__mbsnicmp(void);
extern void func__mbsdec(void);
extern void func__mbsncpy(void);
extern void func__mbcsjis(void);
extern void func__mbbconv(void);
extern void func__mbclen(void);
extern void func__mbscoll(void);
extern void func__mbstok(void);
extern void func__ismbclegal(void);
extern void func__ismbckana(void);
extern void func__ismbcdigit(void);
extern void func__ismbcalnum(void);
extern void func__ismbclower(void);
extern void func__ismbcspace(void);
extern void func__ismbcupper(void);
extern void func__ismbcprint(void);
extern void func__ismbcgraph(void);
extern void func__ismbcpunct(void);
extern void func__mbsnbcpy_s(void);
extern void func__mbsncoll(void);
extern void func__mbsbtype(void);
extern void func__mbbtype(void);
extern void func__mbsdup(void);
extern void func__makepath(void);
extern void func__mbsinc(void);
extern void func__mbsnbcnt(void);
extern void func__mbsnbcat(void);
extern void func__mbsnbset(void);
extern void func__mbsnbcpy(void);
extern void func__rotl(void);
extern void func__swab(void);
extern void func__mbsncat(void);
extern void func__mbscat_s(void);
extern void func__mbscpy_s(void);
extern void func__mbscase_s(void);
extern void func__mbsnset(void);
extern void func__mbsset(void);
extern void func__mbscat(void);
extern void func__mbscpy(void);
extern void func__mbsnbicoll(void);
extern void func__stricoll(void);
extern void func__mbscmp(void);
extern void func__mbccpy(void);
extern void func__ismbcalpha(void);
extern void func__mbsnbcoll(void);
extern void func__mbsninc(void);
extern void func__mbsncmp(void);
extern void func__mbsncoll_l(void);
extern void func__mbsrchr(void);
extern void func__mbspbrk(void);
extern void func__mbsstr(void);
extern void func__mbslwrupr(void);
extern void func__mbsnbicmp(void);
extern void func__strnset_s(void);
extern void func__memicmp(void);
extern void func__mbsicmp(void);
extern void func__read(void);
extern void func__mbsnbcat_s(void);
extern void func__ismbbclass(void);
extern void func__searchenv(void);
extern void func__snprintf(void);
extern void func__snwprintf(void);
extern void func__stricmp(void);
extern void func__strerror_s(void);
extern void func_underscore_case(void);
extern void func__strlwr(void);
extern void func__strlwrupr_s(void);
extern void func__strnicmp(void);
extern void func__strset_s(void);
extern void func__umask_s(void);
extern void func__lsearch_s(void);
extern void func__chvalidator(void);
extern void func__mbsncpy_s(void);
extern void func__mbsninc_l(void);
extern void func__strnset(void);
extern void func__strrev(void);
extern void func__strset(void);
extern void func__wcsrev(void);
extern void func__wcsset(void);
extern void func__wcsnset(void);
extern void func_secure_fltcvt(void);
extern void func_secure_string(void);
extern void func_secure_memory(void);
extern void func_secure_case(void);
extern void func_secure_intcvt(void);
extern void func_secure_env(void);
extern void func_secure_error(void);
extern void func_secure_token(void);
extern void func_secure_printf(void);
extern void func_secure_vprintf(void);
extern void func_secure_streamprintf(void);
extern void func_secure_consoleprintf(void);
extern void func_secure_scanf(void);
extern void func_secure_consoleinput(void);
extern void func_secure_streaminput(void);
extern void func_secure_path(void);
extern void func_secure_file(void);
extern void func_secure_time(void);
extern void func_secure_search(void);
extern void func_secure_mbchar(void);
extern void func_secure_mbstring(void);
extern void func_secure_ftime(void);
extern void func_secure_wcsstring(void);
extern void func__strupr(void);
extern void func__ui64toa(void);
extern void func__ultoa(void);
extern void func__vscprintf(void);
extern void func__vscwprintf(void);
extern void func__vsnprintf(void);
extern void func__vsnwprintf(void);
extern void func__wcsicmp(void);
extern void func___wcsncnt(void);
extern void func___wcserror_s(void);
extern void func__wcsset_s(void);
extern void func__wcslwr(void);
extern void func__wcsnicmp(void);
extern void func__wcsupr(void);
extern void func__wsystem(void);
extern void func__mbstrnlen(void);
extern void func__mbsstr_l(void);
extern void func__mbsset_s(void);
extern void func__mbsnset_s(void);
extern void func__mbsnbset_s(void);
extern void func__mbsncat_s(void);
extern void func__wtoi(void);
extern void func_acos(void);
extern void func_asin(void);
extern void func_atan(void);
extern void func__cabs(void);
extern void func_atexit(void);
extern void func_caseconv_input(void);
extern void func_ceil(void);
extern void func_cos(void);
extern void func_crtdata(void);
extern void func_exp(void);
extern void func_fabs(void);
#if defined(_M_IX86)
extern void func_fdivbug(void);
#endif
extern void func_floor(void);
extern void func_fmod(void);
extern void func_fpcontrol(void);
extern void func_fpcontrol_native(void);
extern void func_frexp(void);
extern void func_log(void);
extern void func_log10(void);
extern void func_mbstowcs(void);
extern void func_mbtowc(void);
extern void func_onexit_export(void);
extern void func_rand_s(void);
extern void func_scanf_endinput(void);
extern void func_setjmp(void);
extern void func_sin(void);
extern void func_sqrt(void);
extern void func_sprintf(void);
extern void func_static_construct(void);
extern void func_static_init(void);
extern void func_strcpy(void);
extern void func_strlen(void);
extern void func_strtoul(void);
extern void func_system(void);
extern void func_tan(void);
extern void func_time_conversion(void);
extern void func_wcsstr(void);
extern void func_wcstombs(void);
extern void func_wcstoul(void);
extern void func_wcrtomb(void);
extern void func_wctomb(void);
#if defined(_M_IX86)
extern void func___getmainargs(void);
extern void func_libm_sse2_precise(void);
#elif defined(_M_ARM)
extern void func___rt_div(void);
extern void func___fto64(void);
extern void func___64tof(void);
#endif

extern void func__set_FMA3_enable(void);
extern void func_CommandLine(void);
extern void func_ExitFlush(void);
extern void func_Msvcr120Errno(void);
extern void func_ieee(void);
extern void func_popen(void);
extern void func_ProcessHeap(void);
extern void func_AlignedSize(void);
extern void func_splitpath(void);
extern void func_StartupHostCheck(void);
extern void func_TimeZoneNames(void);

extern void func_legacy_exports(void);
const struct test winetest_testlist[] =
{
    { "_ecvt", func__ecvt },
    { "_finite", func__finite },
    { "_gcvt", func__gcvt },
    { "_fpclass", func__fpclass },
    { "__iscsym", func___iscsym },
    { "_abs64", func__abs64 },
    { "_i64toa", func__i64toa },
    { "_itoa", func__itoa },
    { "_fcvt", func__fcvt },
    { "_atoi", func__atoi },
    { "_atof", func__atof },
    { "_ltoa", func__ltoa },
    { "_ltoa_s", func__ltoa_s },
    { "_i64toa_s", func__i64toa_s },
    { "_ultoa_s", func__ultoa_s },
    { "_ui64toa_s", func__ui64toa_s },
    { "_atodbl", func__atodbl },
    { "_atoldbl", func__atoldbl },
    { "_ecvt_s", func__ecvt_s },
    { "_strtoi64", func__strtoi64 },
    { "_itoa_s", func__itoa_s },
    { "isascii", func_isascii },
    { "isctype", func_isctype },
    { "_ismbcsymbol", func__ismbcsymbol },
    { "_ismbcl012", func__ismbcl012 },
    { "_isnan", func__isnan },
    { "_mbsntcnt", func__mbsntcnt },
    { "_mbctocase", func__mbctocase },
    { "_mbsspn", func__mbsspn },
    { "_mbscspn", func__mbscspn },
    { "_mbsrev", func__mbsrev },
    { "_mbschr", func__mbschr },
    { "_mbslen", func__mbslen },
    { "_mbsnlen", func__mbsnlen },
    { "_mbsnbcmp", func__mbsnbcmp },
    { "_mbsnextc", func__mbsnextc },
    { "_mbsnicmp", func__mbsnicmp },
    { "_mbsdec", func__mbsdec },
    { "_mbsncpy", func__mbsncpy },
    { "_mbcsjis", func__mbcsjis },
    { "_mbbconv", func__mbbconv },
    { "_mbclen", func__mbclen },
    { "_mbscoll", func__mbscoll },
    { "_mbstok", func__mbstok },
    { "_ismbclegal", func__ismbclegal },
    { "_ismbckana", func__ismbckana },
    { "_ismbcdigit", func__ismbcdigit },
    { "_ismbcalnum", func__ismbcalnum },
    { "_ismbclower", func__ismbclower },
    { "_ismbcspace", func__ismbcspace },
    { "_ismbcupper", func__ismbcupper },
    { "_ismbcprint", func__ismbcprint },
    { "_ismbcgraph", func__ismbcgraph },
    { "_ismbcpunct", func__ismbcpunct },
    { "_mbsnbcpy_s", func__mbsnbcpy_s },
    { "_mbsncoll", func__mbsncoll },
    { "_mbsbtype", func__mbsbtype },
    { "_mbbtype", func__mbbtype },
    { "_mbsdup", func__mbsdup },
    { "_makepath", func__makepath },
    { "_mbsinc", func__mbsinc },
    { "_mbsnbcnt", func__mbsnbcnt },
    { "_mbsnbcat", func__mbsnbcat },
    { "_mbsnbset", func__mbsnbset },
    { "_mbsnbcpy", func__mbsnbcpy },
    { "_rotl", func__rotl },
    { "_swab", func__swab },
    { "_mbsncat", func__mbsncat },
    { "_mbscat_s", func__mbscat_s },
    { "_mbscpy_s", func__mbscpy_s },
    { "_mbscase_s", func__mbscase_s },
    { "_mbsnset", func__mbsnset },
    { "_mbsset", func__mbsset },
    { "_mbscat", func__mbscat },
    { "_mbscpy", func__mbscpy },
    { "_mbsnbicoll", func__mbsnbicoll },
    { "_stricoll", func__stricoll },
    { "_mbscmp", func__mbscmp },
    { "_mbccpy", func__mbccpy },
    { "_ismbcalpha", func__ismbcalpha },
    { "_mbsnbcoll", func__mbsnbcoll },
    { "_mbsninc", func__mbsninc },
    { "_mbsncmp", func__mbsncmp },
    { "_mbsncoll_l", func__mbsncoll_l },
    { "_mbsrchr", func__mbsrchr },
    { "_mbspbrk", func__mbspbrk },
    { "_mbsstr", func__mbsstr },
    { "_mbslwrupr", func__mbslwrupr },
    { "_mbsnbicmp", func__mbsnbicmp },
    { "_strnset_s", func__strnset_s },
    { "_memicmp", func__memicmp },
    { "_mbsicmp", func__mbsicmp },
    { "_read", func__read },
    { "_mbsnbcat_s", func__mbsnbcat_s },
    { "_ismbbclass", func__ismbbclass },
    { "_searchenv", func__searchenv },
    { "_snprintf", func__snprintf },
    { "_snwprintf", func__snwprintf },
    { "_stricmp", func__stricmp },
    { "_strerror_s", func__strerror_s },
    { "underscore_case", func_underscore_case },
    { "_strlwr", func__strlwr },
    { "_strlwrupr_s", func__strlwrupr_s },
    { "_strnicmp", func__strnicmp },
    { "_strset_s", func__strset_s },
    { "_umask_s", func__umask_s },
    { "_lsearch_s", func__lsearch_s },
    { "_chvalidator", func__chvalidator },
    { "_mbsncpy_s", func__mbsncpy_s },
    { "_mbsninc_l", func__mbsninc_l },
    { "_strnset", func__strnset },
    { "_strrev", func__strrev },
    { "_strset", func__strset },
    { "_wcsrev", func__wcsrev },
    { "_wcsset", func__wcsset },
    { "_wcsnset", func__wcsnset },
    { "secure_fltcvt", func_secure_fltcvt },
    { "secure_string", func_secure_string },
    { "secure_memory", func_secure_memory },
    { "secure_case", func_secure_case },
    { "secure_intcvt", func_secure_intcvt },
    { "secure_env", func_secure_env },
    { "secure_error", func_secure_error },
    { "secure_token", func_secure_token },
    { "secure_printf", func_secure_printf },
    { "secure_vprintf", func_secure_vprintf },
    { "secure_streamprintf", func_secure_streamprintf },
    { "secure_consoleprintf", func_secure_consoleprintf },
    { "secure_scanf", func_secure_scanf },
    { "secure_consoleinput", func_secure_consoleinput },
    { "secure_streaminput", func_secure_streaminput },
    { "secure_path", func_secure_path },
    { "secure_file", func_secure_file },
    { "secure_time", func_secure_time },
    { "secure_search", func_secure_search },
    { "secure_mbchar", func_secure_mbchar },
    { "secure_mbstring", func_secure_mbstring },
    { "secure_ftime", func_secure_ftime },
    { "secure_wcsstring", func_secure_wcsstring },
    { "_strupr", func__strupr },
    { "_ui64toa", func__ui64toa },
    { "_ultoa", func__ultoa },
    { "_vscprintf", func__vscprintf },
    { "_vscwprintf", func__vscwprintf },
    { "_vsnprintf", func__vsnprintf },
    { "_vsnwprintf", func__vsnwprintf },
    { "_wcsicmp", func__wcsicmp },
    { "__wcsncnt", func___wcsncnt },
    { "__wcserror_s", func___wcserror_s },
    { "_wcsset_s", func__wcsset_s },
    { "_wcslwr", func__wcslwr },
    { "_wcsnicmp", func__wcsnicmp },
    { "_wcsupr", func__wcsupr },
    { "_wsystem", func__wsystem },
    { "_wtoi", func__wtoi },
    { "acos", func_acos },
    { "asin", func_asin },
    { "atan", func_atan },
    { "_cabs", func__cabs },
    { "atexit", func_atexit },
    { "caseconv_input", func_caseconv_input },
    { "ceil", func_ceil },
    { "cos", func_cos },
    { "crtdata", func_crtdata },
    { "exp", func_exp },
    { "fabs", func_fabs },
#if defined(_M_IX86)
    { "fdivbug", func_fdivbug },
#endif
    { "floor", func_floor },
    { "fmod", func_fmod },
    { "frexp", func_frexp },
    { "log", func_log },
    { "log10", func_log10 },
    { "mbstowcs", func_mbstowcs },
    { "mbtowc", func_mbtowc },
    { "onexit_export", func_onexit_export },
    { "rand_s", func_rand_s },
    { "scanf_endinput", func_scanf_endinput },
    { "setjmp", func_setjmp },
    { "sin", func_sin },
    { "sqrt", func_sqrt },
    { "sprintf", func_sprintf },
    { "static_construct", func_static_construct },
    { "static_init", func_static_init },
    { "strcpy", func_strcpy },
    { "strlen", func_strlen },
    { "strtoul", func_strtoul },
    { "system", func_system },
    { "tan", func_tan },
    { "time_conversion", func_time_conversion },
    { "wcsstr", func_wcsstr },
    { "wcstombs", func_wcstombs },
    { "wcstoul", func_wcstoul },
    { "wcrtomb", func_wcrtomb },
    { "wctomb", func_wctomb },

#if defined(_M_IX86)
    { "__getmainargs", func___getmainargs },
    { "libm_sse2_precise", func_libm_sse2_precise },
#elif defined(_M_AMD64)
    { "fpcontrol", func_fpcontrol },  // x86 / arm need fixing
    { "fpcontrol_native", func_fpcontrol_native },
#elif defined(_M_ARM)
    { "__rt_div", func___rt_div },
    { "__fto64", func___fto64 },
    { "__64tof", func___64tof },
#endif

    { "_set_FMA3_enable", func__set_FMA3_enable },
    { "CommandLine", func_CommandLine },
    { "ExitFlush", func_ExitFlush },
    { "Msvcr120Errno", func_Msvcr120Errno },
    { "ieee", func_ieee },
    { "popen", func_popen },
    { "ProcessHeap", func_ProcessHeap },
    { "AlignedSize", func_AlignedSize },
    { "splitpath", func_splitpath },
    { "StartupHostCheck", func_StartupHostCheck },
    { "TimeZoneNames", func_TimeZoneNames },
    { "_mbstrnlen", func__mbstrnlen },
    { "_mbsstr_l", func__mbsstr_l },
    { "_mbsset_s", func__mbsset_s },
    { "_mbsnset_s", func__mbsnset_s },
    { "_mbsnbset_s", func__mbsnbset_s },
    { "_mbsncat_s", func__mbsncat_s },

    { "legacy_exports", func_legacy_exports },
    { 0, 0 }
};
