# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright 2026 Ahmed ARIF

# Kernel-owned catalog of the system DLLs and drivers produced by this build. No runtime
# pathname is a trust decision, and changes to a DLL regenerate the catalog.
find_program(CI_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
get_property(_ci_targets GLOBAL PROPERTY CI_SYSTEM_TARGETS)
get_property(_ci_drivers GLOBAL PROPERTY CI_SYSTEM_DRIVERS)
list(APPEND _ci_targets ${_ci_drivers})
list(REMOVE_DUPLICATES _ci_targets)
list(SORT _ci_targets)
set(_ci_files "")
set(_ci_inputs "")
foreach(_ci_target IN LISTS _ci_targets)
    list(APPEND _ci_files "$<IF:$<BOOL:$<TARGET_PROPERTY:${_ci_target},ARM64X_FILE>>,$<TARGET_PROPERTY:${_ci_target},ARM64X_FILE>,$<TARGET_FILE:${_ci_target}>>")
endforeach()
# Some OS DLLs are produced by nested builds and staged/stripped before
# installation. Their declared file outputs carry the producer dependencies.
get_property(_ci_staged_files GLOBAL PROPERTY CI_SYSTEM_FILES)
list(APPEND _ci_files ${_ci_staged_files})
list(REMOVE_DUPLICATES _ci_files)
foreach(_ci_file IN LISTS _ci_files)
    string(APPEND _ci_inputs "${_ci_file}\n")
endforeach()
file(GENERATE OUTPUT "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-$<CONFIG>.txt" CONTENT "${_ci_inputs}")
get_property(_ci_optional_files GLOBAL PROPERTY CI_SYSTEM_OPTIONAL_FILES)
set(_ci_optional_inputs "")
foreach(_ci_file IN LISTS _ci_optional_files)
    string(APPEND _ci_optional_inputs "${_ci_file}\n")
endforeach()
file(GENERATE OUTPUT "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional-$<CONFIG>.txt" CONTENT "${_ci_optional_inputs}")
add_custom_command(
    OUTPUT "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.always"
    BYPRODUCTS "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.stamp"
    COMMAND ${CMAKE_COMMAND} -DMODE=stamp
        -DOPTIONAL=${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional-$<CONFIG>.txt
        -DOUTPUT=${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.stamp
        -P ${LIBERNT_SOURCE_DIR}/sdk/cmake/optional_files.cmake
    VERBATIM)
set_source_files_properties("${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.always" PROPERTIES SYMBOLIC TRUE)
if(NOT ARCH STREQUAL "alpha")
    add_custom_command(
        OUTPUT "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog.h"
        COMMAND "${CI_PYTHON_EXECUTABLE}" "${LIBERNT_SOURCE_DIR}/sdk/lib/ci/catalog.py"
            "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-$<CONFIG>.txt"
            "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog.h"
            "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional-$<CONFIG>.txt"
        DEPENDS ${_ci_files} "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-$<CONFIG>.txt" "${LIBERNT_SOURCE_DIR}/sdk/lib/ci/catalog.py"
            "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.stamp"
        COMMENT "Cataloging system images for code integrity"
        VERBATIM)
    add_custom_target(ci_catalog DEPENDS "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog.h" "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog-optional.always")
else()
    file(WRITE "${LIBERNT_BINARY_DIR}/sdk/lib/ci/catalog.h"
        "static const struct { ULONGLONG Size; UCHAR Hash[32]; } MiSystemImageCatalog[] = {\n"
        "    {0ULL, {0}}\n"
        "};\n")
endif()
foreach(_ci_kernel ntoskrnl nvs_neutral)
    if(TARGET ${_ci_kernel})
        if(NOT ARCH STREQUAL "alpha")
            add_dependencies(${_ci_kernel} ci_catalog)
        endif()
        target_include_directories(${_ci_kernel} PRIVATE "${LIBERNT_BINARY_DIR}/sdk/lib/ci")
    endif()
endforeach()
