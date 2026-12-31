
list(APPEND SOURCE
    asn.cpp
    base64.cpp
    certutil.cpp
    decodehex.cpp
    download.cpp
    hashfile.cpp
    urlcache.cpp
    precomp.h)

add_executable(certutil ${SOURCE})
set_module_type(certutil win32cui UNICODE)
target_link_libraries(certutil conutils)
add_importlibs(certutil winhttp wininet crypt32 advapi32 msvcrt kernel32)
add_pch(certutil precomp.h SOURCE)
add_cd_file(TARGET certutil DESTINATION libernt/system32 FOR all)
