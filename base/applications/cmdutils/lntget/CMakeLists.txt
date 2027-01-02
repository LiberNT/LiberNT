include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/zlib/contrib)

list(APPEND SOURCE
    arp.cpp
    category.cpp
    dependencies.cpp
    details.cpp
    gui.cpp
    hash.cpp
    http.cpp
    installed.cpp
    installer.cpp
    main.cpp
    manifest.cpp
    msix.cpp
    opqueue.cpp
    packagemanager.c
    portable.cpp
    scrollclip.cpp
    source.cpp
    source_trust.cpp
    sqlite_index.cpp
    util.cpp
    yaml.cpp)

add_rc_deps(lntget.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/res/lntget.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/ICON-SOURCE.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/res/home.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/browse.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/installed.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/queue.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/about.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/refresh.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/search.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/back.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/minimize.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/maximize.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/restore.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/close.ico)
add_executable(lntget ${SOURCE} lntget.rc)
set_property(TARGET lntget PROPERTY CXX_STANDARD 17)
set_property(TARGET lntget PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(lntget win32cui UNICODE)
if(MSVC)
    set_target_cpp_properties(lntget WITH_EXCEPTIONS)
endif()
target_link_libraries(lntget cppstl cpprt minizip uuid zlib)
add_importlibs(lntget advapi32 bcrypt combase comctl32 crypt32 gdi32 shell32 user32 wininet msvcrt kernel32 ntdll)
add_cd_file(TARGET lntget DESTINATION libernt/system32 FOR all)
add_cd_file(TARGET lntget DESTINATION libernt/LntGetAliases NAME_ON_CD winget.exe FOR all)
