# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise Task Manager actions across modal session list refreshes
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
set(source "${REACTOS_HOST_SOURCE_ROOT}/base/applications/taskmgr")
host_extract(types.inc SOURCE "${source}/app.h"
    BLOCKS "#define PF_HASWINDOW" "enum ProcCategory" "struct ProcExtra" "}" "struct ProcRow" "}"
           "struct UserRow" "}" "#define MIF_SEP" "}" "struct ConfirmOpts" "}")
host_extract(actions.inc SOURCE "${source}/app.h"
    BLOCKS "void DetailsPage_SelectPid(" "void Action_ToggleEfficiency(")
host_extract(users.inc SOURCE "${source}/page_users.cpp"
    BLOCKS "    static LPARAM UserData(" "    }"
           "    void TLOnSelChanged(" "    /* ---------- Page")
add_executable(taskmgr_session_actions t_session_actions.cpp types.inc actions.inc users.inc)
target_include_directories(taskmgr_session_actions PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_options(taskmgr_session_actions PRIVATE -Wall -Wextra -Werror)
add_test(NAME taskmgr.session_actions COMMAND taskmgr_session_actions)
