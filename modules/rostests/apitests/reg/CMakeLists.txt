# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     reg.exe API tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(REG_SOURCE_DIR ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/reg)
file(GLOB reg_rc_deps ${REG_SOURCE_DIR}/lang/*.*)
add_rc_deps(${REG_SOURCE_DIR}/reg.rc ${reg_rc_deps})

if(MSVC)
    set(REG_FORCE_INCLUDE "/FI${CMAKE_CURRENT_SOURCE_DIR}/reg_instrumented.h")
else()
    set(REG_FORCE_INCLUDE -include ${CMAKE_CURRENT_SOURCE_DIR}/reg_instrumented.h)
endif()
set_source_files_properties(${REG_SOURCE_DIR}/reg.c ${REG_SOURCE_DIR}/query.c
    PROPERTIES COMPILE_OPTIONS "${REG_FORCE_INCLUDE}")

add_executable(reg_apitest
    ownership.c
    regalloc.c
    lntshim.c
    stubs.c
    testlist.c
    ${REG_SOURCE_DIR}/query.c
    ${REG_SOURCE_DIR}/reg.c
    ${REG_SOURCE_DIR}/reg.rc)

target_include_directories(reg_apitest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${REG_SOURCE_DIR})
set_module_type(reg_apitest win32cui)
# The production translation units must see the same CRT printf contract as in
# the production reg.exe build; reg_instrumented.h normalizes the legacy
# swprintf define the surrounding build system may set, so no target-level
# printf defines are needed or wanted here.
target_compile_definitions(reg_apitest PRIVATE UNICODE _UNICODE)
target_link_libraries(reg_apitest uuid wine)
add_importlibs(reg_apitest advapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET reg_apitest)
