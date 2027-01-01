# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Filter manager device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME fltmgr.volume_list SOURCE t_volume_list.c COMPONENT fltmgr)
host_c_test(NAME fltmgr.instance_teardown SOURCE t_instance_teardown.c COMPONENT fltmgr LIBS pthread)
host_c_test(NAME fltmgr.port_messages SOURCE t_port_messages.c COMPONENT fltmgr LIBS pthread
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c)
