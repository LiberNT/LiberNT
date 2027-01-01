# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Process manager tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME ps.thread_target SOURCE t_thread_target.c COMPONENT ntoskrnl)
host_c_test(NAME ps.thread_outputs SOURCE t_thread_outputs.c COMPONENT ntoskrnl)
host_c_test(NAME ps.create_process SOURCE t_create_process.c COMPONENT ntoskrnl)
host_c_test(NAME ps.image_affinity SOURCE t_image_affinity.c COMPONENT ntoskrnl)
host_c_test(NAME ps.job_limits SOURCE t_job_limits.c COMPONENT ntoskrnl)
host_c_test(NAME ps.affinity SOURCE t_affinity.c COMPONENT ntoskrnl
    OPTIONS -fsanitize=thread -fno-omit-frame-pointer LIBS -fsanitize=thread pthread)
