# PROJECT:     LiberNT Simplified Chinese Pinyin IME
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Package an explicitly selected offline LiberPy dictionary
# COPYRIGHT:   Copyright 2026 LiberNT

set(LIBERPY_FULL_DICTIONARY "" CACHE FILEPATH "Optional local LiberPy dictionary built with libime")
if(NOT "${LIBERPY_FULL_DICTIONARY}" STREQUAL "")
    if(NOT IS_ABSOLUTE "${LIBERPY_FULL_DICTIONARY}" OR
       NOT EXISTS "${LIBERPY_FULL_DICTIONARY}" OR IS_DIRECTORY "${LIBERPY_FULL_DICTIONARY}")
        message(FATAL_ERROR "LIBERPY_FULL_DICTIONARY must point to an existing local file")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LIBERPY_FULL_DICTIONARY}")
    file(READ "${LIBERPY_FULL_DICTIONARY}" _liberpy_header LIMIT 8 HEX)
    if(NOT _liberpy_header STREQUAL "4c42505901000000")
        message(FATAL_ERROR "Expected an LBPY version 1 dictionary")
    endif()
    file(SHA256 "${LIBERPY_FULL_DICTIONARY}" _liberpy_hash)
    if(NOT _liberpy_hash STREQUAL "fe4f104b9c2deccd71092de8f6ce5ecd153593547e540edee21ceba5ab4e13cc")
        message(FATAL_ERROR "Unexpected dictionary digest. See base/ctf/liberpy/DICTIONARY.md")
    endif()
    add_cd_file(FILE "${LIBERPY_FULL_DICTIONARY}" NAME_ON_CD liberpy.dat
                DESTINATION reactos/system32 NO_CAB FOR all)
    add_cd_file(FILE "${CMAKE_CURRENT_LIST_DIR}/DICTIONARY.md" NAME_ON_CD LiberPy-Dictionary.txt
                DESTINATION reactos NO_CAB FOR all)
    add_cd_file(FILE "${REACTOS_SOURCE_DIR}/COPYING.LIB" NAME_ON_CD LiberPy-LGPL-2.1.txt
                DESTINATION reactos NO_CAB FOR all)
endif()
