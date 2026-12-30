# PROJECT:     LiberNT build system
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Manual Clang static analyzer integration
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

if(ENABLE_CLANG_STATIC_ANALYZER)
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "ENABLE_CLANG_STATIC_ANALYZER requires the Clang toolchain")
    endif()

    find_program(CLANG_CSA_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

    if(CLANG_STATIC_ANALYZER_REPORT_DIR)
        set(_CLANG_CSA_REPORT_DIR "${CLANG_STATIC_ANALYZER_REPORT_DIR}")
    else()
        set(_CLANG_CSA_REPORT_DIR "clang-csa")
    endif()
    if(NOT IS_ABSOLUTE "${_CLANG_CSA_REPORT_DIR}")
        set(_CLANG_CSA_REPORT_DIR "${REACTOS_BINARY_DIR}/${_CLANG_CSA_REPORT_DIR}")
    endif()

    set(_CLANG_CSA_SCOPE_ARGS)
    foreach(_root IN LISTS CLANG_STATIC_ANALYZER_INCLUDE_ROOTS)
        if(_root)
            list(APPEND _CLANG_CSA_SCOPE_ARGS "--include-root=${_root}")
        endif()
    endforeach()
    foreach(_root IN LISTS CLANG_STATIC_ANALYZER_EXCLUDE_ROOTS)
        if(_root)
            list(APPEND _CLANG_CSA_SCOPE_ARGS "--exclude-root=${_root}")
        endif()
    endforeach()
    foreach(_target IN LISTS CLANG_STATIC_ANALYZER_TARGETS)
        if(_target)
            list(APPEND _CLANG_CSA_SCOPE_ARGS "--target=${_target}")
        endif()
    endforeach()

    add_custom_target(clang-csa
        COMMAND "${CLANG_CSA_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/clang-csa.py"
                run
                --build-dir "${REACTOS_BINARY_DIR}"
                --source-root "${REACTOS_SOURCE_DIR}"
                --report-dir "${_CLANG_CSA_REPORT_DIR}"
                --jobs "${CLANG_STATIC_ANALYZER_JOBS}"
                --timeout "${CLANG_STATIC_ANALYZER_TIMEOUT}"
                ${_CLANG_CSA_SCOPE_ARGS}
        COMMENT "Running the Clang static analyzer"
        USES_TERMINAL
        VERBATIM)

    add_custom_target(clang-csa-report
        COMMAND "${CLANG_CSA_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/clang-csa.py"
                summary --report-dir "${_CLANG_CSA_REPORT_DIR}"
        COMMENT "Aggregating Clang static analyzer reports"
        VERBATIM)

    message(STATUS "Clang static analyzer manual target enabled; reports in ${_CLANG_CSA_REPORT_DIR}")
endif()
