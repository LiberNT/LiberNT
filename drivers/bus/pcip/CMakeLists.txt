add_library(pcip MODULE pcip.c pcip.rc)
set_module_type(pcip kernelmodedriver)
add_importlibs(pcip ntoskrnl hal)
add_cd_file(TARGET pcip DESTINATION reactos/system32/drivers NO_CAB FOR all)
