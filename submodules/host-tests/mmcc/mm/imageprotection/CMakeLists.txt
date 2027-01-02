# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise final protection requests from the runtime image loader
# COPYRIGHT:   Copyright 2026 LiberNT contributors

set(loader "${MMCC_KERNEL_ROOT}/mm/nt/ntimgload.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${loader}")
file(READ "${loader}" source)
string(FIND "${source}" "static\nNTSTATUS\nMiProtectImagePages" start)
string(FIND "${source}" "static\nVOID\nMiInitializeImageCookie" end)
if(start LESS 0 OR end LESS_EQUAL start)
    message(FATAL_ERROR "Cannot locate the runtime image protection routine")
endif()
math(EXPR length "${end}-${start}")
string(SUBSTRING "${source}" ${start} ${length} finalizer)
configure_file(imageprotection.c.in imageprotection.c @ONLY)
add_executable(mm_imageprotection "${CMAKE_CURRENT_BINARY_DIR}/imageprotection.c")
add_test(NAME mm.imageprotection COMMAND mm_imageprotection)
