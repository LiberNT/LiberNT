#
# PROJECT:     LiberNT Radeon user-mode transport
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Static user-mode D3DKMT transport library for Mesa r600
# COPYRIGHT:   Copyright 2026 LiberNT Contributors
#

add_library(radeonkmt STATIC
    radeonkmt.c)

add_dependencies(radeonkmt psdk xdk)

target_include_directories(radeonkmt PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${REACTOS_SOURCE_DIR}/sdk/lib/drivers/drm/include/uapi)

target_compile_definitions(radeonkmt PRIVATE
    _CRT_NONSTDC_NO_DEPRECATE
    _CRT_SECURE_NO_WARNINGS)
