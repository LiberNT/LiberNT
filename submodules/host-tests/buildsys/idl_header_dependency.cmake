# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Incremental builds generate RPC stubs again when a file their IDL file includes changes, and only then
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DSUPPORT=<sdk/cmake/widl-support.cmake> -DWORK=<directory> -DNINJA=<ninja> -P idl_header_dependency.cmake

file(REMOVE_RECURSE ${WORK}/project)
file(WRITE ${WORK}/project/CMakeLists.txt "cmake_minimum_required(VERSION 3.17)
project(idl_header_dependency NONE)
set(ARCH amd64)
set(REACTOS_SOURCE_DIR \${CMAKE_CURRENT_SOURCE_DIR})
function(get_includes Out)
    set(\${Out} \"\" PARENT_SCOPE)
endfunction()
function(get_defines Out)
    set(\${Out} \"\" PARENT_SCOPE)
endfunction()
add_executable(native-widl IMPORTED)
set_target_properties(native-widl PROPERTIES IMPORTED_LOCATION \${CMAKE_CURRENT_SOURCE_DIR}/widl.sh)
include(${SUPPORT})
add_rpc_files(client test.idl)
add_rpc_files(server test.idl)
add_subdirectory(sub)
add_custom_target(stubs ALL DEPENDS \${CMAKE_CURRENT_BINARY_DIR}/test_c.c \${CMAKE_CURRENT_BINARY_DIR}/test_s.c)
")
file(WRITE ${WORK}/project/sub/CMakeLists.txt "add_rpc_files(client ../test.idl)\n")
file(WRITE ${WORK}/project/test.idl "#include \"local.h\"\n#include <system.h>\n#include \"other.idl\"\n")
foreach(Name local.h sdk/include/psdk/system.h other.idl unrelated.h)
    file(WRITE ${WORK}/project/${Name} "\n")
endforeach()
file(WRITE ${WORK}/project/widl.sh "#!/bin/sh
while [ $# -gt 1 ]; do
    [ \"$1\" = -o ] && echo \"$2\" >> '${WORK}/project/runs' && : > \"$2\"
    shift
done
")
execute_process(COMMAND chmod +x ${WORK}/project/widl.sh COMMAND_ERROR_IS_FATAL ANY)

function(build Label Expected)
    file(WRITE ${WORK}/project/runs "")
    execute_process(COMMAND ${NINJA} -C ${WORK}/project/build stubs OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    file(STRINGS ${WORK}/project/runs Runs)
    list(LENGTH Runs Count)
    if(Count EQUAL Expected)
        message(STATUS "${Label}: ${Count} files generated")
    else()
        message(SEND_ERROR "${Label}: ${Count} files generated, expected ${Expected}")
    endif()
endfunction()

foreach(Changed local.h sdk/include/psdk/system.h other.idl unrelated.h)
    file(REMOVE_RECURSE ${WORK}/project/build)
    execute_process(COMMAND touch -t 202001010000 local.h sdk/include/psdk/system.h other.idl unrelated.h test.idl widl.sh
        WORKING_DIRECTORY ${WORK}/project COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND ${CMAKE_COMMAND} -G Ninja -DCMAKE_MAKE_PROGRAM=${NINJA} -S ${WORK}/project -B ${WORK}/project/build
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    build("${Changed}: first build" 4)
    build("${Changed}: nothing changed" 0)
    execute_process(COMMAND touch -t 203701010000 ${WORK}/project/${Changed} COMMAND_ERROR_IS_FATAL ANY)
    if(Changed STREQUAL "unrelated.h")
        build("${Changed}: changed" 0)
    else()
        build("${Changed}: changed" 4)
    endif()
endforeach()

file(WRITE ${WORK}/project/added.h "\n")
file(APPEND ${WORK}/project/test.idl "#include \"added.h\"\n")
build("test.idl: include added" 4)
build("test.idl: nothing changed" 0)
file(APPEND ${WORK}/project/added.h "\n")
build("added.h: changed" 4)
