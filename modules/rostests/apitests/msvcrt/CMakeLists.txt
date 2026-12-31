
add_subdirectory(CmdLineUtil)

# Disable builtins, because we want to test the exports, not the compiler's builtins.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-fno-builtin)
endif()

list(APPEND SOURCE_CRT_TESTS
    ../crt/_ecvt.c
    ../crt/_finite.c
    ../crt/_gcvt.c
    ../crt/_fpclass.c
    ../crt/__iscsym.c
    ../crt/_abs64.c
    ../crt/_i64toa.c
    ../crt/_itoa.c
    ../crt/_fcvt.c
    ../crt/_atoi.c
    ../crt/_atof.c
    ../crt/_ltoa.c
    ../crt/_ltoa_s.c
    ../crt/_i64toa_s.c
    ../crt/_ultoa_s.c
    ../crt/_ui64toa_s.c
    ../crt/_atodbl.c
    ../crt/_atoldbl.c
    ../crt/_ecvt_s.c
    ../crt/secure_fltcvt.c
    ../crt/_strtoi64.c
    ../crt/_itoa_s.c
    ../crt/isascii.c
    ../crt/isctype.c
    ../crt/_ismbcsymbol.c
    ../crt/_ismbcl012.c
    ../crt/_isnan.c
    ../crt/_mbsntcnt.c
    ../crt/_mbctocase.c
    ../crt/_mbsspn.c
    ../crt/_mbscspn.c
    ../crt/_mbsrev.c
    ../crt/_mbschr.c
    ../crt/_mbslen.c
    ../crt/_mbsnlen.c
    ../crt/_mbsnbcmp.c
    ../crt/_mbsnextc.c
    ../crt/_mbsnicmp.c
    ../crt/_mbsdec.c
    ../crt/_mbsncpy.c
    ../crt/_mbcsjis.c
    ../crt/_mbbconv.c
    ../crt/_mbclen.c
    ../crt/_mbscoll.c
    ../crt/_mbstok.c
    ../crt/_ismbclegal.c
    ../crt/_ismbckana.c
    ../crt/_ismbcdigit.c
    ../crt/_ismbcalnum.c
    ../crt/_ismbclower.c
    ../crt/_ismbcspace.c
    ../crt/_ismbcupper.c
    ../crt/_ismbcprint.c
    ../crt/_ismbcgraph.c
    ../crt/_ismbcpunct.c
    ../crt/_mbsnbcpy_s.c
    ../crt/_mbsncoll.c
    ../crt/_mbsbtype.c
    ../crt/_mbbtype.c
    ../crt/_mbsdup.c
    ../crt/_makepath.c
    ../crt/_mbsinc.c
    ../crt/_mbsnbcnt.c
    ../crt/_mbsnbcat.c
    ../crt/_mbsnbset.c
    ../crt/_mbsnbcpy.c
    ../crt/_rotl.c
    ../crt/_swab.c
    ../crt/_mbsncat.c
    ../crt/_mbscat_s.c
    ../crt/_mbscpy_s.c
    ../crt/_mbscase_s.c
    ../crt/_mbsnset.c
    ../crt/_mbsset.c
    ../crt/_mbscmp.c
    ../crt/_mbccpy.c
    ../crt/_ismbcalpha.c
    ../crt/_mbsninc.c
    ../crt/_mbsncmp.c
    ../crt/_mbsncoll_l.c
    ../crt/_mbsrchr.c
    ../crt/_mbscat.c
    ../crt/_mbscpy.c
    ../crt/_mbsnbicoll.c
    ../crt/_stricoll.c
    ../crt/_mbspbrk.c
    ../crt/_mbsnbcoll.c
    ../crt/_mbsstr.c
    ../crt/_mbslwrupr.c
    ../crt/_mbsnbicmp.c
    ../crt/_strnset_s.c
    ../crt/_memicmp.c
    ../crt/_mbsicmp.c
    ../crt/_read.c
    ../crt/_mbsnbcat_s.c
    ../crt/_ismbbclass.c
    ../crt/_searchenv.c
    ../crt/_snprintf.c
    ../crt/_snwprintf.c
    ../crt/_stricmp.c
    ../crt/_strerror_s.c
    ../crt/underscore_case.c
    ../crt/_strlwr.c
    ../crt/_strlwrupr_s.c
    ../crt/_strnicmp.c
    ../crt/_strset_s.c
    ../crt/_umask_s.c
    ../crt/_lsearch_s.c
    ../crt/_chvalidator.c
    ../crt/_mbsncpy_s.c
    ../crt/_mbsninc_l.c
    ../crt/_strnset.c
    ../crt/_strrev.c
    ../crt/_strset.c
    ../crt/_wcsrev.c
    ../crt/_wcsset.c
    ../crt/_wcsnset.c
    ../crt/secure_string.c
    ../crt/secure_memory.c
    ../crt/secure_case.c
    ../crt/secure_intcvt.c
    ../crt/secure_env.c
    ../crt/secure_error.c
    ../crt/secure_token.c
    ../crt/secure_printf.c
    ../crt/secure_vprintf.c
    ../crt/secure_streamprintf.c
    ../crt/secure_consoleprintf.c
    ../crt/secure_scanf.c
    ../crt/secure_consoleinput.c
    ../crt/secure_streaminput.c
    ../crt/secure_path.c
    ../crt/secure_file.c
    ../crt/secure_time.c
    ../crt/secure_search.c
    ../crt/secure_mbchar.c
    ../crt/secure_mbstring.c
    ../crt/secure_ftime.c
    ../crt/secure_wcsstring.c
    ../crt/_strupr.c
    ../crt/_ui64toa.c
    ../crt/_ultoa.c
    ../crt/_vscprintf.c
    ../crt/_vscwprintf.c
    ../crt/_vsnprintf.c
    ../crt/_vsnwprintf.c
    ../crt/_wcsicmp.c
    ../crt/__wcsncnt.c
    ../crt/__wcserror_s.c
    ../crt/_wcsset_s.c
    ../crt/_wcslwr.c
    ../crt/_wcsnicmp.c
    ../crt/_wcsupr.c
    ../crt/_wsystem.c
    ../crt/_wtoi.c
    ../crt/acos.c
    ../crt/asin.c
    ../crt/atan.c
    ../crt/_cabs.c
    ../crt/atexit.c
    ../crt/caseconv_input.c
    ../crt/ceil.c
    ../crt/cos.c
    ../crt/crtdata.c
    ../crt/exp.c
    ../crt/fabs.c
    ../crt/floor.c
    ../crt/fmod.c
    frexp.c
    ../crt/log.c
    ../crt/log10.c
    ../crt/mbstowcs.c
    ../crt/mbtowc.c
    ../crt/rand_s.c
    ../crt/scanf_endinput.c
    ../crt/setjmp.c
    ../crt/sin.c
    ../crt/sqrt.c
    ../crt/sprintf.c
    ../crt/static_construct.cpp
    ../crt/static_init.c
    ../crt/strcpy.c
    ../crt/strlen.c
    ../crt/strtoul.c
    ../crt/system.c
    ../crt/tan.c
    ../crt/time_conversion.c
    ../crt/wcsstr.c
    ../crt/wcstombs.c
    ../crt/wcstoul.c
    ../crt/wcrtomb.c
    ../crt/wctomb.c
    ../crt/_mbstrnlen.c
    ../crt/_mbsstr_l.c
    ../crt/_mbsset_s.c
    ../crt/_mbsnset_s.c
    ../crt/_mbsnbset_s.c
    ../crt/_mbsncat_s.c
    ../ucrtbase/fpcontrol_native.c
)

