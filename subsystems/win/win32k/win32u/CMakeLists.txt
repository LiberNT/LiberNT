
set(W32KSVC_LIST ${REACTOS_SOURCE_DIR}/subsystems/win/win32k/include/w32ksvc.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${W32KSVC_LIST})
file(STRINGS ${W32KSVC_LIST} W32KSVC_LINES REGEX "^[ \t]*W32KSVC\\(")
set(W32U_SPEC "")
foreach(W32KSVC_LINE IN LISTS W32KSVC_LINES)
    if(NOT W32KSVC_LINE MATCHES "^[ \t]*W32KSVC\\(([A-Za-z0-9_]+), *([0-9]+),")
        message(FATAL_ERROR "w32ksvc.h: cannot read '${W32KSVC_LINE}'")
    endif()
    string(REPEAT " ptr" ${CMAKE_MATCH_2} W32U_PARAMS)
    string(STRIP "${W32U_PARAMS}" W32U_PARAMS)
    string(APPEND W32U_SPEC "@ stdcall Nt${CMAKE_MATCH_1}(${W32U_PARAMS})\n")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/win32u_local.spec)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/win32u_local.spec W32U_LOCAL_SPEC)
string(APPEND W32U_SPEC "${W32U_LOCAL_SPEC}")
if(WOW64_I386_RUNTIME AND ARCH STREQUAL "i386")
    string(APPEND W32U_SPEC "@ extern Wow64Transition\n")
    set_source_files_properties(sys-stubs.S PROPERTIES COMPILE_DEFINITIONS WOW64_I386_RUNTIME)
endif()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/win32u.spec.new "${W32U_SPEC}")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/win32u.spec.new ${CMAKE_CURRENT_BINARY_DIR}/win32u.spec COPYONLY)
file(RELATIVE_PATH W32U_SPEC_PATH ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/win32u.spec)

spec2def(win32u.dll ${W32U_SPEC_PATH} ADD_IMPORTLIB)

set_source_files_properties(sys-stubs.S PROPERTIES OBJECT_DEPENDS ${W32KSVC_LIST})
add_asm_files(win32u_asm sys-stubs.S)

add_library(win32u MODULE
    ${win32u_asm}
    win32u.c
    ${CMAKE_CURRENT_BINARY_DIR}/win32u.def)

set_target_properties(win32u PROPERTIES LINKER_LANGUAGE "C")
set_module_type(win32u module)
add_dependencies(win32u psdk asm)
add_cd_file(TARGET win32u DESTINATION reactos/system32 FOR all)

if(STACK_PROTECTOR)
    target_compile_options(win32u PRIVATE -fno-stack-protector)
endif()
