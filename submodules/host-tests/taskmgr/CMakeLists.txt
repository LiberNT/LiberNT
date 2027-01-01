# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise Task Manager actions across modal process and session list refreshes
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
host_c_test(NAME taskmgr.process_actions SOURCE t_process_actions.cpp COMPONENT taskmgr)
host_c_test(NAME taskmgr.session_actions SOURCE t_session_actions.cpp COMPONENT taskmgr)
