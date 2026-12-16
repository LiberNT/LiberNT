# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Local session manager host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(source "${REACTOS_HOST_SOURCE_ROOT}/base/services/lsm/sessionstate.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" implementation)
string(FIND "${implementation}" "static DWORD WINAPI StateClient(" first)
if(first LESS 0)
    message(FATAL_ERROR "Cannot locate StateClient in ${source}")
endif()
string(SUBSTRING "${implementation}" ${first} -1 implementation)
configure_file(state_pipe.c.in state_pipe.c @ONLY)
add_executable(lsm_state_pipe "${CMAKE_CURRENT_BINARY_DIR}/state_pipe.c")
target_compile_options(lsm_state_pipe PRIVATE -Wall -Wextra -Werror -Wno-unused-function -Wno-missing-field-initializers)
add_test(NAME lsm.state_pipe COMMAND lsm_state_pipe)
