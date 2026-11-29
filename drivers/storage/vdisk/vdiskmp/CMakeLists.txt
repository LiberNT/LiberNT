
add_library(vdiskmp MODULE vdiskmp.c vdiskmp.rc)
set_module_type(vdiskmp kernelmodedriver)
add_importlibs(vdiskmp storport ntoskrnl hal)
add_cd_file(TARGET vdiskmp DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_registry_inf(vdiskmp_reg.inf)
