
spec2def(twinui.appcore.dll twinui.appcore.spec)

add_library(twinui_appcore MODULE
    activation.c
    execute.c
    ${CMAKE_CURRENT_BINARY_DIR}/twinui.appcore.def)

add_idl_reg_scripts(twinui_appcore registry classes.idl)
set_target_properties(twinui_appcore PROPERTIES OUTPUT_NAME "twinui.appcore")
set_module_type(twinui_appcore win32dll)
target_link_libraries(twinui_appcore uuid wine wine_dll_register)
add_importlibs(twinui_appcore appxdeploymentclient oleaut32 ole32 msvcrt kernel32 ntdll)
add_dependencies(twinui_appcore psdk)
add_cd_file(TARGET twinui_appcore DESTINATION libernt/system32 FOR all)
