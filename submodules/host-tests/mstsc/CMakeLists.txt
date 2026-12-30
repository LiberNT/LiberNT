# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Remote Desktop client protocol host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(MSTSC_SOURCE_DIR ${LIBERNT_HOST_SOURCE_ROOT}/base/applications/mstsc)
set(MSTSC_STUB_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)
foreach(Header windef.h winbase.h wingdi.h wincon.h shlobj.h wincrypt.h)
    file(WRITE ${MSTSC_STUB_DIR}/${Header} "#include \"hostwin.h\"\n")
endforeach()

set(MSTSC_SOURCES "")
foreach(Source asn bitmap bsops cache channels licence mppc orders pstcache rdp rdp5 secure uimain)
    list(APPEND MSTSC_SOURCES ${MSTSC_SOURCE_DIR}/${Source}.c)
endforeach()

add_library(mstsc_client STATIC session.c ${MSTSC_SOURCES})
target_include_directories(mstsc_client PUBLIC ${MSTSC_STUB_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${MSTSC_SOURCE_DIR})
target_compile_definitions(mstsc_client PUBLIC WITH_SSL)
target_compile_options(mstsc_client PUBLIC -std=gnu11 -g -O1 -fno-omit-frame-pointer -fno-strict-aliasing
                       -fsanitize=address)
target_compile_options(mstsc_client PRIVATE -w)
target_link_options(mstsc_client PUBLIC -fsanitize=address)

function(mstsc_test NAME)
    add_executable(mstsc_${NAME} t_${NAME}.c)
    target_compile_options(mstsc_${NAME} PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(mstsc_${NAME} PRIVATE mstsc_client)
    add_test(NAME mstsc.${NAME} COMMAND mstsc_${NAME})
    set_tests_properties(mstsc.${NAME} PROPERTIES TIMEOUT 60
        ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1:max_allocation_size_mb=128")
endfunction()

mstsc_test(packet_bounds)
mstsc_test(surface_bounds)
mstsc_test(desktop_format)
mstsc_test(bitmap_depth)
mstsc_test(bitmap_decode)
mstsc_test(redirect)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mstsc_settings_code.h SOURCE ${MSTSC_SOURCE_DIR}/settings.c
    BLOCKS "#define MAXFILE" "#define MAXFILE"
    FUNCTIONS SetStringToSettings GetIntegerFromSettings GetStringFromSettings ParseSettings ReadRdpFile)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mstsc_win32_code.h SOURCE ${MSTSC_SOURCE_DIR}/win32.c FUNCTIONS uni_to_str)
add_executable(mstsc_settings t_settings.c ${CMAKE_CURRENT_BINARY_DIR}/mstsc_settings_code.h ${CMAKE_CURRENT_BINARY_DIR}/mstsc_win32_code.h)
target_compile_options(mstsc_settings PRIVATE -std=gnu11 -g -O1 -Wall -fshort-wchar -fno-builtin -fsanitize=address -fno-omit-frame-pointer)
target_link_options(mstsc_settings PRIVATE -fsanitize=address)
target_include_directories(mstsc_settings PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME mstsc.settings COMMAND mstsc_settings)
