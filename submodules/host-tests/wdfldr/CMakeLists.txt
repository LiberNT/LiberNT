host_c_test(NAME wdfldr.image_name SOURCE t_image_name.c COMPONENT wdfldr)
host_c_test(NAME wdfldr.binding_bounds SOURCE t_binding_bounds.c
    INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wdf/kmdf/1.17
             ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/wdf/shared/inc/private/common
             ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/wdf/kmdf/inc/private
    DEFINES WDF_STUB WDF_STUB_VERSION=17 __WDF_MAJOR_VERSION=1 __WDF_MINOR_VERSION=17 __WDF_BUILD_NUMBER=0)
