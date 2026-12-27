add_executable(btrfs_archive archive.c)
set_module_type(btrfs_archive win32cui)
add_importlibs(btrfs_archive msvcrt kernel32)
add_rostests_file(TARGET btrfs_archive)
