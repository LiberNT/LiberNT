add_executable(d3dcompiler_47_apitest DistanceRegisters.c InputDeclarations.c Linker.c MinimumPrecision.c ResourceArrays.c ShaderModel2.c testlist.c)
set_module_type(d3dcompiler_47_apitest win32cui)
add_importlibs(d3dcompiler_47_apitest d3d9 d3d11 d3dcompiler_47 user32 msvcrt kernel32)
add_rostests_file(TARGET d3dcompiler_47_apitest)
