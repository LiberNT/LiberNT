
spec2def(twinapi.appcore.dll twinapi.appcore.spec ADD_IMPORTLIB)

add_library(twinapi_appcore MODULE
    twinapi.appcore.c
    ${CMAKE_CURRENT_BINARY_DIR}/twinapi.appcore.def)

set_target_properties(twinapi_appcore PROPERTIES OUTPUT_NAME "twinapi.appcore")
set_module_type(twinapi_appcore win32dll ENTRYPOINT DllMain 12)
add_importlibs(twinapi_appcore kernel32)
add_cd_file(TARGET twinapi_appcore DESTINATION reactos/system32 FOR all)
