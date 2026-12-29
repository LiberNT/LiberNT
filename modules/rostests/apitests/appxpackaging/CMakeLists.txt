
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib)
add_definitions(-D_LARGEFILE64_SOURCE=1)

add_executable(appxpackaging_apitest appxpackaging.c package.c testlist.c)
set_module_type(appxpackaging_apitest win32cui)
target_link_libraries(appxpackaging_apitest wine zlib uuid)
add_importlibs(appxpackaging_apitest bcrypt ole32 oleaut32 msvcrt kernel32)
add_rostests_file(TARGET appxpackaging_apitest)
