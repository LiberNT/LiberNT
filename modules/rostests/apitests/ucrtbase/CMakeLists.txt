
# Hack to replace the old CRT include directory with the UCRT include directory
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/ucrt)

if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-fno-builtin)
endif()

list(APPEND SOURCE
    _ismbchira_l.c
    wcsncat_s.c
    wcsncpy_s.c
    wcsdup.c
    wcsrev.c
    C99Math.c
    memset.c
    wcsupr_s.c
    complex_math.c
    unexpected_handler.c
    cbrt.c
    _wcslwr_s_l.c
    iswblank.c
    ../crt/_finite.c
    _mbstowcs_l.c
    iswxdigit.c
    fmod_special.c
    _wctomb_l.c
    mbstowcs_s.c
    ../crt/_isnan.c
    _wcsupr_s_l.c
    iswspace.c
    ../crt/_wsystem.c
    _mbsnccnt_l.c
    wcsnlen.c
    wcspbrk.c
    _dpcomp.c
    wcsspn.c
    wcscpy_s.c
    rounding_status.c
    ../crt/wcstombs.c
    ../crt/acos.c
    bsearch_s.c
    lfind_s.c
    lsearch_s.c
    wctype.c
    ../crt/asin.c
    _strncoll_l.c
    wctrans.c
    logb.c
    strchr.c
    iswdigit.c
    acosh_boundaries.c
    _mbstowcs_s_l.c
    btowc.c
    ../crt/atan.c
    _strrev.c
    wcscmp.c
    wcsncpy.c
    wcsncat.c
    expm1.c
    _mbsnextc_l.c
    iswprint.c
    ../crt/ceil.c
    strstr.c
    iswupper.c
    nearbyint.c
    _mblen_l.c
    iswalpha.c
    copysign_special.c
    _ismbbkalnum_l.c
    wctob.c
    ../crt/cos.c
    _ismbbalpha_l.c
    iswcntrl.c
    minmax.c
    fabs_special.c
    remainder_special.c
    strcmp.c
    wcsset_s.c
    wcsnset_s.c
    erf_special.c
    qsort.c
    wmemmove_s.c
    ../crt/exp.c
    _ismbbkana_l.c
    wcsrtombs_s.c
    exp2_range.c
    exp_pow_status.c
    nan_domain_status.c
    strspn.c
    mbrtoc16.c
    hypot.c
    _mbsinc_l.c
    mbrlen.c
    hypotf_range.c
    _strnicoll_l.c
    c16rtomb.c
    ../crt/frexp.c
    memchr.c
    wmemcpy_s.c
    ../crt/log2.c
    _ismbbkprint_l.c
    c32rtomb.c
    pow_special.c
    _wcsxfrm_l.c
    mkgmtime64.c
    ../crt/ldexp.c
    _wcsnicoll_l.c
    gmtime32.c
    ldexp_status.c
    bsearch.c
    ../crt/fma.c
    _memccpy.c
    ../crt/log.c
    _strcoll_l.c
    ../crt/log10.c
    _wcstombs_s_l.c
    modff_split.c
    _wcscoll_l.c
    ../crt/mbstowcs.c
    log1p.c
    _mbsnbcnt_l.c
    mkgmtime32.c
    modf.c
    strrchr.c
    wcstol_status.c
    numeric_convert.c
    numeric_simple.c
    lround_boundary.c
    _ismbbpunct_l.c
    mbrtoc32split.c
    ../crt/round.c
    memcmp.c
    ordinal_compare.c
    strftime_week.c
    scalbn.c
    string_search.c
    wstring_search.c
    _ismbbkpunct_l.c
    wcstof_range.c
    remquo.c
    _ismbbprint_l.c
    gmtime64utc.c
    ../crt/setjmp.c
    _mbsdec_l.c
    mbsrtowcs.c
    rint.c
    strcspn.c
    mblen.c
    ../crt/sin.c
    _wcsncoll_l.c
    mbrtowc.c
    cosh_range.c
    qsort_s.c
    wcrtomb.c
    remainder.c
    _ismbblead_l.c
    wcsrtombs.c
    sinh_range.c
    strpbrk.c
    mbtowc.c
    splitpath_s.c
    strcat_s.c
    strncat_s.c
    wcstombs_s.c
    ../crt/sqrt.c
    _mbtowc_l.c
    asctime_s.c
    strtof_hex.c
    _ismbbalnum_l.c
    wcstoull_range.c
    wcsrchr.c
    fdim.c
    memcpy_s.c
    mbsrtowcs_s_bounded.c
    ../crt/system.c
    _wcstombs_l.c
    wcsncmp.c
    wcstok_s.c
    ilogb.c
    _mbclen_l.c
    wctomb_s.c
    tanh_boundaries.c
    strncmp.c
    wcsftime.c
    ../crt/tan.c
    _strxfrm_l.c
    strnlen.c
    round_mode.c
    _ismbbtrail_l.c
    difftime64.c
    trunc.c
    _wcreate_locale.c
    crt_error_state.c
    atanh_negative.c
    memmove_s.c
    wcstoll_range.c
    ../crt/wcsstr.c
    ../crt/wctomb.c
    strcpy_s.c
    strncpy_s.c
    wcstod_subject.c
    wcscspn.c
    wcsnicmp.c
    asinh_range.c
    _ismbbgraph_l.c
    wcsicmp.c
    nextafter.c
    strlwr_s.c
    strupr_s.c
    wcslwr_s.c
    strnset_s.c
    strset_s.c
    intcvt_s.c
    wintcvt_s.c
    secure_fltcvt.c
    secure_path.c
    secure_env.c
    secure_ftime.c
    secure_mbscase.c
    secure_mbstring.c
    secure_file.c
    secure_runtime.c
    strerror_s.c
    atan2_quadrants.c
    strtok_s.c
    makepath_s.c
    wcschr.c
    wcscat_s.c
    secure_dupenv.c
    secure_time.c
    secure_charcvt.c
    secure_wcsrtombs.c
    secure_localtime.c
    secure_fread.c
    secure_caselocale.c
    secure_fmtout.c
    secure_strtime.c
    secure_streamout.c
    secure_searchenv.c
    secure_bulkcvt.c
    secure_filemisc.c
    secure_scanstr.c
    secure_streamin.c
    secure_mbstok.c
    secure_mktemp.c
    secure_mbsset.c
    secure_vfmtout.c
    secure_mbslocale.c
    secure_mbscopy.c
    secure_mbscat.c
    secure_mbccpy.c
    secure_controlfp.c
    testlist.c
    _mbctohira_l.c
)

if(ARCH STREQUAL "i386")
    add_asm_files(ucrtbase_apitest_asm
        i386/fabs_bits.s
        ../crt/i386/setjmp_helper.s
    )
elseif(ARCH STREQUAL "amd64")
    add_asm_files(ucrtbase_apitest_asm
        ../crt/amd64/setjmp_helper.s
    )
endif()

if(NOT ARCH STREQUAL "i386")
    list(APPEND SOURCE fabs_bits.c)
endif()

add_executable(ucrtbase_apitest ${SOURCE} ${ucrtbase_apitest_asm})
target_sources(ucrtbase_apitest PRIVATE _mbctokata_l.c)
set_module_type(ucrtbase_apitest win32cui)
target_compile_definitions(ucrtbase_apitest PRIVATE USE_WINE_TODOS TEST_UCRTBASE TEST_DLL_NAME="ucrtbase.dll")

target_link_libraries(ucrtbase_apitest ${PSEH_LIB} chkstk)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    # Add this manually here, so it can link to ucrtbase.dll and vcstartup
    target_link_libraries(ucrtbase_apitest -lgcc)
endif()

add_importlibs(ucrtbase_apitest ucrtbase kernel32 ntdll)
add_rostests_file(TARGET ucrtbase_apitest)
