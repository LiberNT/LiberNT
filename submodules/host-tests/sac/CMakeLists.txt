# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Special Administration Console driver tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(SAC_ADDRESS_CHECKS OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)

host_c_test(NAME sac.channel_keys SOURCE t_channel_keys.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.commands SOURCE t_commands.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.console_input SOURCE t_console_input.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.dispatch SOURCE t_dispatch.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT})
host_c_test(NAME sac.driver_data SOURCE t_driver_data.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS} pthread)
host_c_test(NAME sac.events SOURCE t_events.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT})
host_c_test(NAME sac.machine_info SOURCE t_machine_info.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.messages SOURCE t_messages.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.service_policy SOURCE t_service_policy.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
host_c_test(NAME sac.utf8_input SOURCE t_utf8_input.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT})
host_c_test(NAME sac.utf8_output SOURCE t_utf8_output.c INCLUDES ${LIBERNT_HOST_SOURCE_ROOT} ${SAC_ADDRESS_CHECKS})
