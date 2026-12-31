# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_program(HOST_TEST_CXX NAMES c++ g++ clang++)

enable_language(CXX)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/association_lifetime.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/CQueryAssociations.cpp
             FUNCTIONS CQueryAssociations::CQueryAssociations CQueryAssociations::~CQueryAssociations
                       CQueryAssociations::CloseKeys? CQueryAssociations::Init)
add_executable(windows_storage_association_lifetime t_association_lifetime.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/association_lifetime.inc)
target_compile_features(windows_storage_association_lifetime PRIVATE cxx_std_11)
target_compile_definitions(windows_storage_association_lifetime PRIVATE __LIBERNT__)
target_include_directories(windows_storage_association_lifetime PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME windows_storage.association_lifetime COMMAND windows_storage_association_lifetime)

host_c_test(NAME explorer.traywnd_nccalcsize SOURCE t_traywnd_nccalcsize.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/association_progid.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/CQueryAssociations.cpp
             FUNCTIONS CQueryAssociations::CQueryAssociations
                       CQueryAssociations::CloseKeys? CQueryAssociations::Init)
add_executable(windows_storage_association_progid t_association_progid.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/association_progid.inc)
target_compile_features(windows_storage_association_progid PRIVATE cxx_std_11)
target_compile_definitions(windows_storage_association_progid PRIVATE __LIBERNT__)
target_include_directories(windows_storage_association_progid PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME windows_storage.association_progid COMMAND windows_storage_association_progid)

host_c_test(NAME explorer.display_work_area SOURCE t_display_work_area.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)

host_c_test(NAME explorer.plasma_shadow_teardown SOURCE t_plasma_shadow_teardown.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)
set(win32 "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32")
host_extract(enum_node.inc SOURCE "${win32}/shell32/CEnumIDListBase.h" BLOCKS "struct ENUMLIST" "}")
host_extract(enum_list.inc SOURCE "${win32}/shell32/CEnumIDListBase.cpp"
    FUNCTIONS CEnumIDListBase::CEnumIDListBase CEnumIDListBase::~CEnumIDListBase CEnumIDListBase::AddToEnumList CEnumIDListBase::DeleteList)
host_extract(drive_init.inc SOURCE "${win32}/windows.storage/folders/CDrivesFolder.cpp"
    BLOCKS "        HRESULT WINAPI Initialize(HWND hwndOwner, DWORD dwFlags, IEnumIDList*" "        }")
add_executable(storage_drive_enum t_drive_enum.cpp enum_node.inc enum_list.inc drive_init.inc)
target_include_directories(storage_drive_enum PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_definitions(storage_drive_enum PRIVATE __LIBERNT__)
target_compile_options(storage_drive_enum PRIVATE -Wall -Wextra -Werror)
add_test(NAME windows.storage.drive_enum COMMAND storage_drive_enum)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/association_command.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/CQueryAssociations.cpp
             FUNCTIONS CQueryAssociations::GetExecutable)
add_executable(windows_storage_association_command t_association_command.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/association_command.inc)
target_compile_features(windows_storage_association_command PRIVATE cxx_std_11)
target_compile_definitions(windows_storage_association_command PRIVATE __LIBERNT__)
target_include_directories(windows_storage_association_command PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME windows_storage.association_command COMMAND windows_storage_association_command)

host_c_test(NAME explorer.trayclock_minute SOURCE t_trayclock_minute.cpp COMPONENT explorer
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)
host_extract(format_enum.inc SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/CIDLDataObj.cpp"
    FUNCTIONS IEnumFORMATETCImpl::IEnumFORMATETCImpl IEnumFORMATETCImpl::~IEnumFORMATETCImpl
              IEnumFORMATETCImpl::Initialize IEnumFORMATETCImpl::Next)
add_executable(shell32_format_enum t_format_enum.cpp format_enum.inc)
target_include_directories(shell32_format_enum PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_definitions(shell32_format_enum PRIVATE __LIBERNT__)
target_compile_options(shell32_format_enum PRIVATE -Wall -Wextra -Werror)
add_test(NAME shell32.format_enum COMMAND shell32_format_enum)

find_package(Threads REQUIRED)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/link_error_mode.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/CShellLink.cpp
             FUNCTIONS CheckTarget)
add_executable(windows_storage_link_error_mode t_link_error_mode.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/link_error_mode.inc)
target_compile_features(windows_storage_link_error_mode PRIVATE cxx_std_11)
target_compile_definitions(windows_storage_link_error_mode PRIVATE __LIBERNT__)
target_include_directories(windows_storage_link_error_mode PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(windows_storage_link_error_mode PRIVATE -fshort-wchar -fno-builtin)
target_link_libraries(windows_storage_link_error_mode PRIVATE Threads::Threads)
foreach(CASE overlap extension exits)
    add_test(NAME windows_storage.link_error_mode_${CASE} COMMAND windows_storage_link_error_mode ${CASE})
endforeach()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/link_lengths.inc
             SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/windows.storage/CShellLink.cpp
             FUNCTIONS Stream_LoadString Stream_ReadChunk Stream_LoadVolume Stream_LoadPath Stream_LoadLocation
                       ShellLink_TerminateStrings? ShellLink_UpdatePath)
