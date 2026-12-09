# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Sign-in screen password decision host test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(msgina_logonuser test.c ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/msgina/logonuser.c)
target_compile_options(msgina_logonuser PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra -Werror)
add_test(NAME msgina.logonuser COMMAND msgina_logonuser)
