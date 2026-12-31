# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate the boot medium test using the winload WIM selection
# COPYRIGHT:   Copyright 2026 LiberNT

file(READ "${SOURCE}" RAMDISK_SOURCE)
set(SELECTION_START "        File.Size = FileSize;\n        OslTrace(\"RAM disk: %ls is %lu bytes\", Path, FileSize);\n")
string(FIND "${RAMDISK_SOURCE}" "${SELECTION_START}" BEGIN)
if(BEGIN LESS 0)
    message(FATAL_ERROR "Unable to find the winload WIM source selection")
endif()
string(SUBSTRING "${RAMDISK_SOURCE}" ${BEGIN} -1 RAMDISK_WIM_SELECTION)
string(FIND "${RAMDISK_WIM_SELECTION}" "\n    }\n\n    if (Path[0] == UNICODE_NULL && !HaveMedium" END)
if(END LESS 0)
    message(FATAL_ERROR "Unable to find the end of the winload WIM source selection")
endif()
string(SUBSTRING "${RAMDISK_WIM_SELECTION}" 0 ${END} RAMDISK_WIM_SELECTION)
configure_file("${FIXTURE}" "${OUTPUT}" @ONLY)
