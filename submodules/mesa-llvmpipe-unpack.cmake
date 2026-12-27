# PROJECT:     LiberNT build system
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Unpack an LLVMpipe archive at configure time or after a source build
# COPYRIGHT:   Copyright 2026 LiberNT

function(_mesa_unpack_payload archive root licenses)
    get_filename_component(root "${root}" ABSOLUTE)
    file(SHA256 "${archive}" hash)
    set(stamp "${root}/.payload-sha256")
    set(inputs "${root}/system32/*" "${root}/licenses/*" "${root}/payload.json")
    if(EXISTS "${stamp}" AND EXISTS "${licenses}")
        file(READ "${stamp}" previous)
        file(GLOB_RECURSE staged RELATIVE "${root}" ${inputs})
        if(previous STREQUAL "${hash}\n${staged}")
            return()
        endif()
    endif()
    file(REMOVE_RECURSE "${root}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${root}")
    # Reproducible ZIP timestamps must not hide changed DLLs from the code integrity catalog.
    file(GLOB drivers "${root}/system32/*")
    if(drivers)
        file(TOUCH_NOCREATE ${drivers})
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${licenses}" --format=zip licenses
                    WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
    file(GLOB_RECURSE staged RELATIVE "${root}" ${inputs})
    file(WRITE "${stamp}" "${hash}\n${staged}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    if(NOT IS_ABSOLUTE "${ROOT}" OR NOT ROOT MATCHES "/mesa-llvmpipe-payload/source$")
        message(FATAL_ERROR "Invalid BasicRender staging directory")
    endif()
    _mesa_unpack_payload("${ARCHIVE}" "${ROOT}" "${LICENSES}")
    execute_process(COMMAND "${PYTHON}" -B "${CMAKE_CURRENT_LIST_DIR}/../sdk/tools/validate_softgpu.py"
                    "${ROOT}" "${ARCH}" ${OPTIONS} COMMAND_ERROR_IS_FATAL ANY)
endif()
