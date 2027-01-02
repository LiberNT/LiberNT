# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Image-list teardown ordering host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT Project

# Extract a text range from a production source file, verbatim. The range
# runs from the begin marker up to (not including) the end marker.
function(iml_extract out_var source begin end)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" implementation)
    string(FIND "${implementation}" "${begin}" first)
    string(FIND "${implementation}" "${end}" last)
    if(first LESS 0 OR last LESS first)
        message(FATAL_ERROR "Cannot locate extraction range in ${source}")
    endif()
    math(EXPR length "${last} - ${first}")
    string(SUBSTRING "${implementation}" ${first} ${length} slice)
    set(${out_var} "${slice}" PARENT_SCOPE)
endfunction()

# --- inetcpl security teardown: struct + cleanup + destroy, verbatim ---
set(INETCPL_CURRENT "${REACTOS_HOST_SOURCE_ROOT}/dll/cpl/inetcpl/security.c")
set(INETCPL_REFERENCE "${CMAKE_CURRENT_SOURCE_DIR}/reference_security.c")

foreach(variant CURRENT REFERENCE)
    set(src "${INETCPL_${variant}}")
    iml_extract(struct_slice "${src}"
        "typedef struct secdlg_data_s {"
        "\n#define NUM_TRACKBAR_POS")
    iml_extract(cleanup_slice "${src}"
        "static void security_cleanup_zones(secdlg_data *sd)"
        "/*********************************************************************\n * security_enum_zones")
    iml_extract(destroy_slice "${src}"
        "static INT_PTR security_on_destroy(secdlg_data * sd)"
        "/*********************************************************************\n * security_on_initdialog")
    string(TOLOWER "${variant}" lcv)
    set(gen "${CMAKE_CURRENT_BINARY_DIR}/inetcpl_security_${lcv}.c")
    file(WRITE "${gen}"
"/* generated: verbatim extraction from the ${variant} inetcpl security.c\n * struct secdlg_data, security_cleanup_zones, security_on_destroy */\n"
        "#include \"guishim.h\"\n#include \"winextra.h\"\n#include \"comshim.h\"\n"
        "#define TRACE(...) do {} while(0)\n"
        "void *LvTestZoneManager(void);\nvoid *LvTestSecManager(void);\n\n"
        "${struct_slice}\n\n"
        "${cleanup_slice}\n\n"
        "${destroy_slice}\n\n"
        "/* trampoline: the harness drives the static teardown through here,\n   with live COM managers in the data, as initdialog leaves them */\n"
        "typedef struct secdlg_data_s secdlg_data;\n"
        "INT_PTR inetcpl_ondestroy_${lcv}(HWND hsec, HWND hlv, HIMAGELIST himl)\n"
        "{\n"
        "    secdlg_data *sd = (secdlg_data *)calloc(1, sizeof(secdlg_data));\n"
        "    sd->hsec = hsec;\n"
        "    sd->hlv = hlv;\n"
        "    sd->himages = himl;\n"
        "    sd->zone_mgr = (IInternetZoneManager *)LvTestZoneManager();\n"
        "    sd->sec_mgr = (IInternetSecurityManager *)LvTestSecManager();\n"
        "    sd->zone_enumerator = 1;\n"
        "    return security_on_destroy(sd);\n"
        "}\n")
endforeach()

add_executable(imagelist_teardown
    t_teardown.c
    deps_current.c
    deps_reference.c
    lv_harness.c
    ${CMAKE_CURRENT_BINARY_DIR}/inetcpl_security_current.c
    ${CMAKE_CURRENT_BINARY_DIR}/inetcpl_security_reference.c)
target_include_directories(imagelist_teardown PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${REACTOS_HOST_SOURCE_ROOT}/base/applications/mscutils/servman)
target_compile_options(imagelist_teardown PRIVATE -Wall -Wextra -Wno-unused-parameter)
# compile as LiberNT compiles production: the teardown guards are live
target_compile_definitions(imagelist_teardown PRIVATE __LIBERNT__)
add_test(NAME imagelist.teardown COMMAND imagelist_teardown)
