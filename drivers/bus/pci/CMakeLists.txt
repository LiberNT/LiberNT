add_library(pci MODULE entry.c pci.rc)
set_module_type(pci kernelmodedriver)
add_importlibs(pci ntoskrnl)
add_cd_file(TARGET pci DESTINATION reactos/system32/drivers NO_CAB FOR all)
