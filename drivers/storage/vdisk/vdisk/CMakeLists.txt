
add_library(vdisk MODULE vdisk.c vdisk.rc)
target_link_libraries(vdisk wdmsec)
set_module_type(vdisk kernelmodedriver)
add_importlibs(vdisk ntoskrnl hal)
add_cd_file(TARGET vdisk DESTINATION reactos/system32/drivers FOR all)
add_registry_inf(vdisk_reg.inf)
