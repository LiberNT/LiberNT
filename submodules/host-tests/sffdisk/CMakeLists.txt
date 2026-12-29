host_c_test(NAME sffdisk.cancel_remove SOURCE t_cancel_remove.c COMPONENT sffdisk)
host_c_test(NAME sffp_sd.cancel_remove SOURCE t_cancel_remove.c COMPONENT sffp_sd DEFINES SFFP_SD)
host_c_test(NAME sffdisk.null_mdl_window SOURCE t_null_mdl_window.c COMPONENT sffdisk
    OPTIONS -fsanitize=undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
    LIBS -fsanitize=undefined)
host_c_test(NAME sffdisk.verify_flag SOURCE t_verify_flag.c COMPONENT sffdisk)
