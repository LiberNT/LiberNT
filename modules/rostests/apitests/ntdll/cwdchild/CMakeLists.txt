
add_executable(cwdchild cwdchild.c)
set_module_type(cwdchild nativecui)
target_link_libraries(cwdchild nt)
add_importlibs(cwdchild ntdll)
add_rostests_file(TARGET cwdchild)
