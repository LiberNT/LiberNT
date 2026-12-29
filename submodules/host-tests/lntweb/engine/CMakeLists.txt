# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     QuickJS under the address sanitizer
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Most of the scripts are tests of QuickJS-ng and have its license, sdk/lib/3rdparty/quickjs/LICENSE.

add_executable(lntweb_engine
    engine-test.c
    ${QUICKJS_DIR}/dtoa.c
    ${QUICKJS_DIR}/libregexp.c
    ${QUICKJS_DIR}/libunicode.c
    ${QUICKJS_DIR}/quickjs.c)
target_include_directories(lntweb_engine PRIVATE ${QUICKJS_DIR})
target_compile_definitions(lntweb_engine PRIVATE _GNU_SOURCE NDEBUG)
target_compile_options(lntweb_engine PRIVATE -g -O1 -w -fsanitize=address)
target_link_options(lntweb_engine PRIVATE -fsanitize=address)
target_link_libraries(lntweb_engine PRIVATE m Threads::Threads)
foreach(Name TestRegExpReference TestInterruptedFind TestTypedArrayLength TestPendingModule TestProtoLiteral)
    add_test(NAME lntweb.engine.${Name} COMMAND lntweb_engine api ${Name})
endforeach()
file(GLOB ENGINE_SCRIPTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.js)
list(FILTER ENGINE_SCRIPTS EXCLUDE REGEX "/(assert|fixture_[^/]*)\\.js$")
foreach(Script ${ENGINE_SCRIPTS})
    get_filename_component(Name ${Script} NAME_WE)
    add_test(NAME lntweb.engine.${Name} COMMAND lntweb_engine ${Script})
endforeach()
