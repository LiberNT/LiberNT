##
## PROJECT:     LiberNT Boot Loader
## LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
## PURPOSE:     Fail the build when \bootmgr outgrows the memory a standard boot record loads it into
## COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
##

file(SIZE "${FILE}" _size)
file(STRINGS "${HEADER}" _limit REGEX "^#define BIOS_STARTUP_FILE_LIMIT +0x[0-9A-Fa-f]+")
string(REGEX REPLACE "^#define BIOS_STARTUP_FILE_LIMIT +(0x[0-9A-Fa-f]+).*$" "\\1" _limit "${_limit}")
math(EXPR _limit "${_limit}")
if(_size GREATER _limit)
    message(FATAL_ERROR "${FILE} is ${_size} bytes, above BIOS_STARTUP_FILE_LIMIT (${_limit})")
endif()
