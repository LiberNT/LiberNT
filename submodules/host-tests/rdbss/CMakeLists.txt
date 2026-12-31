# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RDBSS library host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME rdbss.work_dispatch SOURCE t_work_dispatch.c COMPONENT rxce)
host_c_test(NAME rdbss.common_read SOURCE t_common_read.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.finalize_cancelled SOURCE t_finalize_cancelled.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.open_dropped SOURCE t_open_dropped.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.common_write SOURCE t_common_write.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.query_name SOURCE t_query_name.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.assert SOURCE t_assert.c COMPONENT rxce)
host_c_test(NAME rdbss.complete SOURCE t_complete.c COMPONENT rxce)
host_c_test(NAME rdbss.lock SOURCE t_lock.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.renamed SOURCE t_renamed.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.dispose SOURCE t_dispose.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.rename_target SOURCE t_rename_target.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.second_open SOURCE t_second_open.c COMPONENT rdbsslib)
host_c_test(NAME rdbss.names SOURCE t_names.c COMPONENT rxce)
host_c_test(NAME rdbss.two_users SOURCE t_two_users.c COMPONENT rxce)
host_c_test(NAME rdbss.taken_lock SOURCE t_taken_lock.c COMPONENT rdbsslib)
if(TARGET rdbss_names)
    target_compile_options(rdbss_names PRIVATE -ftrivial-auto-var-init=pattern)
endif()
