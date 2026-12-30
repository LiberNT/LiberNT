add_executable(nfsd_apitest AclMap.c testlist.c)
target_include_directories(nfsd_apitest PRIVATE
    ${LIBERNT_SOURCE_DIR}/base/services/nfsd
    ${LIBERNT_SOURCE_DIR}/dll/3rdparty/libtirpc/tirpc
    ${LIBERNT_SOURCE_DIR}/drivers/filesystems/nfs
    ${LIBERNT_SOURCE_DIR}/dll/np/nfs)
set_module_type(nfsd_apitest win32cui)
add_importlibs(nfsd_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET nfsd_apitest)
