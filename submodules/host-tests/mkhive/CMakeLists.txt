# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Registry hive maker host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(MKHIVE_ROOT ${REACTOS_HOST_SOURCE_ROOT})
set(MKHIVE_HOST_INCLUDE ${MKHIVE_ROOT}/sdk/include/host)

set(MKHIVE_UNICODE_SOURCES
    c_037.c
    c_10000.c
    c_10001.c
    c_10002.c
    c_10003.c
    c_10004.c
    c_10005.c
    c_10006.c
    c_10007.c
    c_10008.c
    c_10010.c
    c_10017.c
    c_10021.c
    c_10029.c
    c_1006.c
    c_10079.c
    c_10081.c
    c_10082.c
    c_1026.c
    c_1250.c
    c_1251.c
    c_1252.c
    c_1253.c
    c_1254.c
    c_1255.c
    c_1256.c
    c_1257.c
    c_1258.c
    c_1361.c
    c_20127.c
    c_20866.c
    c_20932.c
    c_21866.c
    c_28591.c
    c_28592.c
    c_28593.c
    c_28594.c
    c_28595.c
    c_28596.c
    c_28597.c
    c_28598.c
    c_28599.c
    c_28600.c
    c_28601.c
    c_28603.c
    c_28604.c
    c_28605.c
    c_28606.c
    c_424.c
    c_437.c
    c_500.c
    c_737.c
    c_775.c
    c_850.c
    c_852.c
    c_855.c
    c_856.c
    c_857.c
    c_860.c
    c_861.c
    c_862.c
    c_863.c
    c_864.c
    c_865.c
    c_866.c
    c_869.c
    c_874.c
    c_875.c
    c_878.c
    c_932.c
    c_936.c
    c_949.c
    c_950.c
    casemap.c
    compose.c
    cptable.c
    mbtowc.c
    string.c
    utf8.c
    wctomb.c
    wctype.c)
list(TRANSFORM MKHIVE_UNICODE_SOURCES PREPEND ${MKHIVE_ROOT}/sdk/tools/unicode/)
add_library(mkhive_unicode STATIC ${MKHIVE_UNICODE_SOURCES})
target_compile_definitions(mkhive_unicode PRIVATE DECLSPEC_HIDDEN= TARGET_amd64 __REACTOS__)
target_include_directories(mkhive_unicode PRIVATE ${MKHIVE_ROOT}/sdk/tools/unicode ${MKHIVE_HOST_INCLUDE})
target_compile_options(mkhive_unicode PRIVATE -g -std=gnu99 -w)

set(MKHIVE_INFLIB ${MKHIVE_ROOT}/sdk/lib/inflib)
add_library(mkhive_inflib STATIC
    ${MKHIVE_INFLIB}/infcore.c
    ${MKHIVE_INFLIB}/infget.c
    ${MKHIVE_INFLIB}/infput.c
    ${MKHIVE_INFLIB}/infhostgen.c
    ${MKHIVE_INFLIB}/infhostget.c
    ${MKHIVE_INFLIB}/infhostput.c
    ${MKHIVE_INFLIB}/infhostrtl.c)
target_compile_definitions(mkhive_inflib PRIVATE
    INFLIB_HOST TARGET_amd64 _CRT_SECURE_NO_WARNINGS __NO_CTYPE_INLINES __REACTOS__)
target_include_directories(mkhive_inflib PRIVATE ${MKHIVE_INFLIB} ${MKHIVE_HOST_INCLUDE})
target_compile_options(mkhive_inflib PRIVATE -g -std=gnu99 -fshort-wchar -w)

set(MKHIVE_CMLIB ${MKHIVE_ROOT}/sdk/lib/cmlib)
add_library(mkhive_cmlib STATIC
    ${MKHIVE_CMLIB}/cmcheck.c
    ${MKHIVE_CMLIB}/cmheal.c
    ${MKHIVE_CMLIB}/cmindex.c
    ${MKHIVE_CMLIB}/cminit.c
    ${MKHIVE_CMLIB}/cmkeydel.c
    ${MKHIVE_CMLIB}/cmname.c
    ${MKHIVE_CMLIB}/cmse.c
    ${MKHIVE_CMLIB}/cmvalue.c
    ${MKHIVE_CMLIB}/hivebin.c
    ${MKHIVE_CMLIB}/hivecell.c
    ${MKHIVE_CMLIB}/hiveinit.c
    ${MKHIVE_CMLIB}/hivelog.c
    ${MKHIVE_CMLIB}/hivesum.c
    ${MKHIVE_CMLIB}/hivewrt.c)
target_compile_definitions(mkhive_cmlib PRIVATE
    CMLIB_HOST NASSERT NTDDI_VERSION=0x0A000010 TARGET_amd64 _NTSYSTEM_ __NO_CTYPE_INLINES __REACTOS__)
target_include_directories(mkhive_cmlib PRIVATE ${MKHIVE_CMLIB} ${MKHIVE_HOST_INCLUDE})
target_compile_options(mkhive_cmlib PRIVATE -g -std=gnu99 -fshort-wchar -Wno-multichar -w)

set(MKHIVE_SOURCE_DIR ${MKHIVE_ROOT}/sdk/tools/mkhive)
add_executable(mkhive_tool
    ${MKHIVE_SOURCE_DIR}/binhive.c
    ${MKHIVE_SOURCE_DIR}/cmi.c
    ${MKHIVE_SOURCE_DIR}/mkhive.c
    ${MKHIVE_SOURCE_DIR}/reginf.c
    ${MKHIVE_SOURCE_DIR}/registry.c
    ${MKHIVE_SOURCE_DIR}/rtl.c)
target_compile_definitions(mkhive_tool PRIVATE MKHIVE_HOST TARGET_amd64 __REACTOS__)
target_include_directories(mkhive_tool PRIVATE
    ${MKHIVE_SOURCE_DIR} ${MKHIVE_ROOT}/sdk/lib/rtl ${MKHIVE_HOST_INCLUDE} ${MKHIVE_CMLIB} ${MKHIVE_INFLIB})
target_compile_options(mkhive_tool PRIVATE -g -std=gnu99 -fshort-wchar -w)
target_link_libraries(mkhive_tool PRIVATE mkhive_cmlib mkhive_inflib mkhive_unicode)

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(MKHIVE_VALGRIND NAMES valgrind)
if(Python3_Interpreter_FOUND AND MKHIVE_VALGRIND)
    add_test(NAME mkhive.delete_absent_value
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/delete-absent-value-test.py
                 --mkhive $<TARGET_FILE:mkhive_tool> --valgrind ${MKHIVE_VALGRIND})
    set_tests_properties(mkhive.delete_absent_value PROPERTIES TIMEOUT 60)
endif()
