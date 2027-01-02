
include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers/ksecdd
    ${LIBERNT_SOURCE_DIR}/sdk/lib/drivers/virtio)

add_library(virtrng MODULE virtrng.c virtrng.rc)
target_link_libraries(virtrng virtio)
set_module_type(virtrng kernelmodedriver)
add_importlibs(virtrng ntoskrnl hal cng)
add_cd_file(TARGET virtrng DESTINATION libernt/system32/drivers FOR all)
add_driver_inf(virtrng virtrng.inf)
