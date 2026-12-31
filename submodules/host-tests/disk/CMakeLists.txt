# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Disk class driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME disk.geometry_ex_output SOURCE t_geometry_ex_output.c COMPONENT disk)
if(TARGET disk_geometry_ex_output)
    target_compile_options(disk_geometry_ex_output PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(disk_geometry_ex_output PRIVATE -fsanitize=address,undefined)
endif()

host_c_test(NAME disk.mode_page_bounds SOURCE t_mode_page_bounds.c COMPONENT disk
    SOURCES diskpart.c classpart.c)
if(TARGET disk_mode_page_bounds)
    target_compile_options(disk_mode_page_bounds PRIVATE -UDBG -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(disk_mode_page_bounds PRIVATE -fsanitize=address,undefined)
    # The disk driver calls the test's class routines, classpart.c its own
    set_property(SOURCE t_mode_page_bounds.c diskpart.c APPEND PROPERTY COMPILE_DEFINITIONS
        ClassModeSense=__wrap_ClassModeSense ClassSendSrbSynchronous=__wrap_ClassSendSrbSynchronous)
endif()

host_c_test(NAME disk.disk_count SOURCE t_disk_count.c COMPONENT disk)
host_c_test(NAME disk.error_count SOURCE t_error_count.c COMPONENT disk)
host_c_test(NAME disk.verify_flag SOURCE t_verify_flag.c COMPONENT disk)
