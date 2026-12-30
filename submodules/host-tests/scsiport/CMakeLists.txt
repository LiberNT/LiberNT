# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SCSI port driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME scsiport.dos_port_name SOURCE t_dos_port_name.c COMPONENT scsiport)
host_c_test(NAME scsiport.port_count SOURCE t_port_count.c COMPONENT scsiport)
host_c_test(NAME scsiport.adapter_scan_keys SOURCE t_adapter_scan_keys.c COMPONENT scsiport)
host_c_test(NAME scsiport.dump_pointers SOURCE t_dump_pointers.c COMPONENT scsiport)
host_c_test(NAME scsiport.property_reply_length SOURCE t_property_reply_length.c COMPONENT scsiport)
host_c_test(NAME scsiport.copyfield_trim SOURCE t_copyfield_trim.c COMPONENT scsiport)
if(TARGET scsiport_copyfield_trim)
    target_compile_options(scsiport_copyfield_trim PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(scsiport_copyfield_trim PRIVATE -fsanitize=address,undefined)
endif()
