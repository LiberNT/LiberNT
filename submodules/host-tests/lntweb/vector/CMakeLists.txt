# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     plutovg under the address sanitizer
# COPYRIGHT:   Copyright 2026 LiberNT

set(PLUTOVG_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/plutovg)
file(GLOB PLUTOVG_SOURCES CONFIGURE_DEPENDS ${PLUTOVG_DIR}/source/*.c)
add_executable(lntweb_vector vector-test.c ${PLUTOVG_SOURCES})
target_include_directories(lntweb_vector PRIVATE ${PLUTOVG_DIR}/include)
target_compile_definitions(lntweb_vector PRIVATE _GNU_SOURCE NDEBUG PLUTOVG_BUILD PLUTOVG_BUILD_STATIC)
target_compile_options(lntweb_vector PRIVATE -g -O1 -w -fsanitize=address -include ${CMAKE_CURRENT_SOURCE_DIR}/limited-alloc.h)
target_link_options(lntweb_vector PRIVATE -fsanitize=address)
target_link_libraries(lntweb_vector PRIVATE m Threads::Threads)
foreach(Name Allocation DashCount)
    add_test(NAME lntweb.vector.${Name} COMMAND lntweb_vector ${Name})
endforeach()
