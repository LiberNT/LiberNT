
include_directories(../include)

#
# IoCreateFile
#
list(APPEND IOCREATEFILE_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoCreateFile_drv.c)

add_library(iocreatefile_drv MODULE ${IOCREATEFILE_DRV_SOURCE})
set_module_type(iocreatefile_drv kernelmodedriver)
target_link_libraries(iocreatefile_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iocreatefile_drv ntoskrnl hal)
target_compile_definitions(iocreatefile_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(iocreatefile_drv ../include/kmt_test.h)
add_rostests_file(TARGET iocreatefile_drv)

#
# IoCancelOpen
#
list(APPEND IOCANCELOPEN_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoCancelOpen_drv.c)

add_library(iocancelopen_drv MODULE ${IOCANCELOPEN_DRV_SOURCE})
set_module_type(iocancelopen_drv kernelmodedriver)
target_link_libraries(iocancelopen_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iocancelopen_drv ntoskrnl hal)
target_compile_definitions(iocancelopen_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET iocancelopen_drv)

#
# IoSecureOpen
#
list(APPEND IOSECUREOPEN_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoSecureOpen_drv.c)

add_library(iosecureopen_drv MODULE ${IOSECUREOPEN_DRV_SOURCE})
set_module_type(iosecureopen_drv kernelmodedriver)
target_link_libraries(iosecureopen_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iosecureopen_drv ntoskrnl hal)
target_compile_definitions(iosecureopen_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET iosecureopen_drv)

#
# IoDeviceObject
#
list(APPEND IODEVICEOBJECT_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoDeviceObject_drv.c)

add_library(iodeviceobject_drv MODULE ${IODEVICEOBJECT_DRV_SOURCE})
set_module_type(iodeviceobject_drv kernelmodedriver)
target_link_libraries(iodeviceobject_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iodeviceobject_drv ntoskrnl hal)
target_compile_definitions(iodeviceobject_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(iodeviceobject_drv ../include/kmt_test.h)
add_rostests_file(TARGET iodeviceobject_drv)

#
# IoI8042StartInformation
#
list(APPEND IOI8042STARTINFORMATION_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    ${LIBERNT_SOURCE_DIR}/drivers/input/i8042prt/hook_core.c
    IoI8042StartInformation_drv.c)

add_library(ioi8042startinformation_drv MODULE ${IOI8042STARTINFORMATION_DRV_SOURCE})
set_module_type(ioi8042startinformation_drv kernelmodedriver)
target_include_directories(ioi8042startinformation_drv PRIVATE ${LIBERNT_SOURCE_DIR}/drivers/input/i8042prt)
target_link_libraries(ioi8042startinformation_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ioi8042startinformation_drv ntoskrnl hal)
target_compile_definitions(ioi8042startinformation_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET ioi8042startinformation_drv)

#
# IoIs32bitProcess
#
list(APPEND IOIS32BITPROCESS_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoIs32bitProcess_drv.c)

add_library(iois32bitprocess_drv MODULE ${IOIS32BITPROCESS_DRV_SOURCE})
set_module_type(iois32bitprocess_drv kernelmodedriver)
target_link_libraries(iois32bitprocess_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iois32bitprocess_drv ntoskrnl hal)
target_compile_definitions(iois32bitprocess_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET iois32bitprocess_drv)

#
# IoQueryDirectory
#
list(APPEND IOQUERYDIRECTORY_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoQueryDirectory_drv.c)

add_library(ioquerydirectory_drv MODULE ${IOQUERYDIRECTORY_DRV_SOURCE})
set_module_type(ioquerydirectory_drv kernelmodedriver)
target_link_libraries(ioquerydirectory_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ioquerydirectory_drv ntoskrnl hal)
target_compile_definitions(ioquerydirectory_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET ioquerydirectory_drv)

#
# IoQueryEa
#
list(APPEND IOQUERYEA_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoQueryEa_drv.c)

add_library(ioqueryea_drv MODULE ${IOQUERYEA_DRV_SOURCE})
set_module_type(ioqueryea_drv kernelmodedriver)
target_link_libraries(ioqueryea_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ioqueryea_drv ntoskrnl hal)
target_compile_definitions(ioqueryea_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET ioqueryea_drv)

#
# IoQueryQuota
#
list(APPEND IOQUERYQUOTA_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoQueryQuota_drv.c)

add_library(ioqueryquota_drv MODULE ${IOQUERYQUOTA_DRV_SOURCE})
set_module_type(ioqueryquota_drv kernelmodedriver)
target_link_libraries(ioqueryquota_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ioqueryquota_drv ntoskrnl hal)
target_compile_definitions(ioqueryquota_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET ioqueryquota_drv)

#
# IoAddDeviceUnload
#
add_library(ioadddeviceunload_drv MODULE IoAddDeviceUnload_drv.c)
set_module_type(ioadddeviceunload_drv kernelmodedriver)
add_importlibs(ioadddeviceunload_drv ntoskrnl hal)
add_rostests_file(TARGET ioadddeviceunload_drv)

#
# IoStartStateOrder
#
add_library(iostartstate_drv MODULE IoStartStateOrder_drv.c)
set_module_type(iostartstate_drv kernelmodedriver)
add_importlibs(iostartstate_drv ntoskrnl hal)
add_rostests_file(TARGET iostartstate_drv)

#
# IoAsyncStart
#
add_library(ioasyncstart_drv MODULE IoAsyncStart_drv.c)
set_module_type(ioasyncstart_drv kernelmodedriver)
add_importlibs(ioasyncstart_drv ntoskrnl hal)
add_rostests_file(TARGET ioasyncstart_drv)

#
# IoAsyncEnum
#
add_library(ioasyncenum_drv MODULE IoAsyncEnum_drv.c)
set_module_type(ioasyncenum_drv kernelmodedriver)
add_importlibs(ioasyncenum_drv ntoskrnl hal)
add_rostests_file(TARGET ioasyncenum_drv)

#
# IoFilterRequirements
#
add_library(iofilterrequirements_drv MODULE IoFilterRequirements_drv.c)
set_module_type(iofilterrequirements_drv kernelmodedriver)
add_importlibs(iofilterrequirements_drv ntoskrnl hal)
add_rostests_file(TARGET iofilterrequirements_drv)

#
# IoPowerData
#
add_library(iopowerdata_drv MODULE IoPowerData_drv.c)
set_module_type(iopowerdata_drv kernelmodedriver)
add_importlibs(iopowerdata_drv ntoskrnl hal)
add_rostests_file(TARGET iopowerdata_drv)

#
# IoRemoveChild
#
add_library(ioremovechild_drv MODULE IoRemoveChild_drv.c)
set_module_type(ioremovechild_drv kernelmodedriver)
add_importlibs(ioremovechild_drv ntoskrnl hal)
add_rostests_file(TARGET ioremovechild_drv)

#
# IoClassRemove
#
add_library(ioclassremove_drv MODULE IoClassRemove_drv.c)
set_module_type(ioclassremove_drv kernelmodedriver)
add_importlibs(ioclassremove_drv ntoskrnl hal)
add_rostests_file(TARGET ioclassremove_drv)

#
# IoRemoveUnload
#
add_library(ioremoveunload_drv MODULE IoRemoveUnload_drv.c)
set_module_type(ioremoveunload_drv kernelmodedriver)
add_importlibs(ioremoveunload_drv ntoskrnl hal)
add_rostests_file(TARGET ioremoveunload_drv)

#
# IoSwDeviceInUse
#
add_library(ioswdeviceinuse_drv MODULE IoSwDeviceInUse_drv.c)
set_module_type(ioswdeviceinuse_drv kernelmodedriver)
add_importlibs(ioswdeviceinuse_drv ntoskrnl hal)
add_rostests_file(TARGET ioswdeviceinuse_drv)

#
# IoHelper
#
list(APPEND IOHELPER_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoHelper_drv.c)

add_library(iohelper_drv MODULE ${IOHELPER_DRV_SOURCE})
set_module_type(iohelper_drv kernelmodedriver)
target_link_libraries(iohelper_drv kmtest_printf ${PSEH_LIB})
add_importlibs(iohelper_drv ntoskrnl hal)
target_compile_definitions(iohelper_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(iohelper_drv ../include/kmt_test.h)
add_rostests_file(TARGET iohelper_drv)

#
# IoReadWrite
#
list(APPEND IOREADWRITE_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    IoReadWrite_drv.c)

add_library(ioreadwrite_drv MODULE ${IOREADWRITE_DRV_SOURCE})
set_module_type(ioreadwrite_drv kernelmodedriver)
target_link_libraries(ioreadwrite_drv kmtest_printf ${PSEH_LIB})
add_importlibs(ioreadwrite_drv ntoskrnl hal)
target_compile_definitions(ioreadwrite_drv PRIVATE KMT_STANDALONE_DRIVER)
#add_pch(ioreadwrite_drv ../include/kmt_test.h)
add_rostests_file(TARGET ioreadwrite_drv)

add_library(iopcistartlists_drv MODULE IoPciStartLists_drv.c)
set_module_type(iopcistartlists_drv kernelmodedriver)
add_importlibs(iopcistartlists_drv ntoskrnl hal)
add_rostests_file(TARGET iopcistartlists_drv)
