# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_program(HOST_TEST_CXX NAMES c++ g++ clang++)

enable_language(CXX)

host_c_test(NAME explorer.traywnd_nccalcsize SOURCE t_traywnd_nccalcsize.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_c_test(NAME explorer.plasma_shadow_teardown SOURCE t_plasma_shadow_teardown.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_c_test(NAME explorer.trayclock_minute SOURCE t_trayclock_minute.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_extract(format_enum.inc SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/shell32/CIDLDataObj.cpp"
    FUNCTIONS IEnumFORMATETCImpl::IEnumFORMATETCImpl IEnumFORMATETCImpl::~IEnumFORMATETCImpl
              IEnumFORMATETCImpl::Initialize IEnumFORMATETCImpl::Next)
add_executable(shell32_format_enum t_format_enum.cpp format_enum.inc)
target_include_directories(shell32_format_enum PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_definitions(shell32_format_enum PRIVATE __LIBERNT__)
target_compile_options(shell32_format_enum PRIVATE -Wall -Wextra -Werror)
add_test(NAME shell32.format_enum COMMAND shell32_format_enum)

add_executable(systemsettings_network_rows t_network_rows.cpp)
add_test(NAME systemsettings.network_rows COMMAND systemsettings_network_rows)

add_executable(explorer_tray_icon_alpha t_tray_icon_alpha.c)
target_include_directories(explorer_tray_icon_alpha PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(explorer_tray_icon_alpha PRIVATE -Wall -Wextra -Werror)
add_test(NAME explorer.tray_icon_alpha COMMAND explorer_tray_icon_alpha)

set(clock "${CMAKE_CURRENT_BINARY_DIR}/tray_update.h")
set(calendar "${CMAKE_CURRENT_BINARY_DIR}/plasma_cells.h")
set(refresh "${CMAKE_CURRENT_BINARY_DIR}/plasma_update.h")
set(shell_dir "${REACTOS_HOST_SOURCE_ROOT}/base/shell/explorer")
host_extract("${clock}" SOURCE "${shell_dir}/trayclock.cpp" BLOCKS "VOID CTrayClockWnd::Update()" "}")
host_extract("${calendar}" SOURCE "${shell_dir}/plasmaclock.cpp"
    BLOCKS "    BOOL CellEnabled(" "    }" "    INT DecadeYear(" "    }" "    BYTE CellHighlight(" "    }")
host_extract("${refresh}" SOURCE "${shell_dir}/plasmaclock.cpp" FUNCTIONS PlasmaClock_UpdateDate?)
add_executable(explorer_plasma_date t_plasma_date.cpp "${clock}" "${calendar}" "${refresh}")
target_include_directories(explorer_plasma_date PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME explorer.plasma_date COMMAND explorer_plasma_date)
