# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Regedit API tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(REGEDIT_SOURCE_DIR ${LIBERNT_SOURCE_DIR}/base/applications/regedit)
file(GLOB regedit_rc_deps ${REGEDIT_SOURCE_DIR}/res/*.*)
add_rc_deps(${REGEDIT_SOURCE_DIR}/regedit.rc ${regedit_rc_deps})

if(MSVC)
    set(LINEINFO_FORCE_INCLUDE "/FI${CMAKE_CURRENT_SOURCE_DIR}/listview_instrumented.h")
else()
    set(LINEINFO_FORCE_INCLUDE -include ${CMAKE_CURRENT_SOURCE_DIR}/listview_instrumented.h)
endif()
set_source_files_properties(${REGEDIT_SOURCE_DIR}/listview.c PROPERTIES COMPILE_OPTIONS "${LINEINFO_FORCE_INCLUDE}")

add_executable(regedit_apitest
    lineinfo_alloc.c
    lineinfo_lifetime.c
    requirements.c
    stubs.c
    testlist.c
    ${REGEDIT_SOURCE_DIR}/childwnd.c
    ${REGEDIT_SOURCE_DIR}/listview.c
    ${REGEDIT_SOURCE_DIR}/regedit.rc)

target_include_directories(regedit_apitest PRIVATE ${REGEDIT_SOURCE_DIR})
set_module_type(regedit_apitest win32cui)
target_compile_definitions(regedit_apitest PRIVATE UNICODE _UNICODE _CRT_NON_CONFORMING_SWPRINTFS)
target_link_libraries(regedit_apitest uuid wine)
add_importlibs(regedit_apitest user32 gdi32 advapi32 ole32 shell32 comctl32 comdlg32 shlwapi msvcrt kernel32 ntdll)
add_rostests_file(TARGET regedit_apitest)
