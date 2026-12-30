# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the app package signature provider
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(appxsip.dll appxsip.spec)

list(APPEND SOURCE
    appxsip.c
    package.c
    ${CMAKE_CURRENT_BINARY_DIR}/appxsip.def)

add_library(appxsip MODULE ${SOURCE} appxsip.rc)
set_module_type(appxsip win32dll UNICODE)
target_include_directories(appxsip PRIVATE ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib)
target_link_libraries(appxsip zlib_solo)
add_importlibs(appxsip crypt32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET appxsip DESTINATION libernt/system32 FOR all)
