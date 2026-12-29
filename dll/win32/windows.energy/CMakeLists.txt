spec2def(windows.energy.dll windows.energy.spec)

add_library(windows_energy MODULE main.c ${CMAKE_CURRENT_BINARY_DIR}/windows.energy.def)
set_target_properties(windows_energy PROPERTIES OUTPUT_NAME "windows.energy")
add_idl_reg_scripts(windows_energy winrt classes.idl)
set_module_type(windows_energy win32dll)
target_link_libraries(windows_energy uuid wine_dll_canunload)
add_importlibs(windows_energy combase ole32 powrprof msvcrt kernel32 ntdll)
add_cd_file(TARGET windows_energy DESTINATION reactos/system32 FOR all)
