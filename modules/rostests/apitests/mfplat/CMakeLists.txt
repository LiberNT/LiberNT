
add_executable(mfplat_apitest AacEncoder.c DxgiSurfaceLength.c MediaBufferWrapper.c testlist.c)
set_module_type(mfplat_apitest win32cui)
target_link_libraries(mfplat_apitest uuid mfuuid wmcodecdspuuid)
add_importlibs(mfplat_apitest mfplat d3d11 ole32 msvcrt kernel32)
add_rostests_file(TARGET mfplat_apitest)
