# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise Task Manager actions across modal process list refreshes
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
set(source "${REACTOS_HOST_SOURCE_ROOT}/base/applications/taskmgr")
host_extract(types.inc SOURCE "${source}/app.h"
    BLOCKS "#define PF_HASWINDOW" "enum ProcCategory" "struct ProcExtra" "}" "struct ProcRow" "}"
           "struct UserRow" "}" "#define MIF_SEP" "}" "struct ConfirmOpts" "}")
host_extract(priority.inc SOURCE "${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/winbase.h"
    BLOCKS "#define NORMAL_PRIORITY_CLASS" "#define ABOVE_NORMAL_PRIORITY_CLASS")
host_extract(lookup.inc SOURCE "${source}/data.cpp" FUNCTIONS FindProc IsEfficiency)
host_extract(target.inc SOURCE "${source}/app.h"
    BLOCKS "void DetailsPage_SelectPid(" "void Action_ToggleEfficiency(")
host_extract(actions.inc SOURCE "${source}/page_processes.cpp"
    FUNCTIONS Action_EndTask Action_ToggleEfficiency)
host_extract(affinity.inc SOURCE "${source}/dialogs.cpp" FUNCTIONS Dlg_Affinity)
foreach(page processes details users)
    host_extract(${page}.inc SOURCE "${source}/page_${page}.cpp"
        BLOCKS "    void TLOnContext(" "    }")
endforeach()
add_executable(taskmgr_process_actions t_process_actions.cpp types.inc priority.inc lookup.inc target.inc
    actions.inc affinity.inc processes.inc details.inc users.inc)
target_include_directories(taskmgr_process_actions PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${HOSTWDK_DIR}/include")
target_compile_options(taskmgr_process_actions PRIVATE -Wall -Wextra -Werror)
add_test(NAME taskmgr.process_actions COMMAND taskmgr_process_actions)
