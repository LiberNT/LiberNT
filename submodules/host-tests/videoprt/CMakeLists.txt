host_c_test(NAME videoprt.slot_number SOURCE t_slot_number.c COMPONENT videoprt)
host_c_test(NAME videoprt.device_name SOURCE t_device_name.c COMPONENT videoprt)
host_c_test(NAME videoprt.power SOURCE t_power.c COMPONENT videoprt)
host_c_test(NAME videoprt.edid SOURCE t_edid.c COMPONENT videoprt TIMEOUT 120)
