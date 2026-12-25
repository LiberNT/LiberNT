
list(APPEND SOURCE
    dwmac.c
    e100.c
    e1000.c
    basicnic.c
    realtek.c
    virtio.c)

add_library(basicnic ${SOURCE})
target_include_directories(basicnic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
    target_compile_options(basicnic PRIVATE -fno-builtin)
endif()
add_dependencies(basicnic bugcodes xdk)
