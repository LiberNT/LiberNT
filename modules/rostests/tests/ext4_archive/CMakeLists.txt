add_executable(ext4_archive archive.c)
set_module_type(ext4_archive win32cui)
add_importlibs(ext4_archive msvcrt kernel32)
add_rostests_file(TARGET ext4_archive)