add_executable(windows_storage_link_lengths t_link_lengths.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/link_lengths.inc)
target_compile_features(windows_storage_link_lengths PRIVATE cxx_std_11)
target_compile_definitions(windows_storage_link_lengths PRIVATE __LIBERNT__)
target_include_directories(windows_storage_link_lengths PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(windows_storage_link_lengths PRIVATE -g -O1 -fshort-wchar -fno-builtin -fsanitize=address -fno-omit-frame-pointer)
target_link_options(windows_storage_link_lengths PRIVATE -fsanitize=address)
foreach(CASE relative folder string label volume blocks valid)
    add_test(NAME windows_storage.link_lengths_${CASE} COMMAND windows_storage_link_lengths ${CASE})
endforeach()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pidl_oom_libernt.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/windows.storage/wine/pidl.c
             FROM "#else /* __LIBERNT__ */")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pidl_oom.inc
             SOURCE ${CMAKE_CURRENT_BINARY_DIR}/pidl_oom_libernt.inc
             FUNCTIONS SHGetNameFromIDList)
add_executable(windows_storage_pidl_oom t_pidl_oom.c
    ${CMAKE_CURRENT_BINARY_DIR}/pidl_oom.inc)
target_compile_features(windows_storage_pidl_oom PRIVATE c_std_11)
target_compile_definitions(windows_storage_pidl_oom PRIVATE __LIBERNT__)
target_include_directories(windows_storage_pidl_oom PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME windows_storage.pidl_oom COMMAND windows_storage_pidl_oom)

foreach(window CTrayVolumeWnd CVolumeMixerWnd)
    host_extract(${window}.inc SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../../base/shell/explorer/trayflyouts.cpp"
        BLOCKS "class ${window} :" "}")
    host_extract(${window}_drag.inc SOURCE "${CMAKE_CURRENT_BINARY_DIR}/${window}.inc"
        BLOCKS "    LRESULT OnMouseMove(" "    LRESULT OnLButtonUp(" "    BEGIN_MSG_MAP(" "    END_MSG_MAP()")
endforeach()
add_executable(explorer_volume_capture t_volume_capture.cpp CTrayVolumeWnd_drag.inc CVolumeMixerWnd_drag.inc)
target_compile_features(explorer_volume_capture PRIVATE cxx_std_11)
target_include_directories(explorer_volume_capture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME explorer.volume_capture COMMAND explorer_volume_capture)

add_executable(systemsettings_network_rows t_network_rows.cpp)
add_test(NAME systemsettings.network_rows COMMAND systemsettings_network_rows)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/shellfind.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/utils.cpp
             FUNCTIONS SHFindComputer)
add_executable(shell32_findcomputer_activation t_shellfind.cpp ${CMAKE_CURRENT_BINARY_DIR}/shellfind.inc)
target_compile_features(shell32_findcomputer_activation PRIVATE cxx_std_11)
target_compile_definitions(shell32_findcomputer_activation PRIVATE __LIBERNT__)
target_include_directories(shell32_findcomputer_activation PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME shell32.findcomputer_activation COMMAND shell32_findcomputer_activation)

add_executable(explorer_tray_icon_alpha t_tray_icon_alpha.c)
target_include_directories(explorer_tray_icon_alpha PRIVATE ${LIBERNT_HOST_SOURCE_ROOT})
target_compile_options(explorer_tray_icon_alpha PRIVATE -Wall -Wextra -Werror)
add_test(NAME explorer.tray_icon_alpha COMMAND explorer_tray_icon_alpha)

set(clock "${CMAKE_CURRENT_BINARY_DIR}/tray_update.h")
set(calendar "${CMAKE_CURRENT_BINARY_DIR}/plasma_cells.h")
set(refresh "${CMAKE_CURRENT_BINARY_DIR}/plasma_update.h")
set(shell_dir "${LIBERNT_HOST_SOURCE_ROOT}/base/shell/explorer")
host_extract("${clock}" SOURCE "${shell_dir}/trayclock.cpp" BLOCKS "VOID CTrayClockWnd::Update()" "}")
host_extract("${calendar}" SOURCE "${shell_dir}/plasmaclock.cpp"
    BLOCKS "    BOOL CellEnabled(" "    }" "    INT DecadeYear(" "    }" "    BYTE CellHighlight(" "    }")
host_extract("${refresh}" SOURCE "${shell_dir}/plasmaclock.cpp" FUNCTIONS PlasmaClock_UpdateDate?)
add_executable(explorer_plasma_date t_plasma_date.cpp "${clock}" "${calendar}" "${refresh}")
target_include_directories(explorer_plasma_date PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME explorer.plasma_date COMMAND explorer_plasma_date)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/desktop_create.inc
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/shelldesktop/CDesktopBrowser.cpp
             BLOCKS "    Create(NULL, NULL, szProgmanWindowName" "    ChangeWindowMessageFilterEx")
host_c_test(NAME explorer.full_screen_taskbars SOURCE t_full_screen_taskbars.cpp COMPONENT explorer
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/desktop_create.inc
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                     ${CMAKE_CURRENT_BINARY_DIR}
            DEFINES _ATL_NO_EXCEPTIONS
            OPTIONS -fno-access-control)
