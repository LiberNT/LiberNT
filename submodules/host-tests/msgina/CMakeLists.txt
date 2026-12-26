# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Sign-in screen password decision host test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(msgina_logonuser test.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonuser.c)
target_compile_options(msgina_logonuser PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra -Werror)
add_test(NAME msgina.logonuser COMMAND msgina_logonuser)

set(flags "${CMAKE_CURRENT_BINARY_DIR}/registry_flags.h")
set(query "${CMAKE_CURRENT_BINARY_DIR}/registry_query.h")
set(wallpaper "${CMAKE_CURRENT_BINARY_DIR}/wallpaper.h")
host_extract("${flags}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/winreg.h"
    BLOCKS "#define RRF_RT_REG_NONE" "#define RRF_ZEROONFAILURE")
host_extract("${query}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/advapi32/reg/reg.c"
    FUNCTIONS RegpApplyRestrictions RegGetValueW)
host_extract("${wallpaper}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonui.cpp"
    FUNCTIONS WallpaperPath LockScreenUsesWallpaper)
add_executable(msgina_wallpaper t_wallpaper.c "${flags}" "${query}" "${wallpaper}")
target_include_directories(msgina_wallpaper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(msgina_wallpaper PRIVATE -Wall -Wextra -Werror)
add_test(NAME msgina.wallpaper COMMAND msgina_wallpaper)
