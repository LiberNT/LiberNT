# PROJECT:     LiberNT Build System
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports that only the 32-bit half of a WoW64 build carries
# COPYRIGHT:   Copyright 2026 LiberNT

# wow64_guest_spec(<variable> <spec>) sets <variable> to the spec file that
# spec2def reads: <spec> itself, or in the 32-bit half of WoW64 a copy of it
# that also exports Wow64Transition.
function(wow64_guest_spec _variable _spec)
    if(NOT (WOW64_I386_RUNTIME AND ARCH STREQUAL "i386"))
        set(${_variable} ${_spec} PARENT_SCOPE)
        return()
    endif()
    get_filename_component(_name ${_spec} NAME)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_spec})
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/${_spec} _text)
    string(APPEND _text "\n@ extern Wow64Transition\n")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/wow64guest/${_name}.new "${_text}")
    configure_file(${CMAKE_CURRENT_BINARY_DIR}/wow64guest/${_name}.new ${CMAKE_CURRENT_BINARY_DIR}/wow64guest/${_name} COPYONLY)
    file(RELATIVE_PATH _path ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/wow64guest/${_name})
    set(${_variable} ${_path} PARENT_SCOPE)
endfunction()

# wow64_guest_transition(<target>) gives <target>, a DLL without system call
# stubs, the Wow64Transition variable its WoW64 spec exports.
function(wow64_guest_transition _target)
    if(NOT (WOW64_I386_RUNTIME AND ARCH STREQUAL "i386"))
        return()
    endif()
    set(_source ${REACTOS_SOURCE_DIR}/sdk/lib/wow64guest/transition.c)
    set_source_files_properties(${_source} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_sources(${_target} PRIVATE ${_source})
endfunction()
