# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the Device Manager tree view double-click handler
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

if(CMAKE_HOST_WIN32 AND HOSTWDK_devmgr_DEFINES)
    string(REPLACE "|" ";" Defines "${HOSTWDK_devmgr_DEFINES}")
    string(REPLACE "|" ";" Includes "${HOSTWDK_devmgr_INCLUDES}")
    foreach(Name double_click tree)
        add_executable(devmgr_${Name} t_${Name}.cpp)
        target_compile_features(devmgr_${Name} PRIVATE cxx_std_17)
        target_compile_definitions(devmgr_${Name} PRIVATE ${Defines} DEVMGR_NATIVE_WINDOWS _ATL_NO_EXCEPTIONS)
        target_compile_options(devmgr_${Name} PRIVATE -fms-extensions -fno-access-control -fno-exceptions)
        target_include_directories(devmgr_${Name} PRIVATE ${LIBERNT_HOST_SOURCE_ROOT} ${Includes} ${HOSTWDK_DIR}/include)
        target_link_libraries(devmgr_${Name} PRIVATE msvcrt-os comctl32 user32 uxtheme uuid)
        add_test(NAME devmgr.${Name} COMMAND devmgr_${Name})
    endforeach()
else()
    host_c_test(NAME devmgr.double_click SOURCE t_double_click.cpp COMPONENT devmgr
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
        DEFINES _ATL_NO_EXCEPTIONS OPTIONS -frtti)
endif()
