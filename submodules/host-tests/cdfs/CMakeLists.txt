# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     CD-ROM file system driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME cdfs.verify_flag SOURCE t_verify_flag.c COMPONENT cdfs)

set(source "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/cdfs/cddata.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" code)
string(FIND "${code}" "if (Device == NULL)" first REVERSE)
set(end "return STATUS_PENDING;")
string(FIND "${code}" "${end}" last REVERSE)
if(first LESS 0 OR last LESS first)
    message(FATAL_ERROR "Cannot locate CDFS hard-error dispatch in ${source}")
endif()
string(LENGTH "${end}" length)
math(EXPR length "${last} - ${first} + ${length}")
string(SUBSTRING "${code}" ${first} ${length} dispatch)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cdfs_dispatch.inc" "${dispatch}")
host_c_test(NAME cdfs.empty_drive SOURCE t_empty_drive.c INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")