if(ARCH STREQUAL "i386")
    list(APPEND SOURCE_CRT_TESTS
        ../crt/fpcontrol.c)
    list(APPEND SOURCE_CRT_TESTS
        ../crt/__getmainargs.c # FIXME: Moved here because it doesn't work on x64
        libm_sse2_precise.c
    )
    list(APPEND SOURCE_CRT_TESTS
        fdivbug.c
    )
    list(APPEND ASM_SOURCE_CRT_TESTS
        ../crt/i386/setjmp_helper.s
        i386/fdivbug_helper.s
    )
elseif(ARCH STREQUAL "amd64")
    list(APPEND SOURCE_CRT_TESTS
        ../crt/fpcontrol.c)
    list(APPEND ASM_SOURCE_CRT_TESTS
        ../crt/amd64/setjmp_helper.s
    )
elseif(ARCH STREQUAL "arm")
    list(APPEND SOURCE_CRT_TESTS
        ../crt/__rt_div.c
        ../crt/__fto64.c
        ../crt/__64tof.c
    )
endif()
add_asm_files(crt_asm ${ASM_SOURCE_CRT_TESTS})

list(APPEND SOURCE
    ${SOURCE_CRT_TESTS}
    ${crt_asm}
    _set_FMA3_enable.c
    AlignedSize.c
    CommandLine.c
    ExitFlush.c
    Msvcr120Errno.c
    ieee.c
    legacy_exports.c
    onexit_export.c
    popen.c
    ProcessHeap.c
    splitpath.c
    StartupHostCheck.c
    TimeZoneNames.c
    testlist.c)

add_executable(msvcrt_apitest ${SOURCE})
add_dependencies(msvcrt_apitest asm)
target_compile_definitions(msvcrt_apitest PRIVATE TEST_MSVCRT TEST_DLL_NAME="msvcrt.dll")
target_include_directories(msvcrt_apitest PRIVATE ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/startup)
target_link_libraries(msvcrt_apitest wine ${PSEH_LIB})
set_module_type(msvcrt_apitest win32cui)
add_importlibs(msvcrt_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET msvcrt_apitest)

# Helper DLL for testing CRT startup
spec2def(msvcrt_crt_dll_startup.dll ../crt/dll_startup.spec)
add_library(msvcrt_crt_dll_startup MODULE
    ../crt/dll_startup.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/msvcrt_crt_dll_startup.def)
set_module_type(msvcrt_crt_dll_startup win32dll)
add_importlibs(msvcrt_crt_dll_startup msvcrt kernel32 ntdll)
add_rostests_file(TARGET msvcrt_crt_dll_startup)
