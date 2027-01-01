
add_executable(oleaut32_apitest NullObject.c OaBuildVersion.c ReleaseOrder.c SafeArrayLimits.c TypeInfoCustData.c TypeLibValues.c usrmarshal64.c testlist.c)
set_module_type(oleaut32_apitest win32cui)
target_link_libraries(oleaut32_apitest uuid)
add_importlibs(oleaut32_apitest ole32 oleaut32 msvcrt kernel32)
add_rostests_file(TARGET oleaut32_apitest)
